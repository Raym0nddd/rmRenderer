#pragma once

#include "IBL/ibl.hpp"
#include "renderer/passes/sssr_pass.hpp"

namespace rmRenderer
{
    class ReflectionCompositePass
    {
    public:
        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            PassImageBinding baseColor;
            PassImageBinding depth;
            PassImageBinding surface;
            PassImageBinding specularResponse;
            PassImageBinding reflection;
            PassImageBinding rayLength;
            PassImageBinding output;
        };

        void setup(vk::Device device, VmaAllocator allocator, uint32_t frameCount,
            const IBLResource &ibl);
        void writeFrameData(uint32_t frameIndex, const ReflectionFrameData &data);
        void recordPrepareOpaqueRadiance(const RecordInfo &info);
        void record(const RecordInfo &info);
        void cleanup();

    private:
        void dispatch(const RecordInfo &info, bool prepareSource);
        struct FrameData
        {
            GPUBuffer uniform;
            void *mapped = nullptr;
            std::array<vk::DescriptorSet, 2> sets{};
        };
        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        IBLResource ibl{};
        vk::Sampler sampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::PipelineLayout pipelineLayout = nullptr;
        vk::Pipeline pipeline = nullptr;
        std::vector<FrameData> frames;
    };
}
