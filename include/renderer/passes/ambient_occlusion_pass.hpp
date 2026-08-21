#pragma once

#include "renderer/ambient_occlusion.hpp"
#include "renderer/passes/pass_resource_binding.hpp"
#include "render_resource.hpp"

#include <array>
#include <vector>

namespace rmRenderer
{
    class AmbientOcclusionPass
    {
    public:
        // GTAO uses at most five linear-depth levels; small extents may allocate fewer.
        static constexpr uint32_t MaxDepthMipCount = 5;

        struct SetupInfo
        {
            vk::Device device = nullptr;
            VmaAllocator allocator = nullptr;
            uint32_t frameCount = 0;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            uint32_t noiseIndex = 0;
            PassImageBinding depth;
            PassImageBinding normal;
            PassImageBinding linearDepth;
            std::array<vk::ImageView, MaxDepthMipCount> linearDepthMipViews{};
            uint32_t linearDepthMipCount = 0;
            PassImageBinding rawAo;
            PassImageBinding filteredAo;
            glm::mat4 projection{1.0f};
            glm::mat4 inverseProjection{1.0f};
            GtaoSettings settings{};
        };

        void setup(const SetupInfo &setupInfo);
        void record(const RecordInfo &recordInfo);
        void cleanup();

    private:
        struct alignas(16) UBOData
        {
            glm::mat4 projection{1.0f};
            glm::mat4 inverseProjection{1.0f};
            glm::vec4 viewport{};      // xy: extent, zw: inverse extent
            glm::vec4 params{};        // x: radius, y: falloff start, z: thickness, w: intensity
            glm::uvec4 sampleParams{}; // x: slices, y: steps per slice, z: noise index, w: depth mip count
        };

        static_assert(sizeof(UBOData) == 176);

        struct FrameData
        {
            vk::Buffer buffer = nullptr;
            VmaAllocation allocation = nullptr;
            void *mappedPtr = nullptr;
            vk::DescriptorSet descriptorSet = nullptr;
        };

        struct PushConstants
        {
            uint32_t sourceMip = 0;
            uint32_t destinationMip = 0;
            uint32_t width = 0;
            uint32_t height = 0;
        };

        void createFrameData();
        void createDescriptors();
        vk::Pipeline createComputePipeline(const char *shaderPath);
        void createPipelines();
        void updateDescriptors(const RecordInfo &recordInfo);

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        uint32_t frameCount = 0;
        std::vector<FrameData> frames;
        vk::Sampler nearestSampler = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::PipelineLayout pipelineLayout = nullptr;
        vk::Pipeline preparePipeline = nullptr;
        vk::Pipeline downsamplePipeline = nullptr;
        vk::Pipeline gtaoPipeline = nullptr;
        vk::Pipeline filterPipeline = nullptr;
    };
} // namespace rmRenderer
