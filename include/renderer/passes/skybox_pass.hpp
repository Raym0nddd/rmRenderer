#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"

namespace rmRenderer
{
    class SkyboxPass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            PipelineRenderingConfig renderingConfig{};
            IBLResource iblResource{};
        };

        void setup(const SetupInfo &setupInfo);
        void record(vk::CommandBuffer commandBuffer, const Camera &camera);
        void rebuildPipeline(const PipelineRenderingConfig &renderingConfig);
        void cleanup();

    private:
        struct PushConstants
        {
            glm::mat4 invView{1.0f};
            glm::mat4 invProjection{1.0f};
        };

        void createDescriptorResources();
        void createPipeline();

        vk::Device device = nullptr;
        PipelineRenderingConfig renderingConfig{};
        IBLResource iblResource{};

        vk::DescriptorPool descriptorPool = nullptr;
        vk::DescriptorSet descriptorSet = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
