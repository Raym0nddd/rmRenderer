#pragma once

#include "render_scene.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/scene_draw_list.hpp"
#include "renderer/passes/pass_resource_binding.hpp"

#include <array>
#include <span>
#include <vector>

namespace rmRenderer
{
    class DepthNormalPrepass
    {
    public:
        static constexpr uint32_t MaxDepthMipCount = 16;

        struct DepthPyramidRecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            PassImageBinding sourceDepth;
            PassImageBinding pyramid;
            std::array<vk::ImageView, MaxDepthMipCount> mipViews{};
            uint32_t mipCount = 0;
        };

        struct SetupInfo
        {
            vk::Device device = nullptr;
            VmaAllocator allocator = nullptr;
            uint32_t frameCount = 0;
            vk::Format normalFormat = vk::Format::eUndefined;
            vk::Format depthFormat = vk::Format::eUndefined;
            vk::DescriptorSetLayout materialDescriptorSetLayout = nullptr;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            const RenderSceneInput *scene = nullptr;
            const SceneDrawBucket *opaqueDraws = nullptr;
            const SceneDrawBucket *maskedDraws = nullptr;
            vk::DescriptorSet materialDescriptorSet = nullptr;
        };

        void setup(const SetupInfo &setupInfo);
        void updateFrameData(
            uint32_t frameIndex,
            const glm::mat4 &view,
            const glm::mat4 &projection);
        void record(const RecordInfo &recordInfo);
        void recordDepthPyramid(const DepthPyramidRecordInfo &recordInfo);
        void cleanup();

    private:
        struct UBOData
        {
            glm::mat4 view{1.0f};
            glm::mat4 projection{1.0f};
        };

        static_assert(sizeof(UBOData) == 128);

        struct FrameData
        {
            vk::Buffer buffer = nullptr;
            VmaAllocation allocation = nullptr;
            void *mappedPtr = nullptr;
            vk::DescriptorSet descriptorSet = nullptr;
        };

        struct alignas(16) PushConstants
        {
            glm::mat4 model{1.0f};
            uint32_t materialIndex = 0;
            uint32_t padding[3]{};
        };

        static_assert(sizeof(PushConstants) == 80);

        void createFrameData();
        void createDescriptors();
        void recordDrawBucket(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout pipelineLayout,
            const SceneDrawBucket &drawBucket);
        void createPipelines();
        void createDepthPyramidResources();
        void createPipeline(
            bool masked,
            GraphicsPipeline &outPipeline,
            const char *debugName);

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        uint32_t frameCount = 0;
        vk::Format normalFormat = vk::Format::eUndefined;
        vk::Format depthFormat = vk::Format::eUndefined;
        vk::DescriptorSetLayout materialDescriptorSetLayout = nullptr;
        std::vector<FrameData> frames;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        GraphicsPipeline opaquePipeline;
        GraphicsPipeline maskPipeline;
        vk::Sampler depthSampler = nullptr;
        vk::DescriptorPool depthPyramidPool = nullptr;
        vk::DescriptorSetLayout depthPyramidSetLayout = nullptr;
        vk::PipelineLayout depthPyramidLayout = nullptr;
        vk::Pipeline depthPyramidPipeline = nullptr;
        std::vector<std::array<vk::DescriptorSet, MaxDepthMipCount>> depthPyramidSets;
    };
} // namespace rmRenderer
