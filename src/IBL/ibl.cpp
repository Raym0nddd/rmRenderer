#include "IBL/ibl.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "mipmap/mipmap_generator.hpp"
#include "util/image_util.hpp"

#include <stb_image.h>
#include <tinyexr.h>
#include <cstring>
#include <cstdlib>
#include <array>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <vector>

namespace
{
    constexpr std::array<const char *, 4> IBLMapNames = {
        "Environment",
        "Irradiance",
        "Prefiltered",
        "BRDFLUT",
    };
}

namespace rmRenderer
{
    void IBL::init(std::filesystem::path equirectangularImagePath)
    {
        device = VulkanManager::getInstance().getDevice();
        allocator = VulkanManager::getInstance().getAllocator();

        LOG_IBL_TRACE(
            "Starting IBL preprocessing from '{}'.",
            equirectangularImagePath.string());

        if (!loadEquirectangularImage(equirectangularImagePath, equirectangularImage))
        {
            LOG_ERROR("Failed to load equirectangular image for IBL processing!");
            return;
        }

        if (!initIBLResources())
        {
            LOG_ERROR("Failed to initialize Vulkan resources for IBL processing!");
            return;
        }

        if (!createCubemapFromEquirectangular())
        {
            LOG_ERROR("Failed to create environment cubemap from equirectangular image!");
            return;
        }

        if (!createIrradianceMap())
        {
            LOG_ERROR("Failed to create irradiance map from environment cubemap!");
            return;
        }

        if (!createPrefilteredMap())
        {
            LOG_ERROR("Failed to create prefiltered map from environment cubemap!");
            return;
        }

        if (!createBRDFLUT())
        {
            LOG_ERROR("Failed to create BRDF LUT!");
            return;
        }

        isProcessed = true;
        LOG_IBL_TRACE(
            "Finished IBL preprocessing: environment {}x{}, irradiance {}x{}, prefiltered {}x{} ({} mip levels), BRDF LUT {}x{}.",
            iblResource.environmentCubemap.desc.width,
            iblResource.environmentCubemap.desc.height,
            iblResource.irradianceMap.desc.width,
            iblResource.irradianceMap.desc.height,
            iblResource.prefilteredMap.desc.width,
            iblResource.prefilteredMap.desc.height,
            iblResource.prefilteredMapMipLevels,
            iblResource.brdfLUT.desc.width,
            iblResource.brdfLUT.desc.height);
    }

    bool IBL::initIBLResources()
    {
        return createIBLTexture() &&
               createDescriptorSetLayout() &&
               createDescriptorSet() &&
               createPipelineLayout() &&
               createPipelines();
    }

    bool IBL::createIBLTexture()
    {
        iblResource.prefilteredMapMipLevels = MipmapGenerator::calculateMipLevels(prefilteredMapSize);
        const vk::ImageUsageFlags iblMapUsage =
            vk::ImageUsageFlagBits::eSampled |
            vk::ImageUsageFlagBits::eStorage;
        const vk::ImageCreateFlags cubemapFlags = vk::ImageCreateFlagBits::eCubeCompatible;

        GPUImageDesc environmentCubemapDesc{};
        environmentCubemapDesc.width = environmentCubemapSize;
        environmentCubemapDesc.height = environmentCubemapSize;
        environmentCubemapDesc.depth = 1;
        environmentCubemapDesc.mipLevels = MipmapGenerator::calculateMipLevels(environmentCubemapSize);
        environmentCubemapDesc.arrayLayers = 6;
        environmentCubemapDesc.format = hdrFormat;
        environmentCubemapDesc.imageType = vk::ImageType::e2D;
        environmentCubemapDesc.viewType = vk::ImageViewType::eCube;
        environmentCubemapDesc.usage = iblMapUsage;
        environmentCubemapDesc.flags = cubemapFlags;
        ImageUtil::createImage(
            allocator,
            environmentCubemapDesc,
            iblResource.environmentCubemap,
            "IBL.Environment");

        GPUImageDesc irradianceMapDesc{};
        irradianceMapDesc.width = irradianceMapSize;
        irradianceMapDesc.height = irradianceMapSize;
        irradianceMapDesc.depth = 1;
        irradianceMapDesc.mipLevels = 1;
        irradianceMapDesc.arrayLayers = 6;
        irradianceMapDesc.format = hdrFormat;
        irradianceMapDesc.imageType = vk::ImageType::e2D;
        irradianceMapDesc.viewType = vk::ImageViewType::eCube;
        irradianceMapDesc.usage = iblMapUsage;
        irradianceMapDesc.flags = cubemapFlags;
        ImageUtil::createImage(
            allocator,
            irradianceMapDesc,
            iblResource.irradianceMap,
            "IBL.Irradiance");

        GPUImageDesc prefilteredMapDesc{};
        prefilteredMapDesc.width = prefilteredMapSize;
        prefilteredMapDesc.height = prefilteredMapSize;
        prefilteredMapDesc.depth = 1;
        prefilteredMapDesc.mipLevels = iblResource.prefilteredMapMipLevels;
        prefilteredMapDesc.arrayLayers = 6;
        prefilteredMapDesc.format = hdrFormat;
        prefilteredMapDesc.imageType = vk::ImageType::e2D;
        prefilteredMapDesc.viewType = vk::ImageViewType::eCube;
        prefilteredMapDesc.usage = iblMapUsage;
        prefilteredMapDesc.flags = cubemapFlags;
        ImageUtil::createImage(
            allocator,
            prefilteredMapDesc,
            iblResource.prefilteredMap,
            "IBL.Prefiltered");

        vk::SamplerCreateInfo equirectSamplerInfo{};
        equirectSamplerInfo.setMagFilter(vk::Filter::eLinear)
            .setMinFilter(vk::Filter::eLinear)
            .setMipmapMode(vk::SamplerMipmapMode::eLinear)
            .setAddressModeU(vk::SamplerAddressMode::eRepeat)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge);
        auto [equirectSamplerRes, equirectSampler] = device.createSampler(equirectSamplerInfo);
        VK_CHECK(equirectSamplerRes);
        equirectangularSampler = equirectSampler;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            equirectangularSampler,
            "IBL.EquirectangularSampler");

        return createSamplersAndBrdfLutTexture();
    }

    void IBL::initBlack()
    {
        device = VulkanManager::getInstance().getDevice();
        allocator = VulkanManager::getInstance().getAllocator();
        iblResource.prefilteredMapMipLevels = 1;

        GPUImageDesc desc{};
        desc.width = desc.height = desc.depth = desc.mipLevels = 1;
        desc.arrayLayers = 6;
        desc.format = hdrFormat;
        desc.imageType = vk::ImageType::e2D;
        desc.viewType = vk::ImageViewType::eCube;
        desc.flags = vk::ImageCreateFlagBits::eCubeCompatible;
        desc.usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst;
        ImageUtil::createImage(allocator, desc, iblResource.environmentCubemap, "IBL.BlackEnvironment");
        ImageUtil::createImage(allocator, desc, iblResource.irradianceMap, "IBL.BlackIrradiance");
        ImageUtil::createImage(allocator, desc, iblResource.prefilteredMap, "IBL.BlackPrefiltered");

        // Initialize all six faces before the first lighting or reflection pass.
        VulkanManager::getInstance().immediateSubmit(QueueType::Graphics, [&](vk::CommandBuffer cmd)
        {
            const vk::ImageSubresourceRange faces{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 6};
            const vk::ClearColorValue black{std::array<float, 4>{0.0f, 0.0f, 0.0f, 1.0f}};
            for (auto *image : {&iblResource.environmentCubemap, &iblResource.irradianceMap, &iblResource.prefilteredMap})
            {
                ImageUtil::cmdTransitionImageLayout(cmd, *image,
                    vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal,
                    vk::PipelineStageFlagBits2::eNone, vk::AccessFlagBits2::eNone,
                    vk::PipelineStageFlagBits2::eClear, vk::AccessFlagBits2::eTransferWrite);
                cmd.clearColorImage(image->image, vk::ImageLayout::eTransferDstOptimal, black, faces);
                ImageUtil::cmdTransitionImageLayout(cmd, *image,
                    vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal,
                    vk::PipelineStageFlagBits2::eClear, vk::AccessFlagBits2::eTransferWrite,
                    vk::PipelineStageFlagBits2::eFragmentShader | vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderSampledRead);
            }
        });

        // The BRDF response is also used for screen-space reflections without an environment.
        isProcessed = createSamplersAndBrdfLutTexture() && createDescriptorSetLayout() &&
            createDescriptorSet() && createPipelineLayout() && createPipelines() && createBRDFLUT();
    }

    bool IBL::createSamplersAndBrdfLutTexture()
    {
        GPUImageDesc brdfLUTDesc{};
        brdfLUTDesc.width = brdfLUTSize;
        brdfLUTDesc.height = brdfLUTSize;
        brdfLUTDesc.depth = 1;
        brdfLUTDesc.mipLevels = 1;
        brdfLUTDesc.arrayLayers = 1;
        brdfLUTDesc.format = brdfLUTFormat;
        brdfLUTDesc.imageType = vk::ImageType::e2D;
        brdfLUTDesc.viewType = vk::ImageViewType::e2D;
        brdfLUTDesc.usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eStorage;
        brdfLUTDesc.flags = {};
        ImageUtil::createImage(
            allocator,
            brdfLUTDesc,
            iblResource.brdfLUT,
            "IBL.BRDFLUT");

        vk::SamplerCreateInfo cubeSamplerInfo{};
        cubeSamplerInfo.setMagFilter(vk::Filter::eLinear)
            .setMinFilter(vk::Filter::eLinear)
            .setMipmapMode(vk::SamplerMipmapMode::eLinear)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
            .setMaxLod(static_cast<float>(iblResource.environmentCubemap.desc.mipLevels - 1));

        auto [cubeSamplerRes, cubeSampler] = device.createSampler(cubeSamplerInfo);
        VK_CHECK(cubeSamplerRes);
        iblResource.cubeSampler = cubeSampler;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            cubeSampler,
            "IBL.CubeSampler");

        vk::SamplerCreateInfo brdfSamplerInfo{};
        brdfSamplerInfo.setMagFilter(vk::Filter::eLinear)
            .setMinFilter(vk::Filter::eLinear)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge);

        auto [brdfSamplerRes, brdfSampler] = device.createSampler(brdfSamplerInfo);
        VK_CHECK(brdfSamplerRes);
        iblResource.brdfLUTSampler = brdfSampler;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            brdfSampler,
            "IBL.BRDFLUTSampler");

        return true;
    }

    bool IBL::createDescriptorSetLayout()
    {
        // 1. Environment cubemap, irradiance map and prefiltered map need both sampled image and storage image bindings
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

        vk::DescriptorSetLayoutBinding inputOutputBindings[] = {
            sampledImageBinding,
            storageImageBinding,
        };

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(inputOutputBindings);

        const IBLMapType inputOutputMapTypes[] = {
            IBLMapType::EnvironmentCubemap,
            IBLMapType::IrradianceMap,
            IBLMapType::PrefilteredMap,
        };

        for (IBLMapType type : inputOutputMapTypes)
        {
            if (!equirectangularGPUImage.image)
            {
                break;
            }
            auto [res, layout] = device.createDescriptorSetLayout(layoutInfo);
            VK_CHECK(res);
            descriptorSetLayout[toIndex(type)] = layout;
            const uint32_t mapIndex = toIndex(type);
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                layout,
                std::string("IBL.") + IBLMapNames[mapIndex] + ".DescriptorSetLayout");
        }

        // 2. BRDF LUT only needs storage image binding
        storageImageBinding.setBinding(0);
        layoutInfo.setBindings(storageImageBinding);

        auto [res, layout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(res);
        descriptorSetLayout[toIndex(IBLMapType::BRDFLUT)] = layout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            layout,
            "IBL.BRDFLUT.DescriptorSetLayout");

        return true;
    }

    bool IBL::createDescriptorSet()
    {
        // 1. main descriptor pool and sets for environment cubemap, irradiance map and BRDF LUT
        // prefiltered map will use separate descriptor sets for each mip level, 
        // so we only allocate descriptor sets for the other 3 map types here
        const bool brdfOnly = !equirectangularGPUImage.image;
        const uint32_t mainDescriptorSetCount = brdfOnly ? 1 : IBLMapTypeCount - 1;
        vk::DescriptorPoolSize poolSizes[] = {
            vk::DescriptorPoolSize{}
                .setType(vk::DescriptorType::eCombinedImageSampler)
                .setDescriptorCount(2),
            vk::DescriptorPoolSize{}
                .setType(vk::DescriptorType::eStorageImage)
                .setDescriptorCount(3),
        };

        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSizes)
            .setMaxSets(mainDescriptorSetCount);

        auto [poolRes, pool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolRes);
        descriptorPool = pool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorPool,
            "IBL.DescriptorPool");

        const vk::DescriptorSetLayout mainSetLayouts[] = {
            descriptorSetLayout[toIndex(IBLMapType::EnvironmentCubemap)],
            descriptorSetLayout[toIndex(IBLMapType::IrradianceMap)],
            descriptorSetLayout[toIndex(IBLMapType::BRDFLUT)],
        };

        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(descriptorPool)
            .setDescriptorSetCount(mainDescriptorSetCount)
            .setPSetLayouts(brdfOnly ? &mainSetLayouts[2] : mainSetLayouts);

        auto [allocRes, sets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);

        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        if (!brdfOnly)
        {
            descriptorSet[toIndex(IBLMapType::EnvironmentCubemap)] = sets[0];
            descriptorSet[toIndex(IBLMapType::IrradianceMap)] = sets[1];
            debugUtils.setObjectName(sets[0], "IBL.Environment.DescriptorSet");
            debugUtils.setObjectName(sets[1], "IBL.Irradiance.DescriptorSet");
        }
        descriptorSet[toIndex(IBLMapType::BRDFLUT)] = sets.back();
        debugUtils.setObjectName(descriptorSet[toIndex(IBLMapType::BRDFLUT)], "IBL.BRDFLUT.DescriptorSet");

        // 1.1 write IBL resource into descriptors
        for (uint32_t i = 0; i < IBLMapTypeCount; ++i)
        {
            if (!descriptorSet[i])
                continue;

            vk::DescriptorImageInfo sampledImageInfo{};
            vk::DescriptorImageInfo storageImageInfo{};
            if (i != toIndex(IBLMapType::BRDFLUT))
            {
                sampledImageInfo.setSampler((i == toIndex(IBLMapType::EnvironmentCubemap) ? equirectangularSampler : iblResource.cubeSampler))
                    .setImageView(
                        (i == toIndex(IBLMapType::EnvironmentCubemap) ? equirectangularGPUImage.imageView : iblResource.environmentCubemap.imageView))
                    .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

                storageImageInfo.setImageView(
                                    (i == toIndex(IBLMapType::EnvironmentCubemap)) ? iblResource.environmentCubemap.imageView : (i == toIndex(IBLMapType::IrradianceMap)) ? iblResource.irradianceMap.imageView
                                                                                                                                                                          : iblResource.prefilteredMap.imageView)
                    .setImageLayout(vk::ImageLayout::eGeneral);
            }
            else
            {
                storageImageInfo.setImageView(iblResource.brdfLUT.imageView)
                    .setImageLayout(vk::ImageLayout::eGeneral);
            }

            if (i != toIndex(IBLMapType::BRDFLUT))
            {
                std::array<vk::WriteDescriptorSet, 2> descriptorWrites{};
                descriptorWrites[0].setDstSet(descriptorSet[i])
                    .setDstBinding(0)
                    .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
                    .setImageInfo(sampledImageInfo);
                descriptorWrites[1].setDstSet(descriptorSet[i])
                    .setDstBinding(1)
                    .setDescriptorType(vk::DescriptorType::eStorageImage)
                    .setImageInfo(storageImageInfo);
                device.updateDescriptorSets(descriptorWrites, {});
            }
            else
            {
                vk::WriteDescriptorSet descriptorWrites{};
                descriptorWrites.setDstSet(descriptorSet[i])
                    .setDstBinding(0)
                    .setDescriptorType(vk::DescriptorType::eStorageImage)
                    .setImageInfo(storageImageInfo);
                device.updateDescriptorSets(descriptorWrites, {});
            }
        }

        if (brdfOnly)
        {
            return true;
        }

        // 2. prefiltered map descriptor sets for each mip level
        const uint32_t prefilteredMapMipLevels = iblResource.prefilteredMapMipLevels;
        if (prefilteredMapMipLevels == 0)
        {
            LOG_ERROR("Invalid prefiltered map mip level count!");
            return false;
        }

        prefilteredMapMipViews.reserve(prefilteredMapMipLevels);
        for (uint32_t mipLevel = 0; mipLevel < prefilteredMapMipLevels; ++mipLevel)
        {
            vk::ImageViewCreateInfo viewInfo{};
            viewInfo.setImage(iblResource.prefilteredMap.image)
                .setViewType(vk::ImageViewType::eCube)
                .setFormat(iblResource.prefilteredMap.desc.format)
                .setSubresourceRange({
                    vk::ImageAspectFlagBits::eColor,
                    mipLevel,
                    1,
                    0,
                    6,
                });

            auto [viewRes, view] = device.createImageView(viewInfo);
            VK_CHECK(viewRes);
            prefilteredMapMipViews.push_back(view);
            debugUtils.setObjectName(
                view,
                "IBL.Prefiltered.MipView[" + std::to_string(mipLevel) + "]");
        }

        vk::DescriptorPoolSize prefilteredPoolSizes[] = {
            vk::DescriptorPoolSize{}
                .setType(vk::DescriptorType::eCombinedImageSampler)
                .setDescriptorCount(prefilteredMapMipLevels),
            vk::DescriptorPoolSize{}
                .setType(vk::DescriptorType::eStorageImage)
                .setDescriptorCount(prefilteredMapMipLevels),
        };

        vk::DescriptorPoolCreateInfo prefilteredPoolInfo{};
        prefilteredPoolInfo.setPoolSizes(prefilteredPoolSizes)
            .setMaxSets(prefilteredMapMipLevels);

        auto [prefilteredPoolRes, createdPrefilteredPool] = device.createDescriptorPool(prefilteredPoolInfo);
        VK_CHECK(prefilteredPoolRes);
        prefilteredMapDescriptorPool = createdPrefilteredPool;
        debugUtils.setObjectName(
            prefilteredMapDescriptorPool,
            "IBL.Prefiltered.DescriptorPool");

        std::vector<vk::DescriptorSetLayout> prefilteredSetLayouts(
            prefilteredMapMipLevels,
            descriptorSetLayout[toIndex(IBLMapType::PrefilteredMap)]);

        vk::DescriptorSetAllocateInfo prefilteredAllocInfo{};
        prefilteredAllocInfo.setDescriptorPool(prefilteredMapDescriptorPool)
            .setDescriptorSetCount(prefilteredMapMipLevels)
            .setSetLayouts(prefilteredSetLayouts);

        auto [prefilteredAllocRes, createdPrefilteredSets] = device.allocateDescriptorSets(prefilteredAllocInfo);
        VK_CHECK(prefilteredAllocRes);
        prefilteredMapDescriptorSets = createdPrefilteredSets;
        for (uint32_t mipLevel = 0; mipLevel < prefilteredMapMipLevels; ++mipLevel)
        {
            debugUtils.setObjectName(
                prefilteredMapDescriptorSets[mipLevel],
                "IBL.Prefiltered.DescriptorSet[" + std::to_string(mipLevel) + "]");
        }

        // 2.1 write IBL resource into prefiltered map descriptors
        for (uint32_t mipLevel = 0; mipLevel < prefilteredMapMipLevels; ++mipLevel)
        {
            vk::DescriptorImageInfo sampledImageInfo{};
            sampledImageInfo.setSampler(iblResource.cubeSampler)
                .setImageView(iblResource.environmentCubemap.imageView)
                .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

            vk::DescriptorImageInfo storageImageInfo{};
            storageImageInfo.setImageView(prefilteredMapMipViews[mipLevel])
                .setImageLayout(vk::ImageLayout::eGeneral);

            std::array<vk::WriteDescriptorSet, 2> descriptorWrites{};
            descriptorWrites[0].setDstSet(prefilteredMapDescriptorSets[mipLevel])
                .setDstBinding(0)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
                .setImageInfo(sampledImageInfo);
            descriptorWrites[1].setDstSet(prefilteredMapDescriptorSets[mipLevel])
                .setDstBinding(1)
                .setDescriptorType(vk::DescriptorType::eStorageImage)
                .setImageInfo(storageImageInfo);
            device.updateDescriptorSets(descriptorWrites, {});
        }

        return true;
    }

    bool IBL::createPipelineLayout()
    {
        const uint32_t pushConstantSizes[] = {
            sizeof(PushConstantsCubemap),
            sizeof(PushConstantsEnvMap),
            sizeof(PushConstantsEnvMap),
            sizeof(PushConstantsBRDFLUT),
        };

        for (uint32_t i = 0; i < IBLMapTypeCount; ++i)
        {
            if (!descriptorSetLayout[i])
            {
                continue;
            }
            vk::PushConstantRange pushConstantRange{};
            pushConstantRange.setStageFlags(vk::ShaderStageFlagBits::eCompute)
                .setOffset(0)
                .setSize(pushConstantSizes[i]);

            vk::PipelineLayoutCreateInfo layoutInfo{};
            layoutInfo.setSetLayoutCount(1)
                .setSetLayouts(descriptorSetLayout[i])
                .setPushConstantRangeCount(1)
                .setPPushConstantRanges(&pushConstantRange);

            auto [res, layout] = device.createPipelineLayout(layoutInfo);
            VK_CHECK(res);
            pipelineLayout[i] = layout;
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                layout,
                std::string("IBL.") + IBLMapNames[i] + ".PipelineLayout");
        }

        return true;
    }

    bool IBL::createPipelines()
    {
        const char *shaderPaths[] = {
            "shaders/IBL/equirec_to_cubic.comp",
            "shaders/IBL/irradiance_env_map.comp",
            "shaders/IBL/prefiltered_env_map.comp",
            "shaders/IBL/brdf_lut.comp",
        };

        for (uint32_t i = 0; i < IBLMapTypeCount; ++i)
        {
            if (!descriptorSetLayout[i])
            {
                continue;
            }
            vk::ShaderModule shaderModule = VulkanManager::getInstance().createShaderModule(shaderPaths[i]);

            vk::PipelineShaderStageCreateInfo shaderStage{};
            shaderStage.setStage(vk::ShaderStageFlagBits::eCompute)
                .setModule(shaderModule)
                .setPName("main");

            // different from Graphics pipeline creation
            vk::ComputePipelineCreateInfo pipelineInfo{};
            pipelineInfo.setStage(shaderStage)
                .setLayout(pipelineLayout[i]);

            auto [res, createdPipeline] = device.createComputePipeline(VK_NULL_HANDLE, pipelineInfo);
            VK_CHECK(res);

            pipeline[i] = createdPipeline;
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                createdPipeline,
                std::string("IBL.") + IBLMapNames[i] + ".Pipeline");
            device.destroyShaderModule(shaderModule);
        }

        return true;
    }

    bool IBL::loadEquirectangularImage(const std::filesystem::path &imagePath, Image &image)
    {
        const std::string imagePathString = imagePath.string();
        std::string extension = imagePath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        constexpr int requiredChannels = STBI_rgb_alpha;
        int width = 0;
        int height = 0;
        int srcChannels = requiredChannels;
        std::vector<uint8_t> loadedData;

        if (extension == ".exr")
        {
            // using tinyExr to load EXR images, which always outputs 32-bit float data with RGBA channels
            float *exrData = nullptr;
            const char *error = nullptr;
            const int result = LoadEXR(&exrData, &width, &height, imagePathString.c_str(), &error);
            if (result != TINYEXR_SUCCESS)
            {
                LOG_ERROR("Failed to load EXR image {}: {}",
                          imagePathString,
                          error ? error : "unknown TinyEXR error");
                if (error)
                {
                    FreeEXRErrorMessage(error);
                }
                return false;
            }

            const size_t imageDataSize =
                static_cast<size_t>(width) * static_cast<size_t>(height) * requiredChannels * sizeof(float);
            loadedData.resize(imageDataSize);
            std::memcpy(loadedData.data(), exrData, imageDataSize);
            std::free(exrData);
        }
        else
        {
            float *stbData = stbi_loadf(imagePathString.c_str(), &width, &height, &srcChannels, requiredChannels);
            if (!stbData)
            {
                LOG_ERROR("Failed to load equirectangular image {}: {}", imagePathString, stbi_failure_reason());
                return false;
            }

            const size_t imageDataSize =
                static_cast<size_t>(width) * static_cast<size_t>(height) * requiredChannels * sizeof(float);
            loadedData.resize(imageDataSize);
            std::memcpy(loadedData.data(), stbData, imageDataSize);
            stbi_image_free(stbData);
        }

        // 2. fill in our Image structure
        image.name = imagePath.filename().string();
        image.uri = imagePathString;
        image.width = static_cast<size_t>(width);
        image.height = static_cast<size_t>(height);
        image.componentCount = requiredChannels;
        image.bitsPerComponent = sizeof(float) * 8;
        image.isSRGB = false;
        image.isHDR = true;
        image.format = Image::Format::RGBA32F;

        const size_t imageDataSize =
            image.width * image.height * image.componentCount * sizeof(float);
        RM_ASSERT(loadedData.size() == imageDataSize, "Loaded image data size does not match image metadata!");
        image.data = std::move(loadedData);

        // 3. create a GPU image and upload the data
        GPUImageDesc desc{};
        desc.width = static_cast<uint32_t>(image.width);
        desc.height = static_cast<uint32_t>(image.height);
        desc.depth = 1;
        desc.mipLevels = 1;
        desc.arrayLayers = 1;
        desc.format = vk::Format::eR32G32B32A32Sfloat;
        desc.imageType = vk::ImageType::e2D;
        desc.viewType = vk::ImageViewType::e2D;
        desc.usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst;
        desc.flags = {};

        ImageUtil::createImage(
            allocator,
            desc,
            equirectangularGPUImage,
            "IBL.EquirectangularSource");
        UploadManager::getInstance().transferImageData(
            image,
            equirectangularGPUImage,
            vk::ImageLayout::eUndefined,
            vk::ImageLayout::eShaderReadOnlyOptimal);

        // 4. store the loaded image for later use
        equirectangularImage = image;
        LOG_IBL_TRACE(
            "Loaded equirectangular image '{}': {}x{}, {} channels, {} bytes.",
            image.name,
            image.width,
            image.height,
            image.componentCount,
            image.data.size());

        return true;
    }

    bool IBL::createCubemapFromEquirectangular()
    {
        const uint32_t cubemapSize = iblResource.environmentCubemap.desc.width;

        if (!equirectangularGPUImage.image ||
            !equirectangularGPUImage.imageView ||
            !equirectangularSampler ||
            !iblResource.environmentCubemap.image ||
            !iblResource.environmentCubemap.imageView ||
            cubemapSize == 0)
        {
            LOG_ERROR("Invalid resources for equirectangular to cubemap conversion!");
            return false;
        }

        VulkanManager::getInstance().immediateSubmit(
            QueueType::Compute,
            [&](vk::CommandBuffer cmd)
            {
                ScopedDebugLabel passLabel(
                    VulkanManager::getInstance().getDebugUtils(),
                    cmd,
                    "IBL.EquirectToCubemap",
                    DebugLabelColor::IBL);

                // 1. transition cubemap to general layout for writing
                ImageUtil::cmdTransitionImageLayout(
                    cmd,
                    iblResource.environmentCubemap,
                    vk::ImageLayout::eUndefined,
                    vk::ImageLayout::eGeneral,
                    vk::PipelineStageFlagBits2::eNone,
                    vk::AccessFlagBits2::eNone,
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite);

                const uint32_t mapIndex = toIndex(IBLMapType::EnvironmentCubemap);

                // 2. bind pipeline and descriptor sets
                cmd.bindPipeline(
                    vk::PipelineBindPoint::eCompute,
                    pipeline[mapIndex]);

                cmd.bindDescriptorSets(
                    vk::PipelineBindPoint::eCompute,
                    pipelineLayout[mapIndex],
                    0,
                    descriptorSet[mapIndex],
                    {});

                PushConstantsCubemap pushConstants{};
                pushConstants.size = cubemapSize;

                cmd.pushConstants(
                    pipelineLayout[mapIndex],
                    vk::ShaderStageFlagBits::eCompute,
                    0,
                    sizeof(PushConstantsCubemap),
                    &pushConstants);

                // 3. dispatch compute shader
                constexpr uint32_t localSizeX = 16;
                constexpr uint32_t localSizeY = 16;

                const uint32_t groupCountX = (cubemapSize + localSizeX - 1) / localSizeX;
                const uint32_t groupCountY = (cubemapSize + localSizeY - 1) / localSizeY;

                cmd.dispatch(groupCountX, groupCountY, 6);
            });

        // 4. generate mipmaps for the cubemap (needed for prefiltered map generation)
        MipmapGenerator::getInstance().generateMipmaps(
            iblResource.environmentCubemap,
            vk::ImageLayout::eGeneral,
            vk::ImageLayout::eShaderReadOnlyOptimal);

        return true;
    }

    bool IBL::createIrradianceMap()
    {
        const uint32_t irradianceMapSize = iblResource.irradianceMap.desc.width;

        if (!iblResource.environmentCubemap.image ||
            !iblResource.environmentCubemap.imageView ||
            !iblResource.irradianceMap.image ||
            !iblResource.irradianceMap.imageView ||
            !iblResource.cubeSampler ||
            irradianceMapSize == 0)
        {
            LOG_ERROR("Invalid resources for irradiance map generation!");
            return false;
        }

        VulkanManager::getInstance().immediateSubmit(
            QueueType::Compute,
            [&](vk::CommandBuffer cmd)
            {
                ScopedDebugLabel passLabel(
                    VulkanManager::getInstance().getDebugUtils(),
                    cmd,
                    "IBL.Irradiance",
                    DebugLabelColor::IBL);

                // 1. transition irradiance map to general layout for writing
                ImageUtil::cmdTransitionImageLayout(
                    cmd,
                    iblResource.irradianceMap,
                    vk::ImageLayout::eUndefined,
                    vk::ImageLayout::eGeneral,
                    vk::PipelineStageFlagBits2::eNone,
                    vk::AccessFlagBits2::eNone,
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite);

                const uint32_t mapIndex = toIndex(IBLMapType::IrradianceMap);

                // 2. execute compute shader to generate irradiance map from environment cubemap
                cmd.bindPipeline(
                    vk::PipelineBindPoint::eCompute,
                    pipeline[mapIndex]);

                cmd.bindDescriptorSets(
                    vk::PipelineBindPoint::eCompute,
                    pipelineLayout[mapIndex],
                    0,
                    descriptorSet[mapIndex],
                    {});

                PushConstantsEnvMap pushConstants{};
                pushConstants.size = irradianceMapSize;
                pushConstants.roughness = 0.0f; // not used in shader
                pushConstants.sampleCount = 1024;

                cmd.pushConstants(
                    pipelineLayout[mapIndex],
                    vk::ShaderStageFlagBits::eCompute,
                    0,
                    sizeof(PushConstantsEnvMap),
                    &pushConstants);

                constexpr uint32_t localSizeX = 16;
                constexpr uint32_t localSizeY = 16;

                const uint32_t groupCountX = (irradianceMapSize + localSizeX - 1) / localSizeX;
                const uint32_t groupCountY = (irradianceMapSize + localSizeY - 1) / localSizeY;

                cmd.dispatch(groupCountX, groupCountY, 6);

                // 3. transition irradiance map to shader read optimal for sampling in later passes
                ImageUtil::cmdTransitionImageLayout(
                    cmd,
                    iblResource.irradianceMap,
                    vk::ImageLayout::eGeneral,
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite,
                    vk::PipelineStageFlagBits2::eAllCommands,
                    vk::AccessFlagBits2::eShaderSampledRead);
            });

        return true;
    }

    bool IBL::createPrefilteredMap()
    {
        const uint32_t prefilteredMapSize = iblResource.prefilteredMap.desc.width;
        const uint32_t prefilteredMapMipLevels = iblResource.prefilteredMapMipLevels;

        if (!iblResource.environmentCubemap.image ||
            !iblResource.environmentCubemap.imageView ||
            !iblResource.prefilteredMap.image ||
            !iblResource.prefilteredMap.imageView ||
            !iblResource.cubeSampler ||
            prefilteredMapDescriptorSets.size() != prefilteredMapMipLevels ||
            prefilteredMapSize == 0 ||
            prefilteredMapMipLevels == 0)
        {
            LOG_ERROR("Invalid resources for prefiltered map generation!");
            return false;
        }

        const uint32_t mapIndex = toIndex(IBLMapType::PrefilteredMap);

        // execute compute shader for each mip level to generate prefiltered environment map
        VulkanManager::getInstance().immediateSubmit(
            QueueType::Compute,
            [&](vk::CommandBuffer cmd)
            {
                ScopedDebugLabel passLabel(
                    VulkanManager::getInstance().getDebugUtils(),
                    cmd,
                    "IBL.Prefiltered",
                    DebugLabelColor::IBL);

                cmd.bindPipeline(
                    vk::PipelineBindPoint::eCompute,
                    pipeline[mapIndex]);

                constexpr uint32_t localSizeX = 16;
                constexpr uint32_t localSizeY = 16;

                for (uint32_t mipLevel = 0; mipLevel < prefilteredMapMipLevels; ++mipLevel)
                {
                    const std::string mipLabelName =
                        "IBL.Prefiltered.Mip[" + std::to_string(mipLevel) + "]";
                    ScopedDebugLabel mipLabel(
                        VulkanManager::getInstance().getDebugUtils(),
                        cmd,
                        mipLabelName,
                        DebugLabelColor::IBL);

                    const uint32_t mipSize = std::max(1u, prefilteredMapSize >> mipLevel);

                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        iblResource.prefilteredMap,
                        vk::ImageLayout::eUndefined,
                        vk::ImageLayout::eGeneral,
                        vk::PipelineStageFlagBits2::eNone,
                        vk::AccessFlagBits2::eNone,
                        vk::PipelineStageFlagBits2::eComputeShader,
                        vk::AccessFlagBits2::eShaderStorageWrite,
                        vk::ImageAspectFlagBits::eColor,
                        mipLevel,
                        1,
                        0,
                        iblResource.prefilteredMap.desc.arrayLayers);

                    cmd.bindDescriptorSets(
                        vk::PipelineBindPoint::eCompute,
                        pipelineLayout[mapIndex],
                        0,
                        prefilteredMapDescriptorSets[mipLevel],
                        {});

                    PushConstantsEnvMap pushConstants{};
                    pushConstants.size = mipSize;
                    pushConstants.roughness = prefilteredMapMipLevels == 1
                                                  ? 0.0f
                                                  : static_cast<float>(mipLevel) / static_cast<float>(prefilteredMapMipLevels - 1);
                    pushConstants.sampleCount = 1024;

                    cmd.pushConstants(
                        pipelineLayout[mapIndex],
                        vk::ShaderStageFlagBits::eCompute,
                        0,
                        sizeof(PushConstantsEnvMap),
                        &pushConstants);

                    const uint32_t groupCountX = (mipSize + localSizeX - 1) / localSizeX;
                    const uint32_t groupCountY = (mipSize + localSizeY - 1) / localSizeY;
                    cmd.dispatch(groupCountX, groupCountY, 6);

                    ImageUtil::cmdTransitionImageLayout(
                        cmd,
                        iblResource.prefilteredMap,
                        vk::ImageLayout::eGeneral,
                        vk::ImageLayout::eShaderReadOnlyOptimal,
                        vk::PipelineStageFlagBits2::eComputeShader,
                        vk::AccessFlagBits2::eShaderStorageWrite,
                        vk::PipelineStageFlagBits2::eAllCommands,
                        vk::AccessFlagBits2::eShaderSampledRead,
                        vk::ImageAspectFlagBits::eColor,
                        mipLevel,
                        1,
                        0,
                        iblResource.prefilteredMap.desc.arrayLayers);
                }
            });

        return true;
    }

    bool IBL::createBRDFLUT()
    {
        const uint32_t brdfLUTWidth = iblResource.brdfLUT.desc.width;
        const uint32_t brdfLUTHeight = iblResource.brdfLUT.desc.height;

        if (!iblResource.brdfLUT.image ||
            !iblResource.brdfLUT.imageView ||
            !iblResource.brdfLUTSampler ||
            brdfLUTWidth == 0 ||
            brdfLUTHeight == 0)
        {
            LOG_ERROR("Invalid resources for BRDF LUT generation!");
            return false;
        }

        VulkanManager::getInstance().immediateSubmit(
            QueueType::Compute,
            [&](vk::CommandBuffer cmd)
            {
                ScopedDebugLabel passLabel(
                    VulkanManager::getInstance().getDebugUtils(),
                    cmd,
                    "IBL.BRDFLUT",
                    DebugLabelColor::IBL);

                ImageUtil::cmdTransitionImageLayout(
                    cmd,
                    iblResource.brdfLUT,
                    vk::ImageLayout::eUndefined,
                    vk::ImageLayout::eGeneral,
                    vk::PipelineStageFlagBits2::eNone,
                    vk::AccessFlagBits2::eNone,
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite);

                const uint32_t mapIndex = toIndex(IBLMapType::BRDFLUT);

                cmd.bindPipeline(
                    vk::PipelineBindPoint::eCompute,
                    pipeline[mapIndex]);

                cmd.bindDescriptorSets(
                    vk::PipelineBindPoint::eCompute,
                    pipelineLayout[mapIndex],
                    0,
                    descriptorSet[mapIndex],
                    {});

                PushConstantsBRDFLUT pushConstants{};
                pushConstants.width = brdfLUTWidth;
                pushConstants.height = brdfLUTHeight;
                pushConstants.sampleCount = 1024;

                cmd.pushConstants(
                    pipelineLayout[mapIndex],
                    vk::ShaderStageFlagBits::eCompute,
                    0,
                    sizeof(PushConstantsBRDFLUT),
                    &pushConstants);

                constexpr uint32_t localSizeX = 16;
                constexpr uint32_t localSizeY = 16;

                const uint32_t groupCountX = (brdfLUTWidth + localSizeX - 1) / localSizeX;
                const uint32_t groupCountY = (brdfLUTHeight + localSizeY - 1) / localSizeY;

                cmd.dispatch(groupCountX, groupCountY, 1);

                ImageUtil::cmdTransitionImageLayout(
                    cmd,
                    iblResource.brdfLUT,
                    vk::ImageLayout::eGeneral,
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite,
                    vk::PipelineStageFlagBits2::eAllCommands,
                    vk::AccessFlagBits2::eShaderSampledRead);
            });

        return true;
    }

    bool IBL::getIBLResource(IBLResource &resource) const
    {
        if (!isProcessed)
        {
            LOG_ERROR("IBL resources are not ready yet!");
            return false;
        }

        resource = iblResource;
        return true;
    }

    void IBL::cleanup()
    {
        if (!device)
            return;

        VK_CHECK(device.waitIdle());

        auto destroyImage = [&](GPUImage &image)
        {
            ImageUtil::destroyImage(device, allocator, image);
        };

        for (vk::Pipeline &p : pipeline)
        {
            if (p)
            {
                device.destroyPipeline(p);
                p = nullptr;
            }
        }

        for (vk::PipelineLayout &layout : pipelineLayout)
        {
            if (layout)
            {
                device.destroyPipelineLayout(layout);
                layout = nullptr;
            }
        }

        if (descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
            descriptorPool = nullptr;
            for (vk::DescriptorSet &set : descriptorSet)
            {
                set = nullptr;
            }
        }

        if (prefilteredMapDescriptorPool)
        {
            device.destroyDescriptorPool(prefilteredMapDescriptorPool);
            prefilteredMapDescriptorPool = nullptr;
            prefilteredMapDescriptorSets.clear();
        }

        for (vk::ImageView view : prefilteredMapMipViews)
        {
            if (view)
            {
                device.destroyImageView(view);
            }
        }
        prefilteredMapMipViews.clear();

        for (vk::DescriptorSetLayout &layout : descriptorSetLayout)
        {
            if (layout)
            {
                device.destroyDescriptorSetLayout(layout);
                layout = nullptr;
            }
        }

        if (equirectangularSampler)
        {
            device.destroySampler(equirectangularSampler);
            equirectangularSampler = nullptr;
        }

        if (iblResource.cubeSampler)
        {
            device.destroySampler(iblResource.cubeSampler);
            iblResource.cubeSampler = nullptr;
        }

        if (iblResource.brdfLUTSampler)
        {
            device.destroySampler(iblResource.brdfLUTSampler);
            iblResource.brdfLUTSampler = nullptr;
        }

        destroyImage(equirectangularGPUImage);
        destroyImage(iblResource.environmentCubemap);
        destroyImage(iblResource.irradianceMap);
        destroyImage(iblResource.prefilteredMap);
        destroyImage(iblResource.brdfLUT);

        equirectangularImage = {};
        iblResource.prefilteredMapMipLevels = 0;
        isProcessed = false;
    }

} // namespace rmRenderer
