#pragma once

#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "util/id_allocator.hpp"

#include <vector>

namespace rmRenderer
{
    class Renderer
    {
    public:
        virtual ~Renderer() = default;
        virtual void setup();
        virtual void recordCmd(vk::CommandBuffer commandBuffer, uint32_t imageIndex);
        virtual void drawFrame();
        virtual void cleanup();

        static constexpr uint32_t getMaxFramesInFlight() { return MaxFramesInFlight; }
#if RMRENDERER_ENABLE_RDC_DEBUG
        uint32_t getCurrentFrameInFlightIndex() const { return currentFrame; }
        uint32_t getCurrentSwapchainImageIndex() const { return currentImageIndex; }
#endif

    protected:
        GLFWwindow *window;
        vk::Device device;
        VmaAllocator allocator;

        // command buffers
        std::vector<vk::CommandBuffer> commandBuffers;

        // swapchain
        vk::SwapchainKHR swapchain;
        std::vector<vk::Image> swapchainImages;
        std::vector<vk::ImageView> swapchainImageViews;

        // render loop synchronization
        std::vector<vk::Semaphore> imageAvailableSemaphores;
        std::vector<vk::Semaphore> renderFinishedSemaphores;
        std::vector<vk::Fence> inFlightFences;
        uint32_t currentFrame = 0;

        // frames in flight
        static constexpr uint32_t MaxFramesInFlight = 2;
        uint32_t currentImageIndex = 0;

        // callback handles
        IdAllocator::Id refreshSwapchainResourcesCallbackId =
            IdAllocator::InvalidId;
        IdAllocator::Id createRenderFinishedSemaphoresCallbackId =
            IdAllocator::InvalidId;
        IdAllocator::Id destroyRenderFinishedSemaphoresCallbackId =
            IdAllocator::InvalidId;

        virtual vk::PipelineStageFlags getImageAvailableWaitStage() const;

        void initSwapchainRelatedResources();
        void createCommandBuffers();
        void waitAndResetFences(vk::Fence fence);
        bool checkWindowMinimized();
    };
} // namespace rmRenderer
