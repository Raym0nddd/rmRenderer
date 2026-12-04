#pragma once

#include "my_vulkan.hpp"
#include "util/id_allocator.hpp"
#include "renderer/anti_aliasing.hpp"

#include <cstdint>

struct ImDrawData;
struct ImGuiContext;

namespace rmRenderer
{
    class ForwardRenderer;

    class RenderDebugPanel
    {
    public:
        RenderDebugPanel() = default;
        ~RenderDebugPanel();
        RenderDebugPanel(const RenderDebugPanel &) = delete;
        RenderDebugPanel &operator=(const RenderDebugPanel &) = delete;

        void setup();
        void beginFrame();
        void drawSettings(ForwardRenderer &renderer);
        ImDrawData *endFrame();
        bool wantsMouse() const;
        bool wantsKeyboard() const;
        void cleanup();

    private:
        void initializeVulkanBackend();
        void refreshSwapchainBackend();

        ImGuiContext *context = nullptr;
        vk::Device device = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::Format backendColorFormat = vk::Format::eUndefined;
        VkFormat backendVkColorFormat = VK_FORMAT_UNDEFINED;
        uint32_t backendImageCount = 0;
        bool glfwBackendInitialized = false;
        bool vulkanBackendInitialized = false;
        bool swapchainAvailable = false;
        bool frameStarted = false;
        bool aaDraftInitialized = false;
        AntiAliasingSettings aaDraft{};
        IdAllocator::Id createSwapchainCallbackId = IdAllocator::InvalidId;
        IdAllocator::Id destroySwapchainCallbackId = IdAllocator::InvalidId;
    };
}
