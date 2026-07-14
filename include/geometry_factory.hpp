#pragma once

#include "render_resource.hpp"

namespace rmRenderer::GeometryFactory
{
    enum class PlaneOrientation
    {
        XY,
        XZ,
        YZ,
    };

    struct BoxDesc
    {
        glm::vec3 size{1.0f};
        int32_t materialIndex = InvalidMaterialIndex;
    };

    struct PlaneDesc
    {
        glm::vec2 size{1.0f};
        PlaneOrientation orientation = PlaneOrientation::XY;
        int32_t materialIndex = InvalidMaterialIndex;
    };

    struct UVSphereDesc
    {
        float radius = 0.5f;
        uint32_t longitudeSegments = 32;
        uint32_t latitudeSegments = 16;
        int32_t materialIndex = InvalidMaterialIndex;
    };

    MeshData createBox(const BoxDesc &desc = {});
    MeshData createBox(const glm::vec3 &size, int32_t materialIndex = InvalidMaterialIndex);
    MeshData createBox(float width, float height, float depth, int32_t materialIndex = InvalidMaterialIndex);
    MeshData createCube(float sideLength = 1.0f, int32_t materialIndex = InvalidMaterialIndex);
    MeshData createPlane(const PlaneDesc &desc = {});
    MeshData createPlane(
        const glm::vec2 &size,
        PlaneOrientation orientation = PlaneOrientation::XY,
        int32_t materialIndex = InvalidMaterialIndex);
    MeshData createPlane(
        float width,
        float height,
        PlaneOrientation orientation = PlaneOrientation::XY,
        int32_t materialIndex = InvalidMaterialIndex);
    MeshData createUVSphere(const UVSphereDesc &desc = {});
    MeshData createUVSphere(
        float radius,
        uint32_t longitudeSegments = 32,
        uint32_t latitudeSegments = 16,
        int32_t materialIndex = InvalidMaterialIndex);
} // namespace rmRenderer::GeometryFactory
