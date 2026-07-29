#include "renderer/forward_renderer.hpp"

#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"
#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "util/image_util.hpp"
#include "vulkan_manager.hpp"

#include <GLFW/glfw3.h>

#include <array>
#include <string>
#include <vector>

namespace rmRenderer
{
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
        activeAntiAliasingSettings = resolveAntiAliasingSettings(
            requestedAntiAliasingSettings);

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

        ibl.init("assets/studio_small_09_4k.exr");
        RM_ASSERT(
            ibl.getIBLResource(iblResource),
            "Failed to get processed IBL resources.");

        auto createSwapchainResources = [this]()
        {
            createSceneFrameTargets();
            if (passesInitialized)
            {
                const std::vector<vk::ImageView> hdrInputViews =
                    getSceneInputViews();
                toneMappingPass.rebuildInputDescriptors(hdrInputViews);
            }
            rebuildDependentPipelines();
        };
        auto destroySwapchainResources = [this]()
        {
            if (passesInitialized)
            {
                toneMappingPass.releaseInputDescriptors();
            }
            destroySceneFrameTargets();
        };

        createForwardResourceCallbackId =
            VulkanManager::getInstance().registerCreateSwapchainCallback(
                createSwapchainResources);
        destroyForwardResourceCallbackId =
            VulkanManager::getInstance().registerDestroySwapchainCallback(
                destroySwapchainResources);
        createSceneFrameTargets();

        // Setup rendering passes
        shadowPass.setup({
            .device = device,
            .renderSceneInput = renderSceneInput,
            .shadowResources = &shadowResources,
        });
        lightingPass.setup({
            .device = device,
            .allocator = allocator,
            .frameCount = MaxFramesInFlight,
            .renderingConfig = getScenePipelineRenderingConfig(),
            .renderSceneInput = renderSceneInput,
            .iblResource = iblResource,
            .lightDescriptorSetLayout =
                lightResources.getDescriptorSetLayout(),
            .shadowDescriptorSetLayout =
                shadowResources.getDescriptorSetLayout(),
        });
        skyboxPass.setup({
            .device = device,
            .renderingConfig = getScenePipelineRenderingConfig(),
            .iblResource = iblResource,
        });
        const std::vector<vk::ImageView> hdrInputViews =
            getSceneInputViews();
        toneMappingPass.setup({
            .device = device,
            .renderingConfig = getToneMappingPipelineRenderingConfig(),
            .encodeOutputSrgbInShader =
                shouldEncodeToneMappingOutputSrgbInShader(),
            .hdrInputViews = hdrInputViews,
        });
        passesInitialized = true;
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
        });
        debugUtils.endCommandLabel(commandBuffer);

        lightingPass.updateFrameData(currentFrame, camera);

        const vk::Extent2D extent =
            VulkanManager::getInstance().getSwapchainExtent();
        SceneFrameTargets &frameTargets =
            sceneFrameTargets[currentFrame];
        GPUImage &nativeHdrTarget = frameTargets.nativeHdr;
        GPUImage &depthTarget = frameTargets.depth;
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

        std::vector<vk::ImageMemoryBarrier2> preRenderBarriers;
        preRenderBarriers.reserve(multisampleResolve ? 3 : 2);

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

        vk::ImageMemoryBarrier2 depthBarrier{};
        depthBarrier
            .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(vk::AccessFlagBits2::eNone)
            .setDstStageMask(
                vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                vk::PipelineStageFlagBits2::eLateFragmentTests)
            .setDstAccessMask(
                vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
            .setOldLayout(vk::ImageLayout::eUndefined)
            .setNewLayout(
                vk::ImageLayout::eDepthStencilAttachmentOptimal)
            .setImage(depthTarget.image)
            .setSubresourceRange(depthSubresource);
        preRenderBarriers.push_back(depthBarrier);

        vk::DependencyInfo preRenderDependency{};
        preRenderDependency.setImageMemoryBarriers(preRenderBarriers);
        commandBuffer.pipelineBarrier2(preRenderDependency);
        frameTargets.nativeHdrLayout =
            vk::ImageLayout::eColorAttachmentOptimal;

        vk::RenderingAttachmentInfo colorAttachment{};
        colorAttachment
            .setImageView(sceneColorTarget.imageView)
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(
                multisampleResolve
                    ? vk::AttachmentStoreOp::eDontCare
                    : vk::AttachmentStoreOp::eStore)
            .setClearValue(
                vk::ClearValue().setColor(
                    std::array<float, 4>{
                        0.7765f,
                        0.9608f,
                        0.9059f,
                        1.0f,
                    }));

        if (multisampleResolve)
        {
            colorAttachment
                .setResolveMode(vk::ResolveModeFlagBits::eAverage)
                .setResolveImageView(nativeHdrTarget.imageView)
                .setResolveImageLayout(
                    vk::ImageLayout::eColorAttachmentOptimal);
        }
        vk::RenderingAttachmentInfo depthAttachment{};
        depthAttachment
            .setImageView(depthTarget.imageView)
            .setImageLayout(
                vk::ImageLayout::eDepthStencilAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eDontCare)
            .setClearValue(
                vk::ClearValue().setDepthStencil({1.0f, 0}));

        vk::RenderingInfo renderingInfo{};
        renderingInfo
            .setRenderArea(vk::Rect2D{{0, 0}, extent})
            .setLayerCount(1)
            .setColorAttachments(colorAttachment)
            .setPDepthAttachment(&depthAttachment);

        debugUtils.beginCommandLabel(
            commandBuffer,
            "Forward.Main",
            DebugLabelColor::Forward);
        commandBuffer.beginRendering(renderingInfo);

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

        lightingPass.record({
            .commandBuffer = commandBuffer,
            .frameIndex = currentFrame,
            .lightDescriptorSet =
                lightResources.getDescriptorSet(),
            .shadowDescriptorSet =
                shadowResources.getDescriptorSet(currentFrame),
        });
        skyboxPass.record(commandBuffer, camera);

        commandBuffer.endRendering();
        debugUtils.endCommandLabel(commandBuffer);

        // Transition color target to shader read-only for post-processing
        std::array<vk::ImageMemoryBarrier2, 2>
            preToneMappingBarriers{};
        preToneMappingBarriers[0]
            .setSrcStageMask(
                vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setSrcAccessMask(
                vk::AccessFlagBits2::eColorAttachmentWrite)
            .setDstStageMask(
                vk::PipelineStageFlagBits2::eFragmentShader)
            .setDstAccessMask(
                vk::AccessFlagBits2::eShaderSampledRead)
            .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setNewLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
            .setImage(nativeHdrTarget.image)
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eColor,
                0,
                1,
                0,
                1,
            });
        preToneMappingBarriers[1]
            .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(vk::AccessFlagBits2::eNone)
            .setDstStageMask(
                vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setDstAccessMask(
                vk::AccessFlagBits2::eColorAttachmentWrite)
            .setOldLayout(vk::ImageLayout::eUndefined)
            .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setImage(swapchainImages[imageIndex])
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eColor,
                0,
                1,
                0,
                1,
            });

        vk::DependencyInfo preToneMappingDependency{};
        preToneMappingDependency.setImageMemoryBarriers(
            preToneMappingBarriers);
        commandBuffer.pipelineBarrier2(preToneMappingDependency);
        frameTargets.nativeHdrLayout =
            vk::ImageLayout::eShaderReadOnlyOptimal;

        vk::RenderingAttachmentInfo toneMappingAttachment{};
        toneMappingAttachment
            .setImageView(swapchainImageViews[imageIndex])
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eDontCare)
            .setStoreOp(vk::AttachmentStoreOp::eStore);

        vk::RenderingInfo toneMappingRenderingInfo{};
        toneMappingRenderingInfo
            .setRenderArea(vk::Rect2D{{0, 0}, extent})
            .setLayerCount(1)
            .setColorAttachments(toneMappingAttachment);

        debugUtils.beginCommandLabel(
            commandBuffer,
            "PostProcess.Main",
            DebugLabelColor::PostProcess);
        commandBuffer.beginRendering(toneMappingRenderingInfo);
        toneMappingPass.record({
            .commandBuffer = commandBuffer,
            .inputIndex = currentFrame,
            .extent = extent,
            .exposureEV = 0.0f,
        });
        commandBuffer.endRendering();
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

    void ForwardRenderer::drawFrame()
    {
        static float lastFrameTime = 0.0f;
        const float currentFrameTime =
            static_cast<float>(glfwGetTime());
        const float deltaTime = currentFrameTime - lastFrameTime;
        lastFrameTime = currentFrameTime;

        Renderer::drawFrame();
        camera.update(deltaTime);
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
        toneMappingPass.cleanup();
        skyboxPass.cleanup();
        lightingPass.cleanup();
        shadowPass.cleanup();
        destroySceneFrameTargets();
        ibl.cleanup();
        iblResource = {};

        Renderer::cleanup();
    }

    void ForwardRenderer::setAntiAliasingSettings(
        const AntiAliasingSettings &settings)
    {
        applyAntiAliasingSettings(settings);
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
            LOG_WARN("FXAA is not implemented yet. Falling back to None.");
            break;
        case AntiAliasingMode::Taa:
            LOG_WARN("TAA is not implemented yet. Falling back to None.");
            break;
        }

        return activeSettings;
    }

    void ForwardRenderer::applyAntiAliasingSettings(
        const AntiAliasingSettings &settings)
    {
        requestedAntiAliasingSettings = settings;
        if (!device)
        {
            return;
        }

        const AntiAliasingSettings newActiveSettings =
            resolveAntiAliasingSettings(settings);
        if (activeAntiAliasingSettings == newActiveSettings)
        {
            return;
        }

        VulkanManager::getInstance().waitIdle();
        if (passesInitialized)
        {
            toneMappingPass.releaseInputDescriptors();
        }

        destroySceneFrameTargets();
        activeAntiAliasingSettings = newActiveSettings;
        createSceneFrameTargets();

        if (passesInitialized)
        {
            rebuildDependentPipelines();
            toneMappingPass.rebuildInputDescriptors(
                getSceneInputViews());
        }
    }

    PipelineRenderingConfig
    ForwardRenderer::getScenePipelineRenderingConfig() const
    {
        return {
            .colorAttachmentFormats = {ForwardColorFormat},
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
                VulkanManager::getInstance().getSwapchainImageFormat(),
            },
            .rasterizationSamples = vk::SampleCountFlagBits::e1,
        };
    }

    bool ForwardRenderer::shouldEncodeToneMappingOutputSrgbInShader() const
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

    void ForwardRenderer::createSceneFrameTargets()
    {
        destroySceneFrameTargets();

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
                vk::ImageUsageFlagBits::eDepthStencilAttachment,
                vk::ImageAspectFlagBits::eDepth,
                "Forward.Depth" + frameSuffix);
            targets.nativeHdrLayout = vk::ImageLayout::eUndefined;
        }
    }

    void ForwardRenderer::destroySceneFrameTargets()
    {
        for (SceneFrameTargets &targets : sceneFrameTargets)
        {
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
                targets.nativeHdr);
            targets.nativeHdrLayout = vk::ImageLayout::eUndefined;
        }
    }
    std::vector<vk::ImageView>
    ForwardRenderer::getSceneInputViews() const
    {
        std::vector<vk::ImageView> views;
        views.reserve(sceneFrameTargets.size());
        for (const SceneFrameTargets &targets : sceneFrameTargets)
        {
            views.push_back(targets.nativeHdr.imageView);
        }
        return views;
    }

    void ForwardRenderer::rebuildDependentPipelines()
    {
        if (!passesInitialized)
        {
            return;
        }

        const PipelineRenderingConfig sceneRenderingConfig =
            getScenePipelineRenderingConfig();
        lightingPass.rebuildPipeline(sceneRenderingConfig);
        skyboxPass.rebuildPipeline(sceneRenderingConfig);
        toneMappingPass.rebuildOutput(
            getToneMappingPipelineRenderingConfig(),
            shouldEncodeToneMappingOutputSrgbInShader());
    }

    bool ForwardRenderer::usesMultisampleResolve() const
    {
        return activeAntiAliasingSettings.mode ==
               AntiAliasingMode::Msaa;
    }

    vk::PipelineStageFlags
    ForwardRenderer::getImageAvailableWaitStage() const
    {
        return vk::PipelineStageFlagBits::eColorAttachmentOutput;
    }
} // namespace rmRenderer
