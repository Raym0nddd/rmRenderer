#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "macro.hpp"

#include <tuple>

namespace rmRenderer
{
    void UploadManager::init()
    {
        device = VulkanManager::getInstance().getDevice();
        allocator = VulkanManager::getInstance().getAllocator();
        transferQueue = VulkanManager::getInstance().getTransferQueue();
        transferCommandPool = VulkanManager::getInstance().getTransferCommandPool();

        // create staging buffer, 64MB for now, can be resized later if needed
        stagingBufferSize = 64 * 1024 * 1024;
        createBuffer(
            allocator,
            stagingBufferSize,
            vk::BufferUsageFlagBits::eTransferSrc,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
            stagingBuffer.buffer,
            stagingBuffer.allocation);

        // create command buffer for transfer operations
        vk::CommandBufferAllocateInfo allocInfo{};
        allocInfo.setCommandPool(transferCommandPool)
            .setLevel(vk::CommandBufferLevel::ePrimary)
            .setCommandBufferCount(1);
        auto [res, commandBuffer] = device.allocateCommandBuffers(allocInfo);
        VK_CHECK(res);
        transferCommandBuffer = commandBuffer[0];

        vk::FenceCreateInfo fenceInfo{};
        auto [res1, fence] = device.createFence(fenceInfo);
        VK_CHECK(res1);
        transferFence = fence;
    }

    void UploadManager::cleanup()
    {
        // destroy staging buffer
        if (stagingBuffer.buffer)
        {
            vmaDestroyBuffer(allocator, stagingBuffer.buffer, stagingBuffer.allocation);
        }

        // destroy fence
        if (transferFence)
        {
            device.destroyFence(transferFence);
        }

        // destroy command buffer
        if (transferCommandBuffer)
        {
            device.freeCommandBuffers(transferCommandPool, transferCommandBuffer);
        }

        // Images and Sampler should be handled by SceneMgr
        for (const auto& gpuImage : gpuImages)
        {
            if (gpuImage.imageView)
            {
                device.destroyImageView(gpuImage.imageView);
            }
            if (gpuImage.image)
            {
                device.destroyImage(gpuImage.image);
            }
            if (gpuImage.allocation)
            {
                vmaFreeMemory(allocator, gpuImage.allocation);
            }
        }
        gpuImages.clear();

        for (const auto& gpuSampler : gpuSamplers)
        {
            if (gpuSampler.sampler)
            {
                device.destroySampler(gpuSampler.sampler);
            }
        }
        gpuSamplers.clear();
    }

    void UploadManager::cacheImage(const Image& image)
    {
        loadedImages.push_back(image);
    }

    void UploadManager::cacheSampler(const Sampler& sampler)
    {
        loadedSamplers.push_back(sampler);
    }

    void UploadManager::cacheImage(Image&& image)
    {
        loadedImages.push_back(std::move(image));
    }

    void UploadManager::cacheSampler(Sampler&& sampler)
    {
        loadedSamplers.push_back(std::move(sampler));
    }

    bool UploadManager::uploadAllImagesToGPU()
    {
        for (const auto& image : loadedImages)
        {
            GPUImage gpuImage{};
            vk::ImageCreateInfo imageInfo{};
            createImage(
                allocator, 
                image, 
                vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst, 
                gpuImage.image,
                imageInfo, 
                gpuImage.allocation);

            // transfer image data to GPU using staging buffer
            size_t imageDataSize = image.width * image.height * image.componentCount * (image.bitsPerComponent / 8);
            if (imageDataSize > stagingBufferSize)
            {
                resizeStagingBuffer(imageDataSize);
            }
            transferImageData(image, gpuImage);

            // create image view for simplicity
            vk::ImageViewCreateInfo viewInfo{};
            viewInfo.setImage(gpuImage.image)
                .setViewType(vk::ImageViewType::e2D)
                .setFormat(imageInfo.format)
                .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});
            auto [res, imageView] = device.createImageView(viewInfo);
            VK_CHECK(res);
            gpuImage.imageView = imageView;

            gpuImages.push_back(gpuImage);
        }
        return true;
    }

    bool UploadManager::uploadAllSamplersToGPU()
    {
        for (const auto& sampler : loadedSamplers)
        {
            GPUSampler gpuSampler{};
            createSampler(sampler, gpuSampler);
            gpuSamplers.push_back(gpuSampler);
        }
        return true;
    }

    void UploadManager::transferImageData(
        const Image& image, 
        const GPUImage& gpuImage,
        vk::ImageLayout currentLayout,
        vk::ImageLayout targetLayout)
    {
        if (image.data.empty() || gpuImage.image == nullptr || gpuImage.allocation == nullptr)
        {
            LOG_ERROR("Invalid image data or GPU image resource!");
            return;
        }

        // copy image data using staging buffer
        tryMapAndTransferBufferData(allocator, stagingBuffer.allocation, image.data.data(), image.data.size());
        startSingleTimeCommands(transferCommandBuffer);

        // turn layout into transfer dst optimal for copy operation
        // PS: currently graphics queue and transfer queue must be the same
        vk::ImageMemoryBarrier2 barrierBefore{};
        barrierBefore.setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(vk::AccessFlagBits2::eNone)
            .setDstStageMask(vk::PipelineStageFlagBits2::eTransfer)
            .setDstAccessMask(vk::AccessFlagBits2::eTransferWrite)
            .setOldLayout(currentLayout)
            .setNewLayout(vk::ImageLayout::eTransferDstOptimal)
            .setImage(gpuImage.image)
            .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});
        vk::DependencyInfo dependencyInfoBefore{};
        dependencyInfoBefore.setImageMemoryBarriers(barrierBefore);
        transferCommandBuffer.pipelineBarrier2(dependencyInfoBefore);

        vk::BufferImageCopy copyRegion{};
        copyRegion.setBufferOffset(0)
            .setImageSubresource({vk::ImageAspectFlagBits::eColor, 0, 0, 1})
            .setImageExtent({static_cast<uint32_t>(image.width), static_cast<uint32_t>(image.height), 1});
        transferCommandBuffer.copyBufferToImage(
            stagingBuffer.buffer, 
            gpuImage.image, 
            vk::ImageLayout::eTransferDstOptimal, 
            copyRegion);

        // turn layout into shader read only optimal for shader access
        vk::ImageMemoryBarrier2 barrierAfter{};
        barrierAfter.setSrcStageMask(vk::PipelineStageFlagBits2::eTransfer)
            .setSrcAccessMask(vk::AccessFlagBits2::eTransferWrite)
            .setDstStageMask(vk::PipelineStageFlagBits2::eNone)
            .setDstAccessMask(vk::AccessFlagBits2::eNone)
            .setOldLayout(vk::ImageLayout::eTransferDstOptimal)
            .setNewLayout(targetLayout)
            .setImage(gpuImage.image)
            .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});
        vk::DependencyInfo dependencyInfoAfter{};
        dependencyInfoAfter.setImageMemoryBarriers(barrierAfter);
        transferCommandBuffer.pipelineBarrier2(dependencyInfoAfter);

        endSingleTimeCommands(transferCommandBuffer);
    }

    void UploadManager::createBuffer(
        VmaAllocator allocator,
        size_t size,
        vk::BufferUsageFlags usage,
        VmaAllocationCreateFlags flags,
        VmaMemoryUsage memoryUsage,
        vk::Buffer &buffer,
        VmaAllocation &allocation)
    {
        vk::BufferCreateInfo bufferInfo{};
        bufferInfo.setSize(size)
            .setUsage(usage)
            .setSharingMode(vk::SharingMode::eExclusive);
        VmaAllocationCreateInfo allocInfo{};
        allocInfo.usage = memoryUsage;
        allocInfo.flags = flags;
        auto res = vmaCreateBuffer(
            allocator,
            reinterpret_cast<const VkBufferCreateInfo *>(&bufferInfo),
            &allocInfo,
            reinterpret_cast<VkBuffer *>(&buffer),
            &allocation,
            nullptr);
        VK_CHECK(res);
    }

    void UploadManager::createImage(
        VmaAllocator allocator,
        const Image& image,
        vk::ImageUsageFlags usage,
        vk::Image &vkImage,
        vk::ImageCreateInfo &imageInfo,
        VmaAllocation &allocation)
    {
        auto selectImageFormat = [](const Image& image) -> vk::Format
        {
            if (image.bitsPerComponent != 8)
            {
                // only support 8 bits per component for now, other formats can be added later
                LOG_ERROR("Unsupported image format with bits per component: " + std::to_string(image.bitsPerComponent));
                return vk::Format::eUndefined;
            }

            switch (image.componentCount)
            {
                case 1: return vk::Format::eR8G8B8A8Unorm; // treat single channel as RGBA with alpha = 1.0
                case 3: return vk::Format::eR8G8B8Unorm;
                case 4: return vk::Format::eR8G8B8A8Unorm;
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

    void UploadManager::createSampler(
        const Sampler& sampler,
        GPUSampler &gpuSampler)
    {
        auto convertFilter = [](Sampler::Filter filter) -> vk::Filter
        {
            switch (filter)
            {
                case Sampler::Filter::Nearest: 
                case Sampler::Filter::NearestMipmapNearest:
                case Sampler::Filter::NearestMipmapLinear:
                    return vk::Filter::eNearest;
                case Sampler::Filter::Linear: 
                case Sampler::Filter::LinearMipmapNearest:
                case Sampler::Filter::LinearMipmapLinear:
                    return vk::Filter::eLinear;
                default:
                    LOG_ERROR("Unsupported sampler filter!");
                    return vk::Filter::eNearest;
            }
        };
        auto convertMipmapMode = [](Sampler::Filter filter) -> vk::SamplerMipmapMode
        {
            switch (filter)
            {
                case Sampler::Filter::NearestMipmapNearest:
                case Sampler::Filter::LinearMipmapNearest:
                    return vk::SamplerMipmapMode::eNearest;
                case Sampler::Filter::NearestMipmapLinear:
                case Sampler::Filter::LinearMipmapLinear:
                    return vk::SamplerMipmapMode::eLinear;
                default:
                    return vk::SamplerMipmapMode::eNearest; // default to nearest if no mipmap filter specified
            }
        };
        auto convertWrapMode = [](Sampler::WrapMode wrapMode) -> vk::SamplerAddressMode
        {
            switch (wrapMode)
            {
                case Sampler::WrapMode::Repeat:
                    return vk::SamplerAddressMode::eRepeat;
                case Sampler::WrapMode::MirroredRepeat:
                    return vk::SamplerAddressMode::eMirroredRepeat;
                case Sampler::WrapMode::ClampToEdge:
                    return vk::SamplerAddressMode::eClampToEdge;
                default:
                    LOG_ERROR("Unsupported sampler wrap mode!");
                    return vk::SamplerAddressMode::eRepeat;
            }
        };

        
        gpuSampler.samplerInfo.setMagFilter(convertFilter(sampler.magFilter))
            .setMinFilter(convertFilter(sampler.minFilter))
            .setAddressModeU(convertWrapMode(sampler.wrapS))
            .setAddressModeV(convertWrapMode(sampler.wrapT))
            .setAddressModeW(convertWrapMode(sampler.wrapT)) // treat wrapT as wrapR for 2D sampler
            .setAnisotropyEnable(false)
            .setMaxAnisotropy(1.0f)
            .setBorderColor(vk::BorderColor::eIntOpaqueBlack)
            .setUnnormalizedCoordinates(false)
            .setCompareEnable(false)
            .setCompareOp(vk::CompareOp::eAlways)
            .setMipmapMode(convertMipmapMode(sampler.magFilter))
            .setMipLodBias(0.0f)
            .setMinLod(0.0f)
            .setMaxLod(0.0f);
        auto [res, vkSampler] = device.createSampler(gpuSampler.samplerInfo);
        VK_CHECK(res);
        gpuSampler.sampler = vkSampler;
    }

    void UploadManager::tryMapAndTransferBufferData(
        VmaAllocator allocator,
        VmaAllocation allocation,
        const void *data,
        size_t size)
    {
        void *bufferPtr = nullptr;
        auto res = vmaMapMemory(allocator, allocation, &bufferPtr);
        VK_CHECK(res);

        if (!bufferPtr)
            LOG_ERROR("Failed to map memory for data transfer!");

        memcpy(bufferPtr, data, size);
        vmaFlushAllocation(allocator, allocation, 0, size);
        vmaUnmapMemory(allocator, allocation);
    }

    void UploadManager::resizeStagingBuffer(size_t newSize)
    {
        if (stagingBuffer.buffer)
        {
            vmaDestroyBuffer(allocator, stagingBuffer.buffer, stagingBuffer.allocation);
        }
        
        createBuffer(
            allocator,
            newSize,
            vk::BufferUsageFlagBits::eTransferSrc,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
            stagingBuffer.buffer,
            stagingBuffer.allocation);
        stagingBufferSize = newSize;
    }

    void UploadManager::startSingleTimeCommands(vk::CommandBuffer &commandBuffer)
    {
        vk::CommandBufferBeginInfo beginInfo{};
        beginInfo.setFlags(vk::CommandBufferUsageFlagBits::eOneTimeSubmit);
        auto res = commandBuffer.begin(beginInfo);  // will automately reset
        VK_CHECK(res);
    }

    void UploadManager::endSingleTimeCommands(vk::CommandBuffer &commandBuffer)
    {
        auto res = commandBuffer.end();
        VK_CHECK(res);

        vk::SubmitInfo submitInfo{};
        submitInfo.setCommandBuffers(commandBuffer);
        res = transferQueue.submit(submitInfo, transferFence);
        VK_CHECK(res);

        // wait and reset fence for next use
        res = device.waitForFences(transferFence, VK_TRUE, std::numeric_limits<uint64_t>::max());
        VK_CHECK(res);
        res = device.resetFences(transferFence);
        VK_CHECK(res);
    }
} // namespace rmRenderer
