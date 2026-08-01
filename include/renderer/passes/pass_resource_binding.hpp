#pragma once

#include "my_vulkan.hpp"

namespace rmRenderer
{
    struct PassImageBinding
    {
        vk::Image image = nullptr;
        vk::ImageView imageView = nullptr;
        vk::ImageSubresourceRange subresource{};
        vk::Format format = vk::Format::eUndefined;
        vk::Extent2D extent{};
        vk::SampleCountFlagBits samples =
            vk::SampleCountFlagBits::e1;
        vk::ImageLayout layout = vk::ImageLayout::eUndefined;
        vk::PipelineStageFlags2 stages{};
        vk::AccessFlags2 access{};

        explicit operator bool() const
        {
            return image &&
                   imageView &&
                   format != vk::Format::eUndefined &&
                   extent.width > 0 &&
                   extent.height > 0;
        }
    };

    struct PassColorAttachmentBinding
    {
        PassImageBinding image;
        vk::AttachmentLoadOp loadOp =
            vk::AttachmentLoadOp::eDontCare;
        vk::AttachmentStoreOp storeOp =
            vk::AttachmentStoreOp::eStore;
        vk::ClearValue clearValue{};

        PassImageBinding resolveImage;
        vk::ResolveModeFlagBits resolveMode =
            vk::ResolveModeFlagBits::eNone;
    };

    struct PassDepthAttachmentBinding
    {
        PassImageBinding image;
        vk::AttachmentLoadOp loadOp =
            vk::AttachmentLoadOp::eClear;
        vk::AttachmentStoreOp storeOp =
            vk::AttachmentStoreOp::eDontCare;
        vk::ClearValue clearValue{};
    };
} // namespace rmRenderer
