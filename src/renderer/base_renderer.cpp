#include "renderer/base_renderer.hpp"
#include "macro.hpp"

namespace rmRenderer
{
    void Renderer::createCommandBuffers()
    {
        auto commandPool = VulkanManager::getInstance().getCommandPool();

        vk::CommandBufferAllocateInfo allocateInfo{};
        allocateInfo.setCommandPool(commandPool)
            .setLevel(vk::CommandBufferLevel::ePrimary)
            .setCommandBufferCount(MaxFramesInFlight);

        auto [res, commandBuffers] = device.allocateCommandBuffers(allocateInfo);
        VK_CHECK(res);
        this->commandBuffers = commandBuffers;

        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        for (size_t frameIndex = 0; frameIndex < commandBuffers.size(); ++frameIndex)
        {
            debugUtils.setObjectName(
                commandBuffers[frameIndex],
                "Frame.CommandBuffer[" + std::to_string(frameIndex) + "]");
        }
    }

    void Renderer::initSwapchainRelatedResources()
    {
        auto getSwapchainResources = [this]()
        {
            swapchain = VulkanManager::getInstance().getSwapchain();
            swapchainImages = VulkanManager::getInstance().getSwapchainImages();
            swapchainImageViews = VulkanManager::getInstance().getSwapchainImageViews();
        };

        refreshSwapchainResourcesCallbackId =
            VulkanManager::getInstance().registerCreateSwapchainCallback(
                getSwapchainResources);
        getSwapchainResources();
    }

    void Renderer::setup()
    {
        // get device and allocator from VulkanManager
        window = VulkanManager::getInstance().getWindow();
        device = VulkanManager::getInstance().getDevice();
        allocator = VulkanManager::getInstance().getAllocator();

        // create command buffers and sync objects
        createCommandBuffers();

        // get swapchain images and image views
        initSwapchainRelatedResources();

        // create base sync objects here
        imageAvailableSemaphores.resize(MaxFramesInFlight);
        inFlightFences.resize(MaxFramesInFlight);

        vk::SemaphoreCreateInfo semaphoreInfo{};
        vk::FenceCreateInfo fenceInfo{};
        fenceInfo.setFlags(vk::FenceCreateFlagBits::eSignaled);

        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            auto [res1, imageAvailableSemaphore] = device.createSemaphore(semaphoreInfo);
            VK_CHECK(res1);
            this->imageAvailableSemaphores[i] = imageAvailableSemaphore;
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                imageAvailableSemaphore,
                "Frame.ImageAvailableSemaphore[" + std::to_string(i) + "]");

            auto [res2, inFlightFence] = device.createFence(fenceInfo);
            VK_CHECK(res2);
            this->inFlightFences[i] = inFlightFence;
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                inFlightFence,
                "Frame.InFlightFence[" + std::to_string(i) + "]");
        }

        auto createRenderFinishedSemaphores = [this]()
        {
            const size_t imageCount =
                VulkanManager::getInstance().getSwapchainImages().size();
            renderFinishedSemaphores.resize(imageCount);
            vk::SemaphoreCreateInfo semaphoreInfo{};
            for (size_t i = 0; i < imageCount; ++i)
            {
                auto [res, renderFinishedSemaphore] = device.createSemaphore(semaphoreInfo);
                VK_CHECK(res);
                this->renderFinishedSemaphores[i] = renderFinishedSemaphore;
                VulkanManager::getInstance().getDebugUtils().setObjectName(
                    renderFinishedSemaphore,
                    "Swapchain.RenderFinishedSemaphore[" + std::to_string(i) + "]");
            }
        };
        auto cleanRenderFinishedSemaphores = [this]()
        {
            for (const auto &semaphore : renderFinishedSemaphores)
            {
                device.destroySemaphore(semaphore);
            }
            renderFinishedSemaphores.clear();
        };

        // register callback
        createRenderFinishedSemaphoresCallbackId = VulkanManager::getInstance().registerCreateSwapchainCallback(createRenderFinishedSemaphores);
        destroyRenderFinishedSemaphoresCallbackId = VulkanManager::getInstance().registerDestroySwapchainCallback(cleanRenderFinishedSemaphores);

        // create initial render finished semaphores
        createRenderFinishedSemaphores();
    }

    void Renderer::cleanup()
    {
        VulkanManager::getInstance().waitIdle();

        for (const auto &fence : inFlightFences)
        {
            device.destroyFence(fence);
        }
        inFlightFences.clear();

        for (const auto &semaphore : imageAvailableSemaphores)
        {
            device.destroySemaphore(semaphore);
        }
        imageAvailableSemaphores.clear();

        for (const auto &semaphore : renderFinishedSemaphores)
        {
            device.destroySemaphore(semaphore);
        }
        renderFinishedSemaphores.clear();

        device.freeCommandBuffers(VulkanManager::getInstance().getCommandPool(), commandBuffers);
        commandBuffers.clear();

        // unregister callbacks
        if (refreshSwapchainResourcesCallbackId != IdAllocator::InvalidId)
        {
            VulkanManager::getInstance().unregisterCreateSwapchainCallback(
                refreshSwapchainResourcesCallbackId);
            refreshSwapchainResourcesCallbackId = IdAllocator::InvalidId;
        }
        if (createRenderFinishedSemaphoresCallbackId != IdAllocator::InvalidId)
        {
            VulkanManager::getInstance().unregisterCreateSwapchainCallback(
                createRenderFinishedSemaphoresCallbackId);
            createRenderFinishedSemaphoresCallbackId = IdAllocator::InvalidId;
        }
        if (destroyRenderFinishedSemaphoresCallbackId != IdAllocator::InvalidId)
        {
            VulkanManager::getInstance().unregisterDestroySwapchainCallback(
                destroyRenderFinishedSemaphoresCallbackId);
            destroyRenderFinishedSemaphoresCallbackId = IdAllocator::InvalidId;
        }
    }

    // pure color
    void Renderer::recordCmd(vk::CommandBuffer commandBuffer, uint32_t imageIndex)
    {
        auto res = commandBuffer.reset();
        VK_CHECK(res);

        vk::CommandBufferBeginInfo beginInfo{};
        res = commandBuffer.begin(beginInfo);
        VK_CHECK(res);

        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        const std::string frameLabelName =
            "Frame[" + std::to_string(currentFrame) + "].SwapchainImage[" + std::to_string(imageIndex) + "]";
        debugUtils.beginCommandLabel(commandBuffer, frameLabelName, DebugLabelColor::Frame);
        debugUtils.beginCommandLabel(commandBuffer, "Renderer.ClearSwapchain", DebugLabelColor::Forward);

        const vk::ImageSubresourceRange colorRange{
            vk::ImageAspectFlagBits::eColor,
            0,
            1,
            0,
            1,
        };

        // using Synchronization2
        vk::ImageMemoryBarrier2 toTransfer{};
        toTransfer
            .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(vk::AccessFlagBits2::eNone)
            .setDstStageMask(vk::PipelineStageFlagBits2::eTransfer)
            .setDstAccessMask(vk::AccessFlagBits2::eTransferWrite)
            .setOldLayout(vk::ImageLayout::eUndefined)
            .setNewLayout(vk::ImageLayout::eTransferDstOptimal)
            .setImage(swapchainImages[imageIndex])
            .setSubresourceRange(colorRange);

        vk::DependencyInfo dep1{};
        dep1.setImageMemoryBarriers(toTransfer)
            .setImageMemoryBarrierCount(1);
        commandBuffer.pipelineBarrier2(dep1);

        const vk::ClearColorValue clearColor{
            std::array<float, 4>{0.12f, 0.16f, 0.24f, 1.0f},
        };

        commandBuffer.clearColorImage(
            swapchainImages[imageIndex],
            vk::ImageLayout::eTransferDstOptimal,
            clearColor,
            colorRange);

        vk::ImageMemoryBarrier2 toPresent{};
        toPresent
            .setSrcStageMask(vk::PipelineStageFlagBits2::eTransfer)
            .setSrcAccessMask(vk::AccessFlagBits2::eTransferWrite)
            .setDstStageMask(vk::PipelineStageFlagBits2::eNone)
            .setDstAccessMask(vk::AccessFlagBits2::eNone)
            .setOldLayout(vk::ImageLayout::eTransferDstOptimal)
            .setNewLayout(vk::ImageLayout::ePresentSrcKHR)
            .setImage(swapchainImages[imageIndex])
            .setSubresourceRange(colorRange);

        vk::DependencyInfo dep2{};
        dep2.setImageMemoryBarriers(toPresent)
            .setImageMemoryBarrierCount(1);
        commandBuffer.pipelineBarrier2(dep2);
        debugUtils.endCommandLabel(commandBuffer);
        debugUtils.endCommandLabel(commandBuffer);

        res = commandBuffer.end();
        VK_CHECK(res);
    }

    void Renderer::drawFrame()
    {
        if (checkWindowMinimized())
            return;

        waitAndResetFences(inFlightFences[currentFrame]);

        currentImageIndex = VulkanManager::getInstance().swapImage(imageAvailableSemaphores[currentFrame]);

        // test pure color rendering
        recordCmd(commandBuffers[currentFrame], currentImageIndex);

        const std::array<vk::PipelineStageFlags, 1> waitStages = {
            getImageAvailableWaitStage(),
        };

        vk::SubmitInfo submitInfo{};
        submitInfo.setWaitSemaphores(imageAvailableSemaphores[currentFrame])
            .setWaitDstStageMask(waitStages)
            .setCommandBuffers(commandBuffers[currentFrame])
            .setSignalSemaphores(renderFinishedSemaphores[currentImageIndex]);

        auto res = VulkanManager::getInstance().submitCmd(submitInfo, inFlightFences[currentFrame]);
        VK_CHECK(res);

        vk::PresentInfoKHR presentInfo{};
        presentInfo.setWaitSemaphores(renderFinishedSemaphores[currentImageIndex])
            .setSwapchains(swapchain)
            .setImageIndices(currentImageIndex);

        VulkanManager::getInstance().presentImage(presentInfo);

        currentFrame = (currentFrame + 1) % MaxFramesInFlight;
    }

    vk::PipelineStageFlags Renderer::getImageAvailableWaitStage() const
    {
        return vk::PipelineStageFlagBits::eTransfer;
    }

    void Renderer::waitAndResetFences(vk::Fence fence)
    {
        auto res = device.waitForFences(fence, VK_TRUE, std::numeric_limits<uint64_t>::max());
        VK_CHECK(res);

        res = device.resetFences(fence);
        VK_CHECK(res);
    }

    bool Renderer::checkWindowMinimized()
    {
        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        if (width == 0 || height == 0)
        {
            // Window is minimized, skip rendering
            return true;
        }

        return false;
    }

} // namespace rmRenderer
