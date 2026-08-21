#pragma once

#include "render_scene.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"

#include <vector>

namespace rmRenderer
{
    class DepthNormalPrepass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            VmaAllocator allocator = nullptr;
            uint32_t frameCount = 0;
            vk::Format normalFormat = vk::Format::eUndefined;
            vk::Format depthFormat = vk::Format::eUndefined;
            RenderSceneInput renderSceneInput{};
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
        };

        void setup(const SetupInfo &setupInfo);
        void updateFrameData(
            uint32_t frameIndex,
            const glm::mat4 &view,
            const glm::mat4 &projection);
        void record(const RecordInfo &recordInfo);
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

        struct PushConstants
        {
            glm::mat4 model{1.0f};
        };

        void createFrameData();
        void createDescriptors();
        void createPipeline();

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        uint32_t frameCount = 0;
        vk::Format normalFormat = vk::Format::eUndefined;
        vk::Format depthFormat = vk::Format::eUndefined;
        RenderSceneInput renderSceneInput{};
        std::vector<FrameData> frames;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
