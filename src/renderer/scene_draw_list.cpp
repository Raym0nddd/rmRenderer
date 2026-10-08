#include "renderer/scene_draw_list.hpp"

#include "macro.hpp"

#include <algorithm>
#include <cmath>

namespace rmRenderer
{
    void SceneDrawBucket::clear()
    {
        oneSided.clear();
        doubleSided.clear();
    }

    void SceneDrawLists::clear()
    {
        opaque.clear();
        masked.clear();
        transparent.clear();
    }

    void buildSceneDrawLists(
        const RenderSceneInput &scene,
        const glm::mat4 &view,
        SceneDrawLists &outDrawLists,
        bool sortTransparentBackToFront)
    {
        outDrawLists.clear();
        uint32_t stableOrder = 0;

        for (const Renderable &renderable : scene.renderables)
        {
            if (!renderable.visible || renderable.mesh >= scene.meshes.size())
            {
                continue;
            }

            const Mesh &mesh = scene.meshes[renderable.mesh];
            if (mesh.lodCount == 0 || mesh.firstLod >= scene.meshLods.size())
            {
                continue;
            }

            const MeshLod &lod = scene.meshLods[mesh.firstLod];
            for (uint32_t submeshOffset = 0;
                 submeshOffset < lod.submeshCount;
                 ++submeshOffset)
            {
                const uint32_t submeshIndex = lod.firstSubmesh + submeshOffset;
                if (submeshIndex >= scene.submeshes.size())
                {
                    continue;
                }

                const Submesh &submesh = scene.submeshes[submeshIndex];
                if (submesh.materialIndex >= scene.materials.size())
                {
                    LOG_ERROR(
                        "Scene draw references invalid material index {}.",
                        submesh.materialIndex);
                    continue;
                }

                const PBRMaterial &material = scene.materials[submesh.materialIndex];
                SceneDrawItem drawItem{
                    .model = renderable.worldTransform,
                    .firstIndex = submesh.firstIndex,
                    .indexCount = submesh.indexCount,
                    .vertexOffset = submesh.vertexOffset,
                    .materialIndex = submesh.materialIndex,
                    .stableOrder = stableOrder++,
                    .doubleSided = material.doubleSided,
                    .castsShadow = renderable.castsShadow,
                };

                switch (material.alphaMode)
                {
                case MaterialAlphaMode::Opaque:
                    (material.doubleSided
                         ? outDrawLists.opaque.doubleSided
                         : outDrawLists.opaque.oneSided)
                        .push_back(drawItem);
                    break;
                case MaterialAlphaMode::Mask:
                    (material.doubleSided
                         ? outDrawLists.masked.doubleSided
                         : outDrawLists.masked.oneSided)
                        .push_back(drawItem);
                    break;
                case MaterialAlphaMode::Blend:
                {
                    if (sortTransparentBackToFront)
                    {
                        const AABB viewBounds = submesh.localBounds.transformed(
                            view * renderable.worldTransform);
                        drawItem.sortDepth = viewBounds.isValid()
                            ? -viewBounds.min.z
                            : 0.0f;
                        if (!std::isfinite(drawItem.sortDepth))
                        {
                            drawItem.sortDepth = 0.0f;
                        }
                    }
                    outDrawLists.transparent.push_back(drawItem);
                    break;
                }
                }
            }
        }

        if (!sortTransparentBackToFront)
        {
            return;
        }

        std::sort(
            outDrawLists.transparent.begin(),
            outDrawLists.transparent.end(),
            [](const SceneDrawItem &lhs, const SceneDrawItem &rhs)
            {
                if (lhs.sortDepth != rhs.sortDepth)
                {
                    return lhs.sortDepth > rhs.sortDepth;
                }
                if (lhs.doubleSided != rhs.doubleSided)
                {
                    return lhs.doubleSided < rhs.doubleSided;
                }
                return lhs.stableOrder < rhs.stableOrder;
            });
    }
} // namespace rmRenderer
