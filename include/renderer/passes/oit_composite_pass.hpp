#pragma once

#include "renderer/passes/pass_resource_binding.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"
#include "renderer/transparency.hpp"

#include <array>
#include <vector>

namespace rmRenderer
{
    class OitCompositePass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            uint32_t frameCount = 0;
            PipelineRenderingConfig renderingConfig{};
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            PassImageBinding accumulation;
            PassImageBinding revealage;
            PassColorAttachmentBinding hdrOutput;
            PassColorAttachmentBinding reactiveOutput;
            WboitDebugView debugView = WboitDebugView::None;
        };

        void setup(const SetupInfo &setupInfo);
        void record(const RecordInfo &recordInfo);
        void rebuildPipeline(const PipelineRenderingConfig &config);
        void invalidateInputDescriptorCache();
        void cleanup();

    private:
        void createDescriptorResources(uint32_t frameCount);
        void updateInputDescriptors(const RecordInfo &recordInfo);
        void createPipeline();

        vk::Device device = nullptr;
        PipelineRenderingConfig renderingConfig{};
        vk::Sampler colorSampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::DescriptorSet> descriptorSets;
        std::vector<std::array<vk::ImageView, 2>> descriptorImageViews;
        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
