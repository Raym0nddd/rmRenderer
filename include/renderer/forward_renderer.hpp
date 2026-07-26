#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "render_scene.hpp"
#include "renderer/base_renderer.hpp"
#include "renderer/passes/forward_lighting_pass.hpp"
#include "renderer/passes/shadow_pass.hpp"
#include "renderer/passes/skybox_pass.hpp"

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
        struct ForwardDepthTarget
        {
            vk::Image image = nullptr;
            vk::ImageView view = nullptr;
            VmaAllocation allocation = nullptr;
        };

        static constexpr vk::Format ForwardDepthFormat = vk::Format::eD32Sfloat;

        void createForwardDepthTargets();
        void destroyForwardDepthTargets();
        void rebuildFormatDependentPipelines();
        vk::PipelineStageFlags getImageAvailableWaitStage() const override;

        Camera camera;
        RenderSceneInput renderSceneInput;
        LightingResources &lightResources;
        ShadowResources &shadowResources;

        IBL ibl;
        IBLResource iblResource{};
        std::vector<ForwardDepthTarget> depthTargets;

        ShadowPass shadowPass;
        ForwardLightingPass lightingPass;
        SkyboxPass skyboxPass;
        bool passesInitialized = false;

        IdAllocator::Id createDepthResourceCallbackId = IdAllocator::InvalidId;
        IdAllocator::Id destroyDepthResourceCallbackId = IdAllocator::InvalidId;
    };
} // namespace rmRenderer
