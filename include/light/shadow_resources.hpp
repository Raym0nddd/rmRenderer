#pragma once

#include "light/light.hpp"
#include "light/shadow.hpp"
#include "render_resource.hpp"
#include "my_vulkan.hpp"

#include <array>
#include <functional>
#include <string_view>
#include <vector>

namespace rmRenderer
{
    class Camera;
    struct alignas(16) ShadowPassPushConstants
    {
        glm::mat4 model{1.0f};
        glm::mat4 lightViewProj{1.0f};
    };

    class ShadowResources
    {
    public:
        ShadowResources() = default;
        ~ShadowResources() = default;

        ShadowResources(const ShadowResources &) = delete;
        ShadowResources &operator=(const ShadowResources &) = delete;

        void init(uint32_t frameCount);
        void cleanup();

        using ShadowCasterDrawCallback = std::function<void(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout shadowPipelineLayout,
            const glm::mat4 &lightViewProj)>;

        void rebuildShadowData(
            std::vector<DirectionalLight> &directionalLights,
            std::vector<PointLight> &pointLights,
            std::vector<SpotLight> &spotLights);
        void uploadShadowData(uint32_t frameIndex);

        void recordShadowPasses(
            vk::CommandBuffer commandBuffer,
            uint32_t frameIndex,
            const std::vector<DirectionalLight> &directionalLights,
            const std::vector<PointLight> &pointLights,
            const std::vector<SpotLight> &spotLights,
            const ShadowCasterDrawCallback &drawCasters);

        void updateFrameShadowData(
            const std::vector<DirectionalLight> &directionalLights,
            const std::vector<PointLight> &pointLights,
            const std::vector<SpotLight> &spotLights,
            const Camera &camera,
            uint32_t frameIndex);

        uint32_t allocateDirectionalShadowSlot(const ShadowSettings &settings);
        uint32_t allocatePointShadowSlot(const ShadowSettings &settings);
        uint32_t allocateSpotShadowSlot(const ShadowSettings &settings);

        void updateDirectionalShadowSlotSettings(uint32_t slot, const ShadowSettings &settings);
        void updatePointShadowSlotSettings(uint32_t slot, const ShadowSettings &settings);
        void updateSpotShadowSlotSettings(uint32_t slot, const ShadowSettings &settings);

        void releaseDirectionalShadowSlot(uint32_t slot);
        void releasePointShadowSlot(uint32_t slot);
        void releaseSpotShadowSlot(uint32_t slot);

        vk::ImageView getDirectionalCascadeAttachmentView(uint32_t slot, uint32_t cascadeIndex) const;
        vk::ImageView getPointFaceAttachmentView(uint32_t slot, uint32_t faceIndex) const;
        vk::ImageView getSpotAttachmentView(uint32_t slot) const;

        vk::Extent2D getDirectionalShadowExtent(uint32_t slot) const;
        vk::Extent2D getPointShadowExtent(uint32_t slot) const;
        vk::Extent2D getSpotShadowExtent(uint32_t slot) const;

        const GPUShadowData &getGPUShadowData() const { return gpuShadowData; }
        const GPUBuffer &getShadowDataBuffer(uint32_t frameIndex) const;

        vk::DescriptorSetLayout getDescriptorSetLayout() const { return descriptorSetLayout; }
        vk::DescriptorSet getDescriptorSet(uint32_t frameIndex) const;

        vk::PipelineLayout getShadowPipelineLayout() const { return shadowPipelineLayout; }
        vk::Pipeline getShadowPipeline() const { return shadowPipeline; }

    private:
        enum class ShadowSlotKind : uint32_t
        {
            Directional,
            Point,
            Spot,
        };

        void createShadowDataBuffers();
        void createDescriptorSetLayout();
        void createDescriptorSets();
        void updateShadowDataBufferDescriptors();
        void createShadowPipelineLayout();
        void createShadowPipeline();
        void destroyGPUResources();
        void uploadShadowDataToAllFrames();

        vk::Pipeline createDepthOnlyShadowPipeline(const char *vertexShaderPath);

        uint32_t allocateShadowSlot(ShadowSlotKind kind, ShadowSettings settings);
        void updateShadowSlotSettings(ShadowSlotKind kind, uint32_t slot, ShadowSettings settings);
        void releaseShadowSlot(ShadowSlotKind kind, uint32_t slot);

        ShadowMapSlot *getMutableShadowSlot(ShadowSlotKind kind, uint32_t slot);
        const ShadowMapSlot *getShadowSlot(ShadowSlotKind kind, uint32_t slot) const;
        uint32_t getShadowSlotCapacity(ShadowSlotKind kind) const;
        uint32_t getShadowMapDescriptorBinding(ShadowSlotKind kind) const;
        uint32_t getShadowLayerCount(ShadowSlotKind kind) const;
        vk::ImageViewType getShadowSampledViewType(ShadowSlotKind kind) const;
        vk::ImageCreateFlags getShadowImageCreateFlags(ShadowSlotKind kind) const;

        bool createShadowMapResource(
            ShadowSlotKind kind,
            uint32_t slotIndex,
            const ShadowSettings &settings,
            GPUShadowMapResource &resource);
        void destroyShadowMapResource(GPUShadowMapResource &resource);
        void updateShadowMapImageDescriptors(ShadowSlotKind kind, uint32_t slot, const GPUShadowMapResource &resource);
        bool hasFrameResources(uint32_t frameIndex) const;

        void recordDirectionalShadowPasses(
            vk::CommandBuffer commandBuffer,
            const std::vector<DirectionalLight> &directionalLights,
            const ShadowCasterDrawCallback &drawCasters);
        void recordPointShadowPasses(
            vk::CommandBuffer commandBuffer,
            const std::vector<PointLight> &pointLights,
            const ShadowCasterDrawCallback &drawCasters);
        void recordSpotShadowPasses(
            vk::CommandBuffer commandBuffer,
            const std::vector<SpotLight> &spotLights,
            const ShadowCasterDrawCallback &drawCasters);
        void recordSingleShadowPass(
            vk::CommandBuffer commandBuffer,
            GPUShadowMapResource &resource,
            uint32_t layerIndex,
            vk::ImageView attachmentView,
            vk::Extent2D extent,
            const ShadowSettings &settings,
            const glm::mat4 &lightViewProj,
            std::string_view debugLabel,
            const ShadowCasterDrawCallback &drawCasters);
        void transitionShadowLayer(
            vk::CommandBuffer commandBuffer,
            GPUShadowMapResource &resource,
            uint32_t layerIndex,
            vk::ImageLayout newLayout);

        static glm::vec3 normalizeOrDefault(const glm::vec3 &value, const glm::vec3 &fallback);
        static glm::vec3 chooseUp(const glm::vec3 &direction);

        std::array<glm::mat4, MaxShadowCascades> calculateDirectionalLightViewProj(const DirectionalLight &light, const Camera &camera) const;
        std::array<glm::mat4, ShadowCubemapFaceCount> calculatePointLightViewProj(const PointLight &light) const;
        glm::mat4 calculateSpotLightViewProj(const SpotLight &light) const;

        GPUShadowData gpuShadowData{};
        uint32_t framesInFlight = 0;
        std::vector<GPUBuffer> shadowDataBuffers;
        std::vector<void *> mappedShadowData;

        std::array<ShadowMapSlot, MaxDirectionalLights> directionalShadowSlots{};
        std::array<ShadowMapSlot, MaxPointLights> pointShadowSlots{};
        std::array<ShadowMapSlot, MaxSpotLights> spotShadowSlots{};

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::DescriptorSet> descriptorSets;

        vk::PipelineLayout shadowPipelineLayout = nullptr;
        vk::Pipeline shadowPipeline = nullptr;
    };
} // namespace rmRenderer
