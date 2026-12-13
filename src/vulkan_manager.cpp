#include "vulkan_manager.hpp"
#include "macro.hpp"
#include "shader_compile.hpp"

#include <algorithm>
#include <cstring>
#include <vector>
#include <set>
#include <stdexcept>
#include <string>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace rmRenderer
{
    void VulkanManager::init(GLFWwindow *window)
    {
        this->window = window;
        initDispatchLoader();
        createInstance();
        createSurface();
        initializeDeviceResources();
        createSwapchain();
    }

    void VulkanManager::initHeadless()
    {
        window = nullptr;
        initDispatchLoader();
        createInstance();
        initializeDeviceResources();
    }

    void VulkanManager::initializeDeviceResources()
    {
        pickPhysicalDevice();
        createLogicalDevice();
        createAllocator();
        createCommandPool();
    }

    void VulkanManager::cleanup()
    {
        if (device)
        {
            waitIdle();
            cleanupSwapchain();
        }

        if (device)
        {
            // Device callbacks may own command-pool or allocator-backed resources.
            executeCallbacks(onDeviceDestroyed);
        }

        if (commandPool)
        {
            device.destroyCommandPool(commandPool);
        }

        if (transferCommandPool)
        {
            device.destroyCommandPool(transferCommandPool);
        }

        if (allocator != VK_NULL_HANDLE)
        {
            vmaDestroyAllocator(allocator);
            allocator = VK_NULL_HANDLE;
        }

        if (device)
        {
            debugUtils.cleanup();
            device.destroy();
            graphicsQueue = nullptr;
            presentQueue = nullptr;
            transferQueue = nullptr;
        }

        if (surface)
        {
            instance.destroySurfaceKHR(surface);
            surface = nullptr;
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
        physicalDevice = nullptr;
        selectedQueueFamilies = {};

        LOG_INFO("Vulkan resources cleaned up successfully");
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
        // Keep the loader alive for the dispatcher and VMA throughout the lifetime of the VulkanManager.
        static vk::detail::DynamicLoader dl;
        vkGetInstanceProcAddrFn = dl.getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
        vkGetDeviceProcAddrFn = dl.getProcAddress<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");

        if (vkGetInstanceProcAddrFn == nullptr || vkGetDeviceProcAddrFn == nullptr)
        {
            LOG_ERROR("failed to load Vulkan function pointers");
            throw std::runtime_error("Failed to load Vulkan function pointers.");
        }

        VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddrFn);
        LOG_INFO("Successfully loaded Vulkan function pointers");
    }

    void VulkanManager::createInstance()
    {
        std::vector<const char *> enabledLayers;
        std::vector<const char *> enabledExtensions;
        if (window)
        {
            uint32_t extensionCount = 0;
            const char **extensions = glfwGetRequiredInstanceExtensions(&extensionCount);
            if (!extensions || extensionCount == 0)
            {
                throw std::runtime_error("Failed to query GLFW Vulkan extensions.");
            }
            enabledExtensions.assign(extensions, extensions + extensionCount);
        }

        // add desired extensions and layers
        for (const char *layer : DesiredValidationLayers)
        {
            enabledLayers.push_back(layer);
        }

        constexpr bool wantsDebugUtilsExtension =
            RMRENDERER_ENABLE_VULKAN_DEBUG_UTILS || RMRENDERER_ENABLE_ASSERTS;
        if (wantsDebugUtilsExtension)
        {
            // check if VK_EXT_debug_utils is available
            const auto [extensionRes, availableExtensions] = vk::enumerateInstanceExtensionProperties();
            VK_CHECK(extensionRes);
            debugUtilsExtensionEnabled = std::any_of(
                availableExtensions.begin(),
                availableExtensions.end(),
                [](const vk::ExtensionProperties &extension)
                {
                    return std::string_view(extension.extensionName.data()) == VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
                });

            if (debugUtilsExtensionEnabled)
            {
                enabledExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            }
            else
            {
                LOG_WARN("VK_EXT_debug_utils is unavailable; validation messages, object names and command labels are limited.");
            }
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
        if (res != vk::Result::eSuccess)
        {
            throw std::runtime_error("Failed to create Vulkan instance: " + vk::to_string(res));
        }
        this->instance = instance;

        VULKAN_HPP_DEFAULT_DISPATCHER.init(instance);
        LOG_INFO("Vulkan instance created successfully");

#ifndef NDEBUG
        if (debugUtilsExtensionEnabled)
        {
            createDebugMessenger();
        }
#endif
    }

    void VulkanManager::createSurface()
    {
        VkSurfaceKHR rawSurface = VK_NULL_HANDLE;
        const VkResult result = glfwCreateWindowSurface(
            static_cast<VkInstance>(instance),
            window,
            nullptr,
            &rawSurface);
        VK_CHECK(result);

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

        auto getDeviceTypePriority = [](vk::PhysicalDeviceType deviceType) -> uint32_t
        {
            switch (deviceType)
            {
            case vk::PhysicalDeviceType::eDiscreteGpu:
                return 400;
            case vk::PhysicalDeviceType::eIntegratedGpu:
                return 300;
            case vk::PhysicalDeviceType::eVirtualGpu:
                return 200;
            case vk::PhysicalDeviceType::eCpu:
                return 100;
            default:
                return 0;
            }
        };

        const auto [res, devices] = instance.enumeratePhysicalDevices();
        VK_CHECK(res);
        uint32_t selectedPriority = 0;

        for (const auto &candidate : devices)
        {
            const vk::PhysicalDeviceProperties properties = candidate.getProperties();
            LOG_GPU_SELECTION_TRACE(
                "GPU candidate: '{}' (type: {}, Vulkan {}.{}.{})",
                properties.deviceName.data(),
                vk::to_string(properties.deviceType),
                VK_API_VERSION_MAJOR(properties.apiVersion),
                VK_API_VERSION_MINOR(properties.apiVersion),
                VK_API_VERSION_PATCH(properties.apiVersion));

            if (properties.apiVersion < vkApiVersion)
            {
                LOG_GPU_SELECTION_TRACE("  rejected: Vulkan 1.3 is not supported");
                continue;
            }

            const QueueFamilyIndices indices = findQueueFamilies(candidate);
            if (!indices.isComplete(bool(surface)))
            {
                LOG_GPU_SELECTION_TRACE(
                    "  rejected: required queue families are unavailable");
                continue;
            }
            if (indices.graphicsFamily.value() != indices.transferFamily.value())
            {
                LOG_GPU_SELECTION_TRACE(
                    "  rejected: graphics and transfer queues must use the same queue family");
                continue;
            }

            if (surface && !checkDeviceExtensionSupport(candidate))
            {
                LOG_GPU_SELECTION_TRACE("  rejected: required device extensions are unavailable");
                continue;
            }

            if (surface)
            {
                const SwapchainSupportDetails supportDetails = querySwapchainSupport(candidate);
                if (supportDetails.formats.empty() || supportDetails.presentModes.empty())
                {
                    LOG_GPU_SELECTION_TRACE("  rejected: swapchain support is incomplete");
                    continue;
                }
            }

            vk::PhysicalDeviceVulkan12Features vulkan12Features{};
            vk::PhysicalDeviceVulkan13Features vulkan13Features{};
            vulkan13Features.setPNext(&vulkan12Features);

            vk::PhysicalDeviceFeatures2 features2{};
            features2.setPNext(&vulkan13Features);
            candidate.getFeatures2(&features2);

            bool requiredFeaturesSupported = true;
            auto requireFeature = [&](vk::Bool32 supported, const char *featureName)
            {
                if (supported)
                {
                    return;
                }

                requiredFeaturesSupported = false;
                LOG_GPU_SELECTION_TRACE("  rejected: required feature '{}' is unavailable", featureName);
            };

            requireFeature(vulkan12Features.descriptorIndexing, "descriptorIndexing");
            requireFeature(
                vulkan12Features.shaderSampledImageArrayNonUniformIndexing,
                "shaderSampledImageArrayNonUniformIndexing");
            requireFeature(
                vulkan12Features.descriptorBindingPartiallyBound,
                "descriptorBindingPartiallyBound");
            requireFeature(
                vulkan12Features.descriptorBindingSampledImageUpdateAfterBind,
                "descriptorBindingSampledImageUpdateAfterBind");
            requireFeature(
                vulkan12Features.descriptorBindingVariableDescriptorCount,
                "descriptorBindingVariableDescriptorCount");
            requireFeature(vulkan12Features.runtimeDescriptorArray, "runtimeDescriptorArray");
            requireFeature(vulkan12Features.bufferDeviceAddress, "bufferDeviceAddress");
            requireFeature(
                vulkan12Features.shaderStorageBufferArrayNonUniformIndexing,
                "shaderStorageBufferArrayNonUniformIndexing");
            requireFeature(vulkan13Features.dynamicRendering, "dynamicRendering");
            requireFeature(vulkan13Features.synchronization2, "synchronization2");

            if (!requiredFeaturesSupported)
            {
                continue;
            }

            const uint32_t candidatePriority = getDeviceTypePriority(properties.deviceType);
            LOG_GPU_SELECTION_TRACE("  accepted: device-type priority {}", candidatePriority);
            if (!physicalDevice || candidatePriority > selectedPriority)
            {
                physicalDevice = candidate;
                selectedQueueFamilies = indices;
                selectedPriority = candidatePriority;
                LOG_GPU_SELECTION_TRACE("  selected as the current best candidate");
            }
            else
            {
                LOG_GPU_SELECTION_TRACE("  not selected: current selection has equal or higher priority");
            }
        }

        if (!physicalDevice)
        {
            LOG_ERROR("failed to find a suitable GPU");
            throw std::runtime_error("Failed to find a suitable GPU.");
        }
        else
        {
            const vk::PhysicalDeviceProperties properties = physicalDevice.getProperties();
            LOG_INFO(
                "Selected GPU: {} ({})",
                properties.deviceName.data(),
                vk::to_string(properties.deviceType));
        }
    }

    void VulkanManager::createLogicalDevice()
    {
        const QueueFamilyIndices &indices = selectedQueueFamilies;
        if (indices.graphicsFamily.value() != indices.transferFamily.value())
        {
            // Separate transfer queues are not supported yet.
            LOG_ERROR("Separate transfer queue is not supported yet");
            RM_DEBUG_BREAK("Separate transfer queue is not supported yet");
            return;
        }

        std::set<uint32_t> uniqueQueueFamilies = {
            indices.graphicsFamily.value(),
            indices.transferFamily.value(),
        };

        if (surface)
        {
            uniqueQueueFamilies.insert(indices.presentFamily.value());
        }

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

        // Add more features if needed
        vk::PhysicalDeviceVulkan12Features vulkan12Features{};
        vulkan12Features.setDescriptorIndexing(true)
            .setShaderSampledImageArrayNonUniformIndexing(true)
            .setDescriptorBindingPartiallyBound(true)
            .setDescriptorBindingSampledImageUpdateAfterBind(true)
            .setDescriptorBindingVariableDescriptorCount(true)
            .setRuntimeDescriptorArray(true)
            .setBufferDeviceAddress(true)
            .setShaderStorageBufferArrayNonUniformIndexing(true);

        vk::PhysicalDeviceVulkan13Features deviceFeatures{};
        deviceFeatures.setPNext(&vulkan12Features)
            .setDynamicRendering(true)
            .setSynchronization2(true);

        const vk::PhysicalDeviceFeatures supportedFeatures = physicalDevice.getFeatures();
        independentBlendEnabled = supportedFeatures.independentBlend;
        sampleRateShadingEnabled = supportedFeatures.sampleRateShading;
        fragmentStoresAndAtomicsEnabled = supportedFeatures.fragmentStoresAndAtomics;
        vk::PhysicalDeviceFeatures optionalFeatures{};
        optionalFeatures.setIndependentBlend(independentBlendEnabled)
            .setSampleRateShading(sampleRateShadingEnabled)
            .setFragmentStoresAndAtomics(fragmentStoresAndAtomicsEnabled);
        vk::PhysicalDeviceFeatures2KHR features2{};
        features2.setPNext(&deviceFeatures)
            .setFeatures(optionalFeatures);

        std::vector<const char *> enabledExtensions;
        if (surface)
        {
            enabledExtensions.assign(DesiredDeviceExtensions.begin(), DesiredDeviceExtensions.end());
        }
        auto [extensionResult, availableExtensions] = physicalDevice.enumerateDeviceExtensionProperties();
        VK_CHECK(extensionResult);
        postDepthCoverageEnabled = std::any_of(availableExtensions.begin(), availableExtensions.end(),
            [](const vk::ExtensionProperties &extension)
            {
                return std::strcmp(extension.extensionName.data(), VK_EXT_POST_DEPTH_COVERAGE_EXTENSION_NAME) == 0;
            });
        if (postDepthCoverageEnabled)
        {
            enabledExtensions.push_back(VK_EXT_POST_DEPTH_COVERAGE_EXTENSION_NAME);
        }

        vk::DeviceCreateInfo createInfo{};
        createInfo.setQueueCreateInfos(queueCreateInfos)
            .setPNext(&features2)
            .setPEnabledExtensionNames(enabledExtensions);

        auto [res, device] = physicalDevice.createDevice(createInfo);
        if (res != vk::Result::eSuccess)
        {
            throw std::runtime_error("Failed to create logical device: " + vk::to_string(res));
        }

        this->device = device;
        VULKAN_HPP_DEFAULT_DISPATCHER.init(device);

        // init debug utils and set object names
        debugUtils.init(
            device,
            debugUtilsExtensionEnabled && RMRENDERER_ENABLE_VULKAN_DEBUG_UTILS);
        debugUtils.setObjectName(device, "Vulkan.Device");

        graphicsQueue = device.getQueue(indices.graphicsFamily.value(), 0);
        if (surface)
        {
            presentQueue = device.getQueue(indices.presentFamily.value(), 0);
        }
        transferQueue = device.getQueue(indices.transferFamily.value(), 0);
        debugUtils.setObjectName(graphicsQueue, "Queue.Graphics");
        if (presentQueue && presentQueue != graphicsQueue)
        {
            debugUtils.setObjectName(presentQueue, "Queue.Present");
        }
        if (transferQueue != graphicsQueue && transferQueue != presentQueue)
        {
            debugUtils.setObjectName(transferQueue, "Queue.Transfer");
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

        VK_CHECK(vmaCreateAllocator(&createInfo, &allocator));
    }

    void VulkanManager::createSwapchain()
    {
        auto chooseSwapSurfaceFormat = [](const std::vector<vk::SurfaceFormatKHR> &availableFormats)
            -> vk::SurfaceFormatKHR
        {
            if (availableFormats.size() == 1 &&
                availableFormats[0].format == vk::Format::eUndefined)
            {
                return vk::SurfaceFormatKHR{
                    vk::Format::eB8G8R8A8Srgb,
                    vk::ColorSpaceKHR::eSrgbNonlinear,
                };
            }

            constexpr std::array preferredFormats = {
                vk::Format::eB8G8R8A8Srgb,
                vk::Format::eR8G8B8A8Srgb,
                vk::Format::eB8G8R8A8Unorm,
                vk::Format::eR8G8B8A8Unorm,
            };

            for (const vk::Format preferredFormat : preferredFormats)
            {
                for (const auto &availableFormat : availableFormats)
                {
                    if (availableFormat.format == preferredFormat &&
                        availableFormat.colorSpace ==
                            vk::ColorSpaceKHR::eSrgbNonlinear)
                    {
                        return availableFormat;
                    }
                }
            }

            // if the preferred format is not available, just return the first one
            return availableFormats[0];
        };
        auto choosePresentMode = [](const std::vector<vk::PresentModeKHR> &availablePresentModes) -> vk::PresentModeKHR
        {
            for (const auto &availablePresentMode : availablePresentModes)
            {
                // Use mailbox mode if available.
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

        const QueueFamilyIndices &indices = selectedQueueFamilies;
        const std::array<uint32_t, 2> queueFamilyIndices = {
            indices.graphicsFamily.value(),
            indices.presentFamily.value(),
        };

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
        debugUtils.setObjectName(swapchain, "Swapchain");

        auto [res2, swapchainImages] = device.getSwapchainImagesKHR(swapchain);
        VK_CHECK(res2);
        this->swapchainImages = swapchainImages;

        vk::ImageViewCreateInfo viewInfo{};
        viewInfo.setViewType(vk::ImageViewType::e2D)
            .setFormat(surfaceFormat.format)
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eColor,
                0,
                1,
                0,
                1,
            });
        for (size_t imageIndex = 0; imageIndex < swapchainImages.size(); ++imageIndex)
        {
            const vk::Image image = swapchainImages[imageIndex];
            const std::string imageName = "Swapchain.Image[" + std::to_string(imageIndex) + "]";
            debugUtils.setObjectName(image, imageName);

            viewInfo.setImage(image);
            auto [res, imageView] = device.createImageView(viewInfo);
            VK_CHECK(res);
            swapchainImageViews.push_back(imageView);
            debugUtils.setObjectName(imageView, imageName + ".View");
        }

        swapchainImageFormat = surfaceFormat.format;
        swapchainColorSpace = surfaceFormat.colorSpace;
        swapchainExtent = extent;
        ++swapchainGeneration;

        // execute callbacks
        executeCallbacks(onSwapchainCreated);
    }

    void VulkanManager::cleanupSwapchain()
    {
        if (swapchain)
        {
            // Destroy extent-dependent resources before their swapchain dependency.
            executeCallbacks(onSwapchainDestroyed);
        }

        for (const auto &imageView : swapchainImageViews)
        {
            device.destroyImageView(imageView);
        }
        swapchainImageViews.clear();
        swapchainImages.clear();

        if (swapchain)
        {
            device.destroySwapchainKHR(swapchain);
            swapchain = nullptr;
        }
    }

    void VulkanManager::recreateSwapchain()
    {
        int width = 0;
        int height = 0;
        // wait until the window is not minimized( may have better way ?)
        while (width == 0 || height == 0)
        {
            glfwGetFramebufferSize(window, &width, &height);
            if (width == 0 || height == 0)
            {
                glfwWaitEvents();
            }
        }

        // TODO: Use fences to avoid queue-wide waits during swapchain recreation.
        auto res = graphicsQueue.waitIdle();
        VK_CHECK(res);
        res = presentQueue.waitIdle();
        VK_CHECK(res);

        // TODO: Reuse the old swapchain to reduce recreation overhead.
        cleanupSwapchain();
        createSwapchain();
    }

    void VulkanManager::createCommandPool()
    {
        // graphics command pool with resettable command buffers
        vk::CommandPoolCreateInfo poolInfo{};
        poolInfo.setFlags(vk::CommandPoolCreateFlagBits::eResetCommandBuffer)
            .setQueueFamilyIndex(selectedQueueFamilies.graphicsFamily.value());

        auto [res, commandPool] = device.createCommandPool(poolInfo);
        VK_CHECK(res);
        this->commandPool = commandPool;
        debugUtils.setObjectName(commandPool, "CommandPool.Graphics");

        // transfer command pool with transient flag
        vk::CommandPoolCreateInfo transferPoolInfo{};
        transferPoolInfo.setFlags(vk::CommandPoolCreateFlagBits::eResetCommandBuffer)
            .setQueueFamilyIndex(selectedQueueFamilies.transferFamily.value());

        auto [res2, transferCommandPool] = device.createCommandPool(transferPoolInfo);
        VK_CHECK(res2);
        this->transferCommandPool = transferCommandPool;
        debugUtils.setObjectName(transferCommandPool, "CommandPool.Transfer");
    }

    void VulkanManager::createDebugMessenger()
    {
        vk::DebugUtilsMessageSeverityFlagsEXT messageSeverities =
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eError;
#if RMRENDERER_ENABLE_VERBOSE_VALIDATION_TRACE
        messageSeverities |=
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose |
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo;
#endif

        vk::DebugUtilsMessengerCreateInfoEXT createInfo{};
        createInfo.setMessageSeverity(messageSeverities)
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
        (void)pUserData;

        std::string message = pCallbackData && pCallbackData->pMessage
                                  ? pCallbackData->pMessage
                                  : "No validation message provided.";
        message.erase(std::remove(message.begin(), message.end(), '\r'), message.end());
        while (!message.empty() && message.back() == '\n')
        {
            message.pop_back();
        }
        for (size_t newline = message.find('\n');
             newline != std::string::npos;
             newline = message.find('\n', newline + 5))
        {
            message.replace(newline, 1, "\n    ");
        }

        std::string messageTypeString;
        const auto appendMessageType = [&messageTypeString](const char *type)
        {
            if (!messageTypeString.empty())
            {
                messageTypeString += '|';
            }
            messageTypeString += type;
        };
        if (messageTypes & vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral)
        {
            appendMessageType("General");
        }
        if (messageTypes & vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation)
        {
            appendMessageType("Validation");
        }
        if (messageTypes & vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance)
        {
            appendMessageType("Performance");
        }
        if (messageTypeString.empty())
        {
            messageTypeString = "Unknown";
        }

        std::string prefix = "[Vulkan][" + messageTypeString + ']';
        if (pCallbackData &&
            pCallbackData->pMessageIdName &&
            pCallbackData->pMessageIdName[0] != '\0')
        {
            prefix += '[';
            prefix += pCallbackData->pMessageIdName;
            prefix += ']';
        }

        switch (messageSeverity)
        {
        case vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose:
            LOG_TRACE("{} {}", prefix, message);
            break;
        case vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo:
            LOG_TRACE("{} {}", prefix, message);
            break;
        case vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning:
            LOG_WARN("{} {}", prefix, message);
            break;
        case vk::DebugUtilsMessageSeverityFlagBitsEXT::eError:
            LOG_ERROR("{} {}", prefix, message);
            break;
        default:
            LOG_TRACE("{} {}", prefix, message);
            break;
        }
        return VK_FALSE;
    }

    VulkanManager::QueueFamilyIndices VulkanManager::findQueueFamilies(vk::PhysicalDevice device) const
    {
        QueueFamilyIndices indices;
        const auto queueFamilies = device.getQueueFamilyProperties();

        for (uint32_t i = 0; i < queueFamilies.size(); ++i)
        {
            const vk::QueueFlags graphicsTransferFlags =
                vk::QueueFlagBits::eGraphics | vk::QueueFlagBits::eCompute | vk::QueueFlagBits::eTransfer;
            if (!indices.graphicsFamily.has_value() &&
                (queueFamilies[i].queueFlags & graphicsTransferFlags) == graphicsTransferFlags)
            {
                indices.graphicsFamily = i;
                indices.transferFamily = i;
            }

            if (surface)
            {
                auto [surfaceSupportResult, supportsPresent] =
                    device.getSurfaceSupportKHR(i, surface);
                VK_CHECK(surfaceSupportResult);
                if (supportsPresent)
                {
                    indices.presentFamily = i;
                }
            }

            if (indices.isComplete(bool(surface)))
            {
                break;
            }
        }

        return indices;
    }

    vk::ResultValue<uint32_t> VulkanManager::acquireSwapchainImage(vk::Semaphore waitSemaphore)
    {
        auto acquired = device.acquireNextImageKHR(
            swapchain, std::numeric_limits<uint64_t>::max(), waitSemaphore, nullptr);
        if (acquired.result == vk::Result::eErrorOutOfDateKHR)
        {
            recreateSwapchain();
        }
        return acquired;
    }

    void VulkanManager::presentImage(vk::PresentInfoKHR presentInfo, bool recreateAfterPresent)
    {
        auto res = presentQueue.presentKHR(presentInfo);
        switch (res)
        {
        case vk::Result::eSuccess:
            if (recreateAfterPresent)
            {
                recreateSwapchain();
            }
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

    vk::Result VulkanManager::submitCmd(vk::SubmitInfo submitInfo, vk::Fence fence)
    {
        return graphicsQueue.submit(submitInfo, fence);
    }

    // TODO: Reassess immediate-submit ownership when another submission owner appears.
    void VulkanManager::immediateSubmit(QueueType queueType, std::function<void(vk::CommandBuffer cmd)> func)
    {
        vk::CommandPool cmdPool;
        vk::Queue queue;
        switch (queueType)
        {
        case QueueType::Graphics:
        case QueueType::Compute: 
            cmdPool = commandPool;
            queue = graphicsQueue;
            break;
        case QueueType::Transfer:
            cmdPool = transferCommandPool;
            queue = transferQueue;
            break;
        default:
            LOG_ERROR("invalid queue type");
            return;
        }

        // 1. Allocate and begin the command buffer.
        vk::CommandBufferAllocateInfo allocInfo{};
        allocInfo.setCommandPool(cmdPool)
            .setLevel(vk::CommandBufferLevel::ePrimary)
            .setCommandBufferCount(1);

        auto [res, commandBuffers] = device.allocateCommandBuffers(allocInfo);
        VK_CHECK(res);
        vk::CommandBuffer cmdBuffer = commandBuffers[0];
        debugUtils.setObjectName(cmdBuffer, "Immediate.CommandBuffer");
        vk::CommandBufferBeginInfo beginInfo{};
        beginInfo.setFlags(vk::CommandBufferUsageFlagBits::eOneTimeSubmit);
        res = cmdBuffer.begin(beginInfo);
        VK_CHECK(res);

        // 2.record commands
        func(cmdBuffer);

        // 3.end and submit
        res = cmdBuffer.end();
        VK_CHECK(res);
        vk::FenceCreateInfo fenceInfo{};
        auto [res1, fence] = device.createFence(fenceInfo);
        VK_CHECK(res1);
        debugUtils.setObjectName(fence, "Immediate.Fence");
        vk::SubmitInfo submitInfo{};
        submitInfo.setCommandBuffers(cmdBuffer);
        res = queue.submit(submitInfo, fence);
        VK_CHECK(res);

        // 4.wait and cleanup
        res = device.waitForFences(fence, VK_TRUE, std::numeric_limits<uint64_t>::max());
        VK_CHECK(res);
        device.freeCommandBuffers(cmdPool, cmdBuffer);
        device.destroyFence(fence);
    }

    bool VulkanManager::validateDepthFormat(vk::Format format) const
    {
        auto properties = physicalDevice.getFormatProperties(format);
        return bool(properties.optimalTilingFeatures & vk::FormatFeatureFlagBits::eDepthStencilAttachment);
    }

    bool VulkanManager::supportsOptimalTilingFeatures(
        vk::Format format,
        vk::FormatFeatureFlags requiredFeatures) const
    {
        const vk::FormatProperties properties =
            physicalDevice.getFormatProperties(format);
        return (properties.optimalTilingFeatures & requiredFeatures) ==
               requiredFeatures;
    }

    vk::SampleCountFlags VulkanManager::getSupportedImageSampleCounts(
        vk::Format format,
        vk::ImageUsageFlags usage) const
    {
        auto [result, properties] =
            physicalDevice.getImageFormatProperties(
                format,
                vk::ImageType::e2D,
                vk::ImageTiling::eOptimal,
                usage,
                {});
        if (result == vk::Result::eErrorFormatNotSupported)
        {
            return {};
        }
        VK_CHECK(result);

        vk::SampleCountFlags supportedSampleCounts =
            properties.sampleCounts;
        const vk::PhysicalDeviceLimits limits =
            physicalDevice.getProperties().limits;
        if (usage & vk::ImageUsageFlagBits::eColorAttachment)
        {
            supportedSampleCounts &=
                limits.framebufferColorSampleCounts;
        }
        if (usage & vk::ImageUsageFlagBits::eDepthStencilAttachment)
        {
            supportedSampleCounts &=
                limits.framebufferDepthSampleCounts;
        }
        return supportedSampleCounts;
    }

#pragma region callback management
    IdAllocator::Id VulkanManager::registerCreateDeviceCallback(std::function<void()> func)
    {
        auto id = callbackIdAllocator.allocate();
        onDeviceCreated[id] = func;
        return id;
    }
    IdAllocator::Id VulkanManager::registerDestroyDeviceCallback(std::function<void()> func)
    {
        auto id = callbackIdAllocator.allocate();
        onDeviceDestroyed[id] = func;
        return id;
    }
    IdAllocator::Id VulkanManager::registerCreateSwapchainCallback(std::function<void()> func)
    {
        auto id = callbackIdAllocator.allocate();
        onSwapchainCreated[id] = func;
        return id;
    }
    IdAllocator::Id VulkanManager::registerDestroySwapchainCallback(std::function<void()> func)
    {
        auto id = callbackIdAllocator.allocate();
        onSwapchainDestroyed[id] = func;
        return id;
    }

    void VulkanManager::unregisterCreateDeviceCallback(IdAllocator::Id id)
    {
        onDeviceCreated.erase(id);
        callbackIdAllocator.release(id);
    }
    void VulkanManager::unregisterDestroyDeviceCallback(IdAllocator::Id id)
    {
        onDeviceDestroyed.erase(id);
        callbackIdAllocator.release(id);
    }
    void VulkanManager::unregisterCreateSwapchainCallback(IdAllocator::Id id)
    {
        onSwapchainCreated.erase(id);
        callbackIdAllocator.release(id);
    }
    void VulkanManager::unregisterDestroySwapchainCallback(IdAllocator::Id id)
    {
        onSwapchainDestroyed.erase(id);
        callbackIdAllocator.release(id);
    }
#pragma endregion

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

    void VulkanManager::executeCallbacks(
        const std::unordered_map<IdAllocator::Id, std::function<void()>> &callbacks)
    {
        for (const auto &[id, callback] : callbacks)
        {
            callback();
        }
    }

    vk::ShaderModule VulkanManager::createShaderModule(const char *filePath, const char *entry)
    {
        static GlslCompiler compiler;
        auto code = compiler(filePath, entry);

        vk::ShaderModuleCreateInfo createInfo{};
        createInfo.setCodeSize(code.size() * sizeof(uint32_t))
            .setPCode(code.data());

        auto [res, shaderModule] = device.createShaderModule(createInfo);
        VK_CHECK(res);
        debugUtils.setObjectName(shaderModule, std::string("Shader.") + filePath);

        return shaderModule;
    }
#pragma endregion
} // namespace rmRenderer
