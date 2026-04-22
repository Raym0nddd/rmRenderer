#pragma once

// use RM_ASSERT and LOG_ERROR instead of that of vulkan.hpp
#define VULKAN_HPP_NO_EXCEPTIONS
#define VULKAN_HPP_ASSERT_ON_RESULT(...) ((void)0)
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1

#include <vulkan/vulkan.hpp>
#include <GLFW/glfw3.h>
#include <vma/vk_mem_alloc.h>

#include <functional>
#include <vector>
#include <optional>
#include <array>

namespace rmRenderer
{
    class VulkanManager
    {
    public:
        VulkanManager() = default;
        VulkanManager(VulkanManager const &) = delete;
        VulkanManager(VulkanManager &&) = delete;
        ~VulkanManager() = default;

        static VulkanManager &getManager();

        void init(GLFWwindow *window);
        void cleanup();
        void waitIdle();
        GLFWwindow *getWindow() const { return window; }
        vk::Device getDevice() const { return device; }
        VmaAllocator getAllocator() const { return allocator; }
        vk::CommandPool getCommandPool() const { return commandPool; }
        vk::SwapchainKHR getSwapchain() const { return swapchain; }
        std::vector<vk::Image> getSwapchainImages() const { return swapchainImages; }
        std::vector<vk::ImageView> getSwapchainImageViews() const { return swapchainImageViews; }

        void registerCreateSwapchainCallback(std::function<void()> func) { onSwapchainCreated.push_back(func); }
        void registerDestroySwapchainCallback(std::function<void()> func) { onSwapchainDestroyed.push_back(func); }
        void registerCreateDeviceCallback(std::function<void()> func) { onDeviceCreated.push_back(func); }
        void registerDestroyDeviceCallback(std::function<void()> func) { onDeviceDestroyed.push_back(func); }

        // rendering loop
        uint32_t swapImage(vk::Semaphore waitSemaphore);
        void presentImage(vk::PresentInfoKHR presentInfo);
        vk::Result submitCmd(vk::SubmitInfo submitInfo, vk::Fence fence);

    private:
        // layers
        constexpr static auto DesiredValidationLayers = std::to_array({
#ifndef NDEBUG
            "VK_LAYER_KHRONOS_validation",
#endif
        });
        // extensions
        constexpr static auto DesiredInstanceExtensions = std::to_array({
#ifndef NDEBUG
            VK_EXT_DEBUG_UTILS_EXTENSION_NAME, // for debug messenger
            // VK_KHR_SURFACE_EXTENSION_NAME
            // "VK_KHR_win32_surface"
#endif
        });
        constexpr static auto DesiredDeviceExtensions = std::to_array({
            VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        });

        // initialize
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
        vk::Device device;
        vk::Queue graphicsQueue;
        vk::Queue presentQueue;

        // swapchain
        vk::SwapchainKHR swapchain;
        vk::SwapchainKHR oldSwapchain; // for swapchain recreation
        std::vector<vk::Image> swapchainImages;
        std::vector<vk::ImageView> swapchainImageViews;
        vk::Format swapchainImageFormat = vk::Format::eUndefined;
        vk::Extent2D swapchainExtent;

        // command buffer pool
        vk::CommandPool commandPool;

        // VMA allocator
        VmaAllocator allocator = VK_NULL_HANDLE;

        // callbacks
        std::vector<std::function<void()>> onSwapchainCreated;
        std::vector<std::function<void()>> onSwapchainDestroyed;
        std::vector<std::function<void()>> onDeviceCreated;
        std::vector<std::function<void()>> onDeviceDestroyed;

        // util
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

        QueueFamilyIndices findQueueFamilies(vk::PhysicalDevice device) const;
        SwapchainSupportDetails querySwapchainSupport(vk::PhysicalDevice device) const;
        vk::ShaderModule createShaderModule(const char *filePath, const char *entry);

        static void executeCallbacks(const std::vector<std::function<void()>> &callbacks);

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
