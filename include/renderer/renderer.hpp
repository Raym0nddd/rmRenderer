#pragma once

#include "renderer/forward_renderer.hpp"
#include "util/id_allocator.hpp"

#include <filesystem>

namespace rmRenderer
{
    class RenderDebugPanel;

    class Renderer
    {
    public:
        Renderer(RenderSceneInput scene, LightingResources &lights, ShadowResources &shadows)
            : forwardRenderer(scene, lights, shadows)
        {
        }

        Renderer(const Renderer &) = delete;
        Renderer &operator=(const Renderer &) = delete;

        void setup();
        void setupOffscreen(vk::Extent2D extent);
        void drawFrame(RenderDebugPanel &panel);
        void drawOffscreenFrame(bool capture);
        void saveOffscreenPng(const std::filesystem::path &path) const;
        void cleanup();

        ForwardRenderer &getForwardRenderer() { return forwardRenderer; }
        static constexpr uint32_t getMaxFramesInFlight() { return MaxFramesInFlight; }
#if RMRENDERER_ENABLE_RDC_DEBUG
        RdcDebugFrameSnapshot getRdcDebugFrameSnapshot(uint64_t applicationFrameIndex) const;
        uint32_t getCurrentSwapchainImageIndex() const { return currentImageIndex; }
#endif

    private:
        struct FrameSlot
        {
            vk::CommandBuffer commandBuffer;
            vk::Fence fence;
        };

        struct OffscreenResources
        {
            GPUImage color;
            GPUBuffer readback;
            void *mappedReadback = nullptr;
            vk::DeviceSize readbackSize = 0;
            bool ready = false;
        };

        void createFrameResources();
        void createSwapchainResources();
        void destroySwapchainResources();
        void createOffscreenResources(vk::Extent2D extent);
        void destroyOffscreenResources();
        void recordOffscreenReadback(vk::CommandBuffer cmd, const PassImageBinding &source);
        void recordPresentTransition(vk::CommandBuffer cmd, const PassImageBinding &source);
        void beginFrameCommands(const FrameSlot &frame);
        void submitFrame(const FrameSlot &frame, vk::SubmitInfo submit);

        ForwardRenderer forwardRenderer;
        bool sceneInitialized = false;
        vk::Device device;
        VmaAllocator allocator = nullptr;
        std::array<FrameSlot, MaxFramesInFlight> frameSlots{};
        uint32_t currentFrame = 0;
        OffscreenResources offscreen;

        std::array<vk::Semaphore, MaxFramesInFlight> imageAvailable{};
        std::vector<vk::Semaphore> renderFinished;
        std::vector<PassImageBinding> swapchainOutputs;
        uint32_t currentImageIndex = 0;
        IdAllocator::Id createCallbackId = IdAllocator::InvalidId;
        IdAllocator::Id destroyCallbackId = IdAllocator::InvalidId;
    };
} // namespace rmRenderer
