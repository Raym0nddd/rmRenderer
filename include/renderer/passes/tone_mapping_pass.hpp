#pragma once

#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace rmRenderer
{
    class ToneMappingPass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            PipelineRenderingConfig renderingConfig{};
            bool encodeOutputSrgbInShader = false;
            std::span<const vk::ImageView> hdrInputViews{};
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t inputIndex = 0;
            vk::Extent2D extent{};
            float exposureEV = 0.0f;
        };

        void setup(const SetupInfo &setupInfo);
        void record(const RecordInfo &recordInfo);
        void rebuildInputDescriptors(
            std::span<const vk::ImageView> hdrInputViews);
        void releaseInputDescriptors();
        void rebuildOutput(
            const PipelineRenderingConfig &renderingConfig,
            bool encodeOutputSrgbInShader);
        void cleanup();

    private:
        struct PushConstants
        {
            float exposureEV = 0.0f;
            uint32_t encodeOutputSrgb = 0;
        };

        static_assert(sizeof(PushConstants) == 8);

        void createDescriptorResources();
        void createInputDescriptorSets(
            std::span<const vk::ImageView> hdrInputViews);
        void createPipeline();

        vk::Device device = nullptr;
        PipelineRenderingConfig renderingConfig{};
        bool encodeOutputSrgbInShader = false;

        vk::Sampler hdrSampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::DescriptorSet> descriptorSets;

        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
