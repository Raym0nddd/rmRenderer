#include "util/image_util.hpp"

#include "macro.hpp"
#include "vulkan_manager.hpp"

namespace rmRenderer::ImageUtil
{
    // create image & imageView with GPUImageDesc, more flexible and easier to use
    void createImage(
        VmaAllocator allocator,
        const GPUImageDesc &gpuImageDesc,
        GPUImage &gpuImage,
        std::string_view debugName)
    {
        vk::ImageCreateInfo imageInfo{};
        imageInfo.setImageType(gpuImageDesc.imageType)
            .setFormat(gpuImageDesc.format)
            .setExtent({gpuImageDesc.width, gpuImageDesc.height, gpuImageDesc.depth})
            .setMipLevels(gpuImageDesc.mipLevels)
            .setArrayLayers(gpuImageDesc.arrayLayers)
            .setSamples(vk::SampleCountFlagBits::e1)
            .setTiling(vk::ImageTiling::eOptimal)
            .setUsage(gpuImageDesc.usage)
            .setSharingMode(vk::SharingMode::eExclusive)
            .setInitialLayout(vk::ImageLayout::eUndefined)
            .setFlags(gpuImageDesc.flags);

        VmaAllocationCreateInfo allocInfo{};
        allocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

        auto res = vmaCreateImage(
            allocator,
            reinterpret_cast<const VkImageCreateInfo *>(&imageInfo),
            &allocInfo,
            reinterpret_cast<VkImage *>(&gpuImage.image),
            &gpuImage.allocation,
            nullptr);
        VK_CHECK(res);

        vk::ImageViewCreateInfo viewInfo{};
        viewInfo.setImage(gpuImage.image)
            .setViewType(gpuImageDesc.viewType)
            .setFormat(gpuImageDesc.format)
            .setSubresourceRange({
                vk::ImageAspectFlagBits::eColor,
                0,
                gpuImageDesc.mipLevels,
                0,
                gpuImageDesc.arrayLayers,
            });

        vk::Device device = VulkanManager::getInstance().getDevice();
        auto [viewRes, imageView] = device.createImageView(viewInfo);
        VK_CHECK(viewRes);

        gpuImage.imageView = imageView;
        gpuImage.desc = gpuImageDesc;

        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(gpuImage.image, debugName);
        if (!debugName.empty())
        {
            debugUtils.setObjectName(gpuImage.imageView, std::string(debugName) + ".View");
        }
    }

    void destroyImage(
        vk::Device device,
        VmaAllocator allocator,
        GPUImage &gpuImage)
    {
        if (gpuImage.imageView)
        {
            device.destroyImageView(gpuImage.imageView);
            gpuImage.imageView = nullptr;
        }

        if (gpuImage.image && gpuImage.allocation)
        {
            vmaDestroyImage(allocator, gpuImage.image, gpuImage.allocation);
            gpuImage.image = nullptr;
            gpuImage.allocation = nullptr;
            gpuImage.desc = {};
        }
    }

    void cmdTransitionImageLayout(
        vk::CommandBuffer cmd,
        GPUImage &image,
        vk::ImageLayout oldLayout,
        vk::ImageLayout newLayout,
        vk::PipelineStageFlags2 srcStageMask,
        vk::AccessFlags2 srcAccessMask,
        vk::PipelineStageFlags2 dstStageMask,
        vk::AccessFlags2 dstAccessMask,
        vk::ImageAspectFlags aspectMask,
        uint32_t baseMipLevel,
        uint32_t levelCount,
        uint32_t baseArrayLayer,
        uint32_t layerCount)
    {
        if (!cmd || !image.image)
        {
            LOG_ERROR("Invalid command buffer or image for layout transition!");
            return;
        }

        const uint32_t mipLevels = levelCount == 0 ? image.desc.mipLevels == 0 ? 1 : image.desc.mipLevels : levelCount;
        const uint32_t arrayLayers = layerCount == 0 ? image.desc.arrayLayers == 0 ? 1 : image.desc.arrayLayers : layerCount;

        vk::ImageMemoryBarrier2 barrier{};
        barrier.setSrcStageMask(srcStageMask)
            .setSrcAccessMask(srcAccessMask)
            .setDstStageMask(dstStageMask)
            .setDstAccessMask(dstAccessMask)
            .setOldLayout(oldLayout)
            .setNewLayout(newLayout)
            .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
            .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED) // current graphics queue and transfer queue are the same
            .setImage(image.image)
            .setSubresourceRange({
                aspectMask,
                baseMipLevel,
                mipLevels,
                baseArrayLayer,
                arrayLayers,
            });

        vk::DependencyInfo dependencyInfo{};
        dependencyInfo.setImageMemoryBarriers(barrier);

        cmd.pipelineBarrier2(dependencyInfo);
    }
} // namespace rmRenderer::ImageUtil
