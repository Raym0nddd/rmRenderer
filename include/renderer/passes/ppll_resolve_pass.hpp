#pragma once

#include "renderer/ppll.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"
#include "renderer/transparency.hpp"

#include <vector>

namespace rmRenderer
{
    class PpllResolvePass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            uint32_t frameCount = 0;
            PipelineRenderingConfig renderingConfig{};
            uint32_t maxSortedFragments = 64;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            PpllFrameBinding input;
            PassColorAttachmentBinding hdrOutput;
            PassColorAttachmentBinding reactiveOutput;
            PpllSettings settings{};
        };

        void setup(const SetupInfo &setupInfo);
        void writeFrameResourceDescriptors(uint32_t frameIndex, const PpllFrameBinding &binding);
        void record(const RecordInfo &recordInfo);
        void rebuildPipeline(const PipelineRenderingConfig &config, uint32_t maxSortedFragments);
        void cleanup();

    private:
        struct PushConstants
        {
            uint32_t nodeCapacity;
            uint32_t debugView;
            uint32_t maxTraversalNodes;
            uint32_t inspectedLayer;
        };
        static_assert(sizeof(PushConstants) == 16);
        static_assert(offsetof(PushConstants, inspectedLayer) == 12);
        void createPipeline();

        vk::Device device = nullptr;
        PipelineRenderingConfig renderingConfig{};
        uint32_t maxSortedFragments = 64;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::DescriptorSet> descriptorSets;
        GraphicsPipeline pipeline;
    };
}
