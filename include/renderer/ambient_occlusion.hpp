#pragma once

#include <algorithm>
#include <cstdint>

namespace rmRenderer
{
    enum class AmbientOcclusionMode
    {
        None,
        Gtao,
    };

    struct GtaoSettings
    {
        float radius = 1.0f;
        float falloffStart = 0.6f;
        float thickness = 0.25f;
        float intensity = 1.0f;
        uint32_t sliceCount = 3;
        uint32_t stepsPerSlice = 3;

        bool operator==(const GtaoSettings &) const = default;
    };

    struct AmbientOcclusionSettings
    {
        AmbientOcclusionMode mode = AmbientOcclusionMode::None;
        GtaoSettings gtao{};

        bool operator==(const AmbientOcclusionSettings &) const = default;
    };

    inline GtaoSettings sanitizeGtaoSettings(const GtaoSettings &settings)
    {
        return {
            .radius = std::clamp(settings.radius, 0.05f, 10.0f),
            .falloffStart = std::clamp(settings.falloffStart, 0.0f, 0.99f),
            .thickness = std::clamp(settings.thickness, 0.0f, 2.0f),
            .intensity = std::clamp(settings.intensity, 0.0f, 4.0f),
            .sliceCount = std::clamp(settings.sliceCount, 1u, 8u),
            .stepsPerSlice = std::clamp(settings.stepsPerSlice, 1u, 8u),
        };
    }
} // namespace rmRenderer
