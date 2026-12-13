#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "renderer/ambient_occlusion.hpp"
#include "renderer/anti_aliasing.hpp"
#include "renderer/reflections.hpp"

namespace rmRenderer
{
    class ForwardRenderer;

    // An omitted feature inherits the scene's settings.
    struct RenderSettings
    {
        std::optional<CameraView> camera;
        std::optional<EnvironmentSettings> environment;
        std::optional<AntiAliasingSettings> antiAliasing;
        std::optional<AmbientOcclusionSettings> ambientOcclusion;
        std::optional<ReflectionSettings> reflections;
    };

    struct RenderSettingsFile
    {
        RenderSettings settings;
        std::optional<glm::ivec2> dimensions;
        std::optional<uint32_t> frameCount;
        std::optional<double> fixedTimestepSeconds;
    };

    RenderSettingsFile loadRenderSettings(const std::filesystem::path &path);
    void exportRenderSettings(const std::filesystem::path &path, const ForwardRenderer &renderer);
}
