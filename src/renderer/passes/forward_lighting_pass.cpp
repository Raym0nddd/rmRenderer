#include "renderer/passes/forward_lighting_pass.hpp"

#include "macro.hpp"
#include "upload_manager.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>

namespace rmRenderer
{
    void ForwardLightingPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        allocator = setupInfo.allocator;
        frameCount = setupInfo.frameCount;
        renderingConfig = setupInfo.renderingConfig;
        transparentRenderingConfig = setupInfo.transparentRenderingConfig;
        weightedRenderingConfig = setupInfo.weightedRenderingConfig;
        ppllGatherRenderingConfig = setupInfo.ppllGatherRenderingConfig;
        iblResource = setupInfo.iblResource;
        materialDescriptorSetLayout = setupInfo.materialDescriptorSetLayout;
        lightDescriptorSetLayout = setupInfo.lightDescriptorSetLayout;
        shadowDescriptorSetLayout = setupInfo.shadowDescriptorSetLayout;
        usePrepassDepth = setupInfo.usePrepassDepth;
        useSurfaceCache = setupInfo.useSurfaceCache;
        reflectionsEnabled = setupInfo.reflectionsEnabled;

        RM_ASSERT(device, "ForwardLightingPass requires a valid Vulkan device.");
        RM_ASSERT(allocator, "ForwardLightingPass requires a valid VMA allocator.");
        RM_ASSERT(frameCount > 0, "ForwardLightingPass requires at least one frame resource.");
        RM_ASSERT(
            !renderingConfig.colorAttachmentFormats.empty() &&
                renderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "ForwardLightingPass requires a valid color attachment format.");
        RM_ASSERT(
            renderingConfig.depthAttachmentFormat !=
                vk::Format::eUndefined,
            "ForwardLightingPass requires a valid depth format.");
        RM_ASSERT(
            !transparentRenderingConfig.colorAttachmentFormats.empty() &&
                transparentRenderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "ForwardLightingPass requires a valid transparent color attachment format.");
        RM_ASSERT(
            transparentRenderingConfig.depthAttachmentFormat !=
                vk::Format::eUndefined,
            "ForwardLightingPass requires a valid transparent depth format.");
        RM_ASSERT(materialDescriptorSetLayout, "ForwardLightingPass requires a material descriptor set layout.");
        RM_ASSERT(lightDescriptorSetLayout, "ForwardLightingPass requires a light descriptor set layout.");
        RM_ASSERT(shadowDescriptorSetLayout, "ForwardLightingPass requires a shadow descriptor set layout.");

        createFrameData();
        createDescriptorSetLayouts();
        createDescriptorPoolAndSets();
        writeFrameDataDescriptors();
        writeIBLDescriptors();

        vk::SamplerCreateInfo aoSamplerInfo{};
        aoSamplerInfo.setMagFilter(vk::Filter::eNearest)
            .setMinFilter(vk::Filter::eNearest)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge);
        auto [aoSamplerResult, aoSampler] = device.createSampler(aoSamplerInfo);
        VK_CHECK(aoSamplerResult);
        ambientOcclusionSampler = aoSampler;
        createPipelines();
    }

    void ForwardLightingPass::updateFrameData(
        uint32_t frameIndex,
        const Camera &camera,
        const glm::mat4 &jitteredProjection,
        const glm::mat4 &currentViewProjection,
        const glm::mat4 &previousViewProjection)
    {
        if (frameIndex >= frames.size() || !frames[frameIndex].mappedPtr)
        {
            RM_ASSERT(false, "ForwardLightingPass received invalid frame state.");
            return;
        }

        UBOData uboData{};
        uboData.cameraPos = camera.getPosition();
        uboData.view = camera.getViewMatrix();
        uboData.proj = jitteredProjection;
        uboData.currentViewProjection = currentViewProjection;
        uboData.previousViewProjection = previousViewProjection;
        uboData.iblPrefilterMipLevels = iblResource.prefilteredMapMipLevels;

        std::memcpy(frames[frameIndex].mappedPtr, &uboData, sizeof(UBOData));
        VK_CHECK(vmaFlushAllocation(
            allocator,
            frames[frameIndex].allocation,
            0,
            sizeof(UBOData)));
    }

    void ForwardLightingPass::recordOpaque(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !opaquePipeline || !maskPipeline ||
            recordInfo.frameIndex >= frames.size() ||
            !recordInfo.materialDescriptorSet ||
            !recordInfo.lightDescriptorSet ||
            !recordInfo.shadowDescriptorSet ||
            !recordInfo.ambientOcclusion || !recordInfo.scene ||
            !recordInfo.opaqueDraws || !recordInfo.maskedDraws)
        {
            RM_ASSERT(false, "ForwardLightingPass received invalid record state.");
            return;
        }

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "Forward.Opaque",
            DebugLabelColor::Forward);

        // Geometry and sampled AO are shared by the opaque and masked draw buckets.
        recordInfo.commandBuffer.bindVertexBuffers(
            0,
            recordInfo.scene->vertexBuffer,
            vk::DeviceSize{0});
        recordInfo.commandBuffer.bindIndexBuffer(
            recordInfo.scene->indexBuffer,
            0,
            recordInfo.scene->indexType);

        updateAmbientOcclusionDescriptor(
            recordInfo.frameIndex,
            recordInfo.ambientOcclusion);

        updateSurfaceDescriptor(recordInfo.frameIndex,
            recordInfo.surface ? recordInfo.surface : recordInfo.ambientOcclusion);

        // Prepass and Forward visit equal-depth draws in the same order; both retain the last owner.
        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            opaquePipeline.getPipeline());
        bindSceneResources(
            recordInfo.commandBuffer,
            opaquePipeline.getLayout(),
            recordInfo.frameIndex,
            recordInfo.materialDescriptorSet,
            recordInfo.lightDescriptorSet,
            recordInfo.shadowDescriptorSet);
        recordDrawBucket(
            recordInfo.commandBuffer,
            opaquePipeline.getLayout(),
            *recordInfo.opaqueDraws);

        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            maskPipeline.getPipeline());
        bindSceneResources(
            recordInfo.commandBuffer,
            maskPipeline.getLayout(),
            recordInfo.frameIndex,
            recordInfo.materialDescriptorSet,
            recordInfo.lightDescriptorSet,
            recordInfo.shadowDescriptorSet);
        recordDrawBucket(
            recordInfo.commandBuffer,
            maskPipeline.getLayout(),
            *recordInfo.maskedDraws);
    }

    void ForwardLightingPass::recordTransparent(
        const TransparentRecordInfo &recordInfo, bool useBaseColorForValidation)
    {
        recordTransparentDraws(recordInfo, transparentPipeline, RenderDomain::Blend,
            nullptr, false, useBaseColorForValidation);
    }

    void ForwardLightingPass::recordWeightedBlend(
        const TransparentRecordInfo &recordInfo,
        const WboitSettings &settings,
        bool visualizeWeight, bool useBaseColorForValidation)
    {
        recordTransparentDraws(recordInfo, weightedPipeline, RenderDomain::WeightedBlend,
            &settings, visualizeWeight, useBaseColorForValidation);
    }

    void ForwardLightingPass::writePpllFrameResourceDescriptors(
        uint32_t frameIndex, const PpllFrameBinding &binding)
    {
        RM_ASSERT(frameIndex < ppllGatherDescriptorSets.size(),
            "PPLL gather received an invalid descriptor frame slot.");
        // Called after setup or a resource rebuild, before these sets are recorded again.
        writePpllFrameDescriptors(device, ppllGatherDescriptorSets[frameIndex], binding);
    }

    void ForwardLightingPass::recordPpllGather(const TransparentRecordInfo &recordInfo,
        const PpllFrameBinding &binding, bool useBaseColorForValidation)
    {
        RM_ASSERT(recordInfo.commandBuffer && ppllGatherPipeline && binding &&
                recordInfo.frameIndex < ppllGatherDescriptorSets.size(),
            "PPLL gather requires an active pipeline and complete frame bindings.");
        // Storage references were written at resource creation; recording only binds this slot.
        recordInfo.commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
            ppllGatherPipeline.getLayout(), 6, ppllGatherDescriptorSets[recordInfo.frameIndex], {});
        recordTransparentDraws(recordInfo, ppllGatherPipeline, RenderDomain::PpllGather, nullptr, false,
            useBaseColorForValidation, binding.nodeCapacity);
    }

    void ForwardLightingPass::recordTransparentDraws(
        const TransparentRecordInfo &recordInfo,
        const GraphicsPipeline &drawPipeline,
        RenderDomain renderDomain,
        const WboitSettings *settings,
        bool visualizeWeight, bool useBaseColorForValidation, uint32_t nodeCapacity)
    {
        if (!recordInfo.commandBuffer || !drawPipeline ||
            recordInfo.frameIndex >= frames.size() ||
            !recordInfo.materialDescriptorSet ||
            !recordInfo.lightDescriptorSet ||
            !recordInfo.shadowDescriptorSet ||
            !recordInfo.ambientOcclusion || !recordInfo.scene)
        {
            RM_ASSERT(false, "ForwardLightingPass received invalid transparent record state.");
            return;
        }

        if (recordInfo.draws.empty())
        {
            return;
        }

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            renderDomain == RenderDomain::PpllGather ? "Forward.TransparentPpll" :
                (renderDomain == RenderDomain::WeightedBlend
                    ? "Forward.TransparentWeighted" : "Forward.TransparentSorted"),
            DebugLabelColor::Forward);

        // Bind the mesh buffers once; each item below supplies its own model/material state.
        recordInfo.commandBuffer.bindVertexBuffers(
            0,
            recordInfo.scene->vertexBuffer,
            vk::DeviceSize{0});
        recordInfo.commandBuffer.bindIndexBuffer(
            recordInfo.scene->indexBuffer,
            0,
            recordInfo.scene->indexType);

        // Reuse Forward camera/material/IBL/light/shadow/AO bindings for all transparent domains.
        updateAmbientOcclusionDescriptor(
            recordInfo.frameIndex,
            recordInfo.ambientOcclusion);
        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            drawPipeline.getPipeline());
        bindSceneResources(
            recordInfo.commandBuffer,
            drawPipeline.getLayout(),
            recordInfo.frameIndex,
            recordInfo.materialDescriptorSet,
            recordInfo.lightDescriptorSet,
            recordInfo.shadowDescriptorSet);
        // Sorted/WBOIT/PPLL select their output pipeline explicitly; draw submission stays shared.
        recordDrawItems(
            recordInfo.commandBuffer,
            drawPipeline.getLayout(),
            recordInfo.draws,
            settings,
            visualizeWeight, useBaseColorForValidation, nodeCapacity);
    }

    void ForwardLightingPass::rebuildPipelines(
        const PipelineRenderingConfig &newRenderingConfig,
        const PipelineRenderingConfig &newTransparentRenderingConfig,
        const PipelineRenderingConfig &newWeightedRenderingConfig,
        const PipelineRenderingConfig &newPpllGatherRenderingConfig,
        bool newUsePrepassDepth, bool newUseSurfaceCache, bool newReflectionsEnabled)
    {
        RM_ASSERT(
            !newRenderingConfig.colorAttachmentFormats.empty() &&
                newRenderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "ForwardLightingPass requires a valid color attachment format.");
        RM_ASSERT(
            newRenderingConfig.depthAttachmentFormat !=
                vk::Format::eUndefined,
            "ForwardLightingPass requires a valid depth format.");

        RM_ASSERT(
            !newTransparentRenderingConfig.colorAttachmentFormats.empty() &&
                newTransparentRenderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "ForwardLightingPass requires a valid transparent color attachment format.");
        RM_ASSERT(
            newTransparentRenderingConfig.depthAttachmentFormat !=
                vk::Format::eUndefined,
            "ForwardLightingPass requires a valid transparent depth format.");

        if (renderingConfig == newRenderingConfig &&
            transparentRenderingConfig == newTransparentRenderingConfig &&
            weightedRenderingConfig == newWeightedRenderingConfig &&
            ppllGatherRenderingConfig == newPpllGatherRenderingConfig &&
            usePrepassDepth == newUsePrepassDepth &&
            useSurfaceCache == newUseSurfaceCache &&
            reflectionsEnabled == newReflectionsEnabled &&
            opaquePipeline && maskPipeline && transparentPipeline &&
            (newWeightedRenderingConfig.colorAttachmentFormats.empty() || weightedPipeline) &&
            (newPpllGatherRenderingConfig.depthAttachmentFormat == vk::Format::eUndefined || ppllGatherPipeline))
        {
            return;
        }

        renderingConfig = newRenderingConfig;
        transparentRenderingConfig = newTransparentRenderingConfig;
        weightedRenderingConfig = newWeightedRenderingConfig;
        ppllGatherRenderingConfig = newPpllGatherRenderingConfig;
        usePrepassDepth = newUsePrepassDepth;
        useSurfaceCache = newUseSurfaceCache;
        reflectionsEnabled = newReflectionsEnabled;
        opaquePipeline.cleanup();
        maskPipeline.cleanup();
        transparentPipeline.cleanup();
        weightedPipeline.cleanup();
        ppllGatherPipeline.cleanup();
        createPipelines();
    }

    void ForwardLightingPass::cleanup()
    {
        ppllGatherPipeline.cleanup();
        ppllGatherDescriptorSets.clear();
        ppllGatherRenderingConfig = {};
        transparentPipeline.cleanup();
        weightedPipeline.cleanup();
        maskPipeline.cleanup();
        opaquePipeline.cleanup();

        if (device && ambientOcclusionSampler)
        {
            device.destroySampler(ambientOcclusionSampler);
        }
        ambientOcclusionSampler = nullptr;

        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
        }
        descriptorPool = nullptr;
        iblDescriptorSet = nullptr;
        ambientOcclusionDescriptorSets.clear();
        ambientOcclusionDescriptorViews.clear();

        if (device && ppllGatherDescriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(ppllGatherDescriptorSetLayout);
        }
        ppllGatherDescriptorSetLayout = nullptr;
        if (device && iblDescriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(iblDescriptorSetLayout);
        }
        if (device && ambientOcclusionDescriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(ambientOcclusionDescriptorSetLayout);
        }
        if (device && uboDescriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(uboDescriptorSetLayout);
        }
        iblDescriptorSetLayout = nullptr;
        ambientOcclusionDescriptorSetLayout = nullptr;
        uboDescriptorSetLayout = nullptr;

        for (FrameData &frame : frames)
        {
            if (allocator && frame.allocation && frame.mappedPtr)
            {
                vmaUnmapMemory(allocator, frame.allocation);
            }
            if (allocator && frame.buffer)
            {
                vmaDestroyBuffer(allocator, frame.buffer, frame.allocation);
            }
            frame = {};
        }
        frames.clear();

        iblResource = {};
        materialDescriptorSetLayout = nullptr;
        lightDescriptorSetLayout = nullptr;
        shadowDescriptorSetLayout = nullptr;
        renderingConfig = {};
        transparentRenderingConfig = {};
        weightedRenderingConfig = {};
        frameCount = 0;
        allocator = nullptr;
        device = nullptr;
    }

    void ForwardLightingPass::createFrameData()
    {
        frames.resize(frameCount);
        for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
        {
            FrameData &frame = frames[frameIndex];
            UploadManager::createBuffer(
                allocator,
                sizeof(UBOData),
                vk::BufferUsageFlagBits::eUniformBuffer,
                VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
                VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                frame.buffer,
                frame.allocation,
                "Forward.UBO[" + std::to_string(frameIndex) + "]");

            auto mapResult =
                vmaMapMemory(allocator, frame.allocation, &frame.mappedPtr);
            VK_CHECK(mapResult);
        }
    }

    void ForwardLightingPass::createDescriptorSetLayouts()
    {
        vk::DescriptorSetLayoutBinding uboBinding{};
        uboBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eUniformBuffer)
            .setDescriptorCount(1)
            .setStageFlags(
                vk::ShaderStageFlagBits::eVertex |
                vk::ShaderStageFlagBits::eFragment);
        vk::DescriptorSetLayoutCreateInfo uboLayoutInfo{};
        uboLayoutInfo.setBindings(uboBinding);
        auto [uboResult, uboLayout] =
            device.createDescriptorSetLayout(uboLayoutInfo);
        VK_CHECK(uboResult);
        uboDescriptorSetLayout = uboLayout;

        std::array<vk::DescriptorSetLayoutBinding, 3> iblBindings{};
        for (uint32_t bindingIndex = 0; bindingIndex < iblBindings.size(); ++bindingIndex)
        {
            iblBindings[bindingIndex]
                .setBinding(bindingIndex)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
                .setDescriptorCount(1)
                .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        }
        vk::DescriptorSetLayoutCreateInfo iblLayoutInfo{};
        iblLayoutInfo.setBindings(iblBindings);
        auto [iblResult, iblLayout] =
            device.createDescriptorSetLayout(iblLayoutInfo);
        VK_CHECK(iblResult);
        iblDescriptorSetLayout = iblLayout;

        vk::DescriptorSetLayoutBinding aoBinding{};
        aoBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        vk::DescriptorSetLayoutCreateInfo aoLayoutInfo{};
        auto surfaceBinding = aoBinding;
        surfaceBinding.setBinding(1);
        const std::array screenBindings{aoBinding, surfaceBinding};
        aoLayoutInfo.setBindings(screenBindings);
        auto [aoResult, aoLayout] =
            device.createDescriptorSetLayout(aoLayoutInfo);
        VK_CHECK(aoResult);
        ambientOcclusionDescriptorSetLayout = aoLayout;
        ppllGatherDescriptorSetLayout = createPpllDescriptorSetLayout(
            device, "Forward.PpllGather.DescriptorSetLayout");

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            uboDescriptorSetLayout,
            "Forward.UBO.DescriptorSetLayout");
        debugUtils.setObjectName(
            iblDescriptorSetLayout,
            "Forward.IBL.DescriptorSetLayout");
        debugUtils.setObjectName(
            ambientOcclusionDescriptorSetLayout,
            "Forward.AO.DescriptorSetLayout");
    }

    void ForwardLightingPass::createDescriptorPoolAndSets()
    {
        const std::array poolSizes = {
            vk::DescriptorPoolSize{
                vk::DescriptorType::eUniformBuffer,
                frameCount,
            },
            vk::DescriptorPoolSize{
                vk::DescriptorType::eCombinedImageSampler,
                3 + 2 * frameCount,
            },
            vk::DescriptorPoolSize{vk::DescriptorType::eStorageImage, 2 * frameCount},
            vk::DescriptorPoolSize{vk::DescriptorType::eStorageBuffer, 2 * frameCount},
        };

        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSizes)
            .setMaxSets(frameCount * 3 + 1);
        auto [poolResult, createdPool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        descriptorPool = createdPool;

        // One pass-owned pool allocates UBO, IBL, AO, and PPLL Gather sets.
        std::vector<vk::DescriptorSetLayout> setLayouts;
        setLayouts.reserve(frameCount * 3 + 1);
        setLayouts.insert(
            setLayouts.end(),
            frameCount,
            uboDescriptorSetLayout);
        setLayouts.push_back(iblDescriptorSetLayout);
        setLayouts.insert(
            setLayouts.end(),
            frameCount,
            ambientOcclusionDescriptorSetLayout);
        setLayouts.insert(setLayouts.end(), frameCount, ppllGatherDescriptorSetLayout);

        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(descriptorPool)
            .setSetLayouts(setLayouts);
        auto [allocateResult, descriptorSets] =
            device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(allocateResult);

        for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
        {
            frames[frameIndex].descriptorSet = descriptorSets[frameIndex];
        }
        iblDescriptorSet = descriptorSets[frameCount];
        ambientOcclusionDescriptorSets.assign(
            descriptorSets.begin() + frameCount + 1,
            descriptorSets.begin() + frameCount * 2 + 1);
        ppllGatherDescriptorSets.assign(
            descriptorSets.begin() + frameCount * 2 + 1,
            descriptorSets.end());
        ambientOcclusionDescriptorViews.assign(frameCount, nullptr);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(descriptorPool, "Forward.DescriptorPool");
        debugUtils.setObjectName(iblDescriptorSet, "Forward.IBL.DescriptorSet");
        for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
        {
            debugUtils.setObjectName(
                frames[frameIndex].descriptorSet,
                "Forward.UBO.DescriptorSet[" + std::to_string(frameIndex) + "]");
        }
        for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
        {
            debugUtils.setObjectName(
                ambientOcclusionDescriptorSets[frameIndex],
                "Forward.AO.DescriptorSet[" + std::to_string(frameIndex) + "]");
            debugUtils.setObjectName(
                ppllGatherDescriptorSets[frameIndex],
                "Forward.PpllGather.DescriptorSet[" + std::to_string(frameIndex) + "]");
        }
    }

    void ForwardLightingPass::writeFrameDataDescriptors()
    {
        for (FrameData &frame : frames)
        {
            vk::DescriptorBufferInfo bufferInfo{};
            bufferInfo.setBuffer(frame.buffer)
                .setOffset(0)
                .setRange(sizeof(UBOData));
            vk::WriteDescriptorSet descriptorWrite{};
            descriptorWrite.setDstSet(frame.descriptorSet)
                .setDstBinding(0)
                .setDescriptorType(vk::DescriptorType::eUniformBuffer)
                .setBufferInfo(bufferInfo);
            device.updateDescriptorSets(descriptorWrite, {});
        }
    }

    void ForwardLightingPass::writeIBLDescriptors()
    {
        RM_ASSERT(
            iblResource.irradianceMap.imageView &&
                iblResource.prefilteredMap.imageView &&
                iblResource.brdfLUT.imageView &&
                iblResource.cubeSampler &&
                iblResource.brdfLUTSampler,
            "ForwardLightingPass requires valid IBL resources.");

        std::array<vk::DescriptorImageInfo, 3> imageInfos{};
        imageInfos[0]
            .setSampler(iblResource.cubeSampler)
            .setImageView(iblResource.irradianceMap.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
        imageInfos[1]
            .setSampler(iblResource.cubeSampler)
            .setImageView(iblResource.prefilteredMap.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
        imageInfos[2]
            .setSampler(iblResource.brdfLUTSampler)
            .setImageView(iblResource.brdfLUT.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

        std::array<vk::WriteDescriptorSet, 3> descriptorWrites{};
        for (uint32_t bindingIndex = 0;
             bindingIndex < descriptorWrites.size();
             ++bindingIndex)
        {
            descriptorWrites[bindingIndex]
                .setDstSet(iblDescriptorSet)
                .setDstBinding(bindingIndex)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
                .setImageInfo(imageInfos[bindingIndex]);
        }
        device.updateDescriptorSets(descriptorWrites, {});
    }

    void ForwardLightingPass::invalidateScreenDescriptorCache()
    {
        std::fill(
            ambientOcclusionDescriptorViews.begin(),
            ambientOcclusionDescriptorViews.end(),
            vk::ImageView{});
        for (FrameData &frame : frames)
        {
            frame.surfaceDescriptorBinding = vk::DescriptorImageInfo{};
        }
    }

    void ForwardLightingPass::updateAmbientOcclusionDescriptor(
        uint32_t frameIndex,
        const PassImageBinding &ambientOcclusion)
    {
        if (frameIndex >= ambientOcclusionDescriptorSets.size() ||
            frameIndex >= ambientOcclusionDescriptorViews.size())
        {
            RM_ASSERT(false, "ForwardLightingPass received an invalid AO descriptor frame.");
            return;
        }

        if (ambientOcclusionDescriptorViews[frameIndex] == ambientOcclusion.imageView)
        {
            return;
        }

        const vk::DescriptorImageInfo imageInfo(
            ambientOcclusionSampler,
            ambientOcclusion.imageView,
            ambientOcclusion.layout);
        vk::WriteDescriptorSet write{};
        write.setDstSet(ambientOcclusionDescriptorSets[frameIndex])
            .setDstBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setImageInfo(imageInfo);
        device.updateDescriptorSets(write, {});
        ambientOcclusionDescriptorViews[frameIndex] = ambientOcclusion.imageView;
    }

    void ForwardLightingPass::updateSurfaceDescriptor(
        uint32_t frameIndex, const PassImageBinding &surface)
    {
        auto &cachedBinding = frames[frameIndex].surfaceDescriptorBinding;
        if (cachedBinding.imageView == surface.imageView && cachedBinding.imageLayout == surface.layout)
        {
            return;
        }

        const vk::DescriptorImageInfo imageInfo(
            ambientOcclusionSampler, surface.imageView, surface.layout);
        const auto write = vk::WriteDescriptorSet{}
            .setDstSet(ambientOcclusionDescriptorSets[frameIndex]).setDstBinding(1)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(imageInfo);
        device.updateDescriptorSets(write, {});
        cachedBinding = imageInfo;
    }

    void ForwardLightingPass::bindSceneResources(
        vk::CommandBuffer commandBuffer,
        vk::PipelineLayout pipelineLayout,
        uint32_t frameIndex,
        vk::DescriptorSet materialDescriptorSet,
        vk::DescriptorSet lightDescriptorSet,
        vk::DescriptorSet shadowDescriptorSet)
    {
        const std::array descriptorSets = {
            frames[frameIndex].descriptorSet,
            materialDescriptorSet,
            iblDescriptorSet,
            lightDescriptorSet,
            shadowDescriptorSet,
            ambientOcclusionDescriptorSets[frameIndex],
        };
        commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            pipelineLayout,
            0,
            descriptorSets,
            {});
    }

    void ForwardLightingPass::recordDrawBucket(
        vk::CommandBuffer commandBuffer,
        vk::PipelineLayout pipelineLayout,
        const SceneDrawBucket &drawBucket)
    {
        if (!drawBucket.oneSided.empty())
        {
            recordDrawItems(
                commandBuffer,
                pipelineLayout,
                drawBucket.oneSided);
        }

        if (!drawBucket.doubleSided.empty())
        {
            recordDrawItems(
                commandBuffer,
                pipelineLayout,
                drawBucket.doubleSided);
        }
    }

    void ForwardLightingPass::recordDrawItems(
        vk::CommandBuffer commandBuffer,
        vk::PipelineLayout pipelineLayout,
        std::span<const SceneDrawItem> drawItems,
        const WboitSettings *settings,
        bool visualizeWeight, bool useBaseColorForValidation, uint32_t nodeCapacity)
    {
        std::optional<bool> currentDoubleSided;
        for (const SceneDrawItem &drawItem : drawItems)
        {
            if (!currentDoubleSided ||
                *currentDoubleSided != drawItem.doubleSided)
            {
                commandBuffer.setCullMode(
                    drawItem.doubleSided
                        ? vk::CullModeFlags{}
                        : vk::CullModeFlags(
                              vk::CullModeFlagBits::eBack));
                currentDoubleSided = drawItem.doubleSided;
            }

            PushConstants pushConstants{
                .model = drawItem.model,
                .materialIndex = drawItem.materialIndex,
                .debugFlags = (visualizeWeight ? 1u : 0u) | (useBaseColorForValidation ? 2u : 0u),
                .stableDrawKey = drawItem.stableOrder,
                .nodeCapacity = nodeCapacity,
            };
            if (settings)
            {
                pushConstants.weightMode = static_cast<uint32_t>(settings->weightMode);
                pushConstants.depthScale = settings->depthScale;
                pushConstants.alphaScale = settings->alphaScale;
                pushConstants.weightScale = settings->weightScale;
                pushConstants.minWeight = settings->minWeight;
                pushConstants.maxWeight = settings->maxWeight;
            }
            commandBuffer.pushConstants(
                pipelineLayout,
                vk::ShaderStageFlagBits::eVertex |
                    vk::ShaderStageFlagBits::eFragment,
                0,
                sizeof(PushConstants),
                &pushConstants);
            commandBuffer.drawIndexed(
                drawItem.indexCount,
                1,
                drawItem.firstIndex,
                drawItem.vertexOffset,
                0);
        }
    }

    void ForwardLightingPass::createPipelines()
    {
        static_assert(static_cast<uint32_t>(RenderDomain::Opaque) == 0u);
        static_assert(static_cast<uint32_t>(RenderDomain::Mask) == 1u);
        static_assert(static_cast<uint32_t>(RenderDomain::Blend) == 2u);
        static_assert(static_cast<uint32_t>(RenderDomain::WeightedBlend) == 3u);
        static_assert(static_cast<uint32_t>(RenderDomain::PpllGather) == 4u);

        createPipeline(
            RenderDomain::Opaque,
            renderingConfig,
            opaquePipeline,
            "Forward.Opaque.Pipeline");
        createPipeline(
            RenderDomain::Mask,
            renderingConfig,
            maskPipeline,
            "Forward.Mask.Pipeline");
        createPipeline(
            RenderDomain::Blend,
            transparentRenderingConfig,
            transparentPipeline,
            "Forward.TransparentSorted.Pipeline");
        if (!weightedRenderingConfig.colorAttachmentFormats.empty())
        {
            createPipeline(
                RenderDomain::WeightedBlend,
                weightedRenderingConfig,
                weightedPipeline,
                "Forward.TransparentWeighted.Pipeline");
        }
        if (ppllGatherRenderingConfig.depthAttachmentFormat != vk::Format::eUndefined)
        {
            createPipeline(RenderDomain::PpllGather, ppllGatherRenderingConfig,
                ppllGatherPipeline, "Forward.TransparentPpll.Pipeline");
        }
    }

    void ForwardLightingPass::createPipeline(
        RenderDomain renderDomain,
        const PipelineRenderingConfig &config,
        GraphicsPipeline &outPipeline,
        const char *debugName)
    {
        if (renderDomain == RenderDomain::PpllGather)
        {
            // Gather has storage side effects and a read-only opaque depth attachment, but no color output.
            RM_ASSERT(config.colorAttachmentFormats.empty() &&
                    config.depthAttachmentFormat != vk::Format::eUndefined &&
                    config.depthAttachmentFormat == transparentRenderingConfig.depthAttachmentFormat &&
                    config.stencilAttachmentFormat == vk::Format::eUndefined &&
                    config.rasterizationSamples == transparentRenderingConfig.rasterizationSamples,
                "PPLL Gather requires a matching depth-only rendering configuration.");
            RM_ASSERT(ppllGatherDescriptorSetLayout &&
                    VulkanManager::getInstance().isFragmentStoresAndAtomicsEnabled(),
                "PPLL Gather requires storage descriptors and fragment atomics.");
            RM_ASSERT(config.rasterizationSamples == vk::SampleCountFlagBits::e1 ||
                    VulkanManager::getInstance().isPostDepthCoverageEnabled(),
                "MSAA PPLL Gather requires enabled post-depth coverage.");
        }

        std::vector<vk::DescriptorSetLayout> setLayouts = {
            uboDescriptorSetLayout,
            materialDescriptorSetLayout,
            iblDescriptorSetLayout,
            lightDescriptorSetLayout,
            shadowDescriptorSetLayout,
            ambientOcclusionDescriptorSetLayout,
        };

        if (renderDomain == RenderDomain::PpllGather)
        {
            setLayouts.push_back(ppllGatherDescriptorSetLayout);
        }

        vk::PushConstantRange pushConstantRange{};
        pushConstantRange
            .setStageFlags(
                vk::ShaderStageFlagBits::eVertex |
                vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(PushConstants));

        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(setLayouts)
            .setPushConstantRanges(pushConstantRange);
        auto [layoutResult, pipelineLayout] =
            device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);

        vk::ShaderModule forwardVert =
            VulkanManager::getInstance().createShaderModule("shaders/pbr_forward.vert");
        vk::ShaderModule forwardFrag =
            VulkanManager::getInstance().createShaderModule(renderDomain == RenderDomain::PpllGather
                ? (config.rasterizationSamples == vk::SampleCountFlagBits::e1
                    ? "shaders/pbr_ppll_gather.frag" : "shaders/pbr_ppll_gather_msaa.frag")
                : "shaders/pbr_forward.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(forwardVert)
            .setPName("main");
        shaderStages[1]
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(forwardFrag)
            .setPName("main");

        const bool opaqueDomain = renderDomain == RenderDomain::Opaque ||
            renderDomain == RenderDomain::Mask;
        const std::array<uint32_t, 3> constants{
            static_cast<uint32_t>(renderDomain),
            opaqueDomain && reflectionsEnabled ? 1u : 0u,
            opaqueDomain && useSurfaceCache ? 1u : 0u};
        const std::array entries{
            vk::SpecializationMapEntry(6, 0, sizeof(uint32_t)),
            vk::SpecializationMapEntry(7, 4, sizeof(uint32_t)),
            vk::SpecializationMapEntry(8, 8, sizeof(uint32_t))};
        vk::SpecializationInfo specializationInfo{};
        specializationInfo
            .setMapEntries(entries)
            .setDataSize(sizeof(constants))
            .setPData(constants.data());
        shaderStages[1].setPSpecializationInfo(&specializationInfo);

        vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
        vk::VertexInputBindingDescription bindingDescription{};
        bindingDescription.setBinding(0)
            .setStride(sizeof(Vertex))
            .setInputRate(vk::VertexInputRate::eVertex);
        std::array<vk::VertexInputAttributeDescription, 4> attributeDescriptions{};
        attributeDescriptions[0]
            .setBinding(0)
            .setLocation(0)
            .setFormat(vk::Format::eR32G32B32Sfloat)
            .setOffset(offsetof(Vertex, position));
        attributeDescriptions[1]
            .setBinding(0)
            .setLocation(1)
            .setFormat(vk::Format::eR32G32B32Sfloat)
            .setOffset(offsetof(Vertex, normal));
        attributeDescriptions[2]
            .setBinding(0)
            .setLocation(2)
            .setFormat(vk::Format::eR32G32Sfloat)
            .setOffset(offsetof(Vertex, texCoord));
        attributeDescriptions[3]
            .setBinding(0)
            .setLocation(3)
            .setFormat(vk::Format::eR32G32B32A32Sfloat)
            .setOffset(offsetof(Vertex, tangent));
        vertexInputInfo.setVertexBindingDescriptions(bindingDescription)
            .setVertexAttributeDescriptions(attributeDescriptions);

        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.setTopology(vk::PrimitiveTopology::eTriangleList)
            .setPrimitiveRestartEnable(false);

        const std::array dynamicStates = {
            vk::DynamicState::eViewport,
            vk::DynamicState::eScissor,
            vk::DynamicState::eCullMode,
        };
        vk::PipelineDynamicStateCreateInfo dynamicState{};
        dynamicState.setDynamicStates(dynamicStates);

        vk::PipelineViewportStateCreateInfo viewportState{};
        viewportState.setViewportCount(1)
            .setScissorCount(1);

        vk::PipelineRasterizationStateCreateInfo rasterizer{};
        rasterizer.setDepthClampEnable(false)
            .setRasterizerDiscardEnable(false)
            .setPolygonMode(vk::PolygonMode::eFill)
            .setCullMode(vk::CullModeFlagBits::eBack)
            .setFrontFace(vk::FrontFace::eCounterClockwise)
            .setDepthBiasEnable(false)
            .setLineWidth(1.0f);

        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setSampleShadingEnable(false)
            .setAlphaToCoverageEnable(false)
            .setRasterizationSamples(
                config.rasterizationSamples);

        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(opaqueDomain && !usePrepassDepth)
            .setDepthCompareOp(opaqueDomain && usePrepassDepth
                ? vk::CompareOp::eEqual : vk::CompareOp::eLess)
            .setDepthBoundsTestEnable(false)
            .setStencilTestEnable(false);

        vk::PipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment
            .setColorWriteMask(
                vk::ColorComponentFlagBits::eR |
                vk::ColorComponentFlagBits::eG |
                vk::ColorComponentFlagBits::eB |
                vk::ColorComponentFlagBits::eA)
            .setBlendEnable(renderDomain == RenderDomain::Blend);

        if (renderDomain == RenderDomain::Blend)
        {
            colorBlendAttachment
                .setSrcColorBlendFactor(vk::BlendFactor::eOne)
                .setDstColorBlendFactor(vk::BlendFactor::eOneMinusSrcAlpha)
                .setColorBlendOp(vk::BlendOp::eAdd)
                .setSrcAlphaBlendFactor(vk::BlendFactor::eOne)
                .setDstAlphaBlendFactor(vk::BlendFactor::eOneMinusSrcAlpha)
                .setAlphaBlendOp(vk::BlendOp::eAdd);
        }

        const std::vector<vk::Format> &colorFormats =
            config.colorAttachmentFormats;
        std::vector<vk::PipelineColorBlendAttachmentState>
            colorBlendAttachments(
                colorFormats.size(),
                colorBlendAttachment);

        if (renderDomain == RenderDomain::WeightedBlend)
        {
            RM_ASSERT(colorBlendAttachments.size() == 2,
                "Weighted gather requires two color attachments.");
            colorBlendAttachments[0].setBlendEnable(true)
                .setSrcColorBlendFactor(vk::BlendFactor::eOne)
                .setDstColorBlendFactor(vk::BlendFactor::eOne)
                .setColorBlendOp(vk::BlendOp::eAdd)
                .setSrcAlphaBlendFactor(vk::BlendFactor::eOne)
                .setDstAlphaBlendFactor(vk::BlendFactor::eOne)
                .setAlphaBlendOp(vk::BlendOp::eAdd);
            colorBlendAttachments[1].setColorWriteMask(vk::ColorComponentFlagBits::eR)
                .setBlendEnable(true)
                .setSrcColorBlendFactor(vk::BlendFactor::eZero)
                .setDstColorBlendFactor(vk::BlendFactor::eOneMinusSrcColor)
                .setColorBlendOp(vk::BlendOp::eAdd)
                .setSrcAlphaBlendFactor(vk::BlendFactor::eZero)
                .setDstAlphaBlendFactor(vk::BlendFactor::eOneMinusSrcAlpha)
                .setAlphaBlendOp(vk::BlendOp::eAdd);
        }

        vk::PipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.setLogicOpEnable(false)
            .setLogicOp(vk::LogicOp::eCopy)
            .setAttachments(colorBlendAttachments)
            .setBlendConstants({0.0f, 0.0f, 0.0f, 0.0f});

        vk::PipelineRenderingCreateInfo renderingInfo{};
        renderingInfo.setColorAttachmentFormats(colorFormats)
            .setDepthAttachmentFormat(
                config.depthAttachmentFormat)
            .setStencilAttachmentFormat(
                config.stencilAttachmentFormat)
            .setViewMask(config.viewMask);

        vk::GraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.setStages(shaderStages)
            .setPVertexInputState(&vertexInputInfo)
            .setPInputAssemblyState(&inputAssembly)
            .setPViewportState(&viewportState)
            .setPRasterizationState(&rasterizer)
            .setPMultisampleState(&multisampling)
            .setPDepthStencilState(&depthStencil)
            .setPColorBlendState(&colorBlending)
            .setPDynamicState(&dynamicState)
            .setLayout(pipelineLayout)
            .setPNext(&renderingInfo);

        auto [pipelineResult, createdPipeline] =
            device.createGraphicsPipeline(VK_NULL_HANDLE, pipelineInfo);
        VK_CHECK(pipelineResult);
        device.destroyShaderModule(forwardVert);
        device.destroyShaderModule(forwardFrag);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            pipelineLayout,
            std::string(debugName) + ".Layout");
        debugUtils.setObjectName(createdPipeline, debugName);
        outPipeline.adopt(device, createdPipeline, pipelineLayout);
    }
} // namespace rmRenderer
