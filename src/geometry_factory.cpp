#include "geometry_factory.hpp"

#include "macro.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace
{
    /// @brief Appends a face to the mesh LOD
    /// @param lod
    /// @param positions
    /// @param normal
    /// @param tangent
    void appendFace(
        rmRenderer::MeshLodData &lod,
        const std::array<glm::vec3, 4> &positions,
        const glm::vec3 &normal,
        const glm::vec3 &tangent)
    {
        const uint32_t firstVertex = static_cast<uint32_t>(lod.vertices.size());
        const std::array<glm::vec2, 4> texCoords = {
            glm::vec2(0.0f, 0.0f),
            glm::vec2(1.0f, 0.0f),
            glm::vec2(1.0f, 1.0f),
            glm::vec2(0.0f, 1.0f),
        };

        for (uint32_t index = 0; index < positions.size(); ++index)
        {
            lod.vertices.push_back({positions[index], normal, texCoords[index], glm::vec4(tangent, 1.0f)});
        }

        lod.indices.insert(lod.indices.end(), {
            firstVertex + 0,
            firstVertex + 1,
            firstVertex + 2,
            firstVertex + 0,
            firstVertex + 2,
            firstVertex + 3,
        });
    }

    /// @brief Finalizes a mesh from its LOD data
    /// @param lod
    /// @param materialIndex
    /// @return
    rmRenderer::MeshData finishMesh(rmRenderer::MeshLodData &&lod, int32_t materialIndex)
    {
        // Create a single submesh for the entire LOD
        rmRenderer::SubmeshData submesh{};
        submesh.indexCount = static_cast<uint32_t>(lod.indices.size());
        submesh.vertexCount = static_cast<uint32_t>(lod.vertices.size());
        submesh.materialIndex = materialIndex;
        for (const rmRenderer::Vertex &vertex : lod.vertices)
        {
            submesh.localBounds.expand(vertex.position);
        }

        lod.localBounds = submesh.localBounds;
        lod.submeshes.push_back(submesh);

        // Create the final mesh data
        rmRenderer::MeshData mesh{};
        mesh.localBounds = lod.localBounds;
        mesh.lods.push_back(std::move(lod));
        return mesh;
    }
}

namespace rmRenderer::GeometryFactory
{
    MeshData createBox(const BoxDesc &desc)
    {
        RM_ASSERT(desc.size.x > 0.0f && desc.size.y > 0.0f && desc.size.z > 0.0f, "Box size must be positive.");

        const glm::vec3 halfSize = desc.size * 0.5f;
        const float x = halfSize.x;
        const float y = halfSize.y;
        const float z = halfSize.z;
        MeshLodData lod{};

        appendFace(lod, {
            glm::vec3(-x, -y, z), glm::vec3(x, -y, z),
            glm::vec3(x, y, z), glm::vec3(-x, y, z),
        }, glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        appendFace(lod, {
            glm::vec3(x, -y, -z), glm::vec3(-x, -y, -z),
            glm::vec3(-x, y, -z), glm::vec3(x, y, -z),
        }, glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(-1.0f, 0.0f, 0.0f));
        appendFace(lod, {
            glm::vec3(x, -y, z), glm::vec3(x, -y, -z),
            glm::vec3(x, y, -z), glm::vec3(x, y, z),
        }, glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f));
        appendFace(lod, {
            glm::vec3(-x, -y, -z), glm::vec3(-x, -y, z),
            glm::vec3(-x, y, z), glm::vec3(-x, y, -z),
        }, glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        appendFace(lod, {
            glm::vec3(-x, y, z), glm::vec3(x, y, z),
            glm::vec3(x, y, -z), glm::vec3(-x, y, -z),
        }, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        appendFace(lod, {
            glm::vec3(-x, -y, -z), glm::vec3(x, -y, -z),
            glm::vec3(x, -y, z), glm::vec3(-x, -y, z),
        }, glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f));

        return finishMesh(std::move(lod), desc.materialIndex);
    }

    MeshData createBox(const glm::vec3 &size, int32_t materialIndex)
    {
        return createBox(BoxDesc{size, materialIndex});
    }

    MeshData createBox(float width, float height, float depth, int32_t materialIndex)
    {
        return createBox(glm::vec3(width, height, depth), materialIndex);
    }

    MeshData createCube(float sideLength, int32_t materialIndex)
    {
        return createBox(glm::vec3(sideLength), materialIndex);
    }

    MeshData createPlane(const PlaneDesc &desc)
    {
        RM_ASSERT(desc.size.x > 0.0f && desc.size.y > 0.0f, "Plane size must be positive.");

        const glm::vec2 halfSize = desc.size * 0.5f;
        MeshLodData lod{};
        switch (desc.orientation)
        {
        case PlaneOrientation::XY:
            appendFace(lod, {
                glm::vec3(-halfSize.x, -halfSize.y, 0.0f),
                glm::vec3(halfSize.x, -halfSize.y, 0.0f),
                glm::vec3(halfSize.x, halfSize.y, 0.0f),
                glm::vec3(-halfSize.x, halfSize.y, 0.0f),
            }, glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            break;
        case PlaneOrientation::XZ:
            appendFace(lod, {
                glm::vec3(-halfSize.x, 0.0f, halfSize.y),
                glm::vec3(halfSize.x, 0.0f, halfSize.y),
                glm::vec3(halfSize.x, 0.0f, -halfSize.y),
                glm::vec3(-halfSize.x, 0.0f, -halfSize.y),
            }, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            break;
        case PlaneOrientation::YZ:
            appendFace(lod, {
                glm::vec3(0.0f, -halfSize.x, -halfSize.y),
                glm::vec3(0.0f, halfSize.x, -halfSize.y),
                glm::vec3(0.0f, halfSize.x, halfSize.y),
                glm::vec3(0.0f, -halfSize.x, halfSize.y),
            }, glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            break;
        }
        return finishMesh(std::move(lod), desc.materialIndex);
    }

    MeshData createPlane(const glm::vec2 &size, PlaneOrientation orientation, int32_t materialIndex)
    {
        return createPlane(PlaneDesc{size, orientation, materialIndex});
    }

    MeshData createPlane(float width, float height, PlaneOrientation orientation, int32_t materialIndex)
    {
        return createPlane(glm::vec2(width, height), orientation, materialIndex);
    }

    MeshData createUVSphere(const UVSphereDesc &desc)
    {
        RM_ASSERT(desc.radius > 0.0f, "Sphere radius must be positive.");
        RM_ASSERT(desc.longitudeSegments >= 3, "Sphere longitude segment count must be at least 3.");
        RM_ASSERT(desc.latitudeSegments >= 2, "Sphere latitude segment count must be at least 2.");

        MeshLodData lod{};
        const float pi = std::numbers::pi_v<float>;
        for (uint32_t latitude = 0; latitude <= desc.latitudeSegments; ++latitude)
        {
            const float v = static_cast<float>(latitude) / desc.latitudeSegments;
            const float theta = v * pi;
            const float sinTheta = std::sin(theta);
            const float cosTheta = std::cos(theta);

            for (uint32_t longitude = 0; longitude <= desc.longitudeSegments; ++longitude)
            {
                const float u = static_cast<float>(longitude) / desc.longitudeSegments;
                const float phi = u * 2.0f * pi;
                const float sinPhi = std::sin(phi);
                const float cosPhi = std::cos(phi);

                const glm::vec3 normal(sinTheta * cosPhi, cosTheta, sinTheta * sinPhi);
                const glm::vec3 tangent(-sinPhi, 0.0f, cosPhi);
                lod.vertices.push_back({
                    normal * desc.radius,
                    normal,
                    glm::vec2(u, v),
                    glm::vec4(tangent, 1.0f),
                });
            }
        }

        const uint32_t rowSize = desc.longitudeSegments + 1;
        for (uint32_t latitude = 0; latitude < desc.latitudeSegments; ++latitude)
        {
            for (uint32_t longitude = 0; longitude < desc.longitudeSegments; ++longitude)
            {
                const uint32_t current = latitude * rowSize + longitude;
                const uint32_t nextRow = current + rowSize;
                lod.indices.insert(lod.indices.end(), {
                    current, current + 1, nextRow,
                    current + 1, nextRow + 1, nextRow,
                });
            }
        }

        return finishMesh(std::move(lod), desc.materialIndex);
    }

    MeshData createUVSphere(
        float radius,
        uint32_t longitudeSegments,
        uint32_t latitudeSegments,
        int32_t materialIndex)
    {
        return createUVSphere(UVSphereDesc{radius, longitudeSegments, latitudeSegments, materialIndex});
    }
}
