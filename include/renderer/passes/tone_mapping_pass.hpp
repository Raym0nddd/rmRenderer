#pragma once

#include "renderer/passes/pass_resource_binding.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"

#include <cstdint>
#include <vector>

namespace rmRenderer
{
    class ToneMappingPass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            uint32_t frameCount = 0;
            PipelineRenderingConfig renderingConfig{};
            bool encodeOutputSrgbInShader = false;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            PassImageBinding input;
            PassColorAttachmentBinding output;
            float exposureEV = 0.0f;
        };

        void setup(const SetupInfo &setupInfo);
        void record(const RecordInfo &recordInfo);
        void rebuildPipeline(
            const PipelineRenderingConfig &renderingConfig,
            bool encodeOutputSrgbInShader);
        void invalidateInputDescriptorCache();
        void cleanup();

    private:
        struct PushConstants
        {
            float exposureEV = 0.0f;
            uint32_t encodeOutputSrgb = 0;
        };

        static_assert(sizeof(PushConstants) == 8);

        void createDescriptorResources();
        void createInputDescriptorSets(uint32_t frameCount);
        void updateInputDescriptor(
            uint32_t frameIndex,
            const PassImageBinding &input);
        void createPipeline();

        vk::Device device = nullptr;
        PipelineRenderingConfig renderingConfig{};
        bool encodeOutputSrgbInShader = false;

        vk::Sampler hdrSampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::DescriptorSet> descriptorSets;
        std::vector<vk::ImageView> descriptorImageViews;

        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
