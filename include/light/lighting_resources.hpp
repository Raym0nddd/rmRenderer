#pragma once

#include "light/light.hpp"
#include "render_resource.hpp"
#include "my_vulkan.hpp"

#include <cstdint>
#include <vector>

namespace rmRenderer
{
    class LightingResources
    {
    public:
        LightingResources() = default;
        ~LightingResources() = default;

        LightingResources(const LightingResources &) = delete;
        LightingResources &operator=(const LightingResources &) = delete;

        void init();
        void cleanup();

        uint32_t addDirectionalLight(const DirectionalLight &light);
        uint32_t addPointLight(const PointLight &light);
        uint32_t addSpotLight(const SpotLight &light);
        void clearAllLights();

        DirectionalLight &getDirectionalLight(uint32_t index);
        PointLight &getPointLight(uint32_t index);
        SpotLight &getSpotLight(uint32_t index);

        const DirectionalLight &getDirectionalLight(uint32_t index) const;
        const PointLight &getPointLight(uint32_t index) const;
        const SpotLight &getSpotLight(uint32_t index) const;

        const std::vector<DirectionalLight> &getDirectionalLights() const { return directionalLights; }
        const std::vector<PointLight> &getPointLights() const { return pointLights; }
        const std::vector<SpotLight> &getSpotLights() const { return spotLights; }

        std::vector<DirectionalLight> &getMutableDirectionalLights() { return directionalLights; }
        std::vector<PointLight> &getMutablePointLights() { return pointLights; }
        std::vector<SpotLight> &getMutableSpotLights() { return spotLights; }

        const GPULightData &getGPULightData() const { return gpuLightData; }
        const GPUBuffer &getLightDataBuffer() const { return lightDataBuffer; }
        vk::DescriptorSetLayout getDescriptorSetLayout() const { return descriptorSetLayout; }
        vk::DescriptorSet getDescriptorSet() const { return descriptorSet; }

        void rebuildGPUData();
        void uploadGPUData();

    private:
        void createLightDataBuffer();
        void createDescriptorSetLayout();
        void createDescriptorSet();
        void destroyGPUResources();

        std::vector<DirectionalLight> directionalLights;
        std::vector<PointLight> pointLights;
        std::vector<SpotLight> spotLights;

        GPULightData gpuLightData{};
        GPUBuffer lightDataBuffer{};
        void *mappedLightData = nullptr;

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        vk::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::DescriptorPool descriptorPool = nullptr;
        vk::DescriptorSet descriptorSet = nullptr;
    };
} // namespace rmRenderer
