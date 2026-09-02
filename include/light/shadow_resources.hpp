#pragma once

#include "light/light.hpp"
#include "light/shadow.hpp"
#include "render_resource.hpp"
#include "my_vulkan.hpp"

#include <array>
#include <vector>

namespace rmRenderer
{
    class Camera;
    class ShadowPass;

    class ShadowResources
    {
    public:
        ShadowResources() = default;
        ~ShadowResources() = default;

        ShadowResources(const ShadowResources &) = delete;
        ShadowResources &operator=(const ShadowResources &) = delete;

        void init(uint32_t frameCount);
        void cleanup();

        void rebuildShadowData(
            std::vector<DirectionalLight> &directionalLights,
            std::vector<PointLight> &pointLights,
            std::vector<SpotLight> &spotLights);
        void uploadShadowData(uint32_t frameIndex);

        void updateFrameShadowData(
            const std::vector<DirectionalLight> &directionalLights,
            const std::vector<PointLight> &pointLights,
            const std::vector<SpotLight> &spotLights,
            const Camera &camera,
            uint32_t frameIndex);

        vk::DescriptorSetLayout getDescriptorSetLayout() const { return descriptorSetLayout; }
        vk::DescriptorSet getDescriptorSet(uint32_t frameIndex) const;

    private:
        friend class ShadowPass;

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
        void destroyGPUResources();
        void uploadShadowDataToAllFrames();

        uint32_t allocateDirectionalShadowSlot(const ShadowSettings &settings);
        uint32_t allocatePointShadowSlot(const ShadowSettings &settings);
        uint32_t allocateSpotShadowSlot(const ShadowSettings &settings);

        void updateDirectionalShadowSlotSettings(uint32_t slot, const ShadowSettings &settings);
        void updatePointShadowSlotSettings(uint32_t slot, const ShadowSettings &settings);
        void updateSpotShadowSlotSettings(uint32_t slot, const ShadowSettings &settings);

        void releaseDirectionalShadowSlot(uint32_t slot);
        void releasePointShadowSlot(uint32_t slot);
        void releaseSpotShadowSlot(uint32_t slot);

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
    };
} // namespace rmRenderer
