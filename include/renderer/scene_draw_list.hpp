#pragma once

#include "my_glm.hpp"
#include "render_scene.hpp"

#include <cstdint>
#include <vector>

namespace rmRenderer
{
    struct SceneDrawItem
    {
        glm::mat4 model{1.0f};
        uint32_t firstIndex = 0;
        uint32_t indexCount = 0;
        int32_t vertexOffset = 0;
        uint32_t materialIndex = 0;
        float sortDepth = 0.0f;
        uint32_t stableOrder = 0;
        bool doubleSided = false;
        bool castsShadow = true;
    };

    struct SceneDrawBucket
    {
        std::vector<SceneDrawItem> oneSided;
        std::vector<SceneDrawItem> doubleSided;

        void clear();
    };

    struct SceneDrawLists
    {
        SceneDrawBucket opaque;
        SceneDrawBucket masked;
        std::vector<SceneDrawItem> transparent;

        void clear();
    };

    void buildSceneDrawLists(
        const RenderSceneInput &scene,
        const glm::mat4 &view,
        SceneDrawLists &outDrawLists,
        bool sortTransparentBackToFront = true);
} // namespace rmRenderer
