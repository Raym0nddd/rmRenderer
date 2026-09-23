#pragma once

#include "light/light.hpp"
#include "render_scene.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/scene_draw_list.hpp"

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
            ShadowResources *shadowResources = nullptr;
            vk::DescriptorSetLayout materialDescriptorSetLayout = nullptr;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            std::span<const DirectionalLight> directionalLights;
            std::span<const PointLight> pointLights;
            std::span<const SpotLight> spotLights;
            const RenderSceneInput *scene = nullptr;
            const SceneDrawBucket *opaqueDraws = nullptr;
            const SceneDrawBucket *maskedDraws = nullptr;
            vk::DescriptorSet materialDescriptorSet = nullptr;
        };

        void setup(const SetupInfo &setupInfo);
        void record(const RecordInfo &recordInfo);
        void cleanup();

    private:
        struct alignas(16) PushConstants
        {
            glm::mat4 lightViewProjectionModel{1.0f};
            uint32_t materialIndex = 0;
            uint32_t padding[3]{};
        };

        static_assert(sizeof(PushConstants) == 80);

        void createPipelines();
        void createPipeline(
            bool masked,
            GraphicsPipeline &outPipeline,
            const char *debugName);
        void recordDirectionalShadows(
            const RecordInfo &recordInfo);
        void recordPointShadows(
            const RecordInfo &recordInfo);
        void recordSpotShadows(
            const RecordInfo &recordInfo);
        void recordSingleShadow(
            vk::CommandBuffer commandBuffer,
            GPUShadowMapResource &resource,
            uint32_t layerIndex,
            vk::ImageView attachmentView,
            vk::Extent2D extent,
            const ShadowSettings &settings,
            const glm::mat4 &lightViewProj,
            std::string_view debugLabel,
            const RecordInfo &recordInfo);
        void recordShadowCasters(
            vk::CommandBuffer commandBuffer,
            const glm::mat4 &lightViewProj,
            const RecordInfo &recordInfo);
        void recordDrawBucket(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout pipelineLayout,
            const glm::mat4 &lightViewProj,
            const SceneDrawBucket &drawBucket);
        void transitionShadowLayer(
            vk::CommandBuffer commandBuffer,
            GPUShadowMapResource &resource,
            uint32_t layerIndex,
            vk::ImageLayout newLayout);

        vk::Device device = nullptr;
        ShadowResources *shadowResources = nullptr;
        vk::DescriptorSetLayout materialDescriptorSetLayout = nullptr;
        GraphicsPipeline opaquePipeline;
        GraphicsPipeline maskPipeline;
    };
} // namespace rmRenderer
