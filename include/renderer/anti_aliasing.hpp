#pragma once

#include "my_vulkan.hpp"

namespace rmRenderer
{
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

        bool operator==(const AntiAliasingSettings &) const = default;
    };
} // namespace rmRenderer