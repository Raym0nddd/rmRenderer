#pragma once

#include "base_renderer.hpp"
#include "camera.hpp"

namespace rmRenderer
{
    class ForwardRenderer : public Renderer
    {
    public:
        ForwardRenderer() = default;
        ~ForwardRenderer() override = default;

        void setup() override;
        void recordCmd(vk::CommandBuffer commandBuffer, uint32_t imageIndex) override;
        void drawFrame() override;
        void cleanup() override;

    private:
        struct UBOHandle
        {
            vk::Buffer buffer;
            VmaAllocation ubAlloc;
            vk::DescriptorSet descriptorSet;
            void* mappedPtr = nullptr;
        };

        void createDepthResources();
        void cleanupDepthResources();
        void createGraphicsPipeline();

        vk::ShaderModule forward_vert;
        vk::ShaderModule forward_frag;
        Camera camera;

        vk::Buffer vertexBuffer, indexBuffer;
        VmaAllocation vbAlloc, ibAlloc;

        UBOHandle uboHandles[MaxFramesInFlight];

        vk::DescriptorSetLayout descriptorSetLayout;
        vk::DescriptorPool descriptorPool;

        vk::Pipeline pipeline_rect;
        vk::PipelineLayout pipelineLayout_rect;

        vk::Image depthImage;
        vk::ImageView depthImageView;
        VmaAllocation depthImageAlloc;

        IdAllocator::Id createDepthRescoureCallbackId;
        IdAllocator::Id destroyDepthResourceCallbackId;
    };
} // namespace rmRenderer
