#pragma once
#include "render_resource.hpp"
#include "camera.hpp"
#include "light/light.hpp"

#include <filesystem>
#include <optional>
#include <vector>

namespace rmRenderer::GltfLoader
{
    struct PunctualLight
    {
        LightType type;
        glm::vec3 position{};
        glm::vec3 direction{};
        glm::vec3 color{1.0f};
        float intensity;
        std::optional<float> range;
        float innerConeAngle;
        float outerConeAngle;
    };

    struct SceneInfo
    {
        std::optional<CameraView> camera;
        std::vector<PunctualLight> lights;
    };

    bool loadGltfModel(
        const std::filesystem::path &filepath,
        RenderAssetData &outAssetData,
        SceneInfo *outSceneInfo = nullptr);
}
