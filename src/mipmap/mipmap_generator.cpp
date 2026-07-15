#include "mipmap/mipmap_generator.hpp"
#include "vulkan_manager.hpp"
#include "macro.hpp"
#include "util/image_util.hpp"

#include <array>
#include <vector>

namespace rmRenderer
{
    bool MipmapGenerator::init()
    {
        device = VulkanManager::getInstance().getDevice();
        allocator = VulkanManager::getInstance().getAllocator();

        if (!device)
        {
            device = VulkanManager::getInstance().getDevice();
            allocator = VulkanManager::getInstance().getAllocator();
        }

        // create descriptor set layout, pipeline layout and pipeline for cubemap mipmap generation
        if (!createDescriptorSetLayout() ||
            !createDescriptorSet() ||
            !createPipelineLayout() ||
            !createPipeline() ||
            !createSampler())
        {
            LOG_ERROR("Failed to create Vulkan resources for mipmap generation!");
            return false;
        }

        initialized = true;
        return true;
    }

    bool MipmapGenerator::cleanup()
    {
        if (!device)
            return false;

        if (samplerCubemap)
        {
            device.destroySampler(samplerCubemap);
            samplerCubemap = nullptr;
        }
        if (pipelineCubemap)
        {
            device.destroyPipeline(pipelineCubemap);
            pipelineCubemap = nullptr;
        }
        if (pipelineLayoutCubemap)
        {
            device.destroyPipelineLayout(pipelineLayoutCubemap);
            pipelineLayoutCubemap = nullptr;
        }
        if (descriptorPoolCubemap)
        {
            device.destroyDescriptorPool(descriptorPoolCubemap);
            descriptorPoolCubemap = nullptr;
            descriptorSetsCubemap.clear();
        }
        if (descriptorSetLayoutCubemap)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayoutCubemap);
            descriptorSetLayoutCubemap = nullptr;
        }

        initialized = false;
        return true;
    }

    void MipmapGenerator::generateMipmaps(GPUImage &image)
    {
        generateMipmaps(
            image,
            vk::ImageLayout::eShaderReadOnlyOptimal,
            vk::ImageLayout::eShaderReadOnlyOptimal);
    }

    void MipmapGenerator::generateMipmaps(
        GPUImage &image,
        vk::ImageLayout currentLayout,
        vk::ImageLayout targetLayout)
    {
        if (!ensureInitialized())
            return;

        if (!image.image)
        {
            LOG_ERROR("Invalid image for mipmap generation!");
            return;
        }

        if (image.desc.mipLevels <= 1)
            return;

        if (isImage2D(image))
        {
            generateImage2DMipmaps(image, currentLayout, targetLayout);
            return;
        }

        if (isCubemap(image))
        {
            generateCubemapMipmaps(image, currentLayout, targetLayout);
            return;
        }

        LOG_ERROR("Unsupported image type for mipmap generation!");
    }

    bool MipmapGenerator::isCubemap(const GPUImage &image) const
    {
        return image.desc.viewType == vk::ImageViewType::eCube &&
               image.desc.arrayLayers == CubemapLayerCount;
    }

    bool MipmapGenerator::isImage2D(const GPUImage &image) const
    {
        return image.desc.imageType == vk::ImageType::e2D &&
               image.desc.viewType == vk::ImageViewType::e2D &&
               image.desc.arrayLayers == 1;
    }

    void MipmapGenerator::generateCubemapMipmaps(
        GPUImage &image,
        vk::ImageLayout currentLayout,
        vk::ImageLayout targetLayout)
    {
        if (!(image.desc.usage & vk::ImageUsageFlagBits::eSampled) ||
            !(image.desc.usage & vk::ImageUsageFlagBits::eStorage))
        {
            LOG_ERROR("Cubemap mipmap image usage must include sampled and storage flags!");
            return;
        }

        // 1. create image views for each mip level
        std::vector<vk::ImageView> mipViews;
        mipViews.reserve(image.desc.mipLevels);
        for (uint32_t mipLevel = 0; mipLevel < image.desc.mipLevels; ++mipLevel)
        {
            vk::ImageViewCreateInfo viewInfo{};
            viewInfo.setImage(image.image)
                .setViewType(vk::ImageViewType::e2DArray)
                .setFormat(image.desc.format)
                .setSubresourceRange({
                    vk::ImageAspectFlagBits::eColor,
                    mipLevel,
                    1,
                    0,
                    CubemapLayerCount,
                });

            auto [res, view] = device.createImageView(viewInfo);
            VK_CHECK(res);
            mipViews.push_back(view);
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                view,
                "Mipmap.Cubemap.MipView[" + std::to_string(mipLevel) + "]");
        }

        const uint32_t mipPassCount = image.desc.mipLevels - 1;
        if (mipPassCount > MaxMipmapDescriptorSets)
        {
            LOG_ERROR("Cubemap mip levels exceed mipmap descriptor pool capacity!");
            for (vk::ImageView view : mipViews)
            {
                device.destroyImageView(view);
            }
            return;
        }

        VulkanManager::getInstance().immediateSubmit(
            QueueType::Compute,
            [&](vk::CommandBuffer cmd)
            {
                ScopedDebugLabel passLabel(
                    VulkanManager::getInstance().getDebugUtils(),
                    cmd,
                    "Mipmap.Cubemap",
                    DebugLabelColor::Mipmap);

                // 2. execute compute shader to generate mipmaps for each level
                cmd.bindPipeline(vk::PipelineBindPoint::eCompute, pipelineCubemap);

                vk::ImageLayout srcMipLayout = currentLayout;
                for (uint32_t dstMipLevel = 1; dstMipLevel < image.desc.mipLevels; ++dstMipLevel)
                {
                    const std::string mipLabelName =
                        "Mipmap.Cubemap.Mip[" + std::to_string(dstMipLevel) + "]";
                    ScopedDebugLabel mipLabel(
                        VulkanManager::getInstance().getDebugUtils(),
                        cmd,
                        mipLabelName,
                        DebugLabelColor::Mipmap);

                    const uint32_t srcMipLevel = dstMipLevel - 1;
                    const uint32_t srcWidth = mipDimension(image.desc.width, srcMipLevel);
                    const uint32_t srcHeight = mipDimension(image.desc.height, srcMipLevel);
                    const uint32_t dstWidth = mipDimension(image.desc.width, dstMipLevel);
                    const uint32_t dstHeight = mipDimension(image.desc.height, dstMipLevel);

                    if (srcMipLayout != vk::ImageLayout::eShaderReadOnlyOptimal)
                    {
                        ImageUtil::cmdTransitionImageLayout(
                            cmd,
                            image,
                            srcMipLayout,
                            vk::ImageLayout::eShaderReadOnlyOptimal,
                            vk::PipelineStageFlagBits2::eComputeShader,
                            vk::AccessFlagBits2::eShaderStorageWrite,
                            vk::PipelineStageFlagBits2::eComputeShader,
                            vk::AccessFlagBits2::eShaderSampledRead,
                            vk::ImageAspectFlagBits::eColor,
                            srcMipLevel,
                            1,
                            0,
                            image.desc.arrayLayers);
                    }

                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        image,
                        vk::ImageLayout::eUndefined,
                        vk::ImageLayout::eGeneral,
                        vk::PipelineStageFlagBits2::eAllCommands,
                        vk::AccessFlagBits2::eMemoryWrite,
                        vk::PipelineStageFlagBits2::eComputeShader,
                        vk::AccessFlagBits2::eShaderStorageWrite,
                        vk::ImageAspectFlagBits::eColor,
                        dstMipLevel,
                        1,
                        0,
                        image.desc.arrayLayers);

                    vk::DescriptorImageInfo srcImageInfo{};
                    srcImageInfo.setSampler(samplerCubemap)
                        .setImageView(mipViews[srcMipLevel])
                        .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

                    vk::DescriptorImageInfo dstImageInfo{};
                    dstImageInfo.setImageView(mipViews[dstMipLevel])
                        .setImageLayout(vk::ImageLayout::eGeneral);

                    std::array<vk::WriteDescriptorSet, 2> descriptorWrites{};
                    const vk::DescriptorSet mipDescriptorSet = descriptorSetsCubemap[dstMipLevel - 1];

                    descriptorWrites[0].setDstSet(mipDescriptorSet).setDstBinding(0).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(srcImageInfo);
                    descriptorWrites[1].setDstSet(mipDescriptorSet).setDstBinding(1).setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(dstImageInfo);
                    device.updateDescriptorSets(descriptorWrites, {});

                    cmd.bindDescriptorSets(
                        vk::PipelineBindPoint::eCompute,
                        pipelineLayoutCubemap,
                        0,
                        mipDescriptorSet,
                        {});

                    PushConstantsGenerateMipmap pushConstants{};
                    pushConstants.srcWidth = srcWidth;
                    pushConstants.srcHeight = srcHeight;
                    pushConstants.dstWidth = dstWidth;
                    pushConstants.dstHeight = dstHeight;

                    cmd.pushConstants(
                        pipelineLayoutCubemap,
                        vk::ShaderStageFlagBits::eCompute,
                        0,
                        sizeof(PushConstantsGenerateMipmap),
                        &pushConstants);

                    const uint32_t groupCountX = (dstWidth + MipmapLocalSizeX - 1) / MipmapLocalSizeX;
                    const uint32_t groupCountY = (dstHeight + MipmapLocalSizeY - 1) / MipmapLocalSizeY;
                    cmd.dispatch(groupCountX, groupCountY, CubemapLayerCount);

                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        image,
                        vk::ImageLayout::eGeneral,
                        vk::ImageLayout::eShaderReadOnlyOptimal,
                        vk::PipelineStageFlagBits2::eComputeShader,
                        vk::AccessFlagBits2::eShaderStorageWrite,
                        vk::PipelineStageFlagBits2::eComputeShader,
                        vk::AccessFlagBits2::eShaderSampledRead,
                        vk::ImageAspectFlagBits::eColor,
                        dstMipLevel,
                        1,
                        0,
                        image.desc.arrayLayers);

                    srcMipLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
                }

                if (targetLayout != vk::ImageLayout::eShaderReadOnlyOptimal)
                {
                    for (uint32_t mipLevel = 0; mipLevel < image.desc.mipLevels; ++mipLevel)
                    {
                        ImageUtil::cmdTransitionImageLayout(
                            cmd,
                            image,
                            vk::ImageLayout::eShaderReadOnlyOptimal,
                            targetLayout,
                            vk::PipelineStageFlagBits2::eComputeShader,
                            vk::AccessFlagBits2::eShaderSampledRead,
                            vk::PipelineStageFlagBits2::eAllCommands,
                            vk::AccessFlagBits2::eNone,
                            vk::ImageAspectFlagBits::eColor,
                            mipLevel,
                            1,
                            0,
                            image.desc.arrayLayers);
                    }
                }
            });

        for (vk::ImageView view : mipViews)
        {
            device.destroyImageView(view);
        }
    }

    void MipmapGenerator::generateImage2DMipmaps(
        GPUImage &image,
        vk::ImageLayout currentLayout,
        vk::ImageLayout targetLayout)
    {
        if (!(image.desc.usage & vk::ImageUsageFlagBits::eSampled) ||
            !(image.desc.usage & vk::ImageUsageFlagBits::eTransferSrc) ||
            !(image.desc.usage & vk::ImageUsageFlagBits::eTransferDst))
        {
            LOG_ERROR("Image2D mipmap image usage must include sampled, transfer src and transfer dst flags!");
            return;
        }

        if (image.desc.width == 0 || image.desc.height == 0)
        {
            LOG_ERROR("Invalid Image2D size for mipmap generation!");
            return;
        }

        if (currentLayout == vk::ImageLayout::eUndefined)
        {
            LOG_ERROR("Cannot generate Image2D mipmaps from an undefined base mip layout!");
            return;
        }

        VulkanManager::getInstance().immediateSubmit(
            QueueType::Transfer,
            [&](vk::CommandBuffer cmd)
            {
                ScopedDebugLabel passLabel(
                    VulkanManager::getInstance().getDebugUtils(),
                    cmd,
                    "Mipmap.Image2D",
                    DebugLabelColor::Mipmap);

                // 1. transition base mip level to transfer src optimal if needed
                if (currentLayout != vk::ImageLayout::eTransferSrcOptimal)
                {
                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        image,
                        currentLayout,
                        vk::ImageLayout::eTransferSrcOptimal,
                        vk::PipelineStageFlagBits2::eAllCommands,
                        vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
                        vk::PipelineStageFlagBits2::eTransfer,
                        vk::AccessFlagBits2::eTransferRead,
                        vk::ImageAspectFlagBits::eColor,
                        0,
                        1,
                        0,
                        1);
                }

                // 2. generate mipmaps for each level using transfer blits
                for (uint32_t dstMipLevel = 1; dstMipLevel < image.desc.mipLevels; ++dstMipLevel)
                {
                    const std::string mipLabelName =
                        "Mipmap.Image2D.Mip[" + std::to_string(dstMipLevel) + "]";
                    ScopedDebugLabel mipLabel(
                        VulkanManager::getInstance().getDebugUtils(),
                        cmd,
                        mipLabelName,
                        DebugLabelColor::Mipmap);

                    const uint32_t srcMipLevel = dstMipLevel - 1;
                    const uint32_t srcWidth = mipDimension(image.desc.width, srcMipLevel);
                    const uint32_t srcHeight = mipDimension(image.desc.height, srcMipLevel);
                    const uint32_t dstWidth = mipDimension(image.desc.width, dstMipLevel);
                    const uint32_t dstHeight = mipDimension(image.desc.height, dstMipLevel);

                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        image,
                        vk::ImageLayout::eUndefined,
                        vk::ImageLayout::eTransferDstOptimal,
                        vk::PipelineStageFlagBits2::eNone,
                        vk::AccessFlagBits2::eNone,
                        vk::PipelineStageFlagBits2::eTransfer,
                        vk::AccessFlagBits2::eTransferWrite,
                        vk::ImageAspectFlagBits::eColor,
                        dstMipLevel,
                        1,
                        0,
                        1);

                    vk::ImageBlit blit{};
                    blit.setSrcSubresource({vk::ImageAspectFlagBits::eColor, srcMipLevel, 0, 1})
                        .setSrcOffsets({
                            vk::Offset3D{0, 0, 0},
                            vk::Offset3D{static_cast<int32_t>(srcWidth), static_cast<int32_t>(srcHeight), 1},
                        })
                        .setDstSubresource({vk::ImageAspectFlagBits::eColor, dstMipLevel, 0, 1})
                        .setDstOffsets({
                            vk::Offset3D{0, 0, 0},
                            vk::Offset3D{static_cast<int32_t>(dstWidth), static_cast<int32_t>(dstHeight), 1},
                        });

                    cmd.blitImage(
                        image.image,
                        vk::ImageLayout::eTransferSrcOptimal,
                        image.image,
                        vk::ImageLayout::eTransferDstOptimal,
                        blit,
                        vk::Filter::eLinear);

                    // 3. transition src mip level to shader read-only optimal for sampling
                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        image,
                        vk::ImageLayout::eTransferSrcOptimal,
                        vk::ImageLayout::eShaderReadOnlyOptimal,
                        vk::PipelineStageFlagBits2::eTransfer,
                        vk::AccessFlagBits2::eTransferRead,
                        vk::PipelineStageFlagBits2::eAllCommands,
                        vk::AccessFlagBits2::eShaderSampledRead,
                        vk::ImageAspectFlagBits::eColor,
                        srcMipLevel,
                        1,
                        0,
                        1);

                    const bool isLastMip = dstMipLevel == image.desc.mipLevels - 1;
                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        image,
                        vk::ImageLayout::eTransferDstOptimal,
                        isLastMip ? vk::ImageLayout::eShaderReadOnlyOptimal : vk::ImageLayout::eTransferSrcOptimal,
                        vk::PipelineStageFlagBits2::eTransfer,
                        vk::AccessFlagBits2::eTransferWrite,
                        isLastMip ? vk::PipelineStageFlagBits2::eAllCommands : vk::PipelineStageFlagBits2::eTransfer,
                        isLastMip ? vk::AccessFlagBits2::eShaderSampledRead : vk::AccessFlagBits2::eTransferRead,
                        vk::ImageAspectFlagBits::eColor,
                        dstMipLevel,
                        1,
                        0,
                        1);
                }

                // 4. transition the all mip level to the target layout if needed
                if (targetLayout != vk::ImageLayout::eShaderReadOnlyOptimal)
                {
                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        image,
                        vk::ImageLayout::eShaderReadOnlyOptimal,
                        targetLayout,
                        vk::PipelineStageFlagBits2::eAllCommands,
                        vk::AccessFlagBits2::eShaderSampledRead,
                        vk::PipelineStageFlagBits2::eAllCommands,
                        vk::AccessFlagBits2::eNone,
                        vk::ImageAspectFlagBits::eColor,
                        0,
                        image.desc.mipLevels,
                        0,
                        1);
                }
            });
    }

    bool MipmapGenerator::ensureInitialized()
    {
        if (initialized)
            return true;

        return init();
    }

    bool MipmapGenerator::createDescriptorSetLayout()
    {
        vk::DescriptorSetLayoutBinding sampledImageBinding{};
        sampledImageBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eCompute);

        vk::DescriptorSetLayoutBinding storageImageBinding{};
        storageImageBinding.setBinding(1)
            .setDescriptorType(vk::DescriptorType::eStorageImage)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eCompute);

        std::array<vk::DescriptorSetLayoutBinding, 2> bindings = {
            sampledImageBinding,
            storageImageBinding,
        };

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(bindings);

        auto [res, layout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(res);
        descriptorSetLayoutCubemap = layout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorSetLayoutCubemap,
            "Mipmap.Cubemap.DescriptorSetLayout");

        return true;
    }

    bool MipmapGenerator::createDescriptorSet()
    {
        std::array<vk::DescriptorPoolSize, 2> poolSizes = {
            vk::DescriptorPoolSize{}
                .setType(vk::DescriptorType::eCombinedImageSampler)
                .setDescriptorCount(MaxMipmapDescriptorSets),
            vk::DescriptorPoolSize{}
                .setType(vk::DescriptorType::eStorageImage)
                .setDescriptorCount(MaxMipmapDescriptorSets),
        };

        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSizes)
            .setMaxSets(MaxMipmapDescriptorSets);

        auto [poolRes, pool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolRes);
        descriptorPoolCubemap = pool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorPoolCubemap,
            "Mipmap.Cubemap.DescriptorPool");

        std::vector<vk::DescriptorSetLayout> setLayouts(MaxMipmapDescriptorSets, descriptorSetLayoutCubemap);
        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(descriptorPoolCubemap)
            .setDescriptorSetCount(MaxMipmapDescriptorSets)
            .setSetLayouts(setLayouts);

        auto [allocRes, sets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        descriptorSetsCubemap = sets;
        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        for (size_t descriptorIndex = 0; descriptorIndex < descriptorSetsCubemap.size(); ++descriptorIndex)
        {
            debugUtils.setObjectName(
                descriptorSetsCubemap[descriptorIndex],
                "Mipmap.Cubemap.DescriptorSet[" + std::to_string(descriptorIndex) + "]");
        }

        return true;
    }

    bool MipmapGenerator::createPipelineLayout()
    {
        vk::PushConstantRange pushConstantRange{};
        pushConstantRange.setStageFlags(vk::ShaderStageFlagBits::eCompute)
            .setOffset(0)
            .setSize(sizeof(PushConstantsGenerateMipmap));

        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayoutCount(1)
            .setSetLayouts(descriptorSetLayoutCubemap)
            .setPushConstantRangeCount(1)
            .setPPushConstantRanges(&pushConstantRange);

        auto [res, layout] = device.createPipelineLayout(layoutInfo);
        VK_CHECK(res);
        pipelineLayoutCubemap = layout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            pipelineLayoutCubemap,
            "Mipmap.Cubemap.PipelineLayout");

        return true;
    }

    bool MipmapGenerator::createPipeline()
    {
        vk::ShaderModule shaderModule =
            VulkanManager::getInstance().createShaderModule("shaders/mipmap/generate_mipmap_cubemap.comp");

        vk::PipelineShaderStageCreateInfo shaderStage{};
        shaderStage.setStage(vk::ShaderStageFlagBits::eCompute)
            .setModule(shaderModule)
            .setPName("main");

        vk::ComputePipelineCreateInfo pipelineInfo{};
        pipelineInfo.setStage(shaderStage)
            .setLayout(pipelineLayoutCubemap);

        auto [res, createdPipeline] = device.createComputePipeline(VK_NULL_HANDLE, pipelineInfo);
        VK_CHECK(res);
        pipelineCubemap = createdPipeline;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            pipelineCubemap,
            "Mipmap.Cubemap.Pipeline");

        device.destroyShaderModule(shaderModule);

        return true;
    }

    bool MipmapGenerator::createSampler()
    {
        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.setMagFilter(vk::Filter::eLinear)
            .setMinFilter(vk::Filter::eLinear)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
            .setMinLod(0.0f)
            .setMaxLod(0.0f);

        auto [res, sampler] = device.createSampler(samplerInfo);
        VK_CHECK(res);
        samplerCubemap = sampler;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            samplerCubemap,
            "Mipmap.Cubemap.Sampler");

        return true;
    }

} // namespace rmRenderer
