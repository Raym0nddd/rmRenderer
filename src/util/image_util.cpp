#include "util/image_util.hpp"

#include "macro.hpp"
#include "vulkan_manager.hpp"

namespace rmRenderer::ImageUtil
{
    // OBSOLETE!!!
    // createImage with GPUImageDesc instead
    void createImage(
        VmaAllocator allocator,
        const Image &image,
        vk::ImageUsageFlags usage,
        vk::Image &vkImage,
        vk::ImageCreateInfo &imageInfo,
        VmaAllocation &allocation)
    {
        auto selectImageFormat = [](const Image &image) -> vk::Format
        {
            if (image.bitsPerComponent != 8)
            {
                // FIXME: only support 8 bits per component for now, other formats can be added later
                LOG_ERROR("Unsupported image format with bits per component: " + std::to_string(image.bitsPerComponent));
                return vk::Format::eUndefined;
            }

            switch (image.componentCount)
            {
            case 1:
                return image.isSRGB ? vk::Format::eR8G8B8A8Srgb : vk::Format::eR8G8B8A8Unorm;
            case 3:
                return image.isSRGB ? vk::Format::eR8G8B8Srgb : vk::Format::eR8G8B8Unorm;
            case 4:
                return image.isSRGB ? vk::Format::eR8G8B8A8Srgb : vk::Format::eR8G8B8A8Unorm;
            default:
                LOG_ERROR("Unsupported image format with component count: " + std::to_string(image.componentCount));
                return vk::Format::eUndefined;
            }
        };

        imageInfo.setImageType(vk::ImageType::e2D)
            .setExtent(vk::Extent3D{static_cast<uint32_t>(image.width), static_cast<uint32_t>(image.height), 1})
            .setMipLevels(1)
            .setArrayLayers(1)
            .setFormat(selectImageFormat(image))
            .setTiling(vk::ImageTiling::eOptimal)
            .setUsage(usage)
            .setSharingMode(vk::SharingMode::eExclusive)
            .setInitialLayout(vk::ImageLayout::eUndefined);
        VmaAllocationCreateInfo allocInfo{};
        allocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

        auto res = vmaCreateImage(
            allocator,
            reinterpret_cast<const VkImageCreateInfo *>(&imageInfo),
            &allocInfo,
            reinterpret_cast<VkImage *>(&vkImage),
            &allocation,
            nullptr);
        VK_CHECK(res);
    }

    // create image & imageView with GPUImageDesc, more flexible and easier to use
    void createImage(
        VmaAllocator allocator,
        const GPUImageDesc &gpuImageDesc,
        GPUImage &gpuImage)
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
