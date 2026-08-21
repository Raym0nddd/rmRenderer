#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "render_scene.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"
#include "renderer/passes/pass_resource_binding.hpp"

#include <cstddef>
#include <vector>

namespace rmRenderer
{
    class ForwardLightingPass
    {
    public:
        enum class DepthMode
        {
            WriteLess,
            ReadEqual,
        };

        struct SetupInfo
        {
            vk::Device device = nullptr;
            VmaAllocator allocator = nullptr;
            uint32_t frameCount = 0;
            PipelineRenderingConfig renderingConfig{};
            RenderSceneInput renderSceneInput{};
            IBLResource iblResource{};
            vk::DescriptorSetLayout lightDescriptorSetLayout = nullptr;
            vk::DescriptorSetLayout shadowDescriptorSetLayout = nullptr;
            DepthMode depthMode = DepthMode::WriteLess;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            vk::DescriptorSet lightDescriptorSet = nullptr;
            vk::DescriptorSet shadowDescriptorSet = nullptr;
            PassImageBinding ambientOcclusion;
        };

        void setup(const SetupInfo &setupInfo);
        void updateFrameData(
            uint32_t frameIndex,
            const Camera &camera,
            const glm::mat4 &jitteredProjection,
            const glm::mat4 &currentViewProjection,
            const glm::mat4 &previousViewProjection);
        void record(const RecordInfo &recordInfo);
        void rebuildPipeline(
            const PipelineRenderingConfig &renderingConfig,
            DepthMode newDepthMode);
        void cleanup();
        void invalidateAmbientOcclusionDescriptorCache();

    private:
        struct UBOData
        {
            glm::vec3 cameraPos{};
            alignas(16) glm::mat4 view{1.0f};
            alignas(16) glm::mat4 proj{1.0f};
            alignas(16) glm::mat4 currentViewProjection{1.0f};
            alignas(16) glm::mat4 previousViewProjection{1.0f};
            uint32_t iblPrefilterMipLevels = 0;
        };

        static_assert(offsetof(UBOData, cameraPos) == 0);
        static_assert(offsetof(UBOData, view) == 16);
        static_assert(offsetof(UBOData, proj) == 80);
        static_assert(offsetof(UBOData, currentViewProjection) == 144);
        static_assert(offsetof(UBOData, previousViewProjection) == 208);
        static_assert(offsetof(UBOData, iblPrefilterMipLevels) == 272);
        static_assert(sizeof(UBOData) == 288);

        struct FrameData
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

        void createFrameData();
        void createDescriptorSetLayouts();
        void createDescriptorPoolAndSets();
        void writeGlobalDescriptors();
        void writeFrameDataDescriptors();
        void writeIBLDescriptors();
        void updateAmbientOcclusionDescriptor(
            uint32_t frameIndex,
            const PassImageBinding &ambientOcclusion);
        void createPipeline();

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        uint32_t frameCount = 0;
        PipelineRenderingConfig renderingConfig{};
        DepthMode depthMode = DepthMode::WriteLess;

        RenderSceneInput renderSceneInput{};
        IBLResource iblResource{};
        vk::DescriptorSetLayout lightDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout shadowDescriptorSetLayout = nullptr;

        std::vector<FrameData> frames;
        vk::DescriptorSetLayout globalDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout uboDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout iblDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout ambientOcclusionDescriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::DescriptorSet globalDescriptorSet = nullptr;
        vk::DescriptorSet iblDescriptorSet = nullptr;
        vk::Sampler ambientOcclusionSampler = nullptr;
        std::vector<vk::DescriptorSet> ambientOcclusionDescriptorSets;
        std::vector<vk::ImageView> ambientOcclusionDescriptorViews;

        GraphicsPipeline pipeline;
    };
} // namespace rmRenderer
