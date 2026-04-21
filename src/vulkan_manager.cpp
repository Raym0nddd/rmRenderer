#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1

#include "vulkan_manager.hpp"
#include "macro.hpp"

#include <vector>
#include <set>
#include <string>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace rmRenderer
{
    VulkanManager &VulkanManager::getManager()
    {
        static VulkanManager instance;
        return instance;
    }

    void VulkanManager::init(GLFWwindow *window)
    {
        this->window = window;
        initDispatchLoader();
        createInstance();
        createSurface();
        pickPhysicalDevice();
        createLogicalDevice();
        createAllocator();
        createSwapchain();
        createCommandPool();
        createCommandBuffers();
        createSyncObjects();
    }

    void VulkanManager::cleanup()
    {
        waitIdle();
        cleanupSwapchain();

        for (size_t i = 0; i < imageAvailableSemaphores.size(); ++i)
        {
            device.destroySemaphore(imageAvailableSemaphores[i]);
            device.destroyFence(inFlightFences[i]);
        }

        for (size_t i = 0; i < renderFinishedSemaphores.size(); ++i)
        {
            device.destroySemaphore(renderFinishedSemaphores[i]);
        }

        if (commandPool)
        {
            device.destroyCommandPool(commandPool);
        }

        if (allocator != VK_NULL_HANDLE)
        {
            vmaDestroyAllocator(allocator);
            allocator = VK_NULL_HANDLE;
        }

        if (device)
        {
            device.destroy();
            graphicsQueue = nullptr;
            presentQueue = nullptr;

            // execute callbacks
            executeCallbacks(onDeviceDestroyed);
        }

        if (surface)
        {
            instance.destroySurfaceKHR(surface);
        }

#ifndef NDEBUG
        if (debugMessenger)
        {
            instance.destroyDebugUtilsMessengerEXT(debugMessenger);
        }
#endif

        if (instance)
        {
            instance.destroy();
        }

        LOG_INFO("Vulkan resources cleaned up successfully");
    }

    void VulkanManager::drawFrame()
    {
        auto recordCommandBuffer = [this](vk::CommandBuffer commandBuffer, uint32_t imageIndex)
        {
            auto res = commandBuffer.reset();
            VK_CHECK(res);

            vk::CommandBufferBeginInfo beginInfo{};
            res = commandBuffer.begin(beginInfo);
            VK_CHECK(res);

            // TODO: change to Synchronization2
            vk::ImageMemoryBarrier toTransferBarrier{};
            toTransferBarrier.setOldLayout(vk::ImageLayout::eUndefined)
                .setNewLayout(vk::ImageLayout::eTransferDstOptimal)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setImage(swapchainImages[imageIndex])
                .setSubresourceRange(vk::ImageSubresourceRange{
                    vk::ImageAspectFlagBits::eColor,
                    0,
                    1,
                    0,
                    1,
                })
                .setDstAccessMask(vk::AccessFlagBits::eTransferWrite);

            commandBuffer.pipelineBarrier(
                vk::PipelineStageFlagBits::eTopOfPipe,
                vk::PipelineStageFlagBits::eTransfer,
                {},
                {},
                {},
                toTransferBarrier);

            const vk::ClearColorValue clearColor{
                std::array<float, 4>{0.12f, 0.16f, 0.24f, 1.0f},
            };

            const vk::ImageSubresourceRange colorRange{
                vk::ImageAspectFlagBits::eColor,
                0,
                1,
                0,
                1,
            };

            commandBuffer.clearColorImage(
                swapchainImages[imageIndex],
                vk::ImageLayout::eTransferDstOptimal,
                clearColor,
                colorRange);

            vk::ImageMemoryBarrier toPresentBarrier{};
            toPresentBarrier.setOldLayout(vk::ImageLayout::eTransferDstOptimal)
                .setNewLayout(vk::ImageLayout::ePresentSrcKHR)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setImage(swapchainImages[imageIndex])
                .setSubresourceRange(colorRange)
                .setSrcAccessMask(vk::AccessFlagBits::eTransferWrite);

            commandBuffer.pipelineBarrier(
                vk::PipelineStageFlagBits::eTransfer,
                vk::PipelineStageFlagBits::eBottomOfPipe,
                {},
                {},
                {},
                toPresentBarrier);

            res = commandBuffer.end();
            VK_CHECK(res);
        };

        waitAndResetFences(inFlightFences[currentFrame]);

        currentImageIndex = swapImage();

        // test pure color rendering
        recordCommandBuffer(commandBuffers[currentFrame], currentImageIndex);

        constexpr std::array<vk::PipelineStageFlags, 1> waitStages = {
            vk::PipelineStageFlagBits::eTransfer,
        };

        vk::SubmitInfo submitInfo{};
        submitInfo.setWaitSemaphores(imageAvailableSemaphores[currentFrame])
            .setWaitDstStageMask(waitStages)
            .setCommandBuffers(commandBuffers[currentFrame])
            .setSignalSemaphores(renderFinishedSemaphores[currentImageIndex]);

        auto res = graphicsQueue.submit(submitInfo, inFlightFences[currentFrame]);
        VK_CHECK(res);

        vk::PresentInfoKHR presentInfo{};
        presentInfo.setWaitSemaphores(renderFinishedSemaphores[currentImageIndex])
            .setSwapchains(swapchain)
            .setImageIndices(currentImageIndex);

        presentImage(presentInfo);

        currentFrame = (currentFrame + 1) % MaxFramesInFlight;
    }

    void VulkanManager::waitIdle()
    {
        if (!device)
        {
            LOG_ERROR("logical device is not initialized");
            return;
        }

        auto res = device.waitIdle();
        VK_CHECK(res);
    }

    void VulkanManager::initDispatchLoader()
    {
        vk::detail::DynamicLoader dl;
        vkGetInstanceProcAddrFn = dl.getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
        vkGetDeviceProcAddrFn = dl.getProcAddress<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");

        if (vkGetInstanceProcAddrFn == nullptr || vkGetDeviceProcAddrFn == nullptr)
        {
            LOG_ERROR("failed to load Vulkan function pointers");
        }

        VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddrFn);
        LOG_INFO("Successfully loaded Vulkan function pointers");
    }

    void VulkanManager::createInstance()
    {
        uint32_t extensionCount = 0;
        const char **glfwExtensions = glfwGetRequiredInstanceExtensions(&extensionCount);
        if (glfwExtensions == nullptr || extensionCount == 0)
        {
            LOG_ERROR("failed to query GLFW Vulkan extensions");
        }

        std::vector<const char *> enabledLayers;
        std::vector<const char *> enabledExtensions(glfwExtensions, glfwExtensions + extensionCount);

        // add desired extensions and layers
        for (const char *layer : DesiredValidationLayers)
        {
            enabledLayers.push_back(layer);
        }
        for (const char *extension : DesiredInstanceExtensions)
        {
            enabledExtensions.push_back(extension);
        }

        vk::ApplicationInfo appInfo{};
        appInfo.setPApplicationName("rmRenderer")
            .setApplicationVersion(VK_MAKE_API_VERSION(0, 1, 0, 0))
            .setPEngineName("No Engine")
            .setEngineVersion(VK_MAKE_API_VERSION(0, 1, 0, 0))
            .setApiVersion(vkApiVersion);

        vk::InstanceCreateInfo createInfo{};
        createInfo.setPApplicationInfo(&appInfo)
            .setPEnabledExtensionNames(enabledExtensions)
            .setPEnabledLayerNames(enabledLayers);

        auto [res, instance] = vk::createInstance(createInfo);
        this->instance = instance;
        VK_CHECK(res);

        VULKAN_HPP_DEFAULT_DISPATCHER.init(instance);
        LOG_INFO("Vulkan instance created successfully");

#ifndef NDEBUG
        createDebugMessenger();
#endif
    }

    void VulkanManager::createSurface()
    {
        VkSurfaceKHR rawSurface = VK_NULL_HANDLE;
        if (glfwCreateWindowSurface(
                static_cast<VkInstance>(instance), window, nullptr, &rawSurface) != VK_SUCCESS)
        {
            LOG_ERROR("failed to create window surface");
        }

        surface = rawSurface;
    }

    void VulkanManager::pickPhysicalDevice()
    {
        auto checkDeviceExtensionSupport = [](vk::PhysicalDevice candidate) -> bool
        {
            auto [res, availableExtensions] = candidate.enumerateDeviceExtensionProperties();
            VK_CHECK(res);

            std::set<std::string> requiredExtensions(
                DesiredDeviceExtensions.begin(),
                DesiredDeviceExtensions.end());

            for (const auto &extension : availableExtensions)
            {
                requiredExtensions.erase(extension.extensionName);
            }

            return requiredExtensions.empty();
        };

        auto isDeviceSuitable = [&](vk::PhysicalDevice candidate) -> bool
        {
            const QueueFamilyIndices indices = findQueueFamilies(candidate);
            const bool extensionsSupported = checkDeviceExtensionSupport(candidate);

            bool swapchainAdequate = false;
            if (extensionsSupported)
            {
                const VulkanManager::SwapchainSupportDetails supportDetails = querySwapchainSupport(candidate);
                swapchainAdequate =
                    !supportDetails.formats.empty() && !supportDetails.presentModes.empty();
            }

            return indices.isComplete() && extensionsSupported && swapchainAdequate;
        };

        const auto [res, devices] = instance.enumeratePhysicalDevices();
        VK_CHECK(res);
        for (const auto &candidate : devices)
        {
            if (isDeviceSuitable(candidate))
            {
                physicalDevice = candidate;
                break;
            }
        }

        if (!physicalDevice)
        {
            LOG_ERROR("failed to find a suitable GPU");
        }
        else
        {
            LOG_INFO("Selected GPU: {}", physicalDevice.getProperties().deviceName.data());
        }
    }

    void VulkanManager::createLogicalDevice()
    {
        const QueueFamilyIndices indices = findQueueFamilies(physicalDevice);
        std::set<uint32_t> uniqueQueueFamilies = {
            indices.graphicsFamily.value(),
            indices.presentFamily.value(),
        };

        std::vector<vk::DeviceQueueCreateInfo> queueCreateInfos;
        queueCreateInfos.reserve(uniqueQueueFamilies.size());

        constexpr float queuePriority = 1.0f; // all queue have same priority
        for (uint32_t familyIndex : uniqueQueueFamilies)
        {
            queueCreateInfos.emplace_back(
                vk::DeviceQueueCreateFlags{},
                familyIndex,
                1,
                &queuePriority);
        }

        // TODO：turn on Dynamic Rendering and others if needed
        vk::PhysicalDeviceFeatures deviceFeatures{};

        vk::DeviceCreateInfo createInfo{};
        createInfo.setQueueCreateInfos(queueCreateInfos)
            .setPEnabledFeatures(&deviceFeatures)
            .setPEnabledExtensionNames(DesiredDeviceExtensions);

        auto [res, device] = physicalDevice.createDevice(createInfo);
        VK_CHECK(res);
        
        this->device = device;
        VULKAN_HPP_DEFAULT_DISPATCHER.init(device);

        graphicsQueue = device.getQueue(indices.graphicsFamily.value(), 0);
        presentQueue = device.getQueue(indices.presentFamily.value(), 0);

        if (!device)
        {
            LOG_ERROR("failed to create logical device");
        }

        // execute callbacks
        executeCallbacks(onDeviceCreated);
    }

    void VulkanManager::createAllocator()
    {
        VmaVulkanFunctions vulkanFunctions{};
        vulkanFunctions.vkGetInstanceProcAddr = vkGetInstanceProcAddrFn;
        vulkanFunctions.vkGetDeviceProcAddr = vkGetDeviceProcAddrFn;

        VmaAllocatorCreateInfo createInfo{};
        createInfo.instance = static_cast<VkInstance>(instance);
        createInfo.physicalDevice = static_cast<VkPhysicalDevice>(physicalDevice);
        createInfo.device = static_cast<VkDevice>(device);
        createInfo.vulkanApiVersion = vkApiVersion;
        createInfo.pVulkanFunctions = &vulkanFunctions;

        if (vmaCreateAllocator(&createInfo, &allocator) != VK_SUCCESS)
        {
            LOG_ERROR("failed to create VMA allocator");
        }
    }

    void VulkanManager::createSwapchain()
    {
        auto chooseSwapSurfaceFormat = [](const std::vector<vk::SurfaceFormatKHR> &availableFormats)
            -> vk::SurfaceFormatKHR
        {
            for (const auto &availableFormat : availableFormats)
            {
                if (availableFormat.format == vk::Format::eB8G8R8A8Unorm &&
                    availableFormat.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear)
                {
                    return availableFormat;
                }
            }

            // if the preferred format is not available, just return the first one
            return availableFormats[0];
        };
        auto choosePresentMode = [](const std::vector<vk::PresentModeKHR> &availablePresentModes) -> vk::PresentModeKHR
        {
            for (const auto &availablePresentMode : availablePresentModes)
            {
                // use email mode if available
                if (availablePresentMode == vk::PresentModeKHR::eMailbox)
                {
                    return availablePresentMode;
                }
            }

            return vk::PresentModeKHR::eFifo;
        };
        auto chooseSwapExtent = [this](const vk::SurfaceCapabilitiesKHR &capabilities) -> vk::Extent2D
        {
            // use current extent if it is not special value
            if (capabilities.currentExtent.width != std::numeric_limits<uint32_t>::max())
            {
                return capabilities.currentExtent;
            }

            int width = 0;
            int height = 0;
            glfwGetFramebufferSize(window, &width, &height);

            vk::Extent2D actualExtent{
                static_cast<uint32_t>(width),
                static_cast<uint32_t>(height),
            };

            actualExtent.width = std::clamp(
                actualExtent.width,
                capabilities.minImageExtent.width,
                capabilities.maxImageExtent.width);
            actualExtent.height = std::clamp(
                actualExtent.height,
                capabilities.minImageExtent.height,
                capabilities.maxImageExtent.height);

            return actualExtent;
        };

        const SwapchainSupportDetails supportDetails = querySwapchainSupport(physicalDevice);
        const vk::SurfaceFormatKHR surfaceFormat = chooseSwapSurfaceFormat(supportDetails.formats);
        const vk::PresentModeKHR presentMode = choosePresentMode(supportDetails.presentModes);
        const vk::Extent2D extent = chooseSwapExtent(supportDetails.capabilities);

        uint32_t imageCount = supportDetails.capabilities.minImageCount +
                              (supportDetails.capabilities.minImageCount < supportDetails.capabilities.maxImageCount ? 1 : 0);
        if (supportDetails.capabilities.maxImageCount > 0 &&
            imageCount > supportDetails.capabilities.maxImageCount)
        {
            imageCount = supportDetails.capabilities.maxImageCount;
        }

        const QueueFamilyIndices indices = findQueueFamilies(physicalDevice);
        const std::array<uint32_t, 2> queueFamilyIndices = {
            indices.graphicsFamily.value(),
            indices.presentFamily.value(),
        };

        // TODO: if is recreating swapchain, need to consider more about the old swapchain
        vk::SwapchainCreateInfoKHR createInfo{};
        createInfo.setSurface(surface)
            .setMinImageCount(imageCount)
            .setImageFormat(surfaceFormat.format)
            .setImageColorSpace(surfaceFormat.colorSpace)
            .setImageExtent(extent)
            .setImageArrayLayers(1)
            .setImageUsage(vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eColorAttachment)
            .setPreTransform(supportDetails.capabilities.currentTransform)
            .setCompositeAlpha(vk::CompositeAlphaFlagBitsKHR::eOpaque)
            .setPresentMode(presentMode)
            .setClipped(true);

        if (indices.graphicsFamily != indices.presentFamily)
        {
            createInfo.setImageSharingMode(vk::SharingMode::eConcurrent)
                .setQueueFamilyIndices(queueFamilyIndices);
        }
        else
        {
            createInfo.setImageSharingMode(vk::SharingMode::eExclusive);
        }

        auto [res, swapchain] = device.createSwapchainKHR(createInfo);
        VK_CHECK(res);
        this->swapchain = swapchain;

        auto [res2, swapchainImages] = device.getSwapchainImagesKHR(swapchain);
        VK_CHECK(res2);
        this->swapchainImages = swapchainImages;

        swapchainImageFormat = surfaceFormat.format;
        swapchainExtent = extent;

        // execute callbacks
        executeCallbacks(onSwapchainCreated);
    }

    void VulkanManager::cleanupSwapchain()
    {
        if (swapchain)
        {
            device.destroySwapchainKHR(swapchain);
            swapchain = nullptr;

            // execute callbacks
            executeCallbacks(onSwapchainDestroyed);
        }

        swapchainImages.clear();
    }

    void VulkanManager::recreateSwapchain()
    {
        // TODO: review this recreation logic, better compare with that of LearnVulkan

        int width = 0;
        int height = 0;
        // wait until the window is not minimized( may have better way ?)
        while (width == 0 || height == 0)
        {
            glfwGetFramebufferSize(window, &width, &height);
            glfwWaitEvents();
        }

        auto res = graphicsQueue.waitIdle();
        VK_CHECK(res);
        res = presentQueue.waitIdle();
        VK_CHECK(res);

        // TODO: resue old swapchain to avoid some overhead
        cleanupSwapchain();
        createSwapchain();
    }

    void VulkanManager::createCommandPool()
    {
        const QueueFamilyIndices queueFamilyIndices = findQueueFamilies(physicalDevice);

        // only for graphics for now
        vk::CommandPoolCreateInfo poolInfo{};
        poolInfo.setFlags(vk::CommandPoolCreateFlagBits::eResetCommandBuffer)
            .setQueueFamilyIndex(queueFamilyIndices.graphicsFamily.value());

        auto [res, commandPool] = device.createCommandPool(poolInfo);
        VK_CHECK(res);
        this->commandPool = commandPool;
    }

    void VulkanManager::createCommandBuffers()
    {
        vk::CommandBufferAllocateInfo allocateInfo{};
        allocateInfo.setCommandPool(commandPool)
            .setLevel(vk::CommandBufferLevel::ePrimary)
            .setCommandBufferCount(MaxFramesInFlight);

        auto [res, commandBuffers] = device.allocateCommandBuffers(allocateInfo);
        VK_CHECK(res);
        this->commandBuffers = commandBuffers;
    }

    void VulkanManager::createSyncObjects()
    {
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

            auto [res2, inFlightFence] = device.createFence(fenceInfo);
            VK_CHECK(res2);
            this->inFlightFences[i] = inFlightFence;
        }

        auto createRenderFinishedSemaphores = [this]()
        {
            vk::SemaphoreCreateInfo semaphoreInfo{};
            renderFinishedSemaphores.resize(swapchainImages.size());
            for (size_t i = 0; i < swapchainImages.size(); ++i)
            {
                auto [res, renderFinishedSemaphore] = device.createSemaphore(semaphoreInfo);
                VK_CHECK(res);
                this->renderFinishedSemaphores[i] = renderFinishedSemaphore;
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
        registerDestroySwapchainCallback(cleanRenderFinishedSemaphores);
        registerCreateSwapchainCallback(createRenderFinishedSemaphores);

        // create initial render finished semaphores
        createRenderFinishedSemaphores();
    }

    void VulkanManager::createDebugMessenger()
    {
        vk::DebugUtilsMessengerCreateInfoEXT createInfo{};
        createInfo.setMessageSeverity(
                      vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose |
                      vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                      vk::DebugUtilsMessageSeverityFlagBitsEXT::eError)
            .setMessageType(
                vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
                vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance)
            .setPfnUserCallback(debugCallback)
            .setPUserData(nullptr);

        auto [res, debugMessenger] = instance.createDebugUtilsMessengerEXT(createInfo);
        VK_CHECK(res);
        this->debugMessenger = debugMessenger;
    }

    VKAPI_ATTR vk::Bool32 VKAPI_CALL VulkanManager::debugCallback(
        vk::DebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
        vk::DebugUtilsMessageTypeFlagsEXT messageTypes,
        const vk::DebugUtilsMessengerCallbackDataEXT *pCallbackData,
        void *pUserData)
    {
        LOG_WARN("validation layer: {}", pCallbackData->pMessage);
        return VK_FALSE;
    }

    VulkanManager::QueueFamilyIndices VulkanManager::findQueueFamilies(vk::PhysicalDevice device) const
    {
        QueueFamilyIndices indices;
        const auto queueFamilies = device.getQueueFamilyProperties();

        for (uint32_t i = 0; i < queueFamilies.size(); ++i)
        {
            if (queueFamilies[i].queueFlags & vk::QueueFlagBits::eGraphics)
            {
                indices.graphicsFamily = i;
            }

            if (auto [res, support] = device.getSurfaceSupportKHR(i, surface); support)
            {
                indices.presentFamily = i;
            }

            if (indices.isComplete())
            {
                break;
            }
        }

        return indices;
    }

    uint32_t VulkanManager::swapImage()
    {
        while (true)
        {
            auto [result, imageIndex] = device.acquireNextImageKHR(
                swapchain,
                std::numeric_limits<uint64_t>::max(),
                imageAvailableSemaphores[currentFrame],
                nullptr);

            if (result == vk::Result::eSuccess)
                return imageIndex;

            // recreate and acquire again
            if (result == vk::Result::eErrorOutOfDateKHR || result == vk::Result::eSuboptimalKHR)
            {
                LOG_TRACE("Swapchain is out of date or suboptimal, recreating swapchain...");
                recreateSwapchain();
            }
            else
            {
                LOG_ERROR("failed to acquire swap chain image: {}", vk::to_string(result));
                return -1;
            }
        }
    }

    void VulkanManager::presentImage(vk::PresentInfoKHR presentInfo)
    {
        auto res = presentQueue.presentKHR(presentInfo);
        switch (res)
        {
        case vk::Result::eSuccess:
            break;
        case vk::Result::eErrorOutOfDateKHR:
        case vk::Result::eSuboptimalKHR:
            LOG_TRACE("Swapchain is out of date or suboptimal during presentation, recreating swapchain...");
            recreateSwapchain();
            break;
        default:
            LOG_ERROR("failed to present swap chain image: {}", vk::to_string(res));
            break;
        }
    }

    void VulkanManager::waitAndResetFences(vk::Fence fence)
    {
        auto res = device.waitForFences(fence, VK_TRUE, std::numeric_limits<uint64_t>::max());
        VK_CHECK(res);

        res = device.resetFences(fence);
        VK_CHECK(res);
    }

#pragma region Util
    VulkanManager::SwapchainSupportDetails VulkanManager::querySwapchainSupport(vk::PhysicalDevice device) const
    {
        SwapchainSupportDetails details;
        auto [res, capabilities] = device.getSurfaceCapabilitiesKHR(surface);
        VK_CHECK(res);
        details.capabilities = capabilities;
        
        auto [res2, formats] = device.getSurfaceFormatsKHR(surface);
        VK_CHECK(res2);
        details.formats = formats;
        
        auto [res3, presentModes] = device.getSurfacePresentModesKHR(surface);
        VK_CHECK(res3);
        details.presentModes = presentModes;
        return details;
    }

    void VulkanManager::executeCallbacks(const std::vector<std::function<void()>> &callbacks)
    {
        for (const auto &callback : callbacks)
            callback();
    }
#pragma endregion
} // namespace rmRenderer
