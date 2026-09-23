#pragma once

#include "my_vulkan.hpp"

namespace rmRenderer
{
    struct FxaaSettings
    {
        float edgeThreshold = 0.166f;
        float edgeThresholdMin = 0.0833f;
        float subpixelQuality = 0.75f;

        bool operator==(const FxaaSettings &) const = default;
    };

    struct TaaSettings
    {
        float historyWeight = 0.9f;
        float reactiveStrength = 1.0f;

        bool operator==(const TaaSettings &) const = default;
    };

    enum class AntiAliasingMode
    {
        None,
        Msaa,
        Fxaa,
        Taa,
    };

    struct AntiAliasingSettings
    {
        AntiAliasingMode mode = AntiAliasingMode::None;
        vk::SampleCountFlagBits msaaSamples = vk::SampleCountFlagBits::e4;
        FxaaSettings fxaa{};
        TaaSettings taa{};

        bool operator==(const AntiAliasingSettings &) const = default;
    };
} // namespace rmRenderer
