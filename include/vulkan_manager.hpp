#pragma once

#include "macro.hpp"
#include "util/id_allocator.hpp"
#include "util/debug_utils.hpp"
#include "util/singleton_template.hpp"

#include "my_vulkan.hpp"
#include <GLFW/glfw3.h>
#include <vma/vk_mem_alloc.h>
#include <functional>
#include <vector>
#include <unordered_map>
#include <optional>
#include <array>

namespace rmRenderer
{
    enum class QueueType
    {
        Graphics,
        Present,
        Transfer,
        Compute,    // use graphics queue
    };

    class VulkanManager : public Singleton<VulkanManager>
    {
    public:
        void init(GLFWwindow *window);
        void initHeadless();
        void cleanup();
        void waitIdle();
        GLFWwindow *getWindow() const { return window; }
        vk::Instance getVkInstance() const { return instance; }
        uint64_t getSwapchainGeneration() const { return swapchainGeneration; }
        vk::PhysicalDevice getPhysicalDevice() const { return physicalDevice; }
        uint32_t getApiVersion() const { return vkApiVersion; }
        uint32_t getGraphicsQueueFamilyIndex() const
        {
            return selectedQueueFamilies.graphicsFamily.value();
        }
        vk::Device getDevice() const { return device; }
        VmaAllocator getAllocator() const { return allocator; }
        vk::CommandPool getCommandPool() const { return commandPool; }
        vk::CommandPool getTransferCommandPool() const { return transferCommandPool; }
        vk::SwapchainKHR getSwapchain() const { return swapchain; }
        std::vector<vk::Image> getSwapchainImages() const { return swapchainImages; }
        std::vector<vk::ImageView> getSwapchainImageViews() const { return swapchainImageViews; }
        vk::Format getSwapchainImageFormat() const { return swapchainImageFormat; }
        vk::ColorSpaceKHR getSwapchainColorSpace() const { return swapchainColorSpace; }
        vk::Extent2D getSwapchainExtent() const { return swapchainExtent; }
        vk::Queue getGraphicsQueue() const { return graphicsQueue; }
        vk::Queue getPresentQueue() const { return presentQueue; }
        vk::Queue getTransferQueue() const { return transferQueue; }
        const DebugUtils &getDebugUtils() const { return debugUtils; }

        IdAllocator::Id registerCreateSwapchainCallback(std::function<void()> func);
        IdAllocator::Id registerDestroySwapchainCallback(std::function<void()> func);
        IdAllocator::Id registerCreateDeviceCallback(std::function<void()> func);
        IdAllocator::Id registerDestroyDeviceCallback(std::function<void()> func);
        void unregisterCreateSwapchainCallback(IdAllocator::Id id);
        void unregisterDestroySwapchainCallback(IdAllocator::Id id);
        void unregisterCreateDeviceCallback(IdAllocator::Id id);
        void unregisterDestroyDeviceCallback(IdAllocator::Id id);

        // rendering loop
        vk::ResultValue<uint32_t> acquireSwapchainImage(vk::Semaphore waitSemaphore);
        void presentImage(vk::PresentInfoKHR presentInfo, bool recreateAfterPresent);
        vk::Result submitCmd(vk::SubmitInfo submitInfo, vk::Fence fence);

        // single time operations
        void immediateSubmit(QueueType queueType, std::function<void(vk::CommandBuffer cmd)> func);

        bool isIndependentBlendEnabled() const { return independentBlendEnabled; }
        bool isSampleRateShadingEnabled() const { return sampleRateShadingEnabled; }
        bool isFragmentStoresAndAtomicsEnabled() const { return fragmentStoresAndAtomicsEnabled; }
        bool isPostDepthCoverageEnabled() const { return postDepthCoverageEnabled; }
        vk::PhysicalDeviceLimits getDeviceLimits() const { return physicalDevice.getProperties().limits; }
        vk::PhysicalDeviceDescriptorIndexingProperties getDescriptorIndexingProperties() const
        {
            vk::PhysicalDeviceDescriptorIndexingProperties indexingProperties{};
            vk::PhysicalDeviceProperties2 properties{};
            properties.pNext = &indexingProperties;
            physicalDevice.getProperties2(&properties);
            return indexingProperties;
        }
        uint32_t getMaxColorAttachmentCount() const
        {
            return physicalDevice.getProperties().limits.maxColorAttachments;
        }
        bool validateDepthFormat(vk::Format format) const;
        bool supportsOptimalTilingFeatures(
            vk::Format format,
            vk::FormatFeatureFlags requiredFeatures) const;
        vk::SampleCountFlags getSupportedImageSampleCounts(
            vk::Format format,
            vk::ImageUsageFlags usage) const;
        vk::ShaderModule createShaderModule(const char *filePath, const char *entry = "main");

    private:
        friend class Singleton<VulkanManager>;

        VulkanManager() = default;
        ~VulkanManager() = default;

        // layers
        constexpr static auto DesiredValidationLayers = std::to_array({
#ifndef NDEBUG
            "VK_LAYER_KHRONOS_validation",
#endif
        });
        constexpr static auto DesiredDeviceExtensions = std::to_array({
            VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        });

        // initialize
        void initializeDeviceResources();
        void initDispatchLoader();
        void createInstance();
        void createSurface();
        void pickPhysicalDevice();
        void createLogicalDevice();
        void createAllocator();
        void createSwapchain();
        void createCommandPool();

        void recreateSwapchain();
        void cleanupSwapchain();

        GLFWwindow *window = nullptr;

        PFN_vkGetInstanceProcAddr vkGetInstanceProcAddrFn = nullptr;
        PFN_vkGetDeviceProcAddr vkGetDeviceProcAddrFn = nullptr;

        // Vulkan objects
        uint32_t vkApiVersion = VK_API_VERSION_1_3;
        vk::Instance instance;
        vk::SurfaceKHR surface;
        vk::PhysicalDevice physicalDevice;
        bool independentBlendEnabled = false;
        bool sampleRateShadingEnabled = false;
        bool fragmentStoresAndAtomicsEnabled = false;
        bool postDepthCoverageEnabled = false;
        vk::Device device;
        vk::Queue graphicsQueue;
        vk::Queue presentQueue;
        vk::Queue transferQueue;

        // swapchain
        vk::SwapchainKHR swapchain;
        vk::SwapchainKHR oldSwapchain; // for swapchain recreation
        std::vector<vk::Image> swapchainImages;
        std::vector<vk::ImageView> swapchainImageViews;
        vk::Format swapchainImageFormat = vk::Format::eUndefined;
        vk::ColorSpaceKHR swapchainColorSpace =
            vk::ColorSpaceKHR::eSrgbNonlinear;
        vk::Extent2D swapchainExtent;
        uint64_t swapchainGeneration = 0;

        // command buffer pool
        // TODO: Reconsider command-pool ownership when submission ownership is split.
        vk::CommandPool commandPool;
        vk::CommandPool transferCommandPool;

        // VMA allocator
        VmaAllocator allocator = VK_NULL_HANDLE;

        DebugUtils debugUtils;
        bool debugUtilsExtensionEnabled = false;

        // callbacks
        // TODO: Consolidate callback maps only if another lifecycle event is added.
        std::unordered_map<IdAllocator::Id, std::function<void()>> onSwapchainCreated;
        std::unordered_map<IdAllocator::Id, std::function<void()>> onSwapchainDestroyed;
        std::unordered_map<IdAllocator::Id, std::function<void()>> onDeviceCreated;
        std::unordered_map<IdAllocator::Id, std::function<void()>> onDeviceDestroyed;
        IdAllocator callbackIdAllocator;

        // util
        struct QueueFamilyIndices
        {
            std::optional<uint32_t> graphicsFamily;
            std::optional<uint32_t> presentFamily;
            std::optional<uint32_t> transferFamily;

            bool isComplete(bool requirePresent) const
            {
                return graphicsFamily.has_value() && transferFamily.has_value() &&
                       (!requirePresent || presentFamily.has_value());
            }
        };
        QueueFamilyIndices selectedQueueFamilies;

        struct SwapchainSupportDetails
        {
            vk::SurfaceCapabilitiesKHR capabilities;
            std::vector<vk::SurfaceFormatKHR> formats;
            std::vector<vk::PresentModeKHR> presentModes;
        };

        QueueFamilyIndices findQueueFamilies(vk::PhysicalDevice device) const;
        SwapchainSupportDetails querySwapchainSupport(vk::PhysicalDevice device) const;

        static void executeCallbacks(const std::unordered_map<IdAllocator::Id, std::function<void()>> &callbacks);

#ifndef NDEBUG
        // DEBUG
        vk::DebugUtilsMessengerEXT debugMessenger;
        static VKAPI_ATTR vk::Bool32 VKAPI_CALL debugCallback(
            vk::DebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
            vk::DebugUtilsMessageTypeFlagsEXT messageTypes,
            const vk::DebugUtilsMessengerCallbackDataEXT *pCallbackData,
            void *pUserData);

        void createDebugMessenger();
#endif
    };

} // namespace rmRenderer

