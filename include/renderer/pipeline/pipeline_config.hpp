#pragma once

#include "my_vulkan.hpp"

#include <cstdint>
#include <vector>

namespace rmRenderer
{
    struct PipelineRenderingConfig
    {
        std::vector<vk::Format> colorAttachmentFormats;
        vk::Format depthAttachmentFormat = vk::Format::eUndefined;
        vk::Format stencilAttachmentFormat = vk::Format::eUndefined;
        vk::SampleCountFlagBits rasterizationSamples = vk::SampleCountFlagBits::e1;
        uint32_t viewMask = 0;

        bool operator==(const PipelineRenderingConfig &) const = default;
    };
} // namespace rmRenderer