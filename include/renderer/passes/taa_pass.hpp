#pragma once

#include "renderer/anti_aliasing.hpp"
#include "renderer/passes/pass_resource_binding.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace rmRenderer
{
    class TaaPass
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
            PassImageBinding currentColor;
            PassImageBinding motion;
            PassImageBinding depth;
            PassImageBinding previousHistory;
            PassImageBinding previousDepth;
            PassImageBinding reactiveMask;
            PassColorAttachmentBinding output;
            TaaSettings settings{};
            bool historyValid = false;
        };

        void setup(const SetupInfo &setupInfo);
        void record(const RecordInfo &recordInfo);
        void invalidateInputDescriptorCache();
        void cleanup();

    private:
        struct PushConstants
        {
            float inverseWidth = 0.0f;
            float inverseHeight = 0.0f;
            float historyWeight = 0.0f;
            float reactiveStrength = 0.0f;
            uint32_t historyValid = 0;
            uint32_t padding[3]{};
        };

        static_assert(sizeof(PushConstants) == 32);

        void createDescriptorResources();
        void createInputDescriptorSets(uint32_t frameCount);
        void updateInputDescriptors(
            uint32_t frameIndex,
            const RecordInfo &recordInfo);
        void createPipeline();

        vk::Device device = nullptr;
        PipelineRenderingConfig renderingConfig{};

        vk::Sampler linearSampler = nullptr;
        vk::Sampler nearestSampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::DescriptorSet> descriptorSets;
        std::vector<std::array<vk::ImageView, 6>> descriptorImageViews;

        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
