#pragma once

#include "light/light.hpp"
#include "light/shadow.hpp"
#include "render_resource.hpp"
#include "util/singleton_template.hpp"
#include "my_vulkan.hpp"

#include <array>
#include <functional>
#include <vector>

namespace rmRenderer
{
    class Camera;
    struct alignas(16) ShadowPassPushConstants
    {
        glm::mat4 model{1.0f};
        glm::mat4 lightViewProj{1.0f};
    };

    class ShadowManager : public Singleton<ShadowManager>
    {
    public:
        void init();
        void cleanup();

        using ShadowCasterDrawCallback = std::function<void(
            vk::CommandBuffer commandBuffer,
            vk::PipelineLayout shadowPipelineLayout,
            const glm::mat4 &lightViewProj)>;

        void rebuildShadowData(
            std::vector<DirectionalLight> &directionalLights,
            std::vector<PointLight> &pointLights,
            std::vector<SpotLight> &spotLights);
        void uploadGPUData();
        void updateDescriptorSet();

        void recordShadowPasses(
            vk::CommandBuffer commandBuffer,
            const std::vector<DirectionalLight> &directionalLights,
            const std::vector<PointLight> &pointLights,
            const std::vector<SpotLight> &spotLights,
            const ShadowCasterDrawCallback &drawCasters);

        void updateShadowMatrices(
            const std::vector<DirectionalLight> &directionalLights,
            const std::vector<PointLight> &pointLights,
            const std::vector<SpotLight> &spotLights,
            const Camera &camera);

        uint32_t allocateDirectionalShadowSlot(const ShadowSettings &settings);
        uint32_t allocatePointShadowSlot(const ShadowSettings &settings);
        uint32_t allocateSpotShadowSlot(const ShadowSettings &settings);

        void updateDirectionalShadowSlot(uint32_t slot, const ShadowSettings &settings);
        void updatePointShadowSlot(uint32_t slot, const ShadowSettings &settings);
        void updateSpotShadowSlot(uint32_t slot, const ShadowSettings &settings);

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
        const GPUBuffer &getShadowDataBuffer() const { return shadowDataBuffer; }

        vk::DescriptorSetLayout getDescriptorSetLayout() const { return descriptorSetLayout; }
        vk::DescriptorSet getDescriptorSet() const { return descriptorSet; }

        vk::PipelineLayout getShadowPipelineLayout() const { return shadowPipelineLayout; }
        vk::Pipeline getShadowPipeline() const { return shadowPipeline; }

    private:
        friend class Singleton<ShadowManager>;

        ShadowManager() = default;
        ~ShadowManager() = default;

        enum class ShadowSlotKind : uint32_t
        {
            Directional,
            Point,
            Spot,
        };

        void createShadowDataBuffer();
        void createDescriptorSetLayout();
        void createDescriptorSet();
        void createShadowPipelineLayout();
        void createShadowPipeline();
        void destroyGPUResources();

        vk::Pipeline createDepthOnlyShadowPipeline(const char *vertexShaderPath);

        uint32_t allocateShadowSlot(ShadowSlotKind kind, ShadowSettings settings);
        void updateShadowSlot(ShadowSlotKind kind, uint32_t slot, ShadowSettings settings);
        void releaseShadowSlot(ShadowSlotKind kind, uint32_t slot);

        ShadowMapSlot *getMutableShadowSlot(ShadowSlotKind kind, uint32_t slot);
        const ShadowMapSlot *getShadowSlot(ShadowSlotKind kind, uint32_t slot) const;
        uint32_t getShadowSlotCapacity(ShadowSlotKind kind) const;
        uint32_t getShadowDescriptorBinding(ShadowSlotKind kind) const;
        uint32_t getShadowLayerCount(ShadowSlotKind kind) const;
        vk::ImageViewType getShadowSampledViewType(ShadowSlotKind kind) const;
        vk::ImageCreateFlags getShadowImageCreateFlags(ShadowSlotKind kind) const;

        bool createShadowMapResource(ShadowSlotKind kind, const ShadowSettings &settings, GPUShadowMapResource &resource);
        void destroyShadowMapResource(GPUShadowMapResource &resource);
        void updateShadowMapDescriptor(ShadowSlotKind kind, uint32_t slot, const GPUShadowMapResource &resource);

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
        GPUBuffer shadowDataBuffer{};
        void *mappedShadowData = nullptr;

        std::array<ShadowMapSlot, MaxDirectionalLights> directionalShadowSlots{};
        std::array<ShadowMapSlot, MaxPointLights> pointShadowSlots{};
        std::array<ShadowMapSlot, MaxSpotLights> spotShadowSlots{};

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::DescriptorSet descriptorSet = nullptr;

        vk::PipelineLayout shadowPipelineLayout = nullptr;
        vk::Pipeline shadowPipeline = nullptr;
    };
} // namespace rmRenderer
