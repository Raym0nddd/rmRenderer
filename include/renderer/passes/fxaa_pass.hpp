#pragma once

#include "renderer/anti_aliasing.hpp"
#include "renderer/passes/pass_resource_binding.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"

#include <cstdint>
#include <vector>

namespace rmRenderer
{
    class FXAAPass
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
            FxaaSettings settings{};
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
            float inverseWidth = 0.0f;
            float inverseHeight = 0.0f;
            float edgeThreshold = 0.0f;
            float edgeThresholdMin = 0.0f;
            float subpixelQuality = 0.0f;
            uint32_t encodeOutputSrgb = 0;
        };

        static_assert(sizeof(PushConstants) == 24);

        void createDescriptorResources();
        void createInputDescriptorSets(uint32_t frameCount);
        void updateInputDescriptor(
            uint32_t frameIndex,
            const PassImageBinding &input);
        void createPipeline();

        vk::Device device = nullptr;
        PipelineRenderingConfig renderingConfig{};
        bool encodeOutputSrgbInShader = false;

        vk::Sampler colorSampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::DescriptorSet> descriptorSets;
        std::vector<vk::ImageView> descriptorImageViews;

        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
