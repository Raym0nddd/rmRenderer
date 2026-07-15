#include "light/lighting_resources.hpp"

#include "macro.hpp"
#include "upload_manager.hpp"
#include "vulkan_manager.hpp"

#include <cstring>

namespace rmRenderer
{
    void LightingResources::init()
    {
        device = VulkanManager::getInstance().getDevice();
        allocator = VulkanManager::getInstance().getAllocator();

        RM_ASSERT(device, "LightingResources::init requires a valid Vulkan device!");
        RM_ASSERT(allocator, "LightingResources::init requires a valid VMA allocator!");

        createLightDataBuffer();
        createDescriptorSetLayout();
        createDescriptorSet();

        rebuildGPUData();
        uploadGPUData();
    }

    void LightingResources::cleanup()
    {
        destroyGPUResources();
    }

    uint32_t LightingResources::addDirectionalLight(const DirectionalLight &light)
    {
        if (directionalLights.size() >= MaxDirectionalLights)
        {
            LOG_ERROR("Directional light count exceeds MaxDirectionalLights ({})!", MaxDirectionalLights);
            return InvalidShadowIndex;
        }

        directionalLights.push_back(light);
        rebuildGPUData();
        return static_cast<uint32_t>(directionalLights.size() - 1);
    }

    uint32_t LightingResources::addPointLight(const PointLight &light)
    {
        if (pointLights.size() >= MaxPointLights)
        {
            LOG_ERROR("Point light count exceeds MaxPointLights ({})!", MaxPointLights);
            return InvalidShadowIndex;
        }

        pointLights.push_back(light);
        rebuildGPUData();
        return static_cast<uint32_t>(pointLights.size() - 1);
    }

    uint32_t LightingResources::addSpotLight(const SpotLight &light)
    {
        if (spotLights.size() >= MaxSpotLights)
        {
            LOG_ERROR("Spot light count exceeds MaxSpotLights ({})!", MaxSpotLights);
            return InvalidShadowIndex;
        }

        spotLights.push_back(light);
        rebuildGPUData();
        return static_cast<uint32_t>(spotLights.size() - 1);
    }

    void LightingResources::clearAllLights()
    {
        directionalLights.clear();
        pointLights.clear();
        spotLights.clear();
        rebuildGPUData();
    }

    DirectionalLight &LightingResources::getDirectionalLight(uint32_t index)
    {
        RM_ASSERT(index < directionalLights.size(), "Directional light index {} is out of range!", index);
        return directionalLights[index];
    }

    PointLight &LightingResources::getPointLight(uint32_t index)
    {
        RM_ASSERT(index < pointLights.size(), "Point light index {} is out of range!", index);
        return pointLights[index];
    }

    SpotLight &LightingResources::getSpotLight(uint32_t index)
    {
        RM_ASSERT(index < spotLights.size(), "Spot light index {} is out of range!", index);
        return spotLights[index];
    }

    const DirectionalLight &LightingResources::getDirectionalLight(uint32_t index) const
    {
        RM_ASSERT(index < directionalLights.size(), "Directional light index {} is out of range!", index);
        return directionalLights[index];
    }

    const PointLight &LightingResources::getPointLight(uint32_t index) const
    {
        RM_ASSERT(index < pointLights.size(), "Point light index {} is out of range!", index);
        return pointLights[index];
    }

    const SpotLight &LightingResources::getSpotLight(uint32_t index) const
    {
        RM_ASSERT(index < spotLights.size(), "Spot light index {} is out of range!", index);
        return spotLights[index];
    }

    void LightingResources::rebuildGPUData()
    {
        const auto normalizeOrDefault = [](const glm::vec3 &value, const glm::vec3 &fallback)
        {
            const float lengthSquared = glm::dot(value, value);
            if (lengthSquared <= 0.000001f)
            {
                return fallback;
            }
            return glm::normalize(value);
        };

        const auto hasValidShadow = [](const ShadowSettings &settings, uint32_t shadowIndex) -> uint32_t
        {
            return settings.enabled && shadowIndex != InvalidShadowIndex ? 1u : 0u;
        };

        gpuLightData = GPULightData{};
        gpuLightData.lightCounts = glm::uvec4(
            static_cast<uint32_t>(directionalLights.size()),
            static_cast<uint32_t>(pointLights.size()),
            static_cast<uint32_t>(spotLights.size()),
            0u);

        // 1. Update directional lights
        for (uint32_t i = 0; i < directionalLights.size(); ++i)
        {
            const DirectionalLight &light = directionalLights[i];
            GPUDirectionalLight &gpuLight = gpuLightData.directionalLights[i];

            const uint32_t hasShadow = hasValidShadow(light.shadow, light.shadowIndex);
            gpuLight.directionIntensity = glm::vec4(
                normalizeOrDefault(light.direction, glm::vec3(0.0f, -1.0f, 0.0f)),
                light.intensity);
            gpuLight.colorShadow = glm::vec4(light.color, static_cast<float>(hasShadow));
            gpuLight.shadowInfo = glm::uvec4(
                hasShadow ? light.shadowIndex : InvalidShadowIndex,
                light.shadow.cascadeCount,
                0u,
                0u);
        }

        // 2. Update point lights
        for (uint32_t i = 0; i < pointLights.size(); ++i)
        {
            const PointLight &light = pointLights[i];
            GPUPointLight &gpuLight = gpuLightData.pointLights[i];

            const uint32_t hasShadow = hasValidShadow(light.shadow, light.shadowIndex);
            gpuLight.positionIntensity = glm::vec4(light.position, light.intensity);
            gpuLight.colorRange = glm::vec4(light.color, light.range);
            gpuLight.shadowInfo = glm::uvec4(
                hasShadow ? light.shadowIndex : InvalidShadowIndex,
                hasShadow,
                0u,
                0u);
        }

        // 3. Update spot lights
        for (uint32_t i = 0; i < spotLights.size(); ++i)
        {
            const SpotLight &light = spotLights[i];
            GPUSpotLight &gpuLight = gpuLightData.spotLights[i];

            const uint32_t hasShadow = hasValidShadow(light.shadow, light.shadowIndex);
            gpuLight.positionIntensity = glm::vec4(light.position, light.intensity);
            gpuLight.directionInnerCone = glm::vec4(
                normalizeOrDefault(light.direction, glm::vec3(0.0f, -1.0f, 0.0f)),
                light.innerConeAngle);
            gpuLight.colorOuterCone = glm::vec4(light.color, light.outerConeAngle);
            gpuLight.rangeShadow = glm::vec4(light.range, static_cast<float>(hasShadow), 0.0f, 0.0f);
            gpuLight.shadowInfo = glm::uvec4(
                hasShadow ? light.shadowIndex : InvalidShadowIndex,
                0u,
                0u,
                0u);
        }
    }

    void LightingResources::uploadGPUData()
    {
        if (!mappedLightData || !lightDataBuffer.allocation)
        {
            LOG_ERROR("LightingResources light data buffer is not ready for upload!");
            return;
        }

        std::memcpy(mappedLightData, &gpuLightData, sizeof(GPULightData));
        vmaFlushAllocation(allocator, lightDataBuffer.allocation, 0, sizeof(GPULightData));
    }

    void LightingResources::createLightDataBuffer()
    {
        if (lightDataBuffer.buffer)
        {
            return;
        }

        UploadManager::createBuffer(
            allocator,
            sizeof(GPULightData),
            vk::BufferUsageFlagBits::eStorageBuffer,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                VMA_ALLOCATION_CREATE_MAPPED_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
            lightDataBuffer.buffer,
            lightDataBuffer.allocation,
            "Lighting.LightDataBuffer");

        auto res = vmaMapMemory(allocator, lightDataBuffer.allocation, &mappedLightData);
        VK_CHECK(res);
    }

    void LightingResources::createDescriptorSetLayout()
    {
        if (descriptorSetLayout)
        {
            return;
        }

        // only one binding for the SSBO of GPULightData
        vk::DescriptorSetLayoutBinding lightDataBinding{};
        lightDataBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(lightDataBinding);

        auto [res, layout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(res);
        descriptorSetLayout = layout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorSetLayout,
            "Lighting.DescriptorSetLayout");
    }

    void LightingResources::createDescriptorSet()
    {
        if (descriptorSet)
        {
            return;
        }

        // 1. Create descriptor pool
        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eStorageBuffer)
            .setDescriptorCount(1);

        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize)
            .setMaxSets(1);

        auto [poolRes, pool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolRes);
        descriptorPool = pool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorPool,
            "Lighting.DescriptorPool");

        // 2. Allocate descriptor set
        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(descriptorPool)
            .setSetLayouts(descriptorSetLayout)
            .setDescriptorSetCount(1);

        auto [allocRes, descriptorSets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        descriptorSet = descriptorSets[0];
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorSet,
            "Lighting.DescriptorSet");

        // 3. Update descriptor set with the light data buffer
        vk::DescriptorBufferInfo bufferInfo{};
        bufferInfo.setBuffer(lightDataBuffer.buffer)
            .setOffset(0)
            .setRange(sizeof(GPULightData));

        vk::WriteDescriptorSet descriptorWrite{};
        descriptorWrite.setDstSet(descriptorSet)
            .setDstBinding(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setBufferInfo(bufferInfo);

        device.updateDescriptorSets(descriptorWrite, {});
    }

    void LightingResources::destroyGPUResources()
    {
        if (allocator && lightDataBuffer.allocation && mappedLightData)
        {
            vmaUnmapMemory(allocator, lightDataBuffer.allocation);
            mappedLightData = nullptr;
        }

        if (allocator && lightDataBuffer.buffer)
        {
            vmaDestroyBuffer(allocator, lightDataBuffer.buffer, lightDataBuffer.allocation);
            lightDataBuffer = GPUBuffer{};
        }

        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
            descriptorPool = nullptr;
            descriptorSet = nullptr;
        }

        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
            descriptorSetLayout = nullptr;
        }

        device = nullptr;
        allocator = nullptr;
    }
} // namespace rmRenderer
