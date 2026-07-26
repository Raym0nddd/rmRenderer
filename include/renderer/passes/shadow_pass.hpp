#pragma once

#include "light/light.hpp"
#include "render_scene.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"

#include <span>
#include <string_view>

namespace rmRenderer
{
    class ShadowResources;

    class ShadowPass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            RenderSceneInput renderSceneInput{};
            ShadowResources *shadowResources = nullptr;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            std::span<const DirectionalLight> directionalLights;
            std::span<const PointLight> pointLights;
            std::span<const SpotLight> spotLights;
        };

        void setup(const SetupInfo &setupInfo);
        void record(const RecordInfo &recordInfo);
        void cleanup();

    private:
        struct alignas(16) PushConstants
        {
            glm::mat4 model{1.0f};
            glm::mat4 lightViewProj{1.0f};
        };

        void createPipeline();
        void recordDirectionalShadows(
            vk::CommandBuffer commandBuffer,
            std::span<const DirectionalLight> directionalLights);
        void recordPointShadows(
            vk::CommandBuffer commandBuffer,
            std::span<const PointLight> pointLights);
        void recordSpotShadows(
            vk::CommandBuffer commandBuffer,
            std::span<const SpotLight> spotLights);
        void recordSingleShadow(
            vk::CommandBuffer commandBuffer,
            GPUShadowMapResource &resource,
            uint32_t layerIndex,
            vk::ImageView attachmentView,
            vk::Extent2D extent,
            const ShadowSettings &settings,
            const glm::mat4 &lightViewProj,
            std::string_view debugLabel);
        void recordShadowCasters(vk::CommandBuffer commandBuffer, const glm::mat4 &lightViewProj);
        void transitionShadowLayer(
            vk::CommandBuffer commandBuffer,
            GPUShadowMapResource &resource,
            uint32_t layerIndex,
            vk::ImageLayout newLayout);

        vk::Device device = nullptr;
        RenderSceneInput renderSceneInput{};
        ShadowResources *shadowResources = nullptr;
        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
