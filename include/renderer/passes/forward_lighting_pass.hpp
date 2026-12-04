#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "render_scene.hpp"
#include "renderer/pipeline/graphics_pipeline.hpp"
#include "renderer/pipeline/pipeline_config.hpp"
#include "renderer/passes/pass_resource_binding.hpp"
#include "renderer/scene_draw_list.hpp"
#include "renderer/transparency.hpp"
#include "renderer/ppll.hpp"

#include <cstddef>
#include <span>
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
            PipelineRenderingConfig renderingConfig{};
            PipelineRenderingConfig transparentRenderingConfig{};
            PipelineRenderingConfig weightedRenderingConfig{};
            PipelineRenderingConfig ppllGatherRenderingConfig{};
            IBLResource iblResource{};
            vk::DescriptorSetLayout materialDescriptorSetLayout = nullptr;
            vk::DescriptorSetLayout lightDescriptorSetLayout = nullptr;
            vk::DescriptorSetLayout shadowDescriptorSetLayout = nullptr;
            bool usePrepassDepth = false;
            bool useSurfaceCache = false;
            bool reflectionsEnabled = false;
        };

        struct RecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            vk::DescriptorSet materialDescriptorSet = nullptr;
            vk::DescriptorSet lightDescriptorSet = nullptr;
            vk::DescriptorSet shadowDescriptorSet = nullptr;
            PassImageBinding ambientOcclusion;
            PassImageBinding surface;
            const RenderSceneInput *scene = nullptr;
            const SceneDrawBucket *opaqueDraws = nullptr;
            const SceneDrawBucket *maskedDraws = nullptr;
        };

        struct TransparentRecordInfo
        {
            vk::CommandBuffer commandBuffer = nullptr;
            uint32_t frameIndex = 0;
            vk::DescriptorSet materialDescriptorSet = nullptr;
            vk::DescriptorSet lightDescriptorSet = nullptr;
            vk::DescriptorSet shadowDescriptorSet = nullptr;
            PassImageBinding ambientOcclusion;
            const RenderSceneInput *scene = nullptr;
            std::span<const SceneDrawItem> draws;
        };

        void setup(const SetupInfo &setupInfo);
        void writePpllFrameResourceDescriptors(
            uint32_t frameIndex, const PpllFrameBinding &binding);
        void updateFrameData(
            uint32_t frameIndex,
            const Camera &camera,
            const glm::mat4 &jitteredProjection,
            const glm::mat4 &currentViewProjection,
            const glm::mat4 &previousViewProjection);
        void recordOpaque(const RecordInfo &recordInfo);
        void recordTransparent(const TransparentRecordInfo &recordInfo,
            bool useBaseColorForValidation = false);
        void recordPpllGather(const TransparentRecordInfo &recordInfo,
            const PpllFrameBinding &binding, bool useBaseColorForValidation);
        void recordWeightedBlend(
            const TransparentRecordInfo &recordInfo,
            const WboitSettings &settings,
            bool visualizeWeight, bool useBaseColorForValidation = false);
        void rebuildPipelines(
            const PipelineRenderingConfig &renderingConfig,
            const PipelineRenderingConfig &transparentRenderingConfig,
            const PipelineRenderingConfig &weightedRenderingConfig,
            const PipelineRenderingConfig &ppllGatherRenderingConfig,
            bool usePrepassDepth, bool useSurfaceCache, bool reflectionsEnabled);
        void cleanup();
        void invalidateScreenDescriptorCache();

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
            vk::DescriptorImageInfo surfaceDescriptorBinding{};
        };

        struct alignas(16) PushConstants
        {
            glm::mat4 model{1.0f};
            uint32_t materialIndex = 0;
            uint32_t weightMode = 0;
            uint32_t debugFlags = 0;
            float depthScale = 20.0f;
            float alphaScale = 10.0f;
            float weightScale = 1.0f;
            float minWeight = 0.01f;
            float maxWeight = 32.0f;
            uint32_t stableDrawKey = 0;
            uint32_t nodeCapacity = 0;
            uint32_t reserved0 = 0;
            uint32_t reserved1 = 0;
        };

        // Match the GLSL std430 offsets; C++ alignment alone does not guarantee this interface.
        static_assert(offsetof(PushConstants, model) == 0);
        static_assert(offsetof(PushConstants, materialIndex) == 64);
        static_assert(offsetof(PushConstants, weightMode) == 68);
        static_assert(offsetof(PushConstants, debugFlags) == 72);
        static_assert(offsetof(PushConstants, depthScale) == 76);
        static_assert(offsetof(PushConstants, alphaScale) == 80);
        static_assert(offsetof(PushConstants, weightScale) == 84);
        static_assert(offsetof(PushConstants, minWeight) == 88);
        static_assert(offsetof(PushConstants, maxWeight) == 92);
        static_assert(offsetof(PushConstants, stableDrawKey) == 96);
        static_assert(offsetof(PushConstants, nodeCapacity) == 100);
        static_assert(offsetof(PushConstants, reserved0) == 104);
        static_assert(offsetof(PushConstants, reserved1) == 108);
        static_assert(sizeof(PushConstants) == 112);

        void createFrameData();
        void createDescriptorSetLayouts();
        void createDescriptorPoolAndSets();
        void writeFrameDataDescriptors();
        void writeIBLDescriptors();
        void updateAmbientOcclusionDescriptor(
            uint32_t frameIndex,
            const PassImageBinding &ambientOcclusion);
        void updateSurfaceDescriptor(uint32_t frameIndex, const PassImageBinding &surface);
        enum class RenderDomain : uint32_t
        {
            Opaque = 0,
            Mask = 1,
            Blend = 2,
            WeightedBlend = 3,
            PpllGather = 4,
        };

        void recordTransparentDraws(
            const TransparentRecordInfo &recordInfo,
            const GraphicsPipeline &drawPipeline,
            RenderDomain renderDomain,
            const WboitSettings *settings,
            bool visualizeWeight, bool useBaseColorForValidation, uint32_t nodeCapacity = 0);
        void bindSceneResources(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout pipelineLayout,
            uint32_t frameIndex,
            vk::DescriptorSet materialDescriptorSet,
            vk::DescriptorSet lightDescriptorSet,
            vk::DescriptorSet shadowDescriptorSet);
        void recordDrawBucket(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout pipelineLayout,
            const SceneDrawBucket &drawBucket);
        void recordDrawItems(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout pipelineLayout,
            std::span<const SceneDrawItem> drawItems,
            const WboitSettings *settings = nullptr,
            bool visualizeWeight = false, bool useBaseColorForValidation = false,
            uint32_t nodeCapacity = 0);
        void createPipelines();
        void createPipeline(
            RenderDomain renderDomain,
            const PipelineRenderingConfig &config,
            GraphicsPipeline &outPipeline,
            const char *debugName);

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        uint32_t frameCount = 0;
        PipelineRenderingConfig renderingConfig{};
        PipelineRenderingConfig transparentRenderingConfig{};
        PipelineRenderingConfig weightedRenderingConfig{};
        PipelineRenderingConfig ppllGatherRenderingConfig{};
        bool usePrepassDepth = false;
        bool useSurfaceCache = false;
        bool reflectionsEnabled = false;

        IBLResource iblResource{};
        vk::DescriptorSetLayout materialDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout lightDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout shadowDescriptorSetLayout = nullptr;

        std::vector<FrameData> frames;
        vk::DescriptorSetLayout uboDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout iblDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout ambientOcclusionDescriptorSetLayout = nullptr;
        vk::DescriptorSetLayout ppllGatherDescriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::DescriptorSet iblDescriptorSet = nullptr;
        vk::Sampler ambientOcclusionSampler = nullptr;
        std::vector<vk::DescriptorSet> ambientOcclusionDescriptorSets;
        std::vector<vk::DescriptorSet> ppllGatherDescriptorSets;
        std::vector<vk::ImageView> ambientOcclusionDescriptorViews;

        GraphicsPipeline opaquePipeline;
        GraphicsPipeline maskPipeline;
        GraphicsPipeline transparentPipeline;
        GraphicsPipeline weightedPipeline;
        GraphicsPipeline ppllGatherPipeline;
    };
} // namespace rmRenderer
