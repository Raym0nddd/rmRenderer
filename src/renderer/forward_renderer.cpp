#include "renderer/forward_renderer.hpp"

#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"
#include "macro.hpp"
#include "renderer/passes/dynamic_rendering_scope.hpp"
#include "util/debug_utils.hpp"
#include "util/image_util.hpp"
#include "util/math_util.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace rmRenderer
{
    namespace
    {
        const char *getAntiAliasingModeName(AntiAliasingMode mode)
        {
            switch (mode)
            {
            case AntiAliasingMode::None:
                return "None";
            case AntiAliasingMode::Msaa:
                return "MSAA";
            case AntiAliasingMode::Fxaa:
                return "FXAA";
            case AntiAliasingMode::Taa:
                return "TAA";
            }

            return "Unknown";
        }

        const char *getAmbientOcclusionModeName(AmbientOcclusionMode mode)
        {
            switch (mode)
            {
            case AmbientOcclusionMode::None:
                return "None";
            case AmbientOcclusionMode::Ssao:
                return "SSAO";
            case AmbientOcclusionMode::Gtao:
                return "GTAO";
            }

            return "Unknown";
        }
    } // namespace

#if RMRENDERER_ENABLE_RDC_DEBUG
    RdcDebugFrameSnapshot ForwardRenderer::getRdcDebugFrameSnapshot(
        uint64_t applicationFrameIndex) const
    {
        const VulkanManager &vulkanManager = VulkanManager::getInstance();
        const vk::Extent2D extent = vulkanManager.getSwapchainExtent();
        const bool usesTemporalAntiAliasing =
            activeAntiAliasingSettings.mode == AntiAliasingMode::Taa;

        return {
            .applicationFrameIndex = applicationFrameIndex,
            .frameInFlightIndex = getCurrentFrameInFlightIndex(),
            .swapchainImageIndex = getCurrentSwapchainImageIndex(),
            .width = extent.width,
            .height = extent.height,
            .swapchainFormat = vk::to_string(vulkanManager.getSwapchainImageFormat()),
            .swapchainColorSpace = vk::to_string(vulkanManager.getSwapchainColorSpace()),
            .cameraMode = camera.getMode() == Camera::Mode::Free ? "Free" : "Orbit",
            .cameraPosition = camera.getPosition(),
            .cameraFront = camera.getFront(),
            .cameraUp = camera.getUp(),
            .orbitTarget = camera.getOrbitTarget(),
            .verticalFovDegrees = camera.fov,
            .aspectRatio = camera.aspectRatio,
            .nearPlane = camera.nearPlane,
            .farPlane = camera.farPlane,
            .view = camera.getViewMatrix(),
            .projection = camera.getProjectionMatrix(),
            .jitteredProjection = usesTemporalAntiAliasing
                ? getJitteredProjection(extent)
                : camera.getProjectionMatrix(),
            .viewProjection = camera.getViewProjectionMatrix(),
            .previousViewProjection = previousViewProjection,
            .antiAliasingMode = getAntiAliasingModeName(activeAntiAliasingSettings.mode),
            .msaaSamples = static_cast<uint32_t>(activeAntiAliasingSettings.msaaSamples),
            .ambientOcclusionMode = getAmbientOcclusionModeName(activeAmbientOcclusionSettings.mode),
            .requestedAntiAliasingMode = getAntiAliasingModeName(requestedAntiAliasingSettings.mode),
            .requestedMsaaSamples = static_cast<uint32_t>(requestedAntiAliasingSettings.msaaSamples),
            .requestedTransparencyMode = getTransparencyModeName(transparencySettings.mode),
            .activeTransparencyMode = getTransparencyModeName(activeTransparencySettings.mode),
            .transparencyFallbackReason = transparencyFallbackReason,
            .oitAccumulationFormat = usesWboit() ? vk::to_string(ForwardColorFormat) : "Undefined",
            .oitRevealageFormat = vk::to_string(oitRevealageFormat),
            .transparency = activeTransparencySettings,
            .ppllNodeCapacity = ppllNodeCapacity,
            .ppllFrameSerial = usesPpll() ? ppllFrameSerial + 1 : 0,
            .lastCompletedPpllStatistics = ppllStatistics,
            .temporalMetadataRelevant = usesTemporalAntiAliasing,
            .temporalFrameIndex = temporalFrameIndex,
            .previousTemporalDepthFrameIndex = previousTemporalDepthFrameIndex,
            .temporalHistoryValid = temporalHistoryValid,
        };
    }
#endif

    void ForwardRenderer::setup()
    {
        Renderer::setup();

        RM_ASSERT(
            renderSceneInput.vertexBuffer,
            "ForwardRenderer requires a valid scene vertex buffer.");
        RM_ASSERT(
            renderSceneInput.indexBuffer,
            "ForwardRenderer requires a valid scene index buffer.");
        RM_ASSERT(
            renderSceneInput.materialTableBuffer,
            "ForwardRenderer requires a valid scene material table buffer.");
        RM_ASSERT(
            !renderSceneInput.materials.empty(),
            "ForwardRenderer requires CPU material metadata for draw classification.");
        RM_ASSERT(
            VulkanManager::getInstance().validateDepthFormat(ForwardDepthFormat),
            "ForwardRenderer depth format is not supported.");
        RM_ASSERT(
            VulkanManager::getInstance().supportsOptimalTilingFeatures(
                ForwardColorFormat,
                vk::FormatFeatureFlagBits::eColorAttachment |
                    vk::FormatFeatureFlagBits::eSampledImage |
                    vk::FormatFeatureFlagBits::eSampledImageFilterLinear),
            "ForwardRenderer HDR color format does not support the required "
            "color attachment and sampling features.");
        reactiveMaskFormat = selectReactiveMaskFormat();
        resolveRenderSettings();
        activeAmbientOcclusionSettings = resolveAmbientOcclusionSettings(
            requestedAmbientOcclusionSettings);
        if (VulkanManager::getInstance().supportsOptimalTilingFeatures(
                vk::Format::eR16G16Snorm,
                vk::FormatFeatureFlagBits::eColorAttachment |
                    vk::FormatFeatureFlagBits::eSampledImage))
        {
            aoNormalFormat = vk::Format::eR16G16Snorm;
        }
        else if (VulkanManager::getInstance().supportsOptimalTilingFeatures(
                     vk::Format::eR16G16Sfloat,
                     vk::FormatFeatureFlagBits::eColorAttachment |
                         vk::FormatFeatureFlagBits::eSampledImage))
        {
            aoNormalFormat = vk::Format::eR16G16Sfloat;
        }
        else
        {
            aoNormalFormat = ForwardColorFormat;
        }
        RM_ASSERT(
            !usesFxaa() ||
                VulkanManager::getInstance().supportsOptimalTilingFeatures(
                    LinearLdrFormat,
                    vk::FormatFeatureFlagBits::eColorAttachment |
                        vk::FormatFeatureFlagBits::eSampledImage |
                        vk::FormatFeatureFlagBits::eSampledImageFilterLinear),
            "ForwardRenderer linear LDR format does not support the required "
            "color attachment and sampling features.");
        RM_ASSERT(
            !usesTaa() ||
                VulkanManager::getInstance().supportsOptimalTilingFeatures(
                    MotionFormat,
                    vk::FormatFeatureFlagBits::eColorAttachment |
                        vk::FormatFeatureFlagBits::eSampledImage),
            "ForwardRenderer motion format does not support the required "
            "color attachment and sampling features.");
        RM_ASSERT(
            !usesTaa() ||
                VulkanManager::getInstance().supportsOptimalTilingFeatures(
                    ForwardDepthFormat,
                    vk::FormatFeatureFlagBits::eDepthStencilAttachment |
                        vk::FormatFeatureFlagBits::eSampledImage),
            "ForwardRenderer depth format does not support TAA sampling.");
        RM_ASSERT(
            !usesTaa() || reactiveMaskFormat != vk::Format::eUndefined,
            "ForwardRenderer could not find a supported TAA reactive mask format.");

        const vk::Extent2D extent =
            VulkanManager::getInstance().getSwapchainExtent();
        camera =
            Camera(
                glm::radians(60.0f),
                static_cast<float>(extent.width) /
                    static_cast<float>(extent.height),
                0.1f,
                80.0f)
                .setPosition(glm::vec3(0.0f, 5.0f, 18.0f))
                .setTarget(glm::vec3(0.0f, 4.0f, 0.0f))
                .setUp(glm::vec3(0.0f, 1.0f, 0.0f))
                .setMode(Camera::Mode::Free);
        previousViewProjection = camera.getViewProjectionMatrix();

        ibl.init("assets/studio_small_09_4k.exr");
        RM_ASSERT(
            ibl.getIBLResource(iblResource),
            "Failed to get processed IBL resources.");

        ImageUtil::createImage(
            allocator,
            {
                .width = 1,
                .height = 1,
                .depth = 1,
                .mipLevels = 1,
                .arrayLayers = 1,
                .format = AoVisibilityFormat,
                .imageType = vk::ImageType::e2D,
                .viewType = vk::ImageViewType::e2D,
                .samples = vk::SampleCountFlagBits::e1,
                .viewAspect = vk::ImageAspectFlagBits::eColor,
                .usage = vk::ImageUsageFlagBits::eTransferDst |
                    vk::ImageUsageFlagBits::eSampled,
            },
            whiteAmbientOcclusion,
            "AO.WhiteFallback");

        auto createSwapchainResources = [this]()
        {
            createSceneFrameTargets();
            rebuildDependentPipelines();
        };
        auto destroySwapchainResources = [this]()
        {
            destroySceneFrameTargets();
        };

        createForwardResourceCallbackId =
            VulkanManager::getInstance().registerCreateSwapchainCallback(
                createSwapchainResources);
        destroyForwardResourceCallbackId =
            VulkanManager::getInstance().registerDestroySwapchainCallback(
                destroySwapchainResources);
        createSceneFrameTargets();

        // The renderer owns the material binding shared by lighting, masked
        // depth/normal, and masked shadow pipelines.
        createMaterialDescriptor();
        lightingPass.setup({
            .device = device,
            .allocator = allocator,
            .frameCount = MaxFramesInFlight,
            .renderingConfig = getScenePipelineRenderingConfig(),
            .transparentRenderingConfig =
                getTransparentPipelineRenderingConfig(),
            .weightedRenderingConfig = getWeightedPipelineRenderingConfig(),
            .ppllGatherRenderingConfig = getPpllGatherPipelineRenderingConfig(),
            .iblResource = iblResource,
            .materialDescriptorSetLayout = materialDescriptorSetLayout,
            .lightDescriptorSetLayout =
                lightResources.getDescriptorSetLayout(),
            .shadowDescriptorSetLayout =
                shadowResources.getDescriptorSetLayout(),
        });
        oitCompositePass.setup({
            .device = device,
            .frameCount = MaxFramesInFlight,
            .renderingConfig = getOitCompositePipelineRenderingConfig(),
        });
        ppllResolvePass.setup({
            .device = device,
            .frameCount = MaxFramesInFlight,
            .renderingConfig = getPpllResolvePipelineRenderingConfig(),
            .maxSortedFragments = activeTransparencySettings.ppll.maxSortedFragments,
        });
        shadowPass.setup({
            .device = device,
            .shadowResources = &shadowResources,
            .materialDescriptorSetLayout = materialDescriptorSetLayout,
        });
        depthNormalPrepass.setup({
            .device = device,
            .allocator = allocator,
            .frameCount = MaxFramesInFlight,
            .normalFormat = aoNormalFormat,
            .depthFormat = ForwardDepthFormat,
            .materialDescriptorSetLayout = materialDescriptorSetLayout,
        });
        ambientOcclusionPass.setup({
            .device = device,
            .allocator = allocator,
            .frameCount = MaxFramesInFlight,
        });
        skyboxPass.setup({
            .device = device,
            .renderingConfig = getScenePipelineRenderingConfig(),
            .iblResource = iblResource,
        });
        toneMappingPass.setup({
            .device = device,
            .frameCount = MaxFramesInFlight,
            .renderingConfig = getToneMappingPipelineRenderingConfig(),
            .encodeOutputSrgbInShader =
                !usesFxaa() &&
                shouldEncodeFinalOutputSrgbInShader(),
        });
        fxaaPass.setup({
            .device = device,
            .frameCount = MaxFramesInFlight,
            .renderingConfig = getFxaaPipelineRenderingConfig(),
            .encodeOutputSrgbInShader =
                shouldEncodeFinalOutputSrgbInShader(),
        });
        taaPass.setup({
            .device = device,
            .frameCount = MaxFramesInFlight,
            .renderingConfig = getTaaPipelineRenderingConfig(),
        });
        passesInitialized = true;
        // Initial targets were created before pass descriptor sets existed.
        refreshPpllFrameResourceDescriptors();
    }

    void ForwardRenderer::createMaterialDescriptor()
    {
        RM_ASSERT(
            renderSceneInput.materialTableBuffer &&
                renderSceneInput.materialTableBufferSize > 0,
            "ForwardRenderer requires a valid material table buffer.");
        RM_ASSERT(
            renderSceneInput.images.size() <= MaxTextureTableSize,
            "Scene textures exceed the global texture table capacity.");
        RM_ASSERT(
            renderSceneInput.samplers.size() <= MaxSamplerTableSize,
            "Scene samplers exceed the global sampler table capacity.");

        std::array<vk::DescriptorBindingFlags, 3> bindingFlags{};
        bindingFlags.fill(vk::DescriptorBindingFlagBits::ePartiallyBound);
        vk::DescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsInfo{};
        bindingFlagsInfo.setBindingFlags(bindingFlags);

        std::array<vk::DescriptorSetLayoutBinding, 3> bindings{};
        bindings[0]
            .setBinding(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        bindings[1]
            .setBinding(1)
            .setDescriptorType(vk::DescriptorType::eSampledImage)
            .setDescriptorCount(MaxTextureTableSize)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        bindings[2]
            .setBinding(2)
            .setDescriptorType(vk::DescriptorType::eSampler)
            .setDescriptorCount(MaxSamplerTableSize)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(bindings).setPNext(&bindingFlagsInfo);
        auto [layoutResult, createdLayout] =
            device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(layoutResult);
        materialDescriptorSetLayout = createdLayout;

        const std::array poolSizes = {
            vk::DescriptorPoolSize{vk::DescriptorType::eStorageBuffer, 1},
            vk::DescriptorPoolSize{
                vk::DescriptorType::eSampledImage,
                MaxTextureTableSize},
            vk::DescriptorPoolSize{
                vk::DescriptorType::eSampler,
                MaxSamplerTableSize},
        };
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSizes).setMaxSets(1);
        auto [poolResult, createdPool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        materialDescriptorPool = createdPool;

        const std::array setLayouts = {materialDescriptorSetLayout};
        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(materialDescriptorPool)
            .setSetLayouts(setLayouts);
        auto [allocateResult, descriptorSets] =
            device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(allocateResult);
        materialDescriptorSet = descriptorSets.front();

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            materialDescriptorSetLayout,
            "Forward.MaterialTable.DescriptorSetLayout");
        debugUtils.setObjectName(
            materialDescriptorPool,
            "Forward.MaterialTable.DescriptorPool");
        debugUtils.setObjectName(
            materialDescriptorSet,
            "Forward.MaterialTable.DescriptorSet");

        vk::DescriptorBufferInfo materialBufferInfo{};
        materialBufferInfo.setBuffer(renderSceneInput.materialTableBuffer)
            .setOffset(0)
            .setRange(renderSceneInput.materialTableBufferSize);
        vk::WriteDescriptorSet materialWrite{};
        materialWrite.setDstSet(materialDescriptorSet)
            .setDstBinding(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setBufferInfo(materialBufferInfo);
        device.updateDescriptorSets(materialWrite, {});

        for (uint32_t imageIndex = 0;
             imageIndex < renderSceneInput.images.size();
             ++imageIndex)
        {
            vk::DescriptorImageInfo imageInfo{};
            imageInfo.setImageView(renderSceneInput.images[imageIndex].imageView)
                .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
            vk::WriteDescriptorSet imageWrite{};
            imageWrite.setDstSet(materialDescriptorSet)
                .setDstBinding(1)
                .setDstArrayElement(imageIndex)
                .setDescriptorType(vk::DescriptorType::eSampledImage)
                .setImageInfo(imageInfo);
            device.updateDescriptorSets(imageWrite, {});
        }

        for (uint32_t samplerIndex = 0;
             samplerIndex < renderSceneInput.samplers.size();
             ++samplerIndex)
        {
            vk::DescriptorImageInfo samplerInfo{};
            samplerInfo.setSampler(renderSceneInput.samplers[samplerIndex].sampler);
            vk::WriteDescriptorSet samplerWrite{};
            samplerWrite.setDstSet(materialDescriptorSet)
                .setDstBinding(2)
                .setDstArrayElement(samplerIndex)
                .setDescriptorType(vk::DescriptorType::eSampler)
                .setImageInfo(samplerInfo);
            device.updateDescriptorSets(samplerWrite, {});
        }
    }

    void ForwardRenderer::destroyMaterialDescriptor()
    {
        if (device && materialDescriptorPool)
        {
            device.destroyDescriptorPool(materialDescriptorPool);
        }
        materialDescriptorPool = nullptr;
        materialDescriptorSet = nullptr;

        if (device && materialDescriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(materialDescriptorSetLayout);
        }
        materialDescriptorSetLayout = nullptr;
    }

    void ForwardRenderer::recordCmd(
        vk::CommandBuffer commandBuffer,
        uint32_t imageIndex)
    {
        if (imageIndex >= swapchainImages.size() ||
            imageIndex >= swapchainImageViews.size() ||
            currentFrame >= sceneFrameTargets.size())
        {
            LOG_ERROR(
                "ForwardRenderer swapchain image index {} is out of range.",
                imageIndex);
            return;
        }

        // The base renderer already waited this slot fence: consume its prior GPU snapshot first.
        consumePpllStatistics(currentFrame);

        auto result = commandBuffer.reset();
        VK_CHECK(result);

        vk::CommandBufferBeginInfo beginInfo{};
        result = commandBuffer.begin(beginInfo);
        VK_CHECK(result);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        const std::string frameLabelName =
            "Frame[" + std::to_string(currentFrame) +
            "].SwapchainImage[" + std::to_string(imageIndex) + "]";
        debugUtils.beginCommandLabel(
            commandBuffer,
            frameLabelName,
            DebugLabelColor::Frame);

        // Build current scene submission; only Sorted requires CPU depth ordering.
        buildSceneDrawLists(
            renderSceneInput,
            camera.getViewMatrix(),
            sceneDrawLists,
            activeTransparencySettings.mode == TransparencyMode::SortedBlend);
        if (activeTransparencySettings.submissionOrder == TransparentSubmissionOrder::ReverseScene)
        {
            std::reverse(sceneDrawLists.transparent.begin(), sceneDrawLists.transparent.end());
        }

        shadowResources.updateFrameShadowData(
            lightResources.getDirectionalLights(),
            lightResources.getPointLights(),
            lightResources.getSpotLights(),
            camera,
            currentFrame);

        debugUtils.beginCommandLabel(
            commandBuffer,
            "Shadow.All",
            DebugLabelColor::Shadow);
        shadowPass.record({
            .commandBuffer = commandBuffer,
            .directionalLights = lightResources.getDirectionalLights(),
            .pointLights = lightResources.getPointLights(),
            .spotLights = lightResources.getSpotLights(),
            .scene = &renderSceneInput,
            .opaqueDraws = &sceneDrawLists.opaque,
            .maskedDraws = &sceneDrawLists.masked,
            .materialDescriptorSet = materialDescriptorSet,
        });
        debugUtils.endCommandLabel(commandBuffer);

        const vk::Extent2D extent =
            VulkanManager::getInstance().getSwapchainExtent();
        const glm::mat4 currentViewProjection =
            camera.getViewProjectionMatrix();
        const glm::mat4 jitteredProjection =
            getJitteredProjection(extent);
        const glm::mat4 currentSkyboxView =
            glm::mat4(glm::mat3(camera.getViewMatrix()));
        const glm::mat4 currentJitteredSkyboxViewProjection =
            jitteredProjection * currentSkyboxView;
        const glm::mat4 currentSkyboxViewProjection =
            camera.getProjectionMatrix() * currentSkyboxView;
        const glm::mat4 motionPreviousSkyboxViewProjection =
            temporalHistoryValid
                ? previousSkyboxViewProjection
                : currentSkyboxViewProjection;
        const glm::mat4 skyboxClipToWorldDirection =
            glm::inverse(currentJitteredSkyboxViewProjection);
        const glm::mat4 skyboxCurrentToPreviousClip =
            motionPreviousSkyboxViewProjection *
            glm::inverse(currentSkyboxViewProjection);
        const glm::mat4 motionPreviousViewProjection =
            temporalHistoryValid
                ? previousViewProjection
                : currentViewProjection;
        lightingPass.updateFrameData(
            currentFrame,
            camera,
            jitteredProjection,
            currentViewProjection,
            motionPreviousViewProjection);
        if (usesAmbientOcclusion())
        {
            depthNormalPrepass.updateFrameData(
                currentFrame,
                camera.getViewMatrix(),
                jitteredProjection);
        }

        SceneFrameTargets &frameTargets =
            sceneFrameTargets[currentFrame];
        GPUImage &nativeHdrTarget = frameTargets.nativeHdr;
        GPUImage &depthTarget = frameTargets.depth;
        GPUImage &motionTarget = frameTargets.motion;
        GPUImage &reactiveMaskTarget = frameTargets.reactiveMask;
        GPUImage &linearLdrTarget = frameTargets.linearLdr;
        const bool multisampleResolve = usesMultisampleResolve();
        GPUImage &sceneColorTarget =
            multisampleResolve
                ? frameTargets.multisampleHdr
                : nativeHdrTarget;

        const vk::ImageSubresourceRange colorSubresource{
            vk::ImageAspectFlagBits::eColor,
            0,
            1,
            0,
            1,
        };
        const vk::ImageSubresourceRange depthSubresource{
            vk::ImageAspectFlagBits::eDepth,
            0,
            1,
            0,
            1,
        };

        PassImageBinding ambientOcclusionBinding{};
        if (usesAmbientOcclusion())
        {
            GPUImage &aoDepth = frameTargets.aoDepth;
            vk::ImageLayout &aoDepthLayout = frameTargets.aoDepthLayout;

            std::array<vk::ImageMemoryBarrier2, 2> prepassBarriers{};
            prepassBarriers[0]
                .setSrcStageMask(
                    aoDepthLayout == vk::ImageLayout::eDepthStencilReadOnlyOptimal
                        ? vk::PipelineStageFlagBits2::eComputeShader
                        : vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(
                    aoDepthLayout == vk::ImageLayout::eDepthStencilReadOnlyOptimal
                        ? vk::AccessFlagBits2::eShaderSampledRead
                        : vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                    vk::PipelineStageFlagBits2::eLateFragmentTests)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                    vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
                .setOldLayout(aoDepthLayout)
                .setNewLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
                .setImage(aoDepth.image)
                .setSubresourceRange(depthSubresource);
            prepassBarriers[1]
                .setSrcStageMask(
                    frameTargets.aoNormalLayout == vk::ImageLayout::eShaderReadOnlyOptimal
                        ? vk::PipelineStageFlagBits2::eComputeShader
                        : vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(
                    frameTargets.aoNormalLayout == vk::ImageLayout::eShaderReadOnlyOptimal
                        ? vk::AccessFlagBits2::eShaderSampledRead
                        : vk::AccessFlagBits2::eNone)
                .setDstStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(frameTargets.aoNormalLayout)
                .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(frameTargets.aoNormal.image)
                .setSubresourceRange(colorSubresource);
            commandBuffer.pipelineBarrier2(
                vk::DependencyInfo().setImageMemoryBarriers(prepassBarriers));

            const PassColorAttachmentBinding normalAttachment{
                .image = {
                    .image = frameTargets.aoNormal.image,
                    .imageView = frameTargets.aoNormal.imageView,
                    .subresource = colorSubresource,
                    .format = frameTargets.aoNormal.desc.format,
                    .extent = extent,
                    .samples = vk::SampleCountFlagBits::e1,
                    .layout = vk::ImageLayout::eColorAttachmentOptimal,
                    .stages = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    .access = vk::AccessFlagBits2::eColorAttachmentWrite,
                },
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f}),
            };
            const PassDepthAttachmentBinding aoDepthAttachment{
                .image = {
                    .image = aoDepth.image,
                    .imageView = aoDepth.imageView,
                    .subresource = depthSubresource,
                    .format = aoDepth.desc.format,
                    .extent = extent,
                    .samples = vk::SampleCountFlagBits::e1,
                    .layout = vk::ImageLayout::eDepthStencilAttachmentOptimal,
                    .stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                        vk::PipelineStageFlagBits2::eLateFragmentTests,
                    .access = vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                        vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                },
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setDepthStencil({1.0f, 0}),
            };
            {
                const std::array normalAttachments = {normalAttachment};
                DynamicRenderingScope prepassScope(
                    commandBuffer,
                    {
                        .renderArea = vk::Rect2D{{0, 0}, extent},
                        .colorAttachments = normalAttachments,
                        .depthAttachment = &aoDepthAttachment,
                    });
                commandBuffer.setViewport(
                    0,
                    vk::Viewport(0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.0f, 1.0f));
                commandBuffer.setScissor(
                    0,
                    vk::Rect2D(vk::Offset2D{0, 0}, extent));
                depthNormalPrepass.record({
                    .commandBuffer = commandBuffer,
                    .frameIndex = currentFrame,
                    .scene = &renderSceneInput,
                    .opaqueDraws = &sceneDrawLists.opaque,
                    .maskedDraws = &sceneDrawLists.masked,
                    .materialDescriptorSet = materialDescriptorSet,
                });
            }

            std::vector<vk::ImageMemoryBarrier2> aoBarriers;
            aoBarriers.reserve(5);
            aoBarriers.push_back(
                vk::ImageMemoryBarrier2()
                    .setSrcStageMask(vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                        vk::PipelineStageFlagBits2::eLateFragmentTests)
                    .setSrcAccessMask(vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
                    .setDstStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                    .setDstAccessMask(vk::AccessFlagBits2::eShaderSampledRead)
                    .setOldLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
                    .setNewLayout(vk::ImageLayout::eDepthStencilReadOnlyOptimal)
                    .setImage(aoDepth.image)
                    .setSubresourceRange(depthSubresource));
            aoBarriers.push_back(
                vk::ImageMemoryBarrier2()
                    .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                    .setSrcAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
                    .setDstStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                    .setDstAccessMask(vk::AccessFlagBits2::eShaderSampledRead)
                    .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
                    .setNewLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                    .setImage(frameTargets.aoNormal.image)
                    .setSubresourceRange(colorSubresource));
            const auto addGeneralBarrier = [&](GPUImage &image, vk::ImageLayout oldLayout, vk::AccessFlags2 oldAccess)
            {
                aoBarriers.push_back(
                    vk::ImageMemoryBarrier2()
                        .setSrcStageMask(oldLayout == vk::ImageLayout::eUndefined
                            ? vk::PipelineStageFlagBits2::eNone
                            : vk::PipelineStageFlagBits2::eComputeShader |
                                vk::PipelineStageFlagBits2::eFragmentShader)
                        .setSrcAccessMask(
                            oldLayout == vk::ImageLayout::eUndefined
                                ? vk::AccessFlags2{}
                                : oldAccess)
                        .setDstStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                        .setDstAccessMask(vk::AccessFlagBits2::eShaderStorageWrite |
                            vk::AccessFlagBits2::eShaderSampledRead)
                        .setOldLayout(oldLayout)
                        .setNewLayout(vk::ImageLayout::eGeneral)
                        .setImage(image.image)
                        .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, image.desc.mipLevels, 0, 1}));
            };
            addGeneralBarrier(
                frameTargets.linearDepth,
                frameTargets.linearDepthLayout,
                vk::AccessFlagBits2::eShaderSampledRead |
                    vk::AccessFlagBits2::eShaderStorageWrite);
            addGeneralBarrier(
                frameTargets.rawAo,
                frameTargets.rawAoLayout,
                vk::AccessFlagBits2::eShaderSampledRead |
                    vk::AccessFlagBits2::eShaderStorageWrite);
            addGeneralBarrier(frameTargets.filteredAo, frameTargets.filteredAoLayout,
                frameTargets.filteredAoLayout == vk::ImageLayout::eShaderReadOnlyOptimal
                    ? vk::AccessFlagBits2::eShaderSampledRead
                    : vk::AccessFlags2{});
            commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(aoBarriers));
            aoDepthLayout = vk::ImageLayout::eDepthStencilReadOnlyOptimal;
            frameTargets.aoNormalLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
            frameTargets.linearDepthLayout = vk::ImageLayout::eGeneral;
            frameTargets.rawAoLayout = vk::ImageLayout::eGeneral;
            frameTargets.filteredAoLayout = vk::ImageLayout::eGeneral;

            const PassImageBinding aoDepthBinding{
                .image = aoDepth.image,
                .imageView = aoDepth.imageView,
                .subresource = depthSubresource,
                .format = aoDepth.desc.format,
                .extent = extent,
                .layout = vk::ImageLayout::eDepthStencilReadOnlyOptimal,
                .stages = vk::PipelineStageFlagBits2::eComputeShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead,
            };
            const auto colorBinding = [&](GPUImage &image, vk::ImageLayout layout)
            {
                return PassImageBinding{
                    .image = image.image,
                    .imageView = image.imageView,
                    .subresource = {vk::ImageAspectFlagBits::eColor, 0, image.desc.mipLevels, 0, 1},
                    .format = image.desc.format,
                    .extent = extent,
                    .layout = layout,
                    .stages = vk::PipelineStageFlagBits2::eComputeShader,
                    .access = vk::AccessFlagBits2::eShaderSampledRead |
                        vk::AccessFlagBits2::eShaderStorageWrite,
                };
            };
            ambientOcclusionPass.record({
                .commandBuffer = commandBuffer,
                .frameIndex = currentFrame,
                .noiseIndex = usesTaa()
                    ? static_cast<uint32_t>(temporalFrameIndex % 64u)
                    : 0u,
                .depth = aoDepthBinding,
                .normal = colorBinding(frameTargets.aoNormal, vk::ImageLayout::eShaderReadOnlyOptimal),
                .linearDepth = colorBinding(frameTargets.linearDepth, vk::ImageLayout::eGeneral),
                .linearDepthMipViews = frameTargets.linearDepthMipViews,
                .linearDepthMipCount = frameTargets.linearDepthMipCount,
                .rawAo = colorBinding(frameTargets.rawAo, vk::ImageLayout::eGeneral),
                .filteredAo = colorBinding(frameTargets.filteredAo, vk::ImageLayout::eGeneral),
                .projection = jitteredProjection,
                .inverseProjection = glm::inverse(jitteredProjection),
                .settings = activeAmbientOcclusionSettings,
            });
            const vk::ImageMemoryBarrier2 filteredAoBarrier = vk::ImageMemoryBarrier2()
                .setSrcStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                .setSrcAccessMask(vk::AccessFlagBits2::eShaderStorageWrite)
                .setDstStageMask(vk::PipelineStageFlagBits2::eFragmentShader)
                .setDstAccessMask(vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(vk::ImageLayout::eGeneral)
                .setNewLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                .setImage(frameTargets.filteredAo.image)
                .setSubresourceRange(colorSubresource);
            commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(filteredAoBarrier));
            frameTargets.filteredAoLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
            ambientOcclusionBinding = colorBinding(
                frameTargets.filteredAo,
                vk::ImageLayout::eShaderReadOnlyOptimal);
            ambientOcclusionBinding.stages = vk::PipelineStageFlagBits2::eFragmentShader;
            ambientOcclusionBinding.access = vk::AccessFlagBits2::eShaderSampledRead;
        }
        else
        {
            if (whiteAmbientOcclusionLayout == vk::ImageLayout::eUndefined)
            {
                vk::ImageMemoryBarrier2 toClear{};
                toClear.setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
                    .setDstStageMask(vk::PipelineStageFlagBits2::eTransfer)
                    .setDstAccessMask(vk::AccessFlagBits2::eTransferWrite)
                    .setOldLayout(vk::ImageLayout::eUndefined)
                    .setNewLayout(vk::ImageLayout::eTransferDstOptimal)
                    .setImage(whiteAmbientOcclusion.image)
                    .setSubresourceRange(colorSubresource);
                commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(toClear));
                commandBuffer.clearColorImage(
                    whiteAmbientOcclusion.image,
                    vk::ImageLayout::eTransferDstOptimal,
                    vk::ClearColorValue(std::array<float, 4>{1.0f, 0.0f, 0.0f, 0.0f}),
                    colorSubresource);
                vk::ImageMemoryBarrier2 toSample{};
                toSample.setSrcStageMask(vk::PipelineStageFlagBits2::eTransfer)
                    .setSrcAccessMask(vk::AccessFlagBits2::eTransferWrite)
                    .setDstStageMask(vk::PipelineStageFlagBits2::eFragmentShader)
                    .setDstAccessMask(vk::AccessFlagBits2::eShaderSampledRead)
                    .setOldLayout(vk::ImageLayout::eTransferDstOptimal)
                    .setNewLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                    .setImage(whiteAmbientOcclusion.image)
                    .setSubresourceRange(colorSubresource);
                commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(toSample));
                whiteAmbientOcclusionLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
            }
            ambientOcclusionBinding = {
                .image = whiteAmbientOcclusion.image,
                .imageView = whiteAmbientOcclusion.imageView,
                .subresource = colorSubresource,
                .format = whiteAmbientOcclusion.desc.format,
                .extent = {1, 1},
                .layout = vk::ImageLayout::eShaderReadOnlyOptimal,
                .stages = vk::PipelineStageFlagBits2::eFragmentShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead,
            };
        }

        std::vector<vk::ImageMemoryBarrier2> preRenderBarriers;
        preRenderBarriers.reserve(
            multisampleResolve || usesTaa() ? 3 : 2);

        const bool hasPreviousHdrUse =
            frameTargets.nativeHdrLayout ==
            vk::ImageLayout::eShaderReadOnlyOptimal;
        vk::ImageMemoryBarrier2 nativeHdrBarrier{};
        nativeHdrBarrier
            .setSrcStageMask(
                hasPreviousHdrUse
                    ? vk::PipelineStageFlagBits2::eFragmentShader
                    : vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(
                hasPreviousHdrUse
                    ? vk::AccessFlagBits2::eShaderSampledRead
                    : vk::AccessFlagBits2::eNone)
            .setDstStageMask(
                vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setDstAccessMask(
                vk::AccessFlagBits2::eColorAttachmentWrite)
            .setOldLayout(frameTargets.nativeHdrLayout)
            .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setImage(nativeHdrTarget.image)
            .setSubresourceRange(colorSubresource);
        preRenderBarriers.push_back(nativeHdrBarrier);

        if (multisampleResolve)
        {
            vk::ImageMemoryBarrier2 multisampleColorBarrier{};
            multisampleColorBarrier
                .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(vk::ImageLayout::eUndefined)
                .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(sceneColorTarget.image)
                .setSubresourceRange(colorSubresource);
            preRenderBarriers.push_back(multisampleColorBarrier);
        }

        if (usesTaa())
        {
            const bool hasPreviousMotionRead =
                frameTargets.motionLayout ==
                vk::ImageLayout::eShaderReadOnlyOptimal;
            vk::ImageMemoryBarrier2 motionBarrier{};
            motionBarrier
                .setSrcStageMask(
                    hasPreviousMotionRead
                        ? vk::PipelineStageFlagBits2::eFragmentShader
                        : vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(
                    hasPreviousMotionRead
                        ? vk::AccessFlagBits2::eShaderSampledRead
                        : vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(frameTargets.motionLayout)
                .setNewLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(motionTarget.image)
                .setSubresourceRange(colorSubresource);
            preRenderBarriers.push_back(motionBarrier);
        }

        const bool hasPreviousDepthRead =
            usesTaa() &&
            frameTargets.depthLayout ==
                vk::ImageLayout::eDepthStencilReadOnlyOptimal;
        vk::ImageMemoryBarrier2 depthBarrier{};
        depthBarrier
            .setSrcStageMask(
                hasPreviousDepthRead
                    ? vk::PipelineStageFlagBits2::eFragmentShader
                    : vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(
                hasPreviousDepthRead
                    ? vk::AccessFlagBits2::eShaderSampledRead
                    : vk::AccessFlagBits2::eNone)
            .setDstStageMask(
                vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                vk::PipelineStageFlagBits2::eLateFragmentTests)
            .setDstAccessMask(
                vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
            .setOldLayout(
                usesTaa()
                    ? frameTargets.depthLayout
                    : vk::ImageLayout::eUndefined)
            .setNewLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
            .setImage(depthTarget.image)
            .setSubresourceRange(depthSubresource);
        preRenderBarriers.push_back(depthBarrier);

        vk::DependencyInfo preRenderDependency{};
        preRenderDependency.setImageMemoryBarriers(preRenderBarriers);
        commandBuffer.pipelineBarrier2(preRenderDependency);
        frameTargets.nativeHdrLayout =
            vk::ImageLayout::eColorAttachmentOptimal;
        frameTargets.depthLayout =
            vk::ImageLayout::eDepthStencilAttachmentOptimal;
        if (usesTaa())
        {
            frameTargets.motionLayout =
                vk::ImageLayout::eColorAttachmentOptimal;
        }

        PassColorAttachmentBinding colorAttachment{
            .image = {
                .image = sceneColorTarget.image,
                .imageView = sceneColorTarget.imageView,
                .subresource = colorSubresource,
                .format = sceneColorTarget.desc.format,
                .extent = extent,
                .samples = sceneColorTarget.desc.samples,
                .layout =
                    vk::ImageLayout::eColorAttachmentOptimal,
                .stages =
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                .access =
                    vk::AccessFlagBits2::eColorAttachmentWrite,
            },
            .loadOp = vk::AttachmentLoadOp::eClear,
            .storeOp =
                multisampleResolve && !usesOit()
                    ? vk::AttachmentStoreOp::eDontCare
                    : vk::AttachmentStoreOp::eStore,
            .clearValue =
                vk::ClearValue().setColor(
                    std::array<float, 4>{
                        0.7765f,
                        0.9608f,
                        0.9059f,
                        1.0f,
                    }),
        };

        if (multisampleResolve && !usesOit())
        {
            colorAttachment.resolveImage = {
                .image = nativeHdrTarget.image,
                .imageView = nativeHdrTarget.imageView,
                .subresource = colorSubresource,
                .format = nativeHdrTarget.desc.format,
                .extent = extent,
                .samples = nativeHdrTarget.desc.samples,
                .layout =
                    vk::ImageLayout::eColorAttachmentOptimal,
                .stages =
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                .access =
                    vk::AccessFlagBits2::eColorAttachmentWrite,
            };
            colorAttachment.resolveMode =
                vk::ResolveModeFlagBits::eAverage;
        }
        const PassDepthAttachmentBinding depthAttachment{
            .image = {
                .image = depthTarget.image,
                .imageView = depthTarget.imageView,
                .subresource = depthSubresource,
                .format = depthTarget.desc.format,
                .extent = extent,
                .samples = depthTarget.desc.samples,
                .layout = vk::ImageLayout::eDepthStencilAttachmentOptimal,
                .stages =
                    vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                    vk::PipelineStageFlagBits2::eLateFragmentTests,
                .access = vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                    vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
            },
            .loadOp = vk::AttachmentLoadOp::eClear,
            .storeOp = (usesTaa() || usesOit())
                ? vk::AttachmentStoreOp::eStore
                : vk::AttachmentStoreOp::eDontCare,
            .clearValue =
                vk::ClearValue().setDepthStencil({1.0f, 0}),
        };

        debugUtils.beginCommandLabel(
            commandBuffer,
            "Forward.Main",
            DebugLabelColor::Forward);
        {
            std::vector<PassColorAttachmentBinding>
                sceneColorAttachments = {
                    colorAttachment,
                };
            if (usesTaa())
            {
                sceneColorAttachments.push_back({
                    .image = {
                        .image = motionTarget.image,
                        .imageView = motionTarget.imageView,
                        .subresource = colorSubresource,
                        .format = motionTarget.desc.format,
                        .extent = extent,
                        .samples = motionTarget.desc.samples,
                        .layout =
                            vk::ImageLayout::eColorAttachmentOptimal,
                        .stages =
                            vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                        .access =
                            vk::AccessFlagBits2::eColorAttachmentWrite,
                    },
                    .loadOp = vk::AttachmentLoadOp::eClear,
                    .storeOp = vk::AttachmentStoreOp::eStore,
                    .clearValue =
                        vk::ClearValue().setColor(
                            std::array<float, 4>{
                                0.0f,
                                0.0f,
                                0.0f,
                                0.0f,
                            }),
                });
            }
            DynamicRenderingScope sceneScope(
                commandBuffer,
                {
                    .renderArea = vk::Rect2D{{0, 0}, extent},
                    .colorAttachments = sceneColorAttachments,
                    .depthAttachment = &depthAttachment,
                });

            vk::Viewport viewport{};
            viewport
                .setX(0.0f)
                .setY(0.0f)
                .setWidth(static_cast<float>(extent.width))
                .setHeight(static_cast<float>(extent.height))
                .setMinDepth(0.0f)
                .setMaxDepth(1.0f);
            commandBuffer.setViewport(0, viewport);

            vk::Rect2D scissor{};
            scissor.setOffset({0, 0})
                .setExtent(extent);
            commandBuffer.setScissor(0, scissor);

            lightingPass.recordOpaque({
                .commandBuffer = commandBuffer,
                .frameIndex = currentFrame,
                .materialDescriptorSet = materialDescriptorSet,
                .lightDescriptorSet =
                    lightResources.getDescriptorSet(),
                .shadowDescriptorSet =
                    shadowResources.getDescriptorSet(currentFrame),
                .ambientOcclusion = ambientOcclusionBinding,
                .scene = &renderSceneInput,
                .opaqueDraws = &sceneDrawLists.opaque,
                .maskedDraws = &sceneDrawLists.masked,
            });
            skyboxPass.record(
                commandBuffer,
                skyboxClipToWorldDirection,
                skyboxCurrentToPreviousClip);

            if (!usesTaa() && !usesOit() && activeTransparencySettings.enabled)
            {
                lightingPass.recordTransparent({
                    .commandBuffer = commandBuffer,
                    .frameIndex = currentFrame,
                    .materialDescriptorSet = materialDescriptorSet,
                    .lightDescriptorSet =
                        lightResources.getDescriptorSet(),
                    .shadowDescriptorSet =
                        shadowResources.getDescriptorSet(currentFrame),
                    .ambientOcclusion = ambientOcclusionBinding,
                    .scene = &renderSceneInput,
                    .draws = sceneDrawLists.transparent,
                }, activeTransparencySettings.useBaseColorForValidation);
            }
        }
        debugUtils.endCommandLabel(commandBuffer);

        if (multisampleResolve)
        {
            frameTargets.multisampleHdrLayout = vk::ImageLayout::eColorAttachmentOptimal;
        }
        // OIT retains opaque HDR/depth across scopes, then performs its own final scene resolve.
        if (usesWboit())
        {
            recordWboit(commandBuffer, currentFrame, ambientOcclusionBinding);
        }
        else if (usesPpll())
        {
            recordPpll(commandBuffer, currentFrame, ambientOcclusionBinding);
        }

        // if not using OIT and TAA is enabled, we need to render sorted transparent objects in a new render scope
        if (usesTaa() && !usesOit())
        {
            std::array<vk::ImageMemoryBarrier2, 3>
                transparentBarriers{};
            transparentBarriers[0]
                .setSrcStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setSrcAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentRead |
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setNewLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(nativeHdrTarget.image)
                .setSubresourceRange(colorSubresource);
            transparentBarriers[1]
                .setSrcStageMask(
                    vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                    vk::PipelineStageFlagBits2::eLateFragmentTests)
                .setSrcAccessMask(
                    vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                    vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                    vk::PipelineStageFlagBits2::eLateFragmentTests)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eDepthStencilAttachmentRead)
                .setOldLayout(
                    vk::ImageLayout::eDepthStencilAttachmentOptimal)
                .setNewLayout(
                    vk::ImageLayout::eDepthStencilReadOnlyOptimal)
                .setImage(depthTarget.image)
                .setSubresourceRange(depthSubresource);
            const bool hasPreviousReactiveRead =
                frameTargets.reactiveMaskLayout ==
                vk::ImageLayout::eShaderReadOnlyOptimal;
            transparentBarriers[2]
                .setSrcStageMask(
                    hasPreviousReactiveRead
                        ? vk::PipelineStageFlagBits2::eFragmentShader
                        : vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(
                    hasPreviousReactiveRead
                        ? vk::AccessFlagBits2::eShaderSampledRead
                        : vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentRead |
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(frameTargets.reactiveMaskLayout)
                .setNewLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(reactiveMaskTarget.image)
                .setSubresourceRange(colorSubresource);
            commandBuffer.pipelineBarrier2(
                vk::DependencyInfo().setImageMemoryBarriers(
                    transparentBarriers));
            frameTargets.depthLayout =
                vk::ImageLayout::eDepthStencilReadOnlyOptimal;
            frameTargets.reactiveMaskLayout =
                vk::ImageLayout::eColorAttachmentOptimal;

            const std::array transparentColorAttachments = {
                PassColorAttachmentBinding{
                    .image = {
                        .image = nativeHdrTarget.image,
                        .imageView = nativeHdrTarget.imageView,
                        .subresource = colorSubresource,
                        .format = nativeHdrTarget.desc.format,
                        .extent = extent,
                        .samples = nativeHdrTarget.desc.samples,
                        .layout = vk::ImageLayout::eColorAttachmentOptimal,
                        .stages = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                        .access = vk::AccessFlagBits2::eColorAttachmentRead |
                            vk::AccessFlagBits2::eColorAttachmentWrite,
                    },
                    .loadOp = vk::AttachmentLoadOp::eLoad,
                    .storeOp = vk::AttachmentStoreOp::eStore,
                },
                PassColorAttachmentBinding{
                    .image = {
                        .image = reactiveMaskTarget.image,
                        .imageView = reactiveMaskTarget.imageView,
                        .subresource = colorSubresource,
                        .format = reactiveMaskTarget.desc.format,
                        .extent = extent,
                        .samples = reactiveMaskTarget.desc.samples,
                        .layout = vk::ImageLayout::eColorAttachmentOptimal,
                        .stages = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                        .access = vk::AccessFlagBits2::eColorAttachmentRead |
                            vk::AccessFlagBits2::eColorAttachmentWrite,
                    },
                    .loadOp = vk::AttachmentLoadOp::eClear,
                    .storeOp = vk::AttachmentStoreOp::eStore,
                    .clearValue = vk::ClearValue().setColor(
                        std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f}),
                },
            };
            const PassDepthAttachmentBinding transparentDepthAttachment{
                .image = {
                    .image = depthTarget.image,
                    .imageView = depthTarget.imageView,
                    .subresource = depthSubresource,
                    .format = depthTarget.desc.format,
                    .extent = extent,
                    .samples = depthTarget.desc.samples,
                    .layout = vk::ImageLayout::eDepthStencilReadOnlyOptimal,
                    .stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                        vk::PipelineStageFlagBits2::eLateFragmentTests,
                    .access = vk::AccessFlagBits2::eDepthStencilAttachmentRead,
                },
                .loadOp = vk::AttachmentLoadOp::eLoad,
                .storeOp = vk::AttachmentStoreOp::eStore,
            };

            debugUtils.beginCommandLabel(
                commandBuffer,
                "Forward.Transparent",
                DebugLabelColor::Forward);
            {
                DynamicRenderingScope transparentScope(
                    commandBuffer,
                    {
                        .renderArea = vk::Rect2D{{0, 0}, extent},
                        .colorAttachments = transparentColorAttachments,
                        .depthAttachment = &transparentDepthAttachment,
                    });
                commandBuffer.setViewport(
                    0,
                    vk::Viewport(
                        0.0f,
                        0.0f,
                        static_cast<float>(extent.width),
                        static_cast<float>(extent.height),
                        0.0f,
                        1.0f));
                commandBuffer.setScissor(
                    0,
                    vk::Rect2D(vk::Offset2D{0, 0}, extent));

                if (activeTransparencySettings.enabled)
                {
                    lightingPass.recordTransparent({
                        .commandBuffer = commandBuffer,
                        .frameIndex = currentFrame,
                        .materialDescriptorSet = materialDescriptorSet,
                        .lightDescriptorSet =
                            lightResources.getDescriptorSet(),
                        .shadowDescriptorSet =
                            shadowResources.getDescriptorSet(currentFrame),
                        .ambientOcclusion = ambientOcclusionBinding,
                        .scene = &renderSceneInput,
                        .draws = sceneDrawLists.transparent,
                    }, activeTransparencySettings.useBaseColorForValidation);
                }
            }
            debugUtils.endCommandLabel(commandBuffer);
        }

        const uint32_t historyWriteIndex =
            static_cast<uint32_t>(temporalFrameIndex % 2);
        const uint32_t historyReadIndex = 1u - historyWriteIndex;
        TemporalHistoryTarget *historyWriteTarget =
            usesTaa()
                ? &temporalHistoryTargets[historyWriteIndex]
                : nullptr;

        std::vector<vk::ImageMemoryBarrier2>
            preToneMappingBarriers;
        preToneMappingBarriers.reserve(usesTaa() ? 6 : 2);

        vk::ImageMemoryBarrier2 hdrSampleBarrier{};
        hdrSampleBarrier
            .setSrcStageMask(
                vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setSrcAccessMask(
                vk::AccessFlagBits2::eColorAttachmentWrite)
            .setDstStageMask(
                vk::PipelineStageFlagBits2::eFragmentShader)
            .setDstAccessMask(
                vk::AccessFlagBits2::eShaderSampledRead)
            .setOldLayout(
                vk::ImageLayout::eColorAttachmentOptimal)
            .setNewLayout(
                vk::ImageLayout::eShaderReadOnlyOptimal)
            .setImage(nativeHdrTarget.image)
            .setSubresourceRange(colorSubresource);
        preToneMappingBarriers.push_back(hdrSampleBarrier);

        if (usesTaa())
        {
            vk::ImageMemoryBarrier2 motionSampleBarrier{};
            motionSampleBarrier
                .setSrcStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setSrcAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eFragmentShader)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setNewLayout(
                    vk::ImageLayout::eShaderReadOnlyOptimal)
                .setImage(motionTarget.image)
                .setSubresourceRange(colorSubresource);
            preToneMappingBarriers.push_back(motionSampleBarrier);

            vk::ImageMemoryBarrier2 depthSampleBarrier{};
            depthSampleBarrier
                .setSrcStageMask(
                    vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                    vk::PipelineStageFlagBits2::eLateFragmentTests)
                .setSrcAccessMask(
                    vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                    vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eFragmentShader)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(
                    vk::ImageLayout::eDepthStencilReadOnlyOptimal)
                .setNewLayout(
                    vk::ImageLayout::eDepthStencilReadOnlyOptimal)
                .setImage(depthTarget.image)
                .setSubresourceRange(depthSubresource);
            preToneMappingBarriers.push_back(depthSampleBarrier);

            vk::ImageMemoryBarrier2 reactiveSampleBarrier{};
            reactiveSampleBarrier
                .setSrcStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setSrcAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eFragmentShader)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setNewLayout(
                    vk::ImageLayout::eShaderReadOnlyOptimal)
                .setImage(reactiveMaskTarget.image)
                .setSubresourceRange(colorSubresource);
            preToneMappingBarriers.push_back(reactiveSampleBarrier);

            const bool hasPreviousHistoryRead =
                historyWriteTarget->layout ==
                vk::ImageLayout::eShaderReadOnlyOptimal;
            vk::ImageMemoryBarrier2 historyWriteBarrier{};
            historyWriteBarrier
                .setSrcStageMask(
                    hasPreviousHistoryRead
                        ? vk::PipelineStageFlagBits2::eFragmentShader
                        : vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(
                    hasPreviousHistoryRead
                        ? vk::AccessFlagBits2::eShaderSampledRead
                        : vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(historyWriteTarget->layout)
                .setNewLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(historyWriteTarget->image.image)
                .setSubresourceRange(colorSubresource);
            preToneMappingBarriers.push_back(historyWriteBarrier);
        }

        vk::ImageMemoryBarrier2 toneMappingOutputBarrier{};
        if (usesFxaa())
        {
            const bool hasPreviousLdrRead =
                frameTargets.linearLdrLayout ==
                vk::ImageLayout::eShaderReadOnlyOptimal;
            toneMappingOutputBarrier
                .setSrcStageMask(
                    hasPreviousLdrRead
                        ? vk::PipelineStageFlagBits2::eFragmentShader
                        : vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(
                    hasPreviousLdrRead
                        ? vk::AccessFlagBits2::eShaderSampledRead
                        : vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(frameTargets.linearLdrLayout)
                .setNewLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(linearLdrTarget.image)
                .setSubresourceRange(colorSubresource);
            frameTargets.linearLdrLayout =
                vk::ImageLayout::eColorAttachmentOptimal;
        }
        else
        {
            toneMappingOutputBarrier
                .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(vk::ImageLayout::eUndefined)
                .setNewLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(swapchainImages[imageIndex])
                .setSubresourceRange(colorSubresource);
        }
        preToneMappingBarriers.push_back(
            toneMappingOutputBarrier);

        vk::DependencyInfo preToneMappingDependency{};
        preToneMappingDependency.setImageMemoryBarriers(
            preToneMappingBarriers);
        commandBuffer.pipelineBarrier2(
            preToneMappingDependency);
        frameTargets.nativeHdrLayout =
            vk::ImageLayout::eShaderReadOnlyOptimal;
        if (usesTaa())
        {
            frameTargets.motionLayout =
                vk::ImageLayout::eShaderReadOnlyOptimal;
            frameTargets.depthLayout =
                vk::ImageLayout::eDepthStencilReadOnlyOptimal;
            frameTargets.reactiveMaskLayout =
                vk::ImageLayout::eShaderReadOnlyOptimal;
            historyWriteTarget->layout =
                vk::ImageLayout::eColorAttachmentOptimal;
        }

        const PassImageBinding hdrInput{
            .image = nativeHdrTarget.image,
            .imageView = nativeHdrTarget.imageView,
            .subresource = colorSubresource,
            .format = nativeHdrTarget.desc.format,
            .extent = extent,
            .samples = nativeHdrTarget.desc.samples,
            .layout = vk::ImageLayout::eShaderReadOnlyOptimal,
            .stages = vk::PipelineStageFlagBits2::eFragmentShader,
            .access = vk::AccessFlagBits2::eShaderSampledRead,
        };
        PassImageBinding toneMappingInput = hdrInput;

        if (usesTaa())
        {
            const bool hadValidHistory = temporalHistoryValid;
            PassImageBinding previousHistoryInput = hdrInput;
            if (hadValidHistory)
            {
                const TemporalHistoryTarget &historyReadTarget =
                    temporalHistoryTargets[historyReadIndex];
                previousHistoryInput = {
                    .image = historyReadTarget.image.image,
                    .imageView = historyReadTarget.image.imageView,
                    .subresource = colorSubresource,
                    .format = historyReadTarget.image.desc.format,
                    .extent = extent,
                    .samples = historyReadTarget.image.desc.samples,
                    .layout =
                        vk::ImageLayout::eShaderReadOnlyOptimal,
                    .stages =
                        vk::PipelineStageFlagBits2::eFragmentShader,
                    .access =
                        vk::AccessFlagBits2::eShaderSampledRead,
                };
            }

            const PassImageBinding motionInput{
                .image = motionTarget.image,
                .imageView = motionTarget.imageView,
                .subresource = colorSubresource,
                .format = motionTarget.desc.format,
                .extent = extent,
                .samples = motionTarget.desc.samples,
                .layout = vk::ImageLayout::eShaderReadOnlyOptimal,
                .stages = vk::PipelineStageFlagBits2::eFragmentShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead,
            };
            const PassImageBinding depthInput{
                .image = depthTarget.image,
                .imageView = depthTarget.imageView,
                .subresource = depthSubresource,
                .format = depthTarget.desc.format,
                .extent = extent,
                .samples = depthTarget.desc.samples,
                .layout =
                    vk::ImageLayout::eDepthStencilReadOnlyOptimal,
                .stages = vk::PipelineStageFlagBits2::eFragmentShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead,
            };
            const PassImageBinding reactiveMaskInput{
                .image = reactiveMaskTarget.image,
                .imageView = reactiveMaskTarget.imageView,
                .subresource = colorSubresource,
                .format = reactiveMaskTarget.desc.format,
                .extent = extent,
                .samples = reactiveMaskTarget.desc.samples,
                .layout = vk::ImageLayout::eShaderReadOnlyOptimal,
                .stages = vk::PipelineStageFlagBits2::eFragmentShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead,
            };
            const GPUImage &previousDepthTarget =
                hadValidHistory
                    ? sceneFrameTargets[
                          previousTemporalDepthFrameIndex]
                          .depth
                    : depthTarget;
            const PassImageBinding previousDepthInput{
                .image = previousDepthTarget.image,
                .imageView = previousDepthTarget.imageView,
                .subresource = depthSubresource,
                .format = previousDepthTarget.desc.format,
                .extent = extent,
                .samples = previousDepthTarget.desc.samples,
                .layout =
                    vk::ImageLayout::eDepthStencilReadOnlyOptimal,
                .stages = vk::PipelineStageFlagBits2::eFragmentShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead,
            };
            const PassImageBinding historyOutput{
                .image = historyWriteTarget->image.image,
                .imageView = historyWriteTarget->image.imageView,
                .subresource = colorSubresource,
                .format = historyWriteTarget->image.desc.format,
                .extent = extent,
                .samples = historyWriteTarget->image.desc.samples,
                .layout = vk::ImageLayout::eColorAttachmentOptimal,
                .stages =
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                .access = vk::AccessFlagBits2::eColorAttachmentWrite,
            };

            taaPass.record({
                .commandBuffer = commandBuffer,
                .frameIndex = currentFrame,
                .currentColor = hdrInput,
                .motion = motionInput,
                .depth = depthInput,
                .previousHistory = previousHistoryInput,
                .previousDepth = previousDepthInput,
                .reactiveMask = reactiveMaskInput,
                .output = {
                    .image = historyOutput,
                    .loadOp = vk::AttachmentLoadOp::eDontCare,
                    .storeOp = vk::AttachmentStoreOp::eStore,
                },
                .settings = activeAntiAliasingSettings.taa,
                .historyValid = hadValidHistory,
            });

            vk::ImageMemoryBarrier2 historySampleBarrier{};
            historySampleBarrier
                .setSrcStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setSrcAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eFragmentShader)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setNewLayout(
                    vk::ImageLayout::eShaderReadOnlyOptimal)
                .setImage(historyWriteTarget->image.image)
                .setSubresourceRange(colorSubresource);
            vk::DependencyInfo historySampleDependency{};
            historySampleDependency.setImageMemoryBarriers(
                historySampleBarrier);
            commandBuffer.pipelineBarrier2(historySampleDependency);
            historyWriteTarget->layout =
                vk::ImageLayout::eShaderReadOnlyOptimal;

            toneMappingInput = historyOutput;
            toneMappingInput.layout =
                vk::ImageLayout::eShaderReadOnlyOptimal;
            toneMappingInput.stages =
                vk::PipelineStageFlagBits2::eFragmentShader;
            toneMappingInput.access =
                vk::AccessFlagBits2::eShaderSampledRead;

            previousViewProjection = currentViewProjection;
            previousSkyboxViewProjection =
                currentSkyboxViewProjection;
            previousTemporalDepthFrameIndex = currentFrame;
            temporalHistoryValid = true;
            ++temporalFrameIndex;
        }
        const PassImageBinding swapchainOutput{
            .image = swapchainImages[imageIndex],
            .imageView = swapchainImageViews[imageIndex],
            .subresource = colorSubresource,
            .format =
                VulkanManager::getInstance().getSwapchainImageFormat(),
            .extent = extent,
            .samples = vk::SampleCountFlagBits::e1,
            .layout = vk::ImageLayout::eColorAttachmentOptimal,
            .stages =
                vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            .access =
                vk::AccessFlagBits2::eColorAttachmentWrite,
        };

        debugUtils.beginCommandLabel(
            commandBuffer,
            "PostProcess.Main",
            DebugLabelColor::PostProcess);

        if (usesFxaa())
        {
            const PassImageBinding linearLdrOutput{
                .image = linearLdrTarget.image,
                .imageView = linearLdrTarget.imageView,
                .subresource = colorSubresource,
                .format = linearLdrTarget.desc.format,
                .extent = extent,
                .samples = linearLdrTarget.desc.samples,
                .layout =
                    vk::ImageLayout::eColorAttachmentOptimal,
                .stages =
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                .access =
                    vk::AccessFlagBits2::eColorAttachmentWrite,
            };
            toneMappingPass.record({
                .commandBuffer = commandBuffer,
                .frameIndex = currentFrame,
                .input = toneMappingInput,
                .output = {
                    .image = linearLdrOutput,
                    .loadOp = vk::AttachmentLoadOp::eDontCare,
                    .storeOp = vk::AttachmentStoreOp::eStore,
                },
                .exposureEV = 0.0f,
            });

            std::array<vk::ImageMemoryBarrier2, 2>
                preFxaaBarriers{};
            preFxaaBarriers[0]
                .setSrcStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setSrcAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eFragmentShader)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setNewLayout(
                    vk::ImageLayout::eShaderReadOnlyOptimal)
                .setImage(linearLdrTarget.image)
                .setSubresourceRange(colorSubresource);
            preFxaaBarriers[1]
                .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
                .setSrcAccessMask(vk::AccessFlagBits2::eNone)
                .setDstStageMask(
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput)
                .setDstAccessMask(
                    vk::AccessFlagBits2::eColorAttachmentWrite)
                .setOldLayout(vk::ImageLayout::eUndefined)
                .setNewLayout(
                    vk::ImageLayout::eColorAttachmentOptimal)
                .setImage(swapchainImages[imageIndex])
                .setSubresourceRange(colorSubresource);

            vk::DependencyInfo preFxaaDependency{};
            preFxaaDependency.setImageMemoryBarriers(
                preFxaaBarriers);
            commandBuffer.pipelineBarrier2(preFxaaDependency);
            frameTargets.linearLdrLayout =
                vk::ImageLayout::eShaderReadOnlyOptimal;

            const PassImageBinding linearLdrInput{
                .image = linearLdrTarget.image,
                .imageView = linearLdrTarget.imageView,
                .subresource = colorSubresource,
                .format = linearLdrTarget.desc.format,
                .extent = extent,
                .samples = linearLdrTarget.desc.samples,
                .layout =
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                .stages =
                    vk::PipelineStageFlagBits2::eFragmentShader,
                .access =
                    vk::AccessFlagBits2::eShaderSampledRead,
            };
            fxaaPass.record({
                .commandBuffer = commandBuffer,
                .frameIndex = currentFrame,
                .input = linearLdrInput,
                .output = {
                    .image = swapchainOutput,
                    .loadOp = vk::AttachmentLoadOp::eDontCare,
                    .storeOp = vk::AttachmentStoreOp::eStore,
                },
                .settings = activeAntiAliasingSettings.fxaa,
            });
        }
        else
        {
            toneMappingPass.record({
                .commandBuffer = commandBuffer,
                .frameIndex = currentFrame,
                .input = toneMappingInput,
                .output = {
                    .image = swapchainOutput,
                    .loadOp = vk::AttachmentLoadOp::eDontCare,
                    .storeOp = vk::AttachmentStoreOp::eStore,
                },
                .exposureEV = 0.0f,
            });
        }

        debugUtils.endCommandLabel(commandBuffer);

        vk::ImageMemoryBarrier2 presentBarrier{};
        presentBarrier
            .setSrcStageMask(
                vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setSrcAccessMask(
                vk::AccessFlagBits2::eColorAttachmentWrite)
            .setDstStageMask(vk::PipelineStageFlagBits2::eNone)
            .setDstAccessMask(vk::AccessFlagBits2::eNone)
            .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setNewLayout(vk::ImageLayout::ePresentSrcKHR)
            .setImage(swapchainImages[imageIndex])
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eColor,
                0,
                1,
                0,
                1,
            });

        vk::DependencyInfo presentDependency{};
        presentDependency.setImageMemoryBarriers(presentBarrier);
        commandBuffer.pipelineBarrier2(presentDependency);

        debugUtils.endCommandLabel(commandBuffer);
        result = commandBuffer.end();
        VK_CHECK(result);
    }

    void ForwardRenderer::cleanup()
    {
        VulkanManager::getInstance().waitIdle();

        if (createForwardResourceCallbackId != IdAllocator::InvalidId)
        {
            VulkanManager::getInstance()
                .unregisterCreateSwapchainCallback(
                    createForwardResourceCallbackId);
            createForwardResourceCallbackId = IdAllocator::InvalidId;
        }
        if (destroyForwardResourceCallbackId != IdAllocator::InvalidId)
        {
            VulkanManager::getInstance()
                .unregisterDestroySwapchainCallback(
                    destroyForwardResourceCallbackId);
            destroyForwardResourceCallbackId = IdAllocator::InvalidId;
        }

        passesInitialized = false;
        ambientOcclusionPass.cleanup();
        depthNormalPrepass.cleanup();
        taaPass.cleanup();
        oitCompositePass.cleanup();
        ppllResolvePass.cleanup();
        fxaaPass.cleanup();
        toneMappingPass.cleanup();
        skyboxPass.cleanup();
        shadowPass.cleanup();
        lightingPass.cleanup();
        destroyMaterialDescriptor();
        destroySceneFrameTargets();
        ImageUtil::destroyImage(
            device,
            allocator,
            whiteAmbientOcclusion);
        whiteAmbientOcclusionLayout = vk::ImageLayout::eUndefined;
        ibl.cleanup();
        iblResource = {};

        Renderer::cleanup();
    }

    void ForwardRenderer::updateCamera(
        const CameraControlInput &input,
        float deltaTime)
    {
        camera.update(input, deltaTime);
    }

    void ForwardRenderer::setCameraView(
        const glm::vec3 &position,
        const glm::vec3 &target)
    {
        camera.setPosition(position).setTarget(target);
        previousViewProjection = camera.getViewProjectionMatrix();
        invalidateTemporalHistory();
    }

    void ForwardRenderer::setCameraMode(Camera::Mode mode)
    {
        if (camera.getMode() == mode)
        {
            return;
        }

        camera.setMode(mode);
        invalidateTemporalHistory();
    }

    void ForwardRenderer::setAntiAliasingSettings(
        const AntiAliasingSettings &settings)
    {
        applyAntiAliasingSettings(settings);
    }

    void ForwardRenderer::setAmbientOcclusionSettings(
        const AmbientOcclusionSettings &settings)
    {
        applyAmbientOcclusionSettings(settings);
    }

    void ForwardRenderer::setTransparencySettings(
        const TransparencySettings &settings)
    {
        if (transparencySettings == settings)
        {
            return;
        }

        const WboitSettings &w = settings.wboit;
        if (!std::isfinite(w.depthScale) || w.depthScale <= 0.0f ||
            !std::isfinite(w.alphaScale) || w.alphaScale <= 0.0f ||
            !std::isfinite(w.weightScale) || w.weightScale <= 0.0f ||
            !std::isfinite(w.minWeight) || !std::isfinite(w.maxWeight) ||
            w.minWeight <= 0.0f || w.maxWeight < w.minWeight || w.maxWeight > 32.0f)
        {
            LOG_WARN("Rejected invalid WBOIT weight settings.");
            return;
        }
        const PpllSettings &p = settings.ppll;
        if (p.averageNodesPerPixel == 0 || p.averageNodesPerPixel > 1024 ||
            p.poolBudgetMiB == 0 || p.poolBudgetMiB > 1024 ||
            p.maxSortedFragments < 1 || p.maxSortedFragments > 128 ||
            p.maxTraversalNodes < p.maxSortedFragments || p.maxTraversalNodes > 4096 ||
            static_cast<uint32_t>(p.debugView) >= static_cast<uint32_t>(PpllDebugView::Count))
        {
            LOG_WARN("Rejected invalid PPLL capacity/debug settings.");
            return;
        }
        transparencySettings = settings;
        if (device)
        {
            applyRenderSettings();
        }
        invalidateTemporalHistory();
    }

    void ForwardRenderer::invalidateTemporalHistory()
    {
        temporalHistoryValid = false;
    }

    /// @brief Resolves the anti-aliasing settings based on the available hardware support.
    /// @param settings
    /// @return
    AntiAliasingSettings
    ForwardRenderer::resolveAntiAliasingSettings(
        const AntiAliasingSettings &settings) const
    {
        AntiAliasingSettings activeSettings{
            .mode = AntiAliasingMode::None,
            .msaaSamples = vk::SampleCountFlagBits::e1,
        };

        switch (settings.mode)
        {
        case AntiAliasingMode::None:
            break;
        case AntiAliasingMode::Msaa:
        {
            VulkanManager &vulkanManager =
                VulkanManager::getInstance();
            const vk::SampleCountFlags colorSampleCounts =
                vulkanManager.getSupportedImageSampleCounts(
                    ForwardColorFormat,
                    vk::ImageUsageFlagBits::eColorAttachment);
            const vk::SampleCountFlags depthSampleCounts =
                vulkanManager.getSupportedImageSampleCounts(
                    ForwardDepthFormat,
                    vk::ImageUsageFlagBits::eDepthStencilAttachment);
            const vk::SampleCountFlags supportedSampleCounts =
                colorSampleCounts & depthSampleCounts;
            const uint32_t requestedSamples =
                static_cast<uint32_t>(settings.msaaSamples);

            vk::SampleCountFlagBits selectedSamples =
                vk::SampleCountFlagBits::e1;
            if (requestedSamples >= 4 &&
                bool(
                    supportedSampleCounts &
                    vk::SampleCountFlagBits::e4))
            {
                selectedSamples = vk::SampleCountFlagBits::e4;
            }
            else if (requestedSamples >= 2 &&
                     bool(
                         supportedSampleCounts &
                         vk::SampleCountFlagBits::e2))
            {
                selectedSamples = vk::SampleCountFlagBits::e2;
            }

            if (selectedSamples == vk::SampleCountFlagBits::e1)
            {
                LOG_WARN(
                    "MSAA requested at {}x, but the Forward HDR/depth "
                    "formats do not share 2x or 4x support. Falling back "
                    "to None.",
                    requestedSamples);
                break;
            }

            const uint32_t activeSamples =
                static_cast<uint32_t>(selectedSamples);
            if (activeSamples != requestedSamples)
            {
                LOG_WARN(
                    "MSAA requested at {}x; using supported {}x.",
                    requestedSamples,
                    activeSamples);
            }
            else
            {
                LOG_INFO("MSAA enabled at {}x.", activeSamples);
            }

            activeSettings.mode = AntiAliasingMode::Msaa;
            activeSettings.msaaSamples = selectedSamples;
            break;
        }
        case AntiAliasingMode::Fxaa:
            if (!VulkanManager::getInstance()
                     .supportsOptimalTilingFeatures(
                         LinearLdrFormat,
                         vk::FormatFeatureFlagBits::eColorAttachment |
                             vk::FormatFeatureFlagBits::eSampledImage |
                             vk::FormatFeatureFlagBits::eSampledImageFilterLinear))
            {
                LOG_WARN(
                    "FXAA linear LDR format is unsupported. "
                    "Falling back to None.");
                break;
            }
            activeSettings.mode = AntiAliasingMode::Fxaa;
            activeSettings.fxaa = {
                .edgeThreshold = std::clamp(
                    settings.fxaa.edgeThreshold,
                    0.0f,
                    1.0f),
                .edgeThresholdMin = std::clamp(
                    settings.fxaa.edgeThresholdMin,
                    0.0f,
                    1.0f),
                .subpixelQuality = std::clamp(
                    settings.fxaa.subpixelQuality,
                    0.0f,
                    1.0f),
            };
            LOG_INFO(
                "FXAA enabled: edge threshold {}, minimum {}, "
                "subpixel quality {}.",
                activeSettings.fxaa.edgeThreshold,
                activeSettings.fxaa.edgeThresholdMin,
                activeSettings.fxaa.subpixelQuality);
            break;
        case AntiAliasingMode::Taa:
            if (!VulkanManager::getInstance()
                     .supportsOptimalTilingFeatures(
                         MotionFormat,
                         vk::FormatFeatureFlagBits::eColorAttachment |
                             vk::FormatFeatureFlagBits::eSampledImage) ||
                !VulkanManager::getInstance()
                     .supportsOptimalTilingFeatures(
                         ForwardDepthFormat,
                         vk::FormatFeatureFlagBits::eDepthStencilAttachment |
                             vk::FormatFeatureFlagBits::eSampledImage) ||
                reactiveMaskFormat == vk::Format::eUndefined)
            {
                LOG_WARN(
                    "TAA motion/depth/reactive-mask formats are unsupported. "
                    "Falling back to None.");
                break;
            }
            activeSettings.mode = AntiAliasingMode::Taa;
            activeSettings.taa.historyWeight = std::clamp(
                settings.taa.historyWeight,
                0.0f,
                1.0f);
            activeSettings.taa.reactiveStrength = std::clamp(
                settings.taa.reactiveStrength,
                0.0f,
                1.0f);
            LOG_INFO(
                "TAA enabled with history weight {} and reactive strength {}.",
                activeSettings.taa.historyWeight,
                activeSettings.taa.reactiveStrength);
            break;
        }

        return activeSettings;
    }

    AmbientOcclusionSettings
    ForwardRenderer::resolveAmbientOcclusionSettings(
        const AmbientOcclusionSettings &settings) const
    {
        AmbientOcclusionSettings activeSettings{};
        if (settings.mode == AmbientOcclusionMode::None)
        {
            return activeSettings;
        }

        VulkanManager &vulkanManager = VulkanManager::getInstance();
        const bool depthSupported = vulkanManager.supportsOptimalTilingFeatures(
            ForwardDepthFormat,
            vk::FormatFeatureFlagBits::eDepthStencilAttachment |
                vk::FormatFeatureFlagBits::eSampledImage);
        const bool normalSupported =
            vulkanManager.supportsOptimalTilingFeatures(
                vk::Format::eR16G16Snorm,
                vk::FormatFeatureFlagBits::eColorAttachment |
                    vk::FormatFeatureFlagBits::eSampledImage) ||
            vulkanManager.supportsOptimalTilingFeatures(
                vk::Format::eR16G16Sfloat,
                vk::FormatFeatureFlagBits::eColorAttachment |
                    vk::FormatFeatureFlagBits::eSampledImage);
        const bool storageSupported = vulkanManager.supportsOptimalTilingFeatures(
            AoVisibilityFormat,
            vk::FormatFeatureFlagBits::eSampledImage |
                vk::FormatFeatureFlagBits::eStorageImage);
        if (!depthSupported || !normalSupported || !storageSupported)
        {
            LOG_WARN("Ambient occlusion formats are unsupported. Falling back to disabled AO.");
            return activeSettings;
        }

        switch (settings.mode)
        {
        case AmbientOcclusionMode::None:
            break;
        case AmbientOcclusionMode::Ssao:
            activeSettings.mode = AmbientOcclusionMode::Ssao;
            activeSettings.ssao = sanitizeSsaoSettings(settings.ssao);
            break;
        case AmbientOcclusionMode::Gtao:
            activeSettings.mode = AmbientOcclusionMode::Gtao;
            activeSettings.gtao = sanitizeGtaoSettings(settings.gtao);
            break;
        }
        return activeSettings;
    }

    void ForwardRenderer::applyAmbientOcclusionSettings(
        const AmbientOcclusionSettings &settings)
    {
        requestedAmbientOcclusionSettings = settings;
        if (!device)
        {
            return;
        }

        const AmbientOcclusionSettings resolved =
            resolveAmbientOcclusionSettings(settings);
        if (resolved == activeAmbientOcclusionSettings)
        {
            return;
        }
        if (resolved.mode == activeAmbientOcclusionSettings.mode)
        {
            activeAmbientOcclusionSettings = resolved;
            invalidateTemporalHistory();
            return;
        }

        VulkanManager::getInstance().waitIdle();
        destroySceneFrameTargets();
        activeAmbientOcclusionSettings = resolved;
        createSceneFrameTargets();
        rebuildDependentPipelines();
        invalidateTemporalHistory();
        LOG_INFO(
            "Ambient occlusion mode changed to {}.",
            getAmbientOcclusionModeName(activeAmbientOcclusionSettings.mode));
    }

    void ForwardRenderer::recordWboit(
        vk::CommandBuffer commandBuffer,
        uint32_t frameIndex,
        const PassImageBinding &ambientOcclusion)
    {
        SceneFrameTargets &targets = sceneFrameTargets[frameIndex];
        const vk::Extent2D extent = VulkanManager::getInstance().getSwapchainExtent();
        const vk::ImageSubresourceRange colorRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1);
        const vk::ImageSubresourceRange depthRange(vk::ImageAspectFlagBits::eDepth, 0, 1, 0, 1);
        const auto colorStage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
        const auto fragmentStage = vk::PipelineStageFlagBits2::eFragmentShader;
        const vk::PipelineStageFlags2 depthStages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
            vk::PipelineStageFlagBits2::eLateFragmentTests;
        const vk::AccessFlags2 colorReadWrite = vk::AccessFlagBits2::eColorAttachmentRead |
            vk::AccessFlagBits2::eColorAttachmentWrite;

        // Transition reused accumulation/revealage and opaque depth for the Gather scope.
        std::vector<vk::ImageMemoryBarrier2> barriers;
        const auto appendBarrier = [&barriers](vk::Image image,
            vk::ImageSubresourceRange range, vk::ImageLayout oldLayout, vk::ImageLayout newLayout,
            vk::PipelineStageFlags2 srcStages, vk::AccessFlags2 srcAccess,
            vk::PipelineStageFlags2 dstStages, vk::AccessFlags2 dstAccess)
        {
            vk::ImageMemoryBarrier2 barrier{};
            barrier.setImage(image).setSubresourceRange(range)
                .setOldLayout(oldLayout).setNewLayout(newLayout)
                .setSrcStageMask(srcStages).setSrcAccessMask(srcAccess)
                .setDstStageMask(dstStages).setDstAccessMask(dstAccess)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED);
            barriers.push_back(barrier);
        };
        const auto prepareGatherImage = [&](const GPUImage &image, vk::ImageLayout oldLayout)
        {
            const bool previouslyRead = oldLayout == vk::ImageLayout::eShaderReadOnlyOptimal;
            appendBarrier(image.image, colorRange, oldLayout, vk::ImageLayout::eColorAttachmentOptimal,
                previouslyRead ? vk::PipelineStageFlags2(fragmentStage) : vk::PipelineStageFlags2{},
                previouslyRead ? vk::AccessFlags2(vk::AccessFlagBits2::eShaderSampledRead) : vk::AccessFlags2{},
                colorStage, colorReadWrite);
        };
        prepareGatherImage(targets.oitAccumulation, targets.oitAccumulationLayout);
        prepareGatherImage(targets.oitRevealage, targets.oitRevealageLayout);
        appendBarrier(targets.depth.image, depthRange, targets.depthLayout,
            vk::ImageLayout::eDepthStencilReadOnlyOptimal, depthStages,
            vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
            depthStages, vk::AccessFlagBits2::eDepthStencilAttachmentRead);
        commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(barriers));
        targets.depthLayout = vk::ImageLayout::eDepthStencilReadOnlyOptimal;
        targets.oitAccumulationLayout = vk::ImageLayout::eColorAttachmentOptimal;
        targets.oitRevealageLayout = vk::ImageLayout::eColorAttachmentOptimal;

        const auto imageBinding = [&](const GPUImage &image, vk::ImageSubresourceRange range,
            vk::ImageLayout layout, vk::PipelineStageFlags2 stages, vk::AccessFlags2 access)
        {
            return PassImageBinding{
                .image = image.image,
                .imageView = image.imageView,
                .subresource = range,
                .format = image.desc.format,
                .extent = extent,
                .samples = image.desc.samples,
                .layout = layout,
                .stages = stages,
                .access = access,
            };
        };
        // Clear accumulation to zero and revealage to one before shading transparent geometry.
        const std::array gatherColors = {
            PassColorAttachmentBinding{
                .image = imageBinding(targets.oitAccumulation, colorRange,
                    targets.oitAccumulationLayout, colorStage, colorReadWrite),
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{0, 0, 0, 0}),
            },
            PassColorAttachmentBinding{
                .image = imageBinding(targets.oitRevealage, colorRange,
                    targets.oitRevealageLayout, colorStage, colorReadWrite),
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{1, 1, 1, 1}),
            },
        };
        const PassDepthAttachmentBinding gatherDepth{
            .image = imageBinding(targets.depth, depthRange, targets.depthLayout,
                depthStages, vk::AccessFlagBits2::eDepthStencilAttachmentRead),
            .loadOp = vk::AttachmentLoadOp::eLoad,
            .storeOp = vk::AttachmentStoreOp::eStore,
        };
        {
            ScopedDebugLabel gatherLabel(VulkanManager::getInstance().getDebugUtils(),
                commandBuffer, "Transparency.WboitGather", DebugLabelColor::Forward);
            DynamicRenderingScope gatherScope(commandBuffer, {
                .renderArea = vk::Rect2D{{0, 0}, extent},
                .colorAttachments = gatherColors,
                .depthAttachment = &gatherDepth,
            });
            commandBuffer.setViewport(0, vk::Viewport(0, 0,
                static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1));
            commandBuffer.setScissor(0, vk::Rect2D{{0, 0}, extent});
            if (activeTransparencySettings.enabled)
            {
                lightingPass.recordWeightedBlend({
                    .commandBuffer = commandBuffer,
                    .frameIndex = frameIndex,
                    .materialDescriptorSet = materialDescriptorSet,
                    .lightDescriptorSet = lightResources.getDescriptorSet(),
                    .shadowDescriptorSet = shadowResources.getDescriptorSet(frameIndex),
                    .ambientOcclusion = ambientOcclusion,
                    .scene = &renderSceneInput,
                    .draws = sceneDrawLists.transparent,
                }, activeTransparencySettings.wboit,
                    activeTransparencySettings.debugView == WboitDebugView::Weight,
                    activeTransparencySettings.useBaseColorForValidation);
            }
        }

        // Publish Gather attachments for sampled reads, preserving opaque HDR for composite Blend.
        barriers.clear();
        for (const GPUImage *image : {&targets.oitAccumulation, &targets.oitRevealage})
        {
            appendBarrier(image->image, colorRange, vk::ImageLayout::eColorAttachmentOptimal,
                vk::ImageLayout::eShaderReadOnlyOptimal, colorStage,
                vk::AccessFlagBits2::eColorAttachmentWrite,
                fragmentStage, vk::AccessFlagBits2::eShaderSampledRead);
        }
        GPUImage &hdr = usesMultisampleResolve() ? targets.multisampleHdr : targets.nativeHdr;
        const vk::ImageLayout hdrLayout = usesMultisampleResolve()
            ? targets.multisampleHdrLayout : targets.nativeHdrLayout;
        appendBarrier(hdr.image, colorRange, hdrLayout, vk::ImageLayout::eColorAttachmentOptimal,
            colorStage, vk::AccessFlagBits2::eColorAttachmentWrite, colorStage, colorReadWrite);
        if (usesTaa())
        {
            const bool previouslyRead = targets.reactiveMaskLayout == vk::ImageLayout::eShaderReadOnlyOptimal;
            appendBarrier(targets.reactiveMask.image, colorRange, targets.reactiveMaskLayout,
                vk::ImageLayout::eColorAttachmentOptimal,
                previouslyRead ? vk::PipelineStageFlags2(fragmentStage) : vk::PipelineStageFlags2{},
                previouslyRead ? vk::AccessFlags2(vk::AccessFlagBits2::eShaderSampledRead) : vk::AccessFlags2{},
                colorStage, vk::AccessFlagBits2::eColorAttachmentWrite);
            targets.reactiveMaskLayout = vk::ImageLayout::eColorAttachmentOptimal;
        }
        commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(barriers));
        targets.oitAccumulationLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
        targets.oitRevealageLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

        PassColorAttachmentBinding hdrOutput{
            .image = imageBinding(hdr, colorRange, vk::ImageLayout::eColorAttachmentOptimal,
                colorStage, colorReadWrite),
            .loadOp = vk::AttachmentLoadOp::eLoad,
            .storeOp = usesMultisampleResolve() ? vk::AttachmentStoreOp::eDontCare : vk::AttachmentStoreOp::eStore,
        };
        if (usesMultisampleResolve())
        {
            // Resolve only after normalization and blending have completed for each sample.
            hdrOutput.resolveImage = imageBinding(targets.nativeHdr, colorRange,
                targets.nativeHdrLayout, colorStage, vk::AccessFlagBits2::eColorAttachmentWrite);
            hdrOutput.resolveMode = vk::ResolveModeFlagBits::eAverage;
        }
        PassColorAttachmentBinding reactiveOutput{};
        if (usesTaa())
        {
            reactiveOutput = {
                .image = imageBinding(targets.reactiveMask, colorRange, targets.reactiveMaskLayout,
                    colorStage, vk::AccessFlagBits2::eColorAttachmentWrite),
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{0, 0, 0, 0}),
            };
        }
        // Composite normalizes per sample, blends HDR/reactive, and ends with the final MSAA resolve.
        oitCompositePass.record({
            .commandBuffer = commandBuffer,
            .frameIndex = frameIndex,
            .accumulation = imageBinding(targets.oitAccumulation, colorRange,
                targets.oitAccumulationLayout, fragmentStage, vk::AccessFlagBits2::eShaderSampledRead),
            .revealage = imageBinding(targets.oitRevealage, colorRange,
                targets.oitRevealageLayout, fragmentStage, vk::AccessFlagBits2::eShaderSampledRead),
            .hdrOutput = hdrOutput,
            .reactiveOutput = reactiveOutput,
            .debugView = activeTransparencySettings.debugView,
        });
    }

    void ForwardRenderer::applyAntiAliasingSettings(
        const AntiAliasingSettings &settings)
    {
        requestedAntiAliasingSettings = settings;
        if (device)
        {
            applyRenderSettings();
        }
    }

    void ForwardRenderer::applyRenderSettings()
    {
        const AntiAliasingSettings oldAa = activeAntiAliasingSettings;
        const TransparencyMode oldMode = activeTransparencySettings.mode;
        const vk::Format oldRevealageFormat = oitRevealageFormat;
        const uint32_t oldNodeCapacity = ppllNodeCapacity;
        const uint32_t oldSortedCapacity = activeTransparencySettings.ppll.maxSortedFragments;
        resolveRenderSettings();
        if (oldAa == activeAntiAliasingSettings &&
            oldMode == activeTransparencySettings.mode &&
            oldRevealageFormat == oitRevealageFormat && oldNodeCapacity == ppllNodeCapacity &&
            oldSortedCapacity == activeTransparencySettings.ppll.maxSortedFragments)
        {
            return;
        }
        VulkanManager::getInstance().waitIdle();
        destroySceneFrameTargets();
        createSceneFrameTargets();
        if (passesInitialized)
        {
            rebuildDependentPipelines();
        }
        LOG_INFO("Active AA: {}, samples: {}; transparency: {}, revealage: {}.",
            getAntiAliasingModeName(activeAntiAliasingSettings.mode),
            static_cast<uint32_t>(activeAntiAliasingSettings.msaaSamples),
            getTransparencyModeName(activeTransparencySettings.mode), vk::to_string(oitRevealageFormat));
    }

    void ForwardRenderer::resolveRenderSettings()
    {
        activeAntiAliasingSettings = resolveAntiAliasingSettings(requestedAntiAliasingSettings);
        activeTransparencySettings = transparencySettings;
        transparencyFallbackReason.clear();
        oitRevealageFormat = vk::Format::eUndefined;
        ppllNodeCapacity = 0;
        if (transparencySettings.mode == TransparencyMode::PerPixelLinkedList)
        {
            const VulkanManager &manager = VulkanManager::getInstance();
            const vk::PhysicalDeviceLimits limits = manager.getDeviceLimits();
            const auto indexingLimits = manager.getDescriptorIndexingProperties();
            // Shadow set 4 uses UPDATE_AFTER_BIND_POOL. Its resources are excluded from
            // the ordinary per-stage budget but included in the update-after-bind budget.
            constexpr uint32_t ordinaryFragmentResources = MaxTextureTableSize + MaxSamplerTableSize + 11;
            constexpr uint32_t allFragmentResources = ordinaryFragmentResources +
                MaxDirectionalLights + MaxPointLights + MaxSpotLights + 1;
            const auto fallback = [this](const char *reason)
            {
                activeTransparencySettings.mode = TransparencyMode::SortedBlend;
                transparencyFallbackReason = reason;
                LOG_WARN("PPLL fallback to SortedBlend: {}", reason);
            };
            if (!manager.isFragmentStoresAndAtomicsEnabled())
            {
                fallback("fragmentStoresAndAtomics unavailable");
                return;
            }
            if (usesMultisampleResolve() &&
                (!manager.isPostDepthCoverageEnabled() || !manager.isSampleRateShadingEnabled()))
            {
                fallback("MSAA requires post-depth coverage and sample-rate resolve");
                return;
            }
            if (limits.maxBoundDescriptorSets < 7 || limits.maxPerStageDescriptorStorageBuffers < 5 ||
                limits.maxDescriptorSetStorageBuffers < 5 || limits.maxPerStageDescriptorStorageImages < 2 ||
                limits.maxDescriptorSetStorageImages < 2 || limits.maxFragmentCombinedOutputResources < 7 ||
                limits.maxPushConstantsSize < 112 || limits.maxPerStageResources < ordinaryFragmentResources ||
                indexingLimits.maxPerStageUpdateAfterBindResources < allFragmentResources ||
                indexingLimits.maxPerStageDescriptorUpdateAfterBindStorageBuffers < 5 ||
                indexingLimits.maxPerStageDescriptorUpdateAfterBindStorageImages < 2 ||
                indexingLimits.maxDescriptorSetUpdateAfterBindStorageBuffers < 5 ||
                indexingLimits.maxDescriptorSetUpdateAfterBindStorageImages < 2)
            {
                fallback("PPLL exceeds fragment descriptor or push-constant limits");
                return;
            }
            if (!manager.supportsOptimalTilingFeatures(ForwardColorFormat,
                    vk::FormatFeatureFlagBits::eColorAttachmentBlend))
            {
                fallback("HDR format does not support premultiplied attachment blending");
                return;
            }
            const vk::ImageUsageFlags usage = vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eTransferDst;
            if (!manager.supportsOptimalTilingFeatures(vk::Format::eR32Uint,
                    vk::FormatFeatureFlagBits::eStorageImage | vk::FormatFeatureFlagBits::eStorageImageAtomic) ||
                !bool(manager.getSupportedImageSampleCounts(vk::Format::eR32Uint, usage) & vk::SampleCountFlagBits::e1))
            {
                fallback("R32_UINT head/status storage atomics unavailable");
                return;
            }
            ppllNodeCapacity = calculatePpllNodeCapacity();
            if (ppllNodeCapacity == 0)
            {
                fallback("empty PPLL node budget or unsupported buffer range");
            }
            return;
        }
        if (transparencySettings.mode != TransparencyMode::WeightedBlendedOit)
        {
            return;
        }
        const VulkanManager &manager = VulkanManager::getInstance();
        const auto fallback = [this](const char *reason)
        {
            activeTransparencySettings.mode = TransparencyMode::SortedBlend;
            transparencyFallbackReason = reason;
            LOG_WARN("WBOIT fallback to SortedBlend: {}", reason);
        };
        if (!manager.isIndependentBlendEnabled() || manager.getMaxColorAttachmentCount() < 2)
        {
            fallback("independentBlend or two color attachments unavailable");
            return;
        }
        if (usesMultisampleResolve() && !manager.isSampleRateShadingEnabled())
        {
            fallback("sampleRateShading unavailable for MSAA composite");
            return;
        }
        const vk::FormatFeatureFlags features = vk::FormatFeatureFlagBits::eColorAttachment |
            vk::FormatFeatureFlagBits::eColorAttachmentBlend |
            vk::FormatFeatureFlagBits::eSampledImage;
        const vk::ImageUsageFlags usage = vk::ImageUsageFlagBits::eColorAttachment |
            vk::ImageUsageFlagBits::eSampled;
        if (!manager.supportsOptimalTilingFeatures(ForwardColorFormat, features))
        {
            fallback("RGBA16F accumulation lacks attachment/blend/sampled support");
            return;
        }
        const vk::SampleCountFlags accumulationCounts =
            manager.getSupportedImageSampleCounts(ForwardColorFormat, usage);
        vk::SampleCountFlags sceneCounts = vk::SampleCountFlagBits::e1;
        if (usesMultisampleResolve())
        {
            sceneCounts = manager.getSupportedImageSampleCounts(ForwardColorFormat,
                vk::ImageUsageFlagBits::eColorAttachment) &
                manager.getSupportedImageSampleCounts(ForwardDepthFormat,
                    vk::ImageUsageFlagBits::eDepthStencilAttachment);
        }
        const std::array candidates = {vk::SampleCountFlagBits::e4,
            vk::SampleCountFlagBits::e2, vk::SampleCountFlagBits::e1};
        const uint32_t maximum = static_cast<uint32_t>(activeAntiAliasingSettings.msaaSamples);
        for (vk::SampleCountFlagBits samples : candidates)
        {
            if (static_cast<uint32_t>(samples) > maximum ||
                (usesMultisampleResolve() && samples == vk::SampleCountFlagBits::e1) ||
                !bool(sceneCounts & accumulationCounts & samples))
            {
                continue;
            }
            for (vk::Format format : {vk::Format::eR16Sfloat, vk::Format::eR8Unorm})
            {
                if (manager.supportsOptimalTilingFeatures(format, features) &&
                    bool(manager.getSupportedImageSampleCounts(format, usage) & samples))
                {
                    oitRevealageFormat = format;
                    activeAntiAliasingSettings.msaaSamples = samples;
                    if (static_cast<uint32_t>(samples) != maximum)
                    {
                        LOG_WARN("WBOIT lowers MSAA from {}x to {}x for shared image support.",
                            maximum, static_cast<uint32_t>(samples));
                    }
                    return;
                }
            }
        }
        fallback("no shared accumulation/revealage/scene sample count");
    }

    PipelineRenderingConfig ForwardRenderer::getWeightedPipelineRenderingConfig() const
    {
        if (!usesWboit())
        {
            return {};
        }
        return {
            .colorAttachmentFormats = {ForwardColorFormat, oitRevealageFormat},
            .depthAttachmentFormat = ForwardDepthFormat,
            .rasterizationSamples = activeAntiAliasingSettings.msaaSamples,
        };
    }

    PipelineRenderingConfig ForwardRenderer::getOitCompositePipelineRenderingConfig() const
    {
        if (!usesWboit())
        {
            return {};
        }
        PipelineRenderingConfig config = getTransparentPipelineRenderingConfig();
        config.depthAttachmentFormat = vk::Format::eUndefined;
        return config;
    }

    bool ForwardRenderer::usesWboit() const
    {
        return activeTransparencySettings.mode == TransparencyMode::WeightedBlendedOit;
    }

    PipelineRenderingConfig
    ForwardRenderer::getScenePipelineRenderingConfig() const
    {
        std::vector<vk::Format> colorFormats = {
            ForwardColorFormat,
        };
        if (usesTaa())
        {
            colorFormats.push_back(MotionFormat);
        }

        return {
            .colorAttachmentFormats = colorFormats,
            .depthAttachmentFormat = ForwardDepthFormat,
            .rasterizationSamples =
                activeAntiAliasingSettings.msaaSamples,
        };
    }

    PipelineRenderingConfig
    ForwardRenderer::getTransparentPipelineRenderingConfig() const
    {
        std::vector<vk::Format> colorFormats = {
            ForwardColorFormat,
        };
        if (usesTaa())
        {
            RM_ASSERT(
                reactiveMaskFormat != vk::Format::eUndefined,
                "TAA transparency requires a reactive mask format.");
            colorFormats.push_back(reactiveMaskFormat);
        }

        return {
            .colorAttachmentFormats = colorFormats,
            .depthAttachmentFormat = ForwardDepthFormat,
            .rasterizationSamples =
                activeAntiAliasingSettings.msaaSamples,
        };
    }

    PipelineRenderingConfig
    ForwardRenderer::getToneMappingPipelineRenderingConfig() const
    {
        return {
            .colorAttachmentFormats = {
                usesFxaa()
                    ? LinearLdrFormat
                    : VulkanManager::getInstance()
                          .getSwapchainImageFormat(),
            },
            .rasterizationSamples = vk::SampleCountFlagBits::e1,
        };
    }

    PipelineRenderingConfig
    ForwardRenderer::getFxaaPipelineRenderingConfig() const
    {
        return {
            .colorAttachmentFormats = {
                VulkanManager::getInstance().getSwapchainImageFormat(),
            },
            .rasterizationSamples = vk::SampleCountFlagBits::e1,
        };
    }

    PipelineRenderingConfig
    ForwardRenderer::getTaaPipelineRenderingConfig() const
    {
        return {
            .colorAttachmentFormats = {ForwardColorFormat},
            .rasterizationSamples = vk::SampleCountFlagBits::e1,
        };
    }

    bool ForwardRenderer::shouldEncodeFinalOutputSrgbInShader() const
    {
        VulkanManager &vulkanManager =
            VulkanManager::getInstance();
        const vk::ColorSpaceKHR colorSpace =
            vulkanManager.getSwapchainColorSpace();
        RM_ASSERT(
            colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear,
            "Tone Mapping currently supports only an sRGB nonlinear "
            "swapchain color space.");

        const vk::Format format =
            vulkanManager.getSwapchainImageFormat();
        return format != vk::Format::eB8G8R8A8Srgb &&
               format != vk::Format::eR8G8B8A8Srgb;
    }

    glm::mat4 ForwardRenderer::getJitteredProjection(
        vk::Extent2D extent) const
    {
        glm::mat4 projection = camera.getProjectionMatrix();
        if (!usesTaa() || extent.width == 0 || extent.height == 0)
        {
            return projection;
        }

        constexpr uint64_t sampleCount = 16;
        const uint64_t sampleIndex =
            temporalFrameIndex % sampleCount + 1;
        const glm::vec2 jitter{
            halton(sampleIndex, 2) - 0.5f,
            halton(sampleIndex, 3) - 0.5f,
        };
        projection[2][0] +=
            2.0f * jitter.x / static_cast<float>(extent.width);
        projection[2][1] +=
            2.0f * jitter.y / static_cast<float>(extent.height);
        return projection;
    }

    vk::Format ForwardRenderer::selectReactiveMaskFormat() const
    {
        const vk::FormatFeatureFlags requiredFeatures =
            vk::FormatFeatureFlagBits::eColorAttachment |
            vk::FormatFeatureFlagBits::eColorAttachmentBlend |
            vk::FormatFeatureFlagBits::eSampledImage;
        VulkanManager &vulkanManager =
            VulkanManager::getInstance();
        if (vulkanManager.supportsOptimalTilingFeatures(
                PreferredReactiveMaskFormat,
                requiredFeatures))
        {
            return PreferredReactiveMaskFormat;
        }
        if (vulkanManager.supportsOptimalTilingFeatures(
                FallbackReactiveMaskFormat,
                requiredFeatures))
        {
            LOG_WARN(
                "R8_UNORM reactive mask is unsupported; using R16_SFLOAT.");
            return FallbackReactiveMaskFormat;
        }

        LOG_WARN(
            "No color-blendable sampled format is available for the TAA "
            "reactive mask.");
        return vk::Format::eUndefined;
    }

    void ForwardRenderer::createSceneFrameTargets()
    {
        destroySceneFrameTargets();
        // Resize also changes the requested average-depth-complexity budget.
        resolveRenderSettings();

        VulkanManager &vulkanManager =
            VulkanManager::getInstance();
        const vk::Extent2D extent =
            vulkanManager.getSwapchainExtent();
        if (extent.width == 0 ||
            extent.height == 0 ||
            vulkanManager.getSwapchainImages().empty())
        {
            LOG_ERROR(
                "Cannot create scene frame targets for an empty "
                "swapchain.");
            return;
        }

        // update camera aspect ratio here
        camera.aspectRatio =
            static_cast<float>(extent.width) /
            static_cast<float>(extent.height);

        const auto createTarget = [this, extent](
                                      GPUImage &target,
                                      vk::Format format,
                                      vk::SampleCountFlagBits samples,
                                      vk::ImageUsageFlags usage,
                                      vk::ImageAspectFlags viewAspect,
                                      const std::string &debugName)
        {
            const GPUImageDesc imageDesc{
                .width = extent.width,
                .height = extent.height,
                .depth = 1,
                .mipLevels = 1,
                .arrayLayers = 1,
                .format = format,
                .imageType = vk::ImageType::e2D,
                .viewType = vk::ImageViewType::e2D,
                .samples = samples,
                .viewAspect = viewAspect,
                .usage = usage,
            };
            ImageUtil::createImage(
                allocator,
                imageDesc,
                target,
                debugName);
        };

        vk::ImageUsageFlags depthUsage =
            vk::ImageUsageFlagBits::eDepthStencilAttachment;
        if (usesTaa())
        {
            // TAA samples current and previous Forward depth.
            depthUsage |= vk::ImageUsageFlagBits::eSampled;
        }

        for (uint32_t frameIndex = 0;
             frameIndex < sceneFrameTargets.size();
             ++frameIndex)
        {
            SceneFrameTargets &targets =
                sceneFrameTargets[frameIndex];
            const std::string frameSuffix =
                "[Frame" + std::to_string(frameIndex) + "]";

            createTarget(
                targets.nativeHdr,
                ForwardColorFormat,
                vk::SampleCountFlagBits::e1,
                vk::ImageUsageFlagBits::eColorAttachment |
                    vk::ImageUsageFlagBits::eSampled,
                vk::ImageAspectFlagBits::eColor,
                "Forward.SceneHDR" + frameSuffix);

            if (usesTaa())
            {
                createTarget(
                    targets.motion,
                    MotionFormat,
                    vk::SampleCountFlagBits::e1,
                    vk::ImageUsageFlagBits::eColorAttachment |
                        vk::ImageUsageFlagBits::eSampled,
                    vk::ImageAspectFlagBits::eColor,
                    "Forward.Motion" + frameSuffix);
                createTarget(
                    targets.reactiveMask,
                    reactiveMaskFormat,
                    vk::SampleCountFlagBits::e1,
                    vk::ImageUsageFlagBits::eColorAttachment |
                        vk::ImageUsageFlagBits::eSampled,
                    vk::ImageAspectFlagBits::eColor,
                    "Forward.ReactiveMask" + frameSuffix);
            }

            if (usesFxaa())
            {
                createTarget(
                    targets.linearLdr,
                    LinearLdrFormat,
                    vk::SampleCountFlagBits::e1,
                    vk::ImageUsageFlagBits::eColorAttachment |
                        vk::ImageUsageFlagBits::eSampled,
                    vk::ImageAspectFlagBits::eColor,
                    "PostProcess.LinearLDR" + frameSuffix);
            }

            if (usesPpll() && !createPpllFrameResources(frameIndex))
            {
                for (SceneFrameTargets &partial : sceneFrameTargets)
                {
                    destroyPpllFrameResources(partial);
                }
                activeTransparencySettings.mode = TransparencyMode::SortedBlend;
                transparencyFallbackReason = "PPLL GPU allocation failed";
                ppllNodeCapacity = 0;
                LOG_WARN("PPLL fallback to SortedBlend: {}", transparencyFallbackReason);
            }
            if (usesWboit())
            {
                createTarget(targets.oitAccumulation, ForwardColorFormat,
                    activeAntiAliasingSettings.msaaSamples,
                    vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
                    vk::ImageAspectFlagBits::eColor, "Transparency.Accumulation" + frameSuffix);
                createTarget(targets.oitRevealage, oitRevealageFormat,
                    activeAntiAliasingSettings.msaaSamples,
                    vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
                    vk::ImageAspectFlagBits::eColor, "Transparency.Revealage" + frameSuffix);
            }

            if (usesMultisampleResolve())
            {
                createTarget(
                    targets.multisampleHdr,
                    ForwardColorFormat,
                    activeAntiAliasingSettings.msaaSamples,
                    vk::ImageUsageFlagBits::eColorAttachment,
                    vk::ImageAspectFlagBits::eColor,
                    "Forward.MSAAColor" + frameSuffix);
            }

            createTarget(
                targets.depth,
                ForwardDepthFormat,
                activeAntiAliasingSettings.msaaSamples,
                depthUsage,
                vk::ImageAspectFlagBits::eDepth,
                "Forward.Depth" + frameSuffix);
            if (usesAmbientOcclusion())
            {
                createTarget(
                    targets.aoDepth,
                    ForwardDepthFormat,
                    vk::SampleCountFlagBits::e1,
                    vk::ImageUsageFlagBits::eDepthStencilAttachment |
                        vk::ImageUsageFlagBits::eSampled,
                    vk::ImageAspectFlagBits::eDepth,
                    "AO.Depth" + frameSuffix);
                createTarget(
                    targets.aoNormal,
                    aoNormalFormat,
                    vk::SampleCountFlagBits::e1,
                    vk::ImageUsageFlagBits::eColorAttachment |
                        vk::ImageUsageFlagBits::eSampled,
                    vk::ImageAspectFlagBits::eColor,
                    "AO.Normal" + frameSuffix);

                uint32_t mipCount = 1;
                if (activeAmbientOcclusionSettings.mode == AmbientOcclusionMode::Gtao)
                {
                    uint32_t mipExtent = std::max(extent.width, extent.height);
                    while (mipCount < AmbientOcclusionPass::MaxDepthMipCount && mipExtent > 1)
                    {
                        mipExtent = std::max(1u, mipExtent / 2);
                        ++mipCount;
                    }
                }
                const GPUImageDesc linearDepthDesc{
                    .width = extent.width,
                    .height = extent.height,
                    .depth = 1,
                    .mipLevels = mipCount,
                    .arrayLayers = 1,
                    .format = AoLinearDepthFormat,
                    .imageType = vk::ImageType::e2D,
                    .viewType = vk::ImageViewType::e2D,
                    .samples = vk::SampleCountFlagBits::e1,
                    .viewAspect = vk::ImageAspectFlagBits::eColor,
                    .usage = vk::ImageUsageFlagBits::eSampled |
                        vk::ImageUsageFlagBits::eStorage,
                };
                ImageUtil::createImage(
                    allocator,
                    linearDepthDesc,
                    targets.linearDepth,
                    "AO.LinearDepth" + frameSuffix);
                targets.linearDepthMipCount = mipCount;
                for (uint32_t mip = 0; mip < mipCount; ++mip)
                {
                    vk::ImageViewCreateInfo viewInfo{};
                    viewInfo.setImage(targets.linearDepth.image)
                        .setViewType(vk::ImageViewType::e2D)
                        .setFormat(AoLinearDepthFormat)
                        .setSubresourceRange({vk::ImageAspectFlagBits::eColor, mip, 1, 0, 1});
                    auto [viewResult, mipView] = device.createImageView(viewInfo);
                    VK_CHECK(viewResult);
                    targets.linearDepthMipViews[mip] = mipView;
                }
                createTarget(
                    targets.rawAo,
                    AoVisibilityFormat,
                    vk::SampleCountFlagBits::e1,
                    vk::ImageUsageFlagBits::eSampled |
                        vk::ImageUsageFlagBits::eStorage,
                    vk::ImageAspectFlagBits::eColor,
                    "AO.Raw" + frameSuffix);
                createTarget(
                    targets.filteredAo,
                    AoVisibilityFormat,
                    vk::SampleCountFlagBits::e1,
                    vk::ImageUsageFlagBits::eSampled |
                        vk::ImageUsageFlagBits::eStorage,
                    vk::ImageAspectFlagBits::eColor,
                    "AO.Filtered" + frameSuffix);
            }
            targets.nativeHdrLayout = vk::ImageLayout::eUndefined;
            targets.multisampleHdrLayout = vk::ImageLayout::eUndefined;
            targets.oitAccumulationLayout = vk::ImageLayout::eUndefined;
            targets.oitRevealageLayout = vk::ImageLayout::eUndefined;
            targets.depthLayout = vk::ImageLayout::eUndefined;
            targets.motionLayout = vk::ImageLayout::eUndefined;
            targets.reactiveMaskLayout = vk::ImageLayout::eUndefined;
            targets.linearLdrLayout = vk::ImageLayout::eUndefined;
            targets.aoDepthLayout = vk::ImageLayout::eUndefined;
            targets.aoNormalLayout = vk::ImageLayout::eUndefined;
            targets.linearDepthLayout = vk::ImageLayout::eUndefined;
            targets.rawAoLayout = vk::ImageLayout::eUndefined;
            targets.filteredAoLayout = vk::ImageLayout::eUndefined;
        }

        for (uint32_t historyIndex = 0;
             usesTaa() && historyIndex < temporalHistoryTargets.size();
             ++historyIndex)
        {
            TemporalHistoryTarget &historyTarget =
                temporalHistoryTargets[historyIndex];
            createTarget(
                historyTarget.image,
                ForwardColorFormat,
                vk::SampleCountFlagBits::e1,
                vk::ImageUsageFlagBits::eColorAttachment |
                    vk::ImageUsageFlagBits::eSampled,
                vk::ImageAspectFlagBits::eColor,
                "PostProcess.TAA.History[" +
                    std::to_string(historyIndex) + "]");
            historyTarget.layout = vk::ImageLayout::eUndefined;
        }

        // On later rebuilds the pass sets persist, but their image/buffer references must change.
        refreshPpllFrameResourceDescriptors();
        ppllStatistics = {};
        temporalFrameIndex = 0;
        previousTemporalDepthFrameIndex = 0;
        temporalHistoryValid = false;
        previousViewProjection = camera.getViewProjectionMatrix();
        previousSkyboxViewProjection =
            camera.getProjectionMatrix() *
            glm::mat4(glm::mat3(camera.getViewMatrix()));   // only rotation for skybox
    }

    void ForwardRenderer::destroySceneFrameTargets()
    {
        if (passesInitialized)
        {
            toneMappingPass.invalidateInputDescriptorCache();
            fxaaPass.invalidateInputDescriptorCache();
            taaPass.invalidateInputDescriptorCache();
            oitCompositePass.invalidateInputDescriptorCache();
            lightingPass.invalidateAmbientOcclusionDescriptorCache();
        }

        for (TemporalHistoryTarget &historyTarget :
             temporalHistoryTargets)
        {
            ImageUtil::destroyImage(
                device,
                allocator,
                historyTarget.image);
            historyTarget.layout = vk::ImageLayout::eUndefined;
        }

        for (SceneFrameTargets &targets : sceneFrameTargets)
        {
            for (vk::ImageView &mipView : targets.linearDepthMipViews)
            {
                if (device && mipView)
                {
                    device.destroyImageView(mipView);
                }
                mipView = nullptr;
            }
            targets.linearDepthMipCount = 0;
            destroyPpllFrameResources(targets);
            ImageUtil::destroyImage(device, allocator, targets.oitAccumulation);
            ImageUtil::destroyImage(device, allocator, targets.oitRevealage);
            ImageUtil::destroyImage(device, allocator, targets.filteredAo);
            ImageUtil::destroyImage(device, allocator, targets.rawAo);
            ImageUtil::destroyImage(device, allocator, targets.linearDepth);
            ImageUtil::destroyImage(device, allocator, targets.aoNormal);
            ImageUtil::destroyImage(device, allocator, targets.aoDepth);
            ImageUtil::destroyImage(
                device,
                allocator,
                targets.linearLdr);
            ImageUtil::destroyImage(
                device,
                allocator,
                targets.multisampleHdr);
            ImageUtil::destroyImage(
                device,
                allocator,
                targets.depth);
            ImageUtil::destroyImage(
                device,
                allocator,
                targets.reactiveMask);
            ImageUtil::destroyImage(
                device,
                allocator,
                targets.motion);
            ImageUtil::destroyImage(
                device,
                allocator,
                targets.nativeHdr);
            targets.nativeHdrLayout = vk::ImageLayout::eUndefined;
            targets.multisampleHdrLayout = vk::ImageLayout::eUndefined;
            targets.oitAccumulationLayout = vk::ImageLayout::eUndefined;
            targets.oitRevealageLayout = vk::ImageLayout::eUndefined;
            targets.depthLayout = vk::ImageLayout::eUndefined;
            targets.motionLayout = vk::ImageLayout::eUndefined;
            targets.reactiveMaskLayout = vk::ImageLayout::eUndefined;
            targets.linearLdrLayout = vk::ImageLayout::eUndefined;
            targets.aoDepthLayout = vk::ImageLayout::eUndefined;
            targets.aoNormalLayout = vk::ImageLayout::eUndefined;
            targets.linearDepthLayout = vk::ImageLayout::eUndefined;
            targets.rawAoLayout = vk::ImageLayout::eUndefined;
            targets.filteredAoLayout = vk::ImageLayout::eUndefined;
        }
        temporalFrameIndex = 0;
        previousTemporalDepthFrameIndex = 0;
        temporalHistoryValid = false;
    }

    void ForwardRenderer::rebuildDependentPipelines()
    {
        if (!passesInitialized)
        {
            return;
        }

        const PipelineRenderingConfig sceneRenderingConfig =
            getScenePipelineRenderingConfig();
        lightingPass.rebuildPipelines(
            sceneRenderingConfig,
            getTransparentPipelineRenderingConfig(),
            getWeightedPipelineRenderingConfig(),
            getPpllGatherPipelineRenderingConfig());
        oitCompositePass.rebuildPipeline(getOitCompositePipelineRenderingConfig());
        ppllResolvePass.rebuildPipeline(getPpllResolvePipelineRenderingConfig(),
            activeTransparencySettings.ppll.maxSortedFragments);
        skyboxPass.rebuildPipeline(sceneRenderingConfig);
        toneMappingPass.rebuildPipeline(
            getToneMappingPipelineRenderingConfig(),
            !usesFxaa() &&
                shouldEncodeFinalOutputSrgbInShader());
        fxaaPass.rebuildPipeline(
            getFxaaPipelineRenderingConfig(),
            shouldEncodeFinalOutputSrgbInShader());
    }

    bool ForwardRenderer::usesMultisampleResolve() const
    {
        return activeAntiAliasingSettings.mode ==
               AntiAliasingMode::Msaa;
    }

    bool ForwardRenderer::usesFxaa() const
    {
        return activeAntiAliasingSettings.mode ==
               AntiAliasingMode::Fxaa;
    }

    bool ForwardRenderer::usesTaa() const
    {
        return activeAntiAliasingSettings.mode ==
               AntiAliasingMode::Taa;
    }

    bool ForwardRenderer::usesAmbientOcclusion() const
    {
        return activeAmbientOcclusionSettings.mode !=
               AmbientOcclusionMode::None;
    }

    vk::PipelineStageFlags
    ForwardRenderer::getImageAvailableWaitStage() const
    {
        return vk::PipelineStageFlagBits::eColorAttachmentOutput;
    }
} // namespace rmRenderer
