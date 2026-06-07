#pragma once

#include "my_vulkan.hpp"
#include "render_resource.hpp"

#include <vma/vk_mem_alloc.h>

namespace rmRenderer::ImageUtil
{
    void createImage(
        VmaAllocator allocator,
        const Image &image,
        vk::ImageUsageFlags usage,
        vk::Image &vkImage,
        vk::ImageCreateInfo &imageInfo,
        VmaAllocation &allocation);

    void createImage(
        VmaAllocator allocator,
        const GPUImageDesc &gpuImageDesc,
        GPUImage &gpuImage);

    void destroyImage(
        vk::Device device,
        VmaAllocator allocator,
        GPUImage &gpuImage);

    void cmdTransitionImageLayout(
        vk::CommandBuffer cmd,
        GPUImage &image,
        vk::ImageLayout oldLayout,
        vk::ImageLayout newLayout,
        vk::PipelineStageFlags2 srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        vk::AccessFlags2 srcAccessMask = vk::AccessFlagBits2::eNone,
        vk::PipelineStageFlags2 dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        vk::AccessFlags2 dstAccessMask = vk::AccessFlagBits2::eNone,
        vk::ImageAspectFlags aspectMask = vk::ImageAspectFlagBits::eColor,
        uint32_t baseMipLevel = 0,
        uint32_t mipLevels = 0,
        uint32_t baseArrayLayer = 0,
        uint32_t arrayLayers = 0);
} // namespace rmRenderer::ImageUtil
