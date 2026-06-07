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

        // surpport cubemap mipmap generation first
        if (image.desc.viewType != vk::ImageViewType::eCube ||
            image.desc.arrayLayers != CubemapLayerCount)
        {
            LOG_ERROR("MipmapGenerator currently only supports cubemap images!");
            return;
        }

        if (!(image.desc.usage & vk::ImageUsageFlagBits::eSampled) ||
            !(image.desc.usage & vk::ImageUsageFlagBits::eStorage))
        {
            LOG_ERROR("Mipmap image usage must include sampled and storage flags!");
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
                // 2. execute compute shader to generate mipmaps for each level
                cmd.bindPipeline(vk::PipelineBindPoint::eCompute, pipelineCubemap);

                vk::ImageLayout srcMipLayout = currentLayout;
                for (uint32_t dstMipLevel = 1; dstMipLevel < image.desc.mipLevels; ++dstMipLevel)
                {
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
                        vk::ImageLayout::eUndefined,    // since we override the whole mip level, we can use undefined layout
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

        std::vector<vk::DescriptorSetLayout> setLayouts(MaxMipmapDescriptorSets, descriptorSetLayoutCubemap);
        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(descriptorPoolCubemap)
            .setDescriptorSetCount(MaxMipmapDescriptorSets)
            .setSetLayouts(setLayouts);

        auto [allocRes, sets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        descriptorSetsCubemap = sets;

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

        return true;
    }

} // namespace rmRenderer
