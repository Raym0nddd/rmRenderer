#pragma once

#include "base_renderer.hpp"
#include "camera.hpp"
#include "IBL/ibl.hpp"

namespace rmRenderer
{
    struct Vertex;
    struct GPUMesh;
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
            void *mappedPtr = nullptr;
        };

        void uploadAllMeshes(
            const std::vector<Vertex> &vertices,
            const std::vector<uint32_t> &indices,
            std::vector<GPUMesh> &gpuMeshes);
        void createGlobalMaterialTableBuffer();

        void createDescriptorSetLayout();
        void createDescriptorSet();
        bool createIBLDescriptorSet();
        void createGraphicsPipeline();

        vk::ShaderModule forward_vert;
        vk::ShaderModule forward_frag;
        Camera camera;

        vk::Buffer vertexBuffer, indexBuffer;
        VmaAllocation vbAlloc, ibAlloc;

        vk::Buffer globalMaterialTableBuffer;
        VmaAllocation globalMaterialTableAlloc;

        UBOHandle uboHandles[MaxFramesInFlight];

        vk::DescriptorSet globalDescriptorSet;
        vk::DescriptorSet iblDescriptorSet;

        vk::DescriptorSetLayout globalDescriptorSetLayout;
        vk::DescriptorPool globalDescriptorPool;
        vk::DescriptorSetLayout uboDescriptorSetLayout;
        vk::DescriptorPool uboDescriptorPool;
        vk::DescriptorSetLayout iblDescriptorSetLayout;
        vk::DescriptorPool iblDescriptorPool;

        IBL ibl;
        IBLResource iblResource;

        vk::Pipeline pipeline_rect;
        vk::PipelineLayout pipelineLayout_rect;

        vk::Image depthImage;
        vk::ImageView depthImageView;
        VmaAllocation depthImageAlloc;

        IdAllocator::Id createDepthRescoureCallbackId;
        IdAllocator::Id destroyDepthResourceCallbackId;
    };
} // namespace rmRenderer
