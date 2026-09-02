#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "macro.hpp"
#include "mipmap/mipmap_generator.hpp"
#include "util/image_util.hpp"

#include <tuple>

namespace rmRenderer
{
    static bool selectRendererImageFormat(
        const Image &image,
        vk::Format &format)
    {
        if (image.format != Image::Format::RGBA8 ||
            image.componentCount != 4 ||
            image.bitsPerComponent != 8)
        {
            LOG_ERROR(
                "Unsupported image format for renderer upload: components {}, bits per component {}",
                image.componentCount,
                image.bitsPerComponent);
            return false;
        }

        // currently only support RGBA8 format for renderer upload
        format = image.isSRGB ? vk::Format::eR8G8B8A8Srgb : vk::Format::eR8G8B8A8Unorm;
        return true;
    }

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
            stagingBuffer.allocation,
            "Upload.StagingBuffer");

        // create command buffer for transfer operations
        vk::CommandBufferAllocateInfo allocInfo{};
        allocInfo.setCommandPool(transferCommandPool)
            .setLevel(vk::CommandBufferLevel::ePrimary)
            .setCommandBufferCount(1);
        auto [res, commandBuffer] = device.allocateCommandBuffers(allocInfo);
        VK_CHECK(res);
        transferCommandBuffer = commandBuffer[0];
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            transferCommandBuffer,
            "Upload.TransferCommandBuffer");

        vk::FenceCreateInfo fenceInfo{};
        auto [res1, fence] = device.createFence(fenceInfo);
        VK_CHECK(res1);
        transferFence = fence;
        VulkanManager::getInstance().getDebugUtils().setObjectName(transferFence, "Upload.TransferFence");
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
    }

    bool UploadManager::uploadImageToGPU(
        const Image &image,
        GPUImage &gpuImage)
    {
        vk::Format imageFormat = vk::Format::eUndefined;
        if (!selectRendererImageFormat(image, imageFormat))
        {
            return false;
        }

        GPUImageDesc imageDesc{};
        imageDesc.width = static_cast<uint32_t>(image.width);
        imageDesc.height = static_cast<uint32_t>(image.height);
        imageDesc.depth = 1;
        imageDesc.mipLevels = MipmapGenerator::calculateMipLevels(imageDesc.width, imageDesc.height);
        imageDesc.arrayLayers = 1;
        imageDesc.format = imageFormat;
        imageDesc.imageType = vk::ImageType::e2D;
        imageDesc.viewType = vk::ImageViewType::e2D;
        imageDesc.usage = vk::ImageUsageFlagBits::eSampled |
                          vk::ImageUsageFlagBits::eTransferSrc |
                          vk::ImageUsageFlagBits::eTransferDst;

        const std::string imageName = image.name.empty() ? "Upload.Image.Unnamed" : "Upload.Image." + image.name;
        ImageUtil::createImage(allocator, imageDesc, gpuImage, imageName);

        // transfer image data to GPU using staging buffer
        size_t imageDataSize = image.width * image.height * image.componentCount * (image.bitsPerComponent / 8);
        if (imageDataSize > stagingBufferSize)
        {
            resizeStagingBuffer(imageDataSize);
        }
        transferImageData(image, gpuImage);
        MipmapGenerator::getInstance().generateMipmaps(gpuImage);

        LOG_IMAGE_TRACE(
            "Uploaded image '{}' to GPU: {}x{}, format {}, {} mip levels, {} bytes.",
            image.name,
            image.width,
            image.height,
            vk::to_string(imageDesc.format),
            imageDesc.mipLevels,
            imageDataSize);
        return true;
    }

    bool UploadManager::uploadAllImagesToGPU(
        const std::vector<Image> &images,
        std::vector<GPUImage> &gpuImages)
    {
        for (const auto &image : images)
        {
            GPUImage gpuImage{};
            if (!uploadImageToGPU(image, gpuImage))
            {
                return false;
            }

            gpuImages.push_back(gpuImage);
        }
        return true;
    }

    bool UploadManager::uploadAllSamplersToGPU(
        const std::vector<Sampler> &samplers,
        std::vector<GPUSampler> &gpuSamplers)
    {
        for (const auto &sampler : samplers)
        {
            GPUSampler gpuSampler{};
            if (!uploadSamplerToGPU(sampler, gpuSampler))
            {
                return false;
            }
            gpuSamplers.push_back(gpuSampler);
        }
        return true;
    }

    void UploadManager::transferImageData(
        const Image &image,
        const GPUImage &gpuImage,
        vk::ImageLayout currentLayout,
        vk::ImageLayout targetLayout)
    {
        if (image.data.empty() || gpuImage.image == nullptr || gpuImage.allocation == nullptr)
        {
            LOG_ERROR("Invalid image data or GPU image resource!");
            return;
        }

        const size_t expectedImageDataSize =
            image.width * image.height * image.componentCount * (image.bitsPerComponent / 8);
        RM_ASSERT(
            expectedImageDataSize == image.data.size(),
            "Image data size mismatch: expected {} bytes, got {} bytes",
            expectedImageDataSize,
            image.data.size());

        if (image.data.size() > stagingBufferSize)
        {
            resizeStagingBuffer(image.data.size());
            LOG_IMAGE_TRACE(
                "Resized image staging buffer to {} bytes.",
                stagingBufferSize);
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
        VmaAllocation &allocation,
        std::string_view debugName)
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
        VulkanManager::getInstance().getDebugUtils().setObjectName(buffer, debugName);
    }

    bool UploadManager::uploadSamplerToGPU(
        const Sampler &sampler,
        GPUSampler &gpuSampler)
    {
        auto convertFilter = [](Sampler::Filter filter) -> vk::Filter
        {
            switch (filter)
            {
            case Sampler::Filter::Nearest:
                return vk::Filter::eNearest;
            case Sampler::Filter::Linear:
                return vk::Filter::eLinear;
            default:
                LOG_ERROR("Unsupported sampler filter!");
                return vk::Filter::eNearest;
            }
        };
        auto convertMipmapMode = [](Sampler::MipmapMode mipmapMode) -> vk::SamplerMipmapMode
        {
            switch (mipmapMode)
            {
            case Sampler::MipmapMode::None:
            case Sampler::MipmapMode::Nearest:
                return vk::SamplerMipmapMode::eNearest;
            case Sampler::MipmapMode::Linear:
                return vk::SamplerMipmapMode::eLinear;
            default:
                LOG_ERROR("Unsupported sampler mipmap mode!");
                return vk::SamplerMipmapMode::eNearest;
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

        const float maxLod = sampler.mipmapMode == Sampler::MipmapMode::None ? 0.0f : sampler.maxLod;
        gpuSampler.samplerInfo.setMagFilter(convertFilter(sampler.magFilter))
            .setMinFilter(convertFilter(sampler.minFilter))
            .setAddressModeU(convertWrapMode(sampler.wrapS))
            .setAddressModeV(convertWrapMode(sampler.wrapT))
            .setAddressModeW(convertWrapMode(sampler.wrapR))
            .setAnisotropyEnable(false)
            .setMaxAnisotropy(1.0f)
            .setBorderColor(vk::BorderColor::eIntOpaqueBlack)
            .setUnnormalizedCoordinates(false)
            .setCompareEnable(false)
            .setCompareOp(vk::CompareOp::eAlways)
            .setMipmapMode(convertMipmapMode(sampler.mipmapMode))
            .setMipLodBias(0.0f)
            .setMinLod(sampler.minLod)
            .setMaxLod(maxLod); // set maxLod to 0.0f if mipmapMode is None
        auto [res, vkSampler] = device.createSampler(gpuSampler.samplerInfo);
        VK_CHECK(res);
        gpuSampler.sampler = vkSampler;
        VulkanManager::getInstance().getDebugUtils().setObjectName(vkSampler, "Upload.Sampler");
        return true;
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
        {
            LOG_ERROR("Failed to map memory for data transfer!");
            return;
        }

        memcpy(bufferPtr, data, size);
        VK_CHECK(vmaFlushAllocation(allocator, allocation, 0, size));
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
            stagingBuffer.allocation,
            "Upload.StagingBuffer");
        stagingBufferSize = newSize;
    }

    void UploadManager::startSingleTimeCommands(vk::CommandBuffer &commandBuffer)
    {
        vk::CommandBufferBeginInfo beginInfo{};
        beginInfo.setFlags(vk::CommandBufferUsageFlagBits::eOneTimeSubmit);
        auto res = commandBuffer.begin(beginInfo); // Implicitly resets the command buffer.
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
