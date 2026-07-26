#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "render_scene.hpp"
#include "renderer/base_renderer.hpp"
#include "renderer/passes/forward_lighting_pass.hpp"
#include "renderer/passes/shadow_pass.hpp"
#include "renderer/passes/skybox_pass.hpp"
#include "renderer/passes/tone_mapping_pass.hpp"

#include <vector>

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
        struct ForwardColorTarget
        {
            vk::Image image = nullptr;
            vk::ImageView view = nullptr;
            VmaAllocation allocation = nullptr;
            vk::ImageLayout layout = vk::ImageLayout::eUndefined;
        };

        struct ForwardDepthTarget
        {
            vk::Image image = nullptr;
            vk::ImageView view = nullptr;
            VmaAllocation allocation = nullptr;
        };

        static constexpr vk::Format ForwardColorFormat =
            vk::Format::eR16G16B16A16Sfloat;
        static constexpr vk::Format ForwardDepthFormat = vk::Format::eD32Sfloat;

        void createForwardTargets();
        void destroyForwardTargets();
        void createForwardColorTargets();
        void destroyForwardColorTargets();
        void createForwardDepthTargets();
        void destroyForwardDepthTargets();
        std::vector<vk::ImageView> getForwardColorTargetViews() const;
        void rebuildFormatDependentPipelines();
        vk::PipelineStageFlags getImageAvailableWaitStage() const override;

        Camera camera;
        RenderSceneInput renderSceneInput;
        LightingResources &lightResources;
        ShadowResources &shadowResources;

        IBL ibl;
        IBLResource iblResource{};
        std::vector<ForwardColorTarget> colorTargets;
        std::vector<ForwardDepthTarget> depthTargets;

        ShadowPass shadowPass;
        ForwardLightingPass lightingPass;
        SkyboxPass skyboxPass;
        ToneMappingPass toneMappingPass;
        bool passesInitialized = false;

        IdAllocator::Id createForwardResourceCallbackId =
            IdAllocator::InvalidId;
        IdAllocator::Id destroyForwardResourceCallbackId =
            IdAllocator::InvalidId;
    };
} // namespace rmRenderer
