#include "light/shadow_resources.hpp"

#include "camera.hpp"
#include "macro.hpp"
#include "upload_manager.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>

namespace rmRenderer
{
    namespace
    {
        uint32_t clampCascadeCount(uint32_t cascadeCount)
        {
            if (cascadeCount == 0u)
            {
                return 1u;
            }

            return std::min(cascadeCount, MaxShadowCascades);
        }
    } // namespace

    void ShadowResources::init(uint32_t frameCount)
    {
        device = VulkanManager::getInstance().getDevice();
        allocator = VulkanManager::getInstance().getAllocator();
        framesInFlight = std::max(frameCount, 1u);

        RM_ASSERT(device, "ShadowResources::init requires a valid Vulkan device!");
        RM_ASSERT(allocator, "ShadowResources::init requires a valid VMA allocator!");

        createShadowDataBuffers();
        createDescriptorSetLayout();
        createDescriptorSets();
        updateShadowDataBufferDescriptors();

        gpuShadowData = GPUShadowData{};
        uploadShadowDataToAllFrames();
    }

    void ShadowResources::cleanup()
    {
        destroyGPUResources();
    }

    /// @brief Rebuilds the GPU shadow data based on the provided light sources.
    /// This function will allocate, update, or release shadow slots as necessary for each light type (directional, point, and spot lights).
    /// It also updates the GPU shadow data buffer and descriptor set accordingly.
    /// @param directionalLights
    /// @param pointLights
    /// @param spotLights
    void ShadowResources::rebuildShadowData(
        std::vector<DirectionalLight> &directionalLights,
        std::vector<PointLight> &pointLights,
        std::vector<SpotLight> &spotLights)
    {
        gpuShadowData = GPUShadowData{};

        uint32_t directionalShadowCount = 0;
        uint32_t pointShadowCount = 0;
        uint32_t spotShadowCount = 0;

        // 1.Directional Lights
        for (DirectionalLight &light : directionalLights)
        {
            if (!light.shadow.enabled || light.shadow.type != ShadowType::CSM)
            {
                if (light.shadowIndex != InvalidShadowIndex)
                {
                    releaseDirectionalShadowSlot(light.shadowIndex);
                    light.shadowIndex = InvalidShadowIndex;
                }
                continue;
            }

            if (light.shadowIndex == InvalidShadowIndex)
            {
                light.shadowIndex = allocateDirectionalShadowSlot(light.shadow);
            }
            else
            {
                updateDirectionalShadowSlotSettings(light.shadowIndex, light.shadow);
            }

            if (light.shadowIndex == InvalidShadowIndex)
            {
                LOG_WARN("Directional shadow slot allocation failed; shadow skipped.");
                continue;
            }

            const ShadowMapSlot *allocatedDirectionalSlot = getShadowSlot(ShadowSlotKind::Directional, light.shadowIndex);
            if (!allocatedDirectionalSlot || !allocatedDirectionalSlot->occupied)
            {
                light.shadowIndex = InvalidShadowIndex;
                LOG_WARN("Directional shadow slot is invalid after update; shadow skipped.");
                continue;
            }

            const uint32_t shadowIndex = light.shadowIndex;
            GPUCSMShadowData &shadowData = gpuShadowData.directionalShadows[shadowIndex];
            const uint32_t cascadeCount = clampCascadeCount(light.shadow.cascadeCount);

            // FIXME: Compute cascade view-projection matrices and splits from the rendering camera.
            for (uint32_t cascadeIndex = 0; cascadeIndex < MaxShadowCascades; ++cascadeIndex)
            {
                shadowData.lightViewProj[cascadeIndex] = glm::mat4(1.0f);
            }

            // simply evenly distribute cascade splits between near and far planes for now
            glm::vec4 cascadeSplits(light.shadow.farPlane);
            for (uint32_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex)
            {
                const float t = static_cast<float>(cascadeIndex + 1u) / static_cast<float>(cascadeCount);
                cascadeSplits[cascadeIndex] = light.shadow.nearPlane +
                                              (light.shadow.farPlane - light.shadow.nearPlane) * t;
            }

            shadowData.cascadeSplits = cascadeSplits;
            shadowData.bias = glm::vec4(light.shadow.depthBias, light.shadow.normalBias, 0.0f, 0.0f);
            shadowData.metadata = glm::uvec4(cascadeCount, 0u, 0u, 0u);
            ++directionalShadowCount;
        }

        // 2.Point Lights
        for (PointLight &light : pointLights)
        {
            if (!light.shadow.enabled || light.shadow.type != ShadowType::ShadowCubemap)
            {
                if (light.shadowIndex != InvalidShadowIndex)
                {
                    releasePointShadowSlot(light.shadowIndex);
                    light.shadowIndex = InvalidShadowIndex;
                }
                continue;
            }

            if (light.shadowIndex == InvalidShadowIndex)
            {
                light.shadowIndex = allocatePointShadowSlot(light.shadow);
            }
            else
            {
                updatePointShadowSlotSettings(light.shadowIndex, light.shadow);
            }

            if (light.shadowIndex == InvalidShadowIndex)
            {
                LOG_WARN("Point shadow slot allocation failed; shadow skipped.");
                continue;
            }

            const ShadowMapSlot *allocatedPointSlot = getShadowSlot(ShadowSlotKind::Point, light.shadowIndex);
            if (!allocatedPointSlot || !allocatedPointSlot->occupied)
            {
                light.shadowIndex = InvalidShadowIndex;
                LOG_WARN("Point shadow slot is invalid after update; shadow skipped.");
                continue;
            }

            // calculate the lightViewProj matrices for each face
            GPUPointShadowData &shadowData = gpuShadowData.pointShadows[light.shadowIndex];
            for (uint32_t faceIndex = 0; faceIndex < ShadowCubemapFaceCount; ++faceIndex)
            {
                // FIXME: Compute each cubemap face matrix from the point-light position.
                shadowData.lightViewProj[faceIndex] = glm::mat4(1.0f);
            }

            shadowData.positionFar = glm::vec4(light.position, light.shadow.farPlane);
            shadowData.bias = glm::vec4(light.shadow.depthBias, light.shadow.normalBias, 0.0f, 0.0f);
            ++pointShadowCount;
        }

        // 3.Spot Lights
        for (SpotLight &light : spotLights)
        {
            if (!light.shadow.enabled || light.shadow.type != ShadowType::ShadowMap2D)
            {
                if (light.shadowIndex != InvalidShadowIndex)
                {
                    releaseSpotShadowSlot(light.shadowIndex);
                    light.shadowIndex = InvalidShadowIndex;
                }
                continue;
            }

            if (light.shadowIndex == InvalidShadowIndex)
            {
                light.shadowIndex = allocateSpotShadowSlot(light.shadow);
            }
            else
            {
                updateSpotShadowSlotSettings(light.shadowIndex, light.shadow);
            }

            if (light.shadowIndex == InvalidShadowIndex)
            {
                LOG_WARN("Spot shadow slot allocation failed; shadow skipped.");
                continue;
            }

            const ShadowMapSlot *allocatedSpotSlot = getShadowSlot(ShadowSlotKind::Spot, light.shadowIndex);
            if (!allocatedSpotSlot || !allocatedSpotSlot->occupied)
            {
                light.shadowIndex = InvalidShadowIndex;
                LOG_WARN("Spot shadow slot is invalid after update; shadow skipped.");
                continue;
            }

            GPUSpotShadowData &shadowData = gpuShadowData.spotShadows[light.shadowIndex];
            shadowData.lightViewProj = glm::mat4(1.0f); // FIXME: Compute from the light position and direction.
            shadowData.params = glm::vec4(light.shadow.nearPlane, light.shadow.farPlane, 0.0f, 0.0f);
            shadowData.bias = glm::vec4(light.shadow.depthBias, light.shadow.normalBias, 0.0f, 0.0f);
            ++spotShadowCount;
        }

        gpuShadowData.shadowCounts = glm::uvec4(
            directionalShadowCount,
            pointShadowCount,
            spotShadowCount,
            0u);

        uploadShadowDataToAllFrames();
    }

    /// @brief Uploads the current CPU shadow data to the per-frame GPU buffer.
    /// shadow data buffers should have been created and mapped.
    void ShadowResources::uploadShadowData(uint32_t frameIndex)
    {
        if (!hasFrameResources(frameIndex))
        {
            LOG_ERROR("ShadowResources frame index {} is invalid for shadow data upload!", frameIndex);
            return;
        }

        GPUBuffer &shadowDataBuffer = shadowDataBuffers[frameIndex];
        void *mappedData = mappedShadowData[frameIndex];
        if (!mappedData || !shadowDataBuffer.allocation)
        {
            LOG_ERROR("ShadowResources shadow data buffer for frame {} is not ready for upload!", frameIndex);
            return;
        }

        std::memcpy(mappedData, &gpuShadowData, sizeof(GPUShadowData));
        VK_CHECK(vmaFlushAllocation(
            allocator,
            shadowDataBuffer.allocation,
            0,
            sizeof(GPUShadowData)));
    }

    void ShadowResources::uploadShadowDataToAllFrames()
    {
        for (uint32_t frameIndex = 0; frameIndex < framesInFlight; ++frameIndex)
        {
            uploadShadowData(frameIndex);
        }
    }

    void ShadowResources::updateShadowDataBufferDescriptors()
    {
        if (descriptorSets.size() != framesInFlight || shadowDataBuffers.size() != framesInFlight)
        {
            LOG_ERROR("ShadowResources descriptor resources are not ready for update!");
            return;
        }

        // update all descriptor sets for each frame in flight
        for (uint32_t frameIndex = 0; frameIndex < framesInFlight; ++frameIndex)
        {
            if (!descriptorSets[frameIndex] || !shadowDataBuffers[frameIndex].buffer)
            {
                LOG_ERROR("ShadowResources descriptor resources for frame {} are not ready for update!", frameIndex);
                return;
            }

            vk::DescriptorBufferInfo shadowDataBufferInfo{};
            shadowDataBufferInfo.setBuffer(shadowDataBuffers[frameIndex].buffer)
                .setOffset(0)
                .setRange(sizeof(GPUShadowData));

            vk::WriteDescriptorSet descriptorWrite{};
            descriptorWrite.setDstSet(descriptorSets[frameIndex])
                .setDstBinding(0)
                .setDescriptorType(vk::DescriptorType::eStorageBuffer)
                .setBufferInfo(shadowDataBufferInfo);

            device.updateDescriptorSets(descriptorWrite, {});
        }
    }

    uint32_t ShadowResources::allocateDirectionalShadowSlot(const ShadowSettings &settings)
    {
        return allocateShadowSlot(ShadowSlotKind::Directional, settings);
    }

    uint32_t ShadowResources::allocatePointShadowSlot(const ShadowSettings &settings)
    {
        return allocateShadowSlot(ShadowSlotKind::Point, settings);
    }

    uint32_t ShadowResources::allocateSpotShadowSlot(const ShadowSettings &settings)
    {
        return allocateShadowSlot(ShadowSlotKind::Spot, settings);
    }

    void ShadowResources::updateDirectionalShadowSlotSettings(uint32_t slot, const ShadowSettings &settings)
    {
        updateShadowSlotSettings(ShadowSlotKind::Directional, slot, settings);
    }

    void ShadowResources::updatePointShadowSlotSettings(uint32_t slot, const ShadowSettings &settings)
    {
        updateShadowSlotSettings(ShadowSlotKind::Point, slot, settings);
    }

    void ShadowResources::updateSpotShadowSlotSettings(uint32_t slot, const ShadowSettings &settings)
    {
        updateShadowSlotSettings(ShadowSlotKind::Spot, slot, settings);
    }

    void ShadowResources::releaseDirectionalShadowSlot(uint32_t slot)
    {
        releaseShadowSlot(ShadowSlotKind::Directional, slot);
    }

    void ShadowResources::releasePointShadowSlot(uint32_t slot)
    {
        releaseShadowSlot(ShadowSlotKind::Point, slot);
    }

    void ShadowResources::releaseSpotShadowSlot(uint32_t slot)
    {
        releaseShadowSlot(ShadowSlotKind::Spot, slot);
    }

    vk::DescriptorSet ShadowResources::getDescriptorSet(uint32_t frameIndex) const
    {
        if (!hasFrameResources(frameIndex))
        {
            LOG_ERROR("ShadowResources frame index {} is invalid for descriptor set access!", frameIndex);
            return nullptr;
        }

        return descriptorSets[frameIndex];
    }

    void ShadowResources::createShadowDataBuffers()
    {
        if (!shadowDataBuffers.empty())
        {
            return;
        }

        shadowDataBuffers.resize(framesInFlight);
        mappedShadowData.assign(framesInFlight, nullptr);

        for (uint32_t frameIndex = 0; frameIndex < framesInFlight; ++frameIndex)
        {
            UploadManager::createBuffer(
                allocator,
                sizeof(GPUShadowData),
                vk::BufferUsageFlagBits::eStorageBuffer,
                VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
                VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                shadowDataBuffers[frameIndex].buffer,
                shadowDataBuffers[frameIndex].allocation,
                "Shadow.DataBuffer[" + std::to_string(frameIndex) + "]");

            auto res = vmaMapMemory(allocator, shadowDataBuffers[frameIndex].allocation, &mappedShadowData[frameIndex]);
            VK_CHECK(res);
        }
    }

    void ShadowResources::createDescriptorSetLayout()
    {
        if (descriptorSetLayout)
        {
            return;
        }

        std::array<vk::DescriptorSetLayoutBinding, 4> bindings{};
        bindings[0].setBinding(0).setDescriptorType(vk::DescriptorType::eStorageBuffer).setDescriptorCount(1).setStageFlags(vk::ShaderStageFlagBits::eFragment);
        bindings[1].setBinding(1).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setDescriptorCount(MaxDirectionalLights).setStageFlags(vk::ShaderStageFlagBits::eFragment);
        bindings[2].setBinding(2).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setDescriptorCount(MaxPointLights).setStageFlags(vk::ShaderStageFlagBits::eFragment);
        bindings[3].setBinding(3).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setDescriptorCount(MaxSpotLights).setStageFlags(vk::ShaderStageFlagBits::eFragment);

        // using partially bound and update-after-bind flags
        const vk::DescriptorBindingFlags shadowMapBindingFlags =
            vk::DescriptorBindingFlagBits::ePartiallyBound |
            vk::DescriptorBindingFlagBits::eUpdateAfterBind;
        std::array<vk::DescriptorBindingFlags, 4> bindingFlags{};
        bindingFlags[1] = shadowMapBindingFlags;
        bindingFlags[2] = shadowMapBindingFlags;
        bindingFlags[3] = shadowMapBindingFlags;

        vk::DescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsInfo{};
        bindingFlagsInfo.setBindingFlags(bindingFlags);

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setFlags(vk::DescriptorSetLayoutCreateFlagBits::eUpdateAfterBindPool)
            .setBindings(bindings)
            .setPNext(&bindingFlagsInfo);

        auto [res, layout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(res);
        descriptorSetLayout = layout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorSetLayout,
            "Shadow.DescriptorSetLayout");
    }

    void ShadowResources::createDescriptorSets()
    {
        if (!descriptorSets.empty())
        {
            return;
        }

        std::array<vk::DescriptorPoolSize, 2> poolSizes{};
        poolSizes[0].setType(vk::DescriptorType::eStorageBuffer).setDescriptorCount(framesInFlight);
        poolSizes[1].setType(vk::DescriptorType::eCombinedImageSampler).setDescriptorCount(
            (MaxDirectionalLights + MaxPointLights + MaxSpotLights) * framesInFlight);

        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setFlags(vk::DescriptorPoolCreateFlagBits::eUpdateAfterBind)
            .setPoolSizes(poolSizes)
            .setMaxSets(framesInFlight);

        auto [poolRes, pool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolRes);
        descriptorPool = pool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            descriptorPool,
            "Shadow.DescriptorPool");

        std::vector<vk::DescriptorSetLayout> setLayouts(framesInFlight, descriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(descriptorPool)
            .setSetLayouts(setLayouts)
            .setDescriptorSetCount(framesInFlight);

        auto [allocRes, allocatedDescriptorSets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        descriptorSets = allocatedDescriptorSets;
        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        for (size_t frameIndex = 0; frameIndex < descriptorSets.size(); ++frameIndex)
        {
            debugUtils.setObjectName(
                descriptorSets[frameIndex],
                "Shadow.DescriptorSet[" + std::to_string(frameIndex) + "]");
        }
    }

    uint32_t ShadowResources::allocateShadowSlot(ShadowSlotKind kind, ShadowSettings settings)
    {
        for (uint32_t slotIndex = 0; slotIndex < getShadowSlotCapacity(kind); ++slotIndex)
        {
            // find the first free slot
            ShadowMapSlot *slot = getMutableShadowSlot(kind, slotIndex);
            if (!slot || slot->occupied)
            {
                continue;
            }

            // create the shadow map resource for this slot
            if (!createShadowMapResource(kind, slotIndex, settings, slot->resource))
            {
                destroyShadowMapResource(slot->resource);
                return InvalidShadowIndex;
            }

            slot->settings = settings;
            slot->occupied = true;
            ++slot->generation;

            // update the descriptor set for this slot
            updateShadowMapImageDescriptors(kind, slotIndex, slot->resource);
            return slotIndex;
        }

        return InvalidShadowIndex;
    }

    void ShadowResources::updateShadowSlotSettings(ShadowSlotKind kind, uint32_t slotIndex, ShadowSettings settings)
    {
        ShadowMapSlot *slot = getMutableShadowSlot(kind, slotIndex);
        if (!slot || !slot->occupied)
        {
            LOG_WARN("Shadow slot update ignored for invalid or free slot {}.", slotIndex);
            return;
        }

        // only rebuild the shadow map resource if the resolution has changed
        const bool needsResourceRebuild = slot->settings.resolution != settings.resolution;
        if (needsResourceRebuild)
        {
            VulkanManager::getInstance().waitIdle(); // FIXME: Replace the device-wide wait with resource retirement.
            destroyShadowMapResource(slot->resource);

            if (!createShadowMapResource(kind, slotIndex, settings, slot->resource))
            {
                slot->settings = {};
                slot->occupied = false;
                ++slot->generation;
                LOG_ERROR("Shadow slot {} resource rebuild failed; slot released.", slotIndex);
                return;
            }

            updateShadowMapImageDescriptors(kind, slotIndex, slot->resource);
            ++slot->generation;
        }

        slot->settings = settings;
    }

    void ShadowResources::releaseShadowSlot(ShadowSlotKind kind, uint32_t slotIndex)
    {
        ShadowMapSlot *slot = getMutableShadowSlot(kind, slotIndex);
        if (!slot || !slot->occupied)
        {
            return;
        }

        VulkanManager::getInstance().waitIdle();    // could be optimized
        destroyShadowMapResource(slot->resource);
        slot->settings = {};
        slot->occupied = false;
        ++slot->generation;
    }

    ShadowMapSlot *ShadowResources::getMutableShadowSlot(ShadowSlotKind kind, uint32_t slot)
    {
        switch (kind)
        {
        case ShadowSlotKind::Directional:
            return slot < directionalShadowSlots.size() ? &directionalShadowSlots[slot] : nullptr;
        case ShadowSlotKind::Point:
            return slot < pointShadowSlots.size() ? &pointShadowSlots[slot] : nullptr;
        case ShadowSlotKind::Spot:
            return slot < spotShadowSlots.size() ? &spotShadowSlots[slot] : nullptr;
        }

        return nullptr;
    }

    const ShadowMapSlot *ShadowResources::getShadowSlot(ShadowSlotKind kind, uint32_t slot) const
    {
        switch (kind)
        {
        case ShadowSlotKind::Directional:
            return slot < directionalShadowSlots.size() ? &directionalShadowSlots[slot] : nullptr;
        case ShadowSlotKind::Point:
            return slot < pointShadowSlots.size() ? &pointShadowSlots[slot] : nullptr;
        case ShadowSlotKind::Spot:
            return slot < spotShadowSlots.size() ? &spotShadowSlots[slot] : nullptr;
        }

        return nullptr;
    }

    uint32_t ShadowResources::getShadowSlotCapacity(ShadowSlotKind kind) const
    {
        switch (kind)
        {
        case ShadowSlotKind::Directional:
            return MaxDirectionalLights;
        case ShadowSlotKind::Point:
            return MaxPointLights;
        case ShadowSlotKind::Spot:
            return MaxSpotLights;
        }

        return 0;
    }

    uint32_t ShadowResources::getShadowMapDescriptorBinding(ShadowSlotKind kind) const
    {
        // bindings: 0 = shadow data buffer, 1 = directional shadow maps, 2 = point shadow maps, 3 = spot shadow maps
        switch (kind)
        {
        case ShadowSlotKind::Directional:
            return 1;
        case ShadowSlotKind::Point:
            return 2;
        case ShadowSlotKind::Spot:
            return 3;
        }

        return 0;
    }

    uint32_t ShadowResources::getShadowLayerCount(ShadowSlotKind kind) const
    {
        switch (kind)
        {
        case ShadowSlotKind::Directional:
            return MaxShadowCascades;
        case ShadowSlotKind::Point:
            return ShadowCubemapFaceCount;
        case ShadowSlotKind::Spot:
            return 1;
        }

        return 0;
    }

    vk::ImageViewType ShadowResources::getShadowSampledViewType(ShadowSlotKind kind) const
    {
        switch (kind)
        {
        case ShadowSlotKind::Directional:
            return vk::ImageViewType::e2DArray;
        case ShadowSlotKind::Point:
            return vk::ImageViewType::eCube;
        case ShadowSlotKind::Spot:
            return vk::ImageViewType::e2D;
        }

        return vk::ImageViewType::e2D;
    }

    vk::ImageCreateFlags ShadowResources::getShadowImageCreateFlags(ShadowSlotKind kind) const
    {
        return kind == ShadowSlotKind::Point ? vk::ImageCreateFlags(vk::ImageCreateFlagBits::eCubeCompatible) : vk::ImageCreateFlags{};
    }

    bool ShadowResources::createShadowMapResource(
        ShadowSlotKind kind,
        uint32_t slotIndex,
        const ShadowSettings &settings,
        GPUShadowMapResource &resource)
    {
        const uint32_t resolution = settings.resolution == 0u ? 1u : settings.resolution;
        const uint32_t layerCount = getShadowLayerCount(kind);
        const vk::ImageViewType sampledViewType = getShadowSampledViewType(kind);
        const vk::ImageCreateFlags flags = getShadowImageCreateFlags(kind);

        resource.width = resolution;
        resource.height = resolution;
        resource.layerCount = layerCount;
        resource.format = vk::Format::eD32Sfloat;

        vk::ImageCreateInfo imageInfo{};
        imageInfo.setImageType(vk::ImageType::e2D)
            .setFormat(resource.format)
            .setExtent({resolution, resolution, 1})
            .setMipLevels(1)
            .setArrayLayers(layerCount)
            .setSamples(vk::SampleCountFlagBits::e1)
            .setTiling(vk::ImageTiling::eOptimal)
            .setUsage(vk::ImageUsageFlagBits::eDepthStencilAttachment | vk::ImageUsageFlagBits::eSampled)
            .setSharingMode(vk::SharingMode::eExclusive)
            .setInitialLayout(vk::ImageLayout::eUndefined)
            .setFlags(flags);

        VmaAllocationCreateInfo allocInfo{};
        allocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

        auto imageRes = vmaCreateImage(
            allocator,
            reinterpret_cast<const VkImageCreateInfo *>(&imageInfo),
            &allocInfo,
            reinterpret_cast<VkImage *>(&resource.image.image),
            &resource.image.allocation,
            nullptr);
        VK_CHECK(imageRes);

        const char *kindName = "Unknown";
        const char *subresourceName = "AttachmentView";
        switch (kind)
        {
        case ShadowSlotKind::Directional:
            kindName = "Directional";
            subresourceName = "CascadeView";
            break;
        case ShadowSlotKind::Point:
            kindName = "Point";
            subresourceName = "FaceView";
            break;
        case ShadowSlotKind::Spot:
            kindName = "Spot";
            break;
        }
        const std::string resourceName =
            "Shadow." + std::string(kindName) + "[" + std::to_string(slotIndex) + "]";
        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(resource.image.image, resourceName + ".Image");

        resource.image.desc = GPUImageDesc{
            .width = resolution,
            .height = resolution,
            .depth = 1,
            .mipLevels = 1,
            .arrayLayers = layerCount,
            .format = resource.format,
            .imageType = vk::ImageType::e2D,
            .viewType = sampledViewType,
            .viewAspect = vk::ImageAspectFlagBits::eDepth,
            .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment | vk::ImageUsageFlagBits::eSampled,
            .flags = flags,
        };

        // sampled view for lighting pass access
        vk::ImageViewCreateInfo sampledViewInfo{};
        sampledViewInfo.setImage(resource.image.image)
            .setViewType(sampledViewType)
            .setFormat(resource.format)
            .setSubresourceRange({vk::ImageAspectFlagBits::eDepth, 0, 1, 0, layerCount});
        auto [sampledViewRes, sampledView] = device.createImageView(sampledViewInfo);
        VK_CHECK(sampledViewRes);
        resource.sampledView = sampledView;
        resource.image.imageView = sampledView;
        debugUtils.setObjectName(sampledView, resourceName + ".SampledView");

        // create attachment views for each layer of the shadow map
        resource.attachmentViews.reserve(layerCount);
        resource.layerLayouts.assign(layerCount, vk::ImageLayout::eUndefined);
        for (uint32_t layerIndex = 0; layerIndex < layerCount; ++layerIndex)
        {
            vk::ImageViewCreateInfo attachmentViewInfo{};
            attachmentViewInfo.setImage(resource.image.image)
                .setViewType(vk::ImageViewType::e2D)
                .setFormat(resource.format)
                .setSubresourceRange({vk::ImageAspectFlagBits::eDepth, 0, 1, layerIndex, 1});

            auto [attachmentViewRes, attachmentView] = device.createImageView(attachmentViewInfo);
            VK_CHECK(attachmentViewRes);
            resource.attachmentViews.push_back(attachmentView);
            debugUtils.setObjectName(
                attachmentView,
                resourceName + "." + subresourceName + "[" + std::to_string(layerIndex) + "]");
        }

        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.setMagFilter(vk::Filter::eLinear)
            .setMinFilter(vk::Filter::eLinear)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToBorder)
            .setAddressModeV(vk::SamplerAddressMode::eClampToBorder)
            .setAddressModeW(vk::SamplerAddressMode::eClampToBorder)
            .setBorderColor(vk::BorderColor::eFloatOpaqueWhite)
            .setMinLod(0.0f)
            .setMaxLod(1.0f)
            .setCompareEnable(false);

        auto [samplerRes, sampler] = device.createSampler(samplerInfo);
        VK_CHECK(samplerRes);
        resource.sampler = sampler;
        debugUtils.setObjectName(sampler, resourceName + ".Sampler");
        return true;
    }

    void ShadowResources::destroyShadowMapResource(GPUShadowMapResource &resource)
    {
        if (device && resource.sampler)
        {
            device.destroySampler(resource.sampler);
            resource.sampler = nullptr;
        }

        if (device)
        {
            for (vk::ImageView view : resource.attachmentViews)
            {
                if (view)
                {
                    device.destroyImageView(view);
                }
            }
            resource.attachmentViews.clear();
            resource.layerLayouts.clear();

            const vk::ImageView sampledView = resource.sampledView;
            if (sampledView)
            {
                device.destroyImageView(sampledView);
                resource.sampledView = nullptr;
            }

            if (resource.image.imageView && resource.image.imageView != sampledView)
            {
                device.destroyImageView(resource.image.imageView);
            }
            resource.image.imageView = nullptr;
        }

        if (allocator && resource.image.image)
        {
            vmaDestroyImage(allocator, resource.image.image, resource.image.allocation);
            resource.image = GPUImage{};
        }

        resource.width = 0;
        resource.height = 0;
        resource.layerCount = 0;
        resource.format = vk::Format::eD32Sfloat;
    }

    void ShadowResources::updateShadowMapImageDescriptors(ShadowSlotKind kind, uint32_t slot, const GPUShadowMapResource &resource)
    {
        if (descriptorSets.empty() || !resource.sampledView || !resource.sampler)
        {
            return;
        }

        vk::DescriptorImageInfo imageInfo{};
        imageInfo.setSampler(resource.sampler)
            .setImageView(resource.sampledView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

        // update the descriptor set for each frame in flight
        for (vk::DescriptorSet descriptorSet : descriptorSets)
        {
            if (!descriptorSet)
            {
                continue;
            }

            vk::WriteDescriptorSet descriptorWrite{};
            descriptorWrite.setDstSet(descriptorSet)
                .setDstBinding(getShadowMapDescriptorBinding(kind))
                .setDstArrayElement(slot)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
                .setImageInfo(imageInfo);

            device.updateDescriptorSets(descriptorWrite, {});
        }
    }

    bool ShadowResources::hasFrameResources(uint32_t frameIndex) const
    {
        return frameIndex < framesInFlight &&
               frameIndex < shadowDataBuffers.size() &&
               frameIndex < mappedShadowData.size() &&
               frameIndex < descriptorSets.size();
    }

    void ShadowResources::destroyGPUResources()
    {
        for (ShadowMapSlot &slot : directionalShadowSlots)
        {
            destroyShadowMapResource(slot.resource);
            slot = ShadowMapSlot{};
        }

        for (ShadowMapSlot &slot : pointShadowSlots)
        {
            destroyShadowMapResource(slot.resource);
            slot = ShadowMapSlot{};
        }

        for (ShadowMapSlot &slot : spotShadowSlots)
        {
            destroyShadowMapResource(slot.resource);
            slot = ShadowMapSlot{};
        }

        for (uint32_t frameIndex = 0; frameIndex < shadowDataBuffers.size(); ++frameIndex)
        {
            const bool hasMappedData = frameIndex < mappedShadowData.size() && mappedShadowData[frameIndex];
            if (allocator && shadowDataBuffers[frameIndex].allocation && hasMappedData)
            {
                vmaUnmapMemory(allocator, shadowDataBuffers[frameIndex].allocation);
                mappedShadowData[frameIndex] = nullptr;
            }
        }
        mappedShadowData.clear();

        for (GPUBuffer &shadowDataBuffer : shadowDataBuffers)
        {
            if (allocator && shadowDataBuffer.buffer)
            {
                vmaDestroyBuffer(allocator, shadowDataBuffer.buffer, shadowDataBuffer.allocation);
                shadowDataBuffer = GPUBuffer{};
            }
        }
        shadowDataBuffers.clear();

        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
            descriptorPool = nullptr;
            descriptorSets.clear();
        }

        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
            descriptorSetLayout = nullptr;
        }

        framesInFlight = 0;
        device = nullptr;
        allocator = nullptr;
    }

    void ShadowResources::updateFrameShadowData(
        const std::vector<DirectionalLight> &directionalLights,
        const std::vector<PointLight> &pointLights,
        const std::vector<SpotLight> &spotLights,
        const Camera &camera,
        uint32_t frameIndex)
    {
        if (!hasFrameResources(frameIndex))
        {
            LOG_ERROR("ShadowResources frame index {} is invalid for shadow data update!", frameIndex);
            return;
        }

        // 1. Update directional light shadows
        for (const DirectionalLight &light : directionalLights)
        {
            if (!light.shadow.enabled || light.shadow.type != ShadowType::CSM || light.shadowIndex == InvalidShadowIndex)
            {
                continue;
            }

            const ShadowMapSlot *slot = getShadowSlot(ShadowSlotKind::Directional, light.shadowIndex);
            if (!slot || !slot->occupied)
            {
                continue;
            }

            const auto matrices = calculateDirectionalLightViewProj(light, camera);
            GPUCSMShadowData &shadowData = gpuShadowData.directionalShadows[light.shadowIndex];
            for (uint32_t cascadeIndex = 0; cascadeIndex < MaxShadowCascades; ++cascadeIndex)
            {
                shadowData.lightViewProj[cascadeIndex] = matrices[cascadeIndex];
            }

            const uint32_t cascadeCount = clampCascadeCount(light.shadow.cascadeCount);
            const float cameraNear = std::max(camera.nearPlane, 0.001f);
            const float cameraFar = std::max(camera.farPlane, cameraNear + 0.001f);
            glm::vec4 cascadeSplits(cameraFar);
            for (uint32_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex)
            {
                const float t = static_cast<float>(cascadeIndex + 1u) / static_cast<float>(cascadeCount);
                cascadeSplits[cascadeIndex] = cameraNear + (cameraFar - cameraNear) * t;
            }
            shadowData.cascadeSplits = cascadeSplits;
        }

        // 2. Update point light shadows
        for (const PointLight &light : pointLights)
        {
            if (!light.shadow.enabled || light.shadow.type != ShadowType::ShadowCubemap || light.shadowIndex == InvalidShadowIndex)
            {
                continue;
            }

            const ShadowMapSlot *slot = getShadowSlot(ShadowSlotKind::Point, light.shadowIndex);
            if (!slot || !slot->occupied)
            {
                continue;
            }

            const auto matrices = calculatePointLightViewProj(light);
            GPUPointShadowData &shadowData = gpuShadowData.pointShadows[light.shadowIndex];
            for (uint32_t faceIndex = 0; faceIndex < ShadowCubemapFaceCount; ++faceIndex)
            {
                shadowData.lightViewProj[faceIndex] = matrices[faceIndex];
            }
        }

        // 3. Update spot light shadows
        for (const SpotLight &light : spotLights)
        {
            if (!light.shadow.enabled || light.shadow.type != ShadowType::ShadowMap2D || light.shadowIndex == InvalidShadowIndex)
            {
                continue;
            }

            const ShadowMapSlot *slot = getShadowSlot(ShadowSlotKind::Spot, light.shadowIndex);
            if (!slot || !slot->occupied)
            {
                continue;
            }

            gpuShadowData.spotShadows[light.shadowIndex].lightViewProj = calculateSpotLightViewProj(light);
        }

        uploadShadowData(frameIndex);
    }

    glm::vec3 ShadowResources::normalizeOrDefault(const glm::vec3 &value, const glm::vec3 &fallback)
    {
        const float lengthSquared = glm::dot(value, value);
        if (lengthSquared <= 0.000001f)
        {
            return fallback;
        }
        return glm::normalize(value);
    }

    glm::vec3 ShadowResources::chooseUp(const glm::vec3 &direction)
    {
        const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
        if (std::abs(glm::dot(direction, worldUp)) > 0.98f)
        {
            return glm::vec3(0.0f, 0.0f, 1.0f);
        }
        return worldUp;
    }

    std::array<glm::mat4, MaxShadowCascades> ShadowResources::calculateDirectionalLightViewProj(
        const DirectionalLight &light,
        const Camera &camera) const
    {
        std::array<glm::mat4, MaxShadowCascades> result{};
        result.fill(glm::mat4(1.0f));

        // stable-csm
        const glm::vec3 lightDirection = normalizeOrDefault(light.direction, glm::vec3(0.0f, -1.0f, 0.0f));
        const glm::vec3 lightUpCandidate = chooseUp(lightDirection);
        const glm::vec3 lightRight = normalizeOrDefault(
            glm::cross(lightDirection, lightUpCandidate),
            glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::vec3 lightUp = normalizeOrDefault(
            glm::cross(lightRight, lightDirection),
            lightUpCandidate);
        const glm::mat4 inverseCameraView = glm::inverse(camera.getViewMatrix());

        const float cameraNear = std::max(camera.nearPlane, 0.001f);
        const float cameraFar = std::max(camera.farPlane, cameraNear + 0.001f);
        const uint32_t cascadeCount = clampCascadeCount(light.shadow.cascadeCount);
        const uint32_t shadowResolution = std::max(light.shadow.resolution, 1u);
        const float tanHalfFov = std::tan(camera.fov * 0.5f);

        float cascadeNear = cameraNear;
        for (uint32_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex)
        {
            const float cascadeFar = cameraNear + (cameraFar - cameraNear) *
                                                  static_cast<float>(cascadeIndex + 1u) /
                                                  static_cast<float>(cascadeCount);

            // 1.calculate the frustum corners in world space for this cascade
            std::array<glm::vec3, 8> frustumCorners{};
            uint32_t cornerIndex = 0;
            for (float depth : {cascadeNear, cascadeFar})
            {
                const float halfHeight = tanHalfFov * depth;
                const float halfWidth = halfHeight * camera.aspectRatio;
                const std::array<glm::vec3, 4> viewCorners = {
                    glm::vec3(-halfWidth, -halfHeight, -depth),
                    glm::vec3(halfWidth, -halfHeight, -depth),
                    glm::vec3(halfWidth, halfHeight, -depth),
                    glm::vec3(-halfWidth, halfHeight, -depth),
                };

                for (const glm::vec3 &viewCorner : viewCorners)
                {
                    // transform to world space
                    frustumCorners[cornerIndex++] = glm::vec3(inverseCameraView * glm::vec4(viewCorner, 1.0f));
                }
            }

            // 2. Keep the shadow texel lattice scale stable while the camera
            // rotates. Snapping only the projection center is insufficient if
            // a tight light-space AABB is still used: its width and height vary
            // with camera orientation, so worldUnitsPerTexel also varies and
            // the texel grid continuously expands or contracts around the
            // snapped center. The cascade frustum corners still move normally;
            // only the enclosing XY extent is made rotation-invariant.
            //
            // For this symmetric perspective-frustum slice, the far-plane
            // corner is the farthest corner from its view-space depth midpoint.
            // The resulting sphere is slightly less resolution-efficient than
            // a tight AABB, but its radius depends only on FOV, aspect and the
            // cascade split distances, not on camera orientation.
            const float cascadeCenterDepth = (cascadeNear + cascadeFar) * 0.5f;
            const glm::vec3 viewSpaceCenter(0.0f, 0.0f, -cascadeCenterDepth);
            glm::vec3 center = glm::vec3(
                inverseCameraView * glm::vec4(viewSpaceCenter, 1.0f));

            const float farHalfHeight = tanHalfFov * cascadeFar;
            const float farHalfWidth = farHalfHeight * camera.aspectRatio;
            const float halfDepth = (cascadeFar - cascadeNear) * 0.5f;
            float radius = glm::length(glm::vec3(farHalfWidth, farHalfHeight, halfDepth));
            radius = std::max(radius, 0.01f);

            // Leave one texel of guard space so snapping the center cannot
            // move a frustum corner outside the orthographic projection.
            if (shadowResolution > 2u)
            {
                radius *= static_cast<float>(shadowResolution) /
                          static_cast<float>(shadowResolution - 2u);
            }

            // 3. Snap the cascade center in the fixed light-space XY basis.
            // Because radius is stable under camera rotation, the texel size
            // below is stable too. The projection can therefore move only by
            // whole texels instead of sliding or rescaling continuously over
            // static world geometry. FOV, aspect or split changes may still
            // change radius and intentionally rebuild the texel lattice.
            const float worldUnitsPerTexel =
                (2.0f * radius) / static_cast<float>(shadowResolution);
            const float centerLightX = glm::dot(center, lightRight);
            const float centerLightY = glm::dot(center, lightUp);
            const float snappedCenterLightX =
                std::round(centerLightX / worldUnitsPerTexel) * worldUnitsPerTexel;
            const float snappedCenterLightY =
                std::round(centerLightY / worldUnitsPerTexel) * worldUnitsPerTexel;
            center += lightRight * (snappedCenterLightX - centerLightX);
            center += lightUp * (snappedCenterLightY - centerLightY);

            // 4. Keep the existing light-space Z fit. Z does not control the
            // shadow texel lattice in XY, so it can stay tight for depth precision.
            const glm::mat4 lightView = glm::lookAt(
                center - lightDirection * radius,
                center,
                lightUp);
            float minLightSpaceZ = std::numeric_limits<float>::max();
            float maxLightSpaceZ = std::numeric_limits<float>::lowest();
            for (const glm::vec3 &corner : frustumCorners)
            {
                const glm::vec3 lightSpaceCorner = glm::vec3(lightView * glm::vec4(corner, 1.0f));
                minLightSpaceZ = std::min(minLightSpaceZ, lightSpaceCorner.z);
                maxLightSpaceZ = std::max(maxLightSpaceZ, lightSpaceCorner.z);
            }

            // 5. Pad the light-space depth range to avoid clipping casters.
            const float zPadding = radius;
            const float zNear = std::max(0.001f, -maxLightSpaceZ - zPadding);
            const float zFar = std::max(zNear + 0.001f, -minLightSpaceZ + zPadding);
            glm::mat4 lightProjection = glm::ortho(
                -radius,
                radius,
                radius,    // Flip Y for Vulkan
                -radius,
                zNear,
                zFar);
            result[cascadeIndex] = lightProjection * lightView;

            cascadeNear = cascadeFar;
        }

        // fill remaining cascades with the last valid cascade matrix
        for (uint32_t cascadeIndex = cascadeCount; cascadeIndex < MaxShadowCascades; ++cascadeIndex)
        {
            result[cascadeIndex] = result[cascadeCount - 1u];
        }

        return result;
    }

    std::array<glm::mat4, ShadowCubemapFaceCount> ShadowResources::calculatePointLightViewProj(const PointLight &light) const
    {
        std::array<glm::mat4, ShadowCubemapFaceCount> result{};
        const glm::vec3 position = light.position;
        const float nearPlane = std::max(light.shadow.nearPlane, 0.001f);
        const float farPlane = std::max(light.shadow.farPlane, nearPlane + 0.001f);

        glm::mat4 projection = glm::perspective(glm::radians(90.0f), 1.0f, nearPlane, farPlane);    // 90-degree FOV for cubemap faces
        projection[1][1] *= -1.0f; // flip Y for Vulkan

        // CAREFUL: should match Vulkan cubemap face order: +X, -X, +Y, -Y, +Z, -Z
        const std::array<glm::vec3, ShadowCubemapFaceCount> directions = {
            glm::vec3(1.0f, 0.0f, 0.0f),
            glm::vec3(-1.0f, 0.0f, 0.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            glm::vec3(0.0f, -1.0f, 0.0f),
            glm::vec3(0.0f, 0.0f, 1.0f),
            glm::vec3(0.0f, 0.0f, -1.0f),
        };
        const std::array<glm::vec3, ShadowCubemapFaceCount> ups = {
            glm::vec3(0.0f, -1.0f, 0.0f),
            glm::vec3(0.0f, -1.0f, 0.0f),
            glm::vec3(0.0f, 0.0f, 1.0f),
            glm::vec3(0.0f, 0.0f, -1.0f),
            glm::vec3(0.0f, -1.0f, 0.0f),
            glm::vec3(0.0f, -1.0f, 0.0f),
        };

        for (uint32_t faceIndex = 0; faceIndex < ShadowCubemapFaceCount; ++faceIndex)
        {
            result[faceIndex] = projection * glm::lookAt(position, position + directions[faceIndex], ups[faceIndex]);
        }

        return result;
    }

    glm::mat4 ShadowResources::calculateSpotLightViewProj(const SpotLight &light) const
    {
        const glm::vec3 direction = normalizeOrDefault(light.direction, glm::vec3(0.0f, -1.0f, 0.0f));
        const float nearPlane = std::max(light.shadow.nearPlane, 0.001f);
        const float farPlane = std::max(light.shadow.farPlane, nearPlane + 0.001f);
        const float fov = std::clamp(light.outerConeAngle * 2.0f, glm::radians(1.0f), glm::radians(175.0f));

        glm::mat4 projection = glm::perspective(fov, 1.0f, nearPlane, farPlane);
        projection[1][1] *= -1.0f; // flip Y for Vulkan
        const glm::mat4 view = glm::lookAt(light.position, light.position + direction, chooseUp(direction));
        return projection * view;
    }
} // namespace rmRenderer
