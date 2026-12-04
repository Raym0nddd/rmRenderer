#pragma once

#include "renderer/reflections.hpp"
#include "renderer/passes/pass_resource_binding.hpp"
#include "render_resource.hpp"

#include <array>
#include <vector>

namespace rmRenderer
{
    // std140: seven mat4 followed by five 16-byte vectors (528 bytes).
    struct alignas(16) ReflectionFrameData
    {
        glm::mat4 projection{1.0f};
        glm::mat4 inverseProjection{1.0f};
        glm::mat4 view{1.0f};
        glm::mat4 inverseView{1.0f};
        glm::mat4 previousRasterViewProjection{1.0f};
        glm::mat4 previousView{1.0f};
        glm::mat4 previousInverseRasterViewProjection{1.0f};
        glm::vec4 viewport{};
        glm::vec4 traceParams{};
        glm::vec4 denoiseParams{};
        glm::uvec4 frameParams{};
        glm::vec4 environmentParams{};
    };

    class SssrPass
    {
    public:
        enum class Stage : uint32_t
        {
            Trace,
            Reproject,
            Prefilter,
            Resolve,
            Count,
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            Stage stage = Stage::Trace;
            // Bindings 1..12: depth, surface, Hi-Z, opaque radiance, raw,
            // ray length, previous reflection/depth/surface/moments, reprojected, filtered.
            std::array<PassImageBinding, 12> inputs{};
            PassImageBinding radianceOutput;
            PassImageBinding momentsOutput;
            PassImageBinding rayLengthOutput;
        };

        void setup(vk::Device device, VmaAllocator allocator, uint32_t frameCount);
        void writeFrameData(uint32_t frameIndex, const ReflectionFrameData &data);
        void record(const RecordInfo &info);
        void cleanup();

    private:
        struct FrameData
        {
            GPUBuffer uniform;
            void *mapped = nullptr;
            std::array<vk::DescriptorSet, 4> sets{};
        };
        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        vk::Sampler nearestSampler = nullptr;
        vk::Sampler linearSampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::PipelineLayout pipelineLayout = nullptr;
        std::array<vk::Pipeline, 4> pipelines{};
        std::vector<FrameData> frames;
    };
}
