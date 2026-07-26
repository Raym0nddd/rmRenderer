#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "render_scene.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"

#include <vector>

namespace rmRenderer
{
    class ForwardLightingPass
    {
    public:
        struct SetupInfo
        {
            vk::Device device = nullptr;
            VmaAllocator allocator = nullptr;
            uint32_t frameCount = 0;
            vk::Format colorFormat = vk::Format::eUndefined;
            vk::Format depthFormat = vk::Format::eUndefined;
            RenderSceneInput renderSceneInput{};
            IBLResource iblResource{};
            vk::DescriptorSetLayout lightDescriptorSetLayout = nullptr;
            vk::DescriptorSetLayout shadowDescriptorSetLayout = nullptr;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            vk::DescriptorSet lightDescriptorSet = nullptr;
            vk::DescriptorSet shadowDescriptorSet = nullptr;
        };

        void setup(const SetupInfo &setupInfo);
        void updateFrameData(uint32_t frameIndex, const Camera &camera);
        void record(const RecordInfo &recordInfo);
        void rebuildPipeline(vk::Format colorFormat, vk::Format depthFormat);
        void cleanup();

    private:
        struct UBOData
        {
            glm::vec3 cameraPos{};
            alignas(16) glm::mat4 view{1.0f};
            alignas(16) glm::mat4 proj{1.0f};
            alignas(16) uint32_t iblPrefilterMipLevels = 0;
        };

        struct UBOHandle
        {
            vk::Buffer buffer = nullptr;
            VmaAllocation allocation = nullptr;
            vk::DescriptorSet descriptorSet = nullptr;
            void *mappedPtr = nullptr;
        };

        struct PushConstants
        {
            glm::mat4 model{1.0f};
            uint32_t materialIndex = 0;
        };

        void createUniformBuffers();
        void createDescriptorSetLayouts();
        void createDescriptorPoolAndSets();
        void writeGlobalDescriptors();
        void writeUniformBufferDescriptors();
        void writeIBLDescriptors();
        void createPipeline();

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        uint32_t frameCount = 0;
        vk::Format colorFormat = vk::Format::eUndefined;
        vk::Format depthFormat = vk::Format::eUndefined;

        RenderSceneInput renderSceneInput{};
        IBLResource iblResource{};
        vk::DescriptorSetLayout lightDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout shadowDescriptorSetLayout = nullptr;

        std::vector<UBOHandle> uboHandles;
        vk::DescriptorSetLayout globalDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout uboDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout iblDescriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::DescriptorSet globalDescriptorSet = nullptr;
        vk::DescriptorSet iblDescriptorSet = nullptr;

        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
