#pragma once

#include "base_renderer.hpp"
#include "camera.hpp"
#include "IBL/ibl.hpp"
#include "render_scene.hpp"

namespace rmRenderer
{
    class LightingResources;
    class ShadowResources;

    class ForwardRenderer : public Renderer
    {
    public:
        ForwardRenderer(
            RenderSceneInput renderSceneInput,
            LightingResources &lightResources,
            ShadowResources &shadowResources)
            : renderSceneInput(renderSceneInput),
              lightResources(lightResources),
              shadowResources(shadowResources)
        {
        }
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

        void createDescriptorSetLayout();
        void createDescriptorSet();
        bool createIBLDescriptorSet();
        void createGraphicsPipeline();

        void recordShadowCasters(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout shadowPipelineLayout,
            const glm::mat4 &lightViewProj);

        void createSkyboxPipeline();

        vk::ShaderModule forward_vert;
        vk::ShaderModule forward_frag;
        Camera camera;

        RenderSceneInput renderSceneInput;
        LightingResources &lightResources;
        ShadowResources &shadowResources;

        UBOHandle uboHandles[MaxFramesInFlight];

        vk::DescriptorSet globalDescriptorSet;
        vk::DescriptorSet iblDescriptorSet;

        // TODO: tidy the descriptor pool
        vk::DescriptorSetLayout globalDescriptorSetLayout;
        vk::DescriptorPool globalDescriptorPool;
        vk::DescriptorSetLayout uboDescriptorSetLayout;
        vk::DescriptorPool uboDescriptorPool;
        vk::DescriptorSetLayout iblDescriptorSetLayout;
        vk::DescriptorPool iblDescriptorPool;

        IBL ibl;
        IBLResource iblResource;
        vk::DescriptorPool skyboxDescriptorPool;
        vk::DescriptorSet skyboxDescriptorSet;
        vk::DescriptorSetLayout skyboxDescriptorSetLayout;
        vk::PipelineLayout skyboxPipelineLayout;
        vk::Pipeline skyboxPipeline;

        vk::Pipeline pipeline_rect;
        vk::PipelineLayout pipelineLayout_rect;

        vk::Image depthImage;
        vk::ImageView depthImageView;
        VmaAllocation depthImageAlloc;

        IdAllocator::Id createDepthRescoureCallbackId;
        IdAllocator::Id destroyDepthResourceCallbackId;
    };
} // namespace rmRenderer
