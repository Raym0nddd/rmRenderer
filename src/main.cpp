#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1

#include <vulkan/vulkan.hpp>
#include <GLFW/glfw3.h>
#include <vma/vk_mem_alloc.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace
{
    constexpr uint32_t kWindowWidth = 1280;
    constexpr uint32_t kWindowHeight = 720;
    constexpr uint32_t kMaxFramesInFlight = 2;

    constexpr std::array<const char *, 1> kRequiredDeviceExtensions = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
    };

    struct QueueFamilyIndices
    {
        std::optional<uint32_t> graphicsFamily;
        std::optional<uint32_t> presentFamily;

        bool isComplete() const
        {
            return graphicsFamily.has_value() && presentFamily.has_value();
        }
    };

    struct SwapchainSupportDetails
    {
        vk::SurfaceCapabilitiesKHR capabilities;
        std::vector<vk::SurfaceFormatKHR> formats;
        std::vector<vk::PresentModeKHR> presentModes;
    };

    class ClearColorApp
    {
    public:
        void run()
        {
            initWindow();
            initVulkan();
            mainLoop();
            cleanup();
        }

    private:
        GLFWwindow *window = nullptr;

        PFN_vkGetInstanceProcAddr vkGetInstanceProcAddrFn = nullptr;
        PFN_vkGetDeviceProcAddr vkGetDeviceProcAddrFn = nullptr;

        vk::Instance instance;
        vk::SurfaceKHR surface;
        vk::PhysicalDevice physicalDevice;
        vk::Device device;
        vk::Queue graphicsQueue;
        vk::Queue presentQueue;

        vk::SwapchainKHR swapchain;
        std::vector<vk::Image> swapchainImages;
        vk::Format swapchainImageFormat = vk::Format::eUndefined;
        vk::Extent2D swapchainExtent;

        vk::CommandPool commandPool;
        std::vector<vk::CommandBuffer> commandBuffers;

        std::vector<vk::Semaphore> imageAvailableSemaphores;
        std::vector<vk::Semaphore> renderFinishedSemaphores;
        std::vector<vk::Fence> inFlightFences;
        std::vector<vk::Fence> imagesInFlight;
        uint32_t currentFrame = 0;
        bool framebufferResized = false;

        VmaAllocator allocator = VK_NULL_HANDLE;

        static void framebufferResizeCallback(GLFWwindow *glfwWindow, int, int)
        {
            auto *app = reinterpret_cast<ClearColorApp *>(glfwGetWindowUserPointer(glfwWindow));
            app->framebufferResized = true;
        }

        void initWindow()
        {
            if (glfwInit() != GLFW_TRUE)
            {
                throw std::runtime_error("failed to initialize GLFW");
            }

            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
            glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

            window = glfwCreateWindow(
                static_cast<int>(kWindowWidth),
                static_cast<int>(kWindowHeight),
                "Vulkan.hpp Clear Color",
                nullptr,
                nullptr);
            if (window == nullptr)
            {
                throw std::runtime_error("failed to create window");
            }

            glfwSetWindowUserPointer(window, this);
            glfwSetFramebufferSizeCallback(window, framebufferResizeCallback);
        }

        void initVulkan()
        {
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

        void initDispatchLoader()
        {
            vk::detail::DynamicLoader dl;
            vkGetInstanceProcAddrFn = dl.getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
            vkGetDeviceProcAddrFn = dl.getProcAddress<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");

            if (vkGetInstanceProcAddrFn == nullptr || vkGetDeviceProcAddrFn == nullptr)
            {
                throw std::runtime_error("failed to load Vulkan function pointers");
            }

            VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddrFn);
        }

        void createInstance()
        {
            uint32_t extensionCount = 0;
            const char **glfwExtensions = glfwGetRequiredInstanceExtensions(&extensionCount);
            if (glfwExtensions == nullptr || extensionCount == 0)
            {
                throw std::runtime_error("failed to query GLFW Vulkan extensions");
            }

            std::vector<const char *> enabledExtensions(glfwExtensions, glfwExtensions + extensionCount);

            vk::ApplicationInfo appInfo{};
            appInfo.setPApplicationName("rmRenderer Clear Color")
                .setApplicationVersion(VK_MAKE_API_VERSION(0, 1, 0, 0))
                .setPEngineName("No Engine")
                .setEngineVersion(VK_MAKE_API_VERSION(0, 1, 0, 0))
                .setApiVersion(VK_API_VERSION_1_3);

            vk::InstanceCreateInfo createInfo{};
            createInfo.setPApplicationInfo(&appInfo).setPEnabledExtensionNames(enabledExtensions);

            instance = vk::createInstance(createInfo);
            VULKAN_HPP_DEFAULT_DISPATCHER.init(instance);
        }

        void createSurface()
        {
            VkSurfaceKHR rawSurface = VK_NULL_HANDLE;
            if (glfwCreateWindowSurface(
                    static_cast<VkInstance>(instance), window, nullptr, &rawSurface) != VK_SUCCESS)
            {
                throw std::runtime_error("failed to create window surface");
            }

            surface = rawSurface;
        }

        void pickPhysicalDevice()
        {
            const auto devices = instance.enumeratePhysicalDevices();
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
                throw std::runtime_error("failed to find a suitable GPU");
            }
        }

        void createLogicalDevice()
        {
            const QueueFamilyIndices indices = findQueueFamilies(physicalDevice);
            std::set<uint32_t> uniqueQueueFamilies = {
                indices.graphicsFamily.value(),
                indices.presentFamily.value(),
            };

            std::vector<vk::DeviceQueueCreateInfo> queueCreateInfos;
            queueCreateInfos.reserve(uniqueQueueFamilies.size());

            constexpr float queuePriority = 1.0f;
            for (uint32_t familyIndex : uniqueQueueFamilies)
            {
                queueCreateInfos.emplace_back(
                    vk::DeviceQueueCreateFlags{},
                    familyIndex,
                    1,
                    &queuePriority);
            }

            vk::PhysicalDeviceFeatures deviceFeatures{};

            vk::DeviceCreateInfo createInfo{};
            createInfo.setQueueCreateInfos(queueCreateInfos)
                .setPEnabledFeatures(&deviceFeatures)
                .setPEnabledExtensionNames(kRequiredDeviceExtensions);

            device = physicalDevice.createDevice(createInfo);
            VULKAN_HPP_DEFAULT_DISPATCHER.init(device);

            graphicsQueue = device.getQueue(indices.graphicsFamily.value(), 0);
            presentQueue = device.getQueue(indices.presentFamily.value(), 0);
        }

        void createAllocator()
        {
            VmaVulkanFunctions vulkanFunctions{};
            vulkanFunctions.vkGetInstanceProcAddr = vkGetInstanceProcAddrFn;
            vulkanFunctions.vkGetDeviceProcAddr = vkGetDeviceProcAddrFn;

            VmaAllocatorCreateInfo createInfo{};
            createInfo.instance = static_cast<VkInstance>(instance);
            createInfo.physicalDevice = static_cast<VkPhysicalDevice>(physicalDevice);
            createInfo.device = static_cast<VkDevice>(device);
            createInfo.vulkanApiVersion = VK_API_VERSION_1_3;
            createInfo.pVulkanFunctions = &vulkanFunctions;

            if (vmaCreateAllocator(&createInfo, &allocator) != VK_SUCCESS)
            {
                throw std::runtime_error("failed to create VMA allocator");
            }
        }

        void createSwapchain()
        {
            const SwapchainSupportDetails supportDetails = querySwapchainSupport(physicalDevice);
            const vk::SurfaceFormatKHR surfaceFormat = chooseSwapSurfaceFormat(supportDetails.formats);
            const vk::PresentModeKHR presentMode = choosePresentMode(supportDetails.presentModes);
            const vk::Extent2D extent = chooseSwapExtent(supportDetails.capabilities);

            uint32_t imageCount = supportDetails.capabilities.minImageCount + 1;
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

            vk::SwapchainCreateInfoKHR createInfo{};
            createInfo.setSurface(surface)
                .setMinImageCount(imageCount)
                .setImageFormat(surfaceFormat.format)
                .setImageColorSpace(surfaceFormat.colorSpace)
                .setImageExtent(extent)
                .setImageArrayLayers(1)
                .setImageUsage(vk::ImageUsageFlagBits::eTransferDst)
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

            swapchain = device.createSwapchainKHR(createInfo);
            swapchainImages = device.getSwapchainImagesKHR(swapchain);
            swapchainImageFormat = surfaceFormat.format;
            swapchainExtent = extent;
            imagesInFlight.assign(swapchainImages.size(), vk::Fence{});
        }

        void createCommandPool()
        {
            const QueueFamilyIndices queueFamilyIndices = findQueueFamilies(physicalDevice);

            vk::CommandPoolCreateInfo poolInfo{};
            poolInfo.setFlags(vk::CommandPoolCreateFlagBits::eResetCommandBuffer)
                .setQueueFamilyIndex(queueFamilyIndices.graphicsFamily.value());

            commandPool = device.createCommandPool(poolInfo);
        }

        void createCommandBuffers()
        {
            vk::CommandBufferAllocateInfo allocateInfo{};
            allocateInfo.setCommandPool(commandPool)
                .setLevel(vk::CommandBufferLevel::ePrimary)
                .setCommandBufferCount(kMaxFramesInFlight);

            commandBuffers = device.allocateCommandBuffers(allocateInfo);
        }

        void createSyncObjects()
        {
            imageAvailableSemaphores.resize(kMaxFramesInFlight);
            renderFinishedSemaphores.resize(kMaxFramesInFlight);
            inFlightFences.resize(kMaxFramesInFlight);

            vk::SemaphoreCreateInfo semaphoreInfo{};
            vk::FenceCreateInfo fenceInfo{};
            fenceInfo.setFlags(vk::FenceCreateFlagBits::eSignaled);

            for (uint32_t i = 0; i < kMaxFramesInFlight; ++i)
            {
                imageAvailableSemaphores[i] = device.createSemaphore(semaphoreInfo);
                renderFinishedSemaphores[i] = device.createSemaphore(semaphoreInfo);
                inFlightFences[i] = device.createFence(fenceInfo);
            }
        }

        void mainLoop()
        {
            while (glfwWindowShouldClose(window) == GLFW_FALSE)
            {
                glfwPollEvents();
                drawFrame();
            }

            static_cast<void>(device.waitIdle());
        }

        void drawFrame()
        {
            static_cast<void>(device.waitForFences(
                inFlightFences[currentFrame],
                VK_TRUE,
                std::numeric_limits<uint64_t>::max()));

            const auto acquireResult = device.acquireNextImageKHR(
                swapchain,
                std::numeric_limits<uint64_t>::max(),
                imageAvailableSemaphores[currentFrame],
                vk::Fence{});

            if (acquireResult.result == vk::Result::eErrorOutOfDateKHR)
            {
                recreateSwapchain();
                return;
            }
            if (acquireResult.result != vk::Result::eSuccess &&
                acquireResult.result != vk::Result::eSuboptimalKHR)
            {
                throw std::runtime_error("failed to acquire swapchain image");
            }

            const uint32_t imageIndex = acquireResult.value;
            if (imagesInFlight[imageIndex])
            {
                static_cast<void>(device.waitForFences(
                    imagesInFlight[imageIndex],
                    VK_TRUE,
                    std::numeric_limits<uint64_t>::max()));
            }
            imagesInFlight[imageIndex] = inFlightFences[currentFrame];

            static_cast<void>(device.resetFences(inFlightFences[currentFrame]));
            recordCommandBuffer(commandBuffers[currentFrame], imageIndex);

            constexpr std::array<vk::PipelineStageFlags, 1> waitStages = {
                vk::PipelineStageFlagBits::eTransfer,
            };

            vk::SubmitInfo submitInfo{};
            submitInfo.setWaitSemaphores(imageAvailableSemaphores[currentFrame])
                .setWaitDstStageMask(waitStages)
                .setCommandBuffers(commandBuffers[currentFrame])
                .setSignalSemaphores(renderFinishedSemaphores[currentFrame]);

            graphicsQueue.submit(submitInfo, inFlightFences[currentFrame]);

            vk::PresentInfoKHR presentInfo{};
            presentInfo.setWaitSemaphores(renderFinishedSemaphores[currentFrame])
                .setSwapchains(swapchain)
                .setImageIndices(imageIndex);

            const vk::Result presentResult = presentQueue.presentKHR(presentInfo);
            if (presentResult == vk::Result::eErrorOutOfDateKHR ||
                presentResult == vk::Result::eSuboptimalKHR || framebufferResized)
            {
                framebufferResized = false;
                recreateSwapchain();
            }
            else if (presentResult != vk::Result::eSuccess)
            {
                throw std::runtime_error("failed to present swapchain image");
            }

            currentFrame = (currentFrame + 1) % kMaxFramesInFlight;
        }

        void recordCommandBuffer(vk::CommandBuffer commandBuffer, uint32_t imageIndex)
        {
            commandBuffer.reset();

            vk::CommandBufferBeginInfo beginInfo{};
            commandBuffer.begin(beginInfo);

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

            commandBuffer.end();
        }

        void recreateSwapchain()
        {
            int width = 0;
            int height = 0;
            while (width == 0 || height == 0)
            {
                glfwGetFramebufferSize(window, &width, &height);
                glfwWaitEvents();
            }

            static_cast<void>(device.waitIdle());
            cleanupSwapchain();
            createSwapchain();
        }

        void cleanupSwapchain()
        {
            if (swapchain)
            {
                device.destroySwapchainKHR(swapchain);
                swapchain = nullptr;
            }

            swapchainImages.clear();
            imagesInFlight.clear();
        }

        void cleanup()
        {
            cleanupSwapchain();

            for (size_t i = 0; i < imageAvailableSemaphores.size(); ++i)
            {
                device.destroySemaphore(renderFinishedSemaphores[i]);
                device.destroySemaphore(imageAvailableSemaphores[i]);
                device.destroyFence(inFlightFences[i]);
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
            }

            if (surface)
            {
                instance.destroySurfaceKHR(surface);
            }

            if (instance)
            {
                instance.destroy();
            }

            if (window != nullptr)
            {
                glfwDestroyWindow(window);
                window = nullptr;
            }
            glfwTerminate();
        }

        bool isDeviceSuitable(vk::PhysicalDevice candidate) const
        {
            const QueueFamilyIndices indices = findQueueFamilies(candidate);
            const bool extensionsSupported = checkDeviceExtensionSupport(candidate);

            bool swapchainAdequate = false;
            if (extensionsSupported)
            {
                const SwapchainSupportDetails supportDetails = querySwapchainSupport(candidate);
                swapchainAdequate =
                    !supportDetails.formats.empty() && !supportDetails.presentModes.empty();
            }

            return indices.isComplete() && extensionsSupported && swapchainAdequate;
        }

        QueueFamilyIndices findQueueFamilies(vk::PhysicalDevice candidate) const
        {
            QueueFamilyIndices indices;
            const auto queueFamilies = candidate.getQueueFamilyProperties();

            for (uint32_t i = 0; i < queueFamilies.size(); ++i)
            {
                if (queueFamilies[i].queueFlags & vk::QueueFlagBits::eGraphics)
                {
                    indices.graphicsFamily = i;
                }

                if (candidate.getSurfaceSupportKHR(i, surface))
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

        bool checkDeviceExtensionSupport(vk::PhysicalDevice candidate) const
        {
            const auto availableExtensions = candidate.enumerateDeviceExtensionProperties();
            std::set<std::string> requiredExtensions(
                kRequiredDeviceExtensions.begin(),
                kRequiredDeviceExtensions.end());

            for (const auto &extension : availableExtensions)
            {
                requiredExtensions.erase(extension.extensionName);
            }

            return requiredExtensions.empty();
        }

        SwapchainSupportDetails querySwapchainSupport(vk::PhysicalDevice candidate) const
        {
            SwapchainSupportDetails details;
            details.capabilities = candidate.getSurfaceCapabilitiesKHR(surface);
            details.formats = candidate.getSurfaceFormatsKHR(surface);
            details.presentModes = candidate.getSurfacePresentModesKHR(surface);
            return details;
        }

        vk::SurfaceFormatKHR chooseSwapSurfaceFormat(
            const std::vector<vk::SurfaceFormatKHR> &availableFormats) const
        {
            for (const auto &availableFormat : availableFormats)
            {
                if (availableFormat.format == vk::Format::eB8G8R8A8Srgb &&
                    availableFormat.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear)
                {
                    return availableFormat;
                }
            }

            return availableFormats.front();
        }

        vk::PresentModeKHR choosePresentMode(
            const std::vector<vk::PresentModeKHR> &availablePresentModes) const
        {
            for (const auto presentMode : availablePresentModes)
            {
                if (presentMode == vk::PresentModeKHR::eMailbox)
                {
                    return presentMode;
                }
            }

            return vk::PresentModeKHR::eFifo;
        }

        vk::Extent2D chooseSwapExtent(const vk::SurfaceCapabilitiesKHR &capabilities) const
        {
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
        }
    };
} // namespace

int main()
{
    try
    {
        ClearColorApp app;
        app.run();
    }
    catch (const std::exception &exception)
    {
        std::cerr << exception.what() << '\n';
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
