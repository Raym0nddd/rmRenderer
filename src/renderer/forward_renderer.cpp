#include "renderer/forward_renderer.hpp"

#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"
#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <GLFW/glfw3.h>

#include <array>
#include <string>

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
            createForwardDepthTargets();
            rebuildFormatDependentPipelines();
        };
        auto destroySwapchainResources = [this]()
        {
            destroyForwardDepthTargets();
        };

        createDepthResourceCallbackId =
            VulkanManager::getInstance().registerCreateSwapchainCallback(
                createSwapchainResources);
        destroyDepthResourceCallbackId =
            VulkanManager::getInstance().registerDestroySwapchainCallback(
                destroySwapchainResources);
        createForwardDepthTargets();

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
            .colorFormat =
                VulkanManager::getInstance().getSwapchainImageFormat(),
            .depthFormat = ForwardDepthFormat,
            .renderSceneInput = renderSceneInput,
            .iblResource = iblResource,
            .lightDescriptorSetLayout =
                lightResources.getDescriptorSetLayout(),
            .shadowDescriptorSetLayout =
                shadowResources.getDescriptorSetLayout(),
        });
        skyboxPass.setup({
            .device = device,
            .colorFormat =
                VulkanManager::getInstance().getSwapchainImageFormat(),
            .depthFormat = ForwardDepthFormat,
            .iblResource = iblResource,
        });
        passesInitialized = true;
    }

    void ForwardRenderer::recordCmd(
        vk::CommandBuffer commandBuffer,
        uint32_t imageIndex)
    {
        if (imageIndex >= swapchainImages.size() ||
            imageIndex >= swapchainImageViews.size() ||
            imageIndex >= depthTargets.size())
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
        const ForwardDepthTarget &depthTarget = depthTargets[imageIndex];

        std::array<vk::ImageMemoryBarrier2, 2> preRenderBarriers{};
        preRenderBarriers[0]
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
        preRenderBarriers[1]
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
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eDepth,
                0,
                1,
                0,
                1,
            });

        vk::DependencyInfo preRenderDependency{};
        preRenderDependency.setImageMemoryBarriers(preRenderBarriers);
        commandBuffer.pipelineBarrier2(preRenderDependency);

        vk::RenderingAttachmentInfo colorAttachment{};
        colorAttachment
            .setImageView(swapchainImageViews[imageIndex])
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eStore)
            .setClearValue(
                vk::ClearValue().setColor(
                    std::array<float, 4>{
                        0.7765f,
                        0.9608f,
                        0.9059f,
                        1.0f,
                    }));

        vk::RenderingAttachmentInfo depthAttachment{};
        depthAttachment
            .setImageView(depthTarget.view)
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

        if (createDepthResourceCallbackId != IdAllocator::InvalidId)
        {
            VulkanManager::getInstance()
                .unregisterCreateSwapchainCallback(
                    createDepthResourceCallbackId);
            createDepthResourceCallbackId = IdAllocator::InvalidId;
        }
        if (destroyDepthResourceCallbackId != IdAllocator::InvalidId)
        {
            VulkanManager::getInstance()
                .unregisterDestroySwapchainCallback(
                    destroyDepthResourceCallbackId);
            destroyDepthResourceCallbackId = IdAllocator::InvalidId;
        }

        passesInitialized = false;
        skyboxPass.cleanup();
        lightingPass.cleanup();
        shadowPass.cleanup();
        destroyForwardDepthTargets();
        ibl.cleanup();
        iblResource = {};

        Renderer::cleanup();
    }

    void ForwardRenderer::createForwardDepthTargets()
    {
        destroyForwardDepthTargets();

        VulkanManager &vulkanManager =
            VulkanManager::getInstance();
        const vk::Extent2D extent =
            vulkanManager.getSwapchainExtent();
        const size_t imageCount =
            vulkanManager.getSwapchainImages().size();
        if (extent.width == 0 ||
            extent.height == 0 ||
            imageCount == 0)
        {
            LOG_ERROR(
                "Cannot create forward depth targets for an empty swapchain.");
            return;
        }

        // Update camera aspect ratio based on swapchain extent
        camera.aspectRatio =
            static_cast<float>(extent.width) /
            static_cast<float>(extent.height);

        depthTargets.resize(imageCount);
        for (size_t imageIndex = 0;
             imageIndex < depthTargets.size();
             ++imageIndex)
        {
            ForwardDepthTarget &target = depthTargets[imageIndex];

            vk::ImageCreateInfo imageInfo{};
            imageInfo
                .setImageType(vk::ImageType::e2D)
                .setFormat(ForwardDepthFormat)
                .setExtent({extent.width, extent.height, 1})
                .setMipLevels(1)
                .setArrayLayers(1)
                .setSamples(vk::SampleCountFlagBits::e1)
                .setTiling(vk::ImageTiling::eOptimal)
                .setUsage(
                    vk::ImageUsageFlagBits::eDepthStencilAttachment)
                .setSharingMode(vk::SharingMode::eExclusive)
                .setInitialLayout(vk::ImageLayout::eUndefined);

            VmaAllocationCreateInfo allocationInfo{};
            allocationInfo.flags =
                VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
            allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;

            const VkResult createResult = vmaCreateImage(
                allocator,
                reinterpret_cast<const VkImageCreateInfo *>(&imageInfo),
                &allocationInfo,
                reinterpret_cast<VkImage *>(&target.image),
                &target.allocation,
                nullptr);
            VK_CHECK(createResult);

            vk::ImageViewCreateInfo viewInfo{};
            viewInfo
                .setImage(target.image)
                .setViewType(vk::ImageViewType::e2D)
                .setFormat(ForwardDepthFormat)
                .setSubresourceRange(vk::ImageSubresourceRange{
                    vk::ImageAspectFlagBits::eDepth,
                    0,
                    1,
                    0,
                    1,
                });
            auto [viewResult, view] =
                device.createImageView(viewInfo);
            VK_CHECK(viewResult);
            target.view = view;

            const DebugUtils &debugUtils =
                vulkanManager.getDebugUtils();
            debugUtils.setObjectName(
                target.image,
                "Forward.Depth.Image[" +
                    std::to_string(imageIndex) + "]");
            debugUtils.setObjectName(
                target.view,
                "Forward.Depth.View[" +
                    std::to_string(imageIndex) + "]");
        }
    }

    void ForwardRenderer::destroyForwardDepthTargets()
    {
        for (ForwardDepthTarget &target : depthTargets)
        {
            if (device && target.view)
            {
                device.destroyImageView(target.view);
            }
            if (allocator && target.image)
            {
                vmaDestroyImage(
                    allocator,
                    target.image,
                    target.allocation);
            }
            target = {};
        }
        depthTargets.clear();
    }

    void ForwardRenderer::rebuildFormatDependentPipelines()
    {
        if (!passesInitialized)
        {
            return;
        }

        const vk::Format colorFormat =
            VulkanManager::getInstance().getSwapchainImageFormat();
        lightingPass.rebuildPipeline(
            colorFormat,
            ForwardDepthFormat);
        skyboxPass.rebuildPipeline(
            colorFormat,
            ForwardDepthFormat);
    }

    vk::PipelineStageFlags
    ForwardRenderer::getImageAvailableWaitStage() const
    {
        return vk::PipelineStageFlagBits::eColorAttachmentOutput;
    }
} // namespace rmRenderer
