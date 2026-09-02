#include "renderer/passes/forward_lighting_pass.hpp"

#include "macro.hpp"
#include "upload_manager.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <string>

namespace rmRenderer
{
    void ForwardLightingPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        allocator = setupInfo.allocator;
        frameCount = setupInfo.frameCount;
        renderingConfig = setupInfo.renderingConfig;
        renderSceneInput = setupInfo.renderSceneInput;
        iblResource = setupInfo.iblResource;
        lightDescriptorSetLayout = setupInfo.lightDescriptorSetLayout;
        shadowDescriptorSetLayout = setupInfo.shadowDescriptorSetLayout;
        depthMode = setupInfo.depthMode;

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
        RM_ASSERT(renderSceneInput.vertexBuffer, "ForwardLightingPass requires a valid scene vertex buffer.");
        RM_ASSERT(renderSceneInput.indexBuffer, "ForwardLightingPass requires a valid scene index buffer.");
        RM_ASSERT(renderSceneInput.materialTableBuffer, "ForwardLightingPass requires a valid material table buffer.");
        RM_ASSERT(lightDescriptorSetLayout, "ForwardLightingPass requires a light descriptor set layout.");
        RM_ASSERT(shadowDescriptorSetLayout, "ForwardLightingPass requires a shadow descriptor set layout.");

        createFrameData();
        createDescriptorSetLayouts();
        createDescriptorPoolAndSets();
        writeGlobalDescriptors();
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
        createPipeline();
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

    void ForwardLightingPass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !pipeline ||
            recordInfo.frameIndex >= frames.size() ||
            !recordInfo.lightDescriptorSet ||
            !recordInfo.shadowDescriptorSet ||
            !recordInfo.ambientOcclusion)
        {
            RM_ASSERT(false, "ForwardLightingPass received invalid record state.");
            return;
        }

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "Forward.Opaque",
            DebugLabelColor::Forward);

        const vk::PipelineLayout pipelineLayout = pipeline.getLayout();
        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getPipeline());
        recordInfo.commandBuffer.bindVertexBuffers(
            0,
            renderSceneInput.vertexBuffer,
            vk::DeviceSize{0});
        recordInfo.commandBuffer.bindIndexBuffer(
            renderSceneInput.indexBuffer,
            0,
            renderSceneInput.indexType);

        updateAmbientOcclusionDescriptor(
            recordInfo.frameIndex,
            recordInfo.ambientOcclusion);
        const std::array descriptorSets = {
            frames[recordInfo.frameIndex].descriptorSet,
            globalDescriptorSet,
            iblDescriptorSet,
            recordInfo.lightDescriptorSet,
            recordInfo.shadowDescriptorSet,
            ambientOcclusionDescriptorSets[recordInfo.frameIndex],
        };
        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            pipelineLayout,
            0,
            descriptorSets,
            {});

        for (const Renderable &renderable : renderSceneInput.renderables)
        {
            if (!renderable.visible || renderable.mesh >= renderSceneInput.meshes.size())
            {
                continue;
            }

            const Mesh &mesh = renderSceneInput.meshes[renderable.mesh];
            if (mesh.lodCount == 0 || mesh.firstLod >= renderSceneInput.meshLods.size())
            {
                continue;
            }
            const MeshLod &lod = renderSceneInput.meshLods[mesh.firstLod];

            PushConstants pushConstants{};
            pushConstants.model = renderable.worldTransform;
            for (uint32_t submeshOffset = 0; submeshOffset < lod.submeshCount; ++submeshOffset)
            {
                const uint32_t submeshIndex = lod.firstSubmesh + submeshOffset;
                if (submeshIndex >= renderSceneInput.submeshes.size())
                {
                    continue;
                }

                const Submesh &submesh = renderSceneInput.submeshes[submeshIndex];
                pushConstants.materialIndex = submesh.materialIndex;
                recordInfo.commandBuffer.pushConstants(
                    pipelineLayout,
                    vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
                    0,
                    sizeof(PushConstants),
                    &pushConstants);
                recordInfo.commandBuffer.drawIndexed(
                    submesh.indexCount,
                    1,
                    submesh.firstIndex,
                    submesh.vertexOffset,
                    0);
            }
        }
    }

    void ForwardLightingPass::rebuildPipeline(
        const PipelineRenderingConfig &newRenderingConfig,
        DepthMode newDepthMode)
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

        if (renderingConfig == newRenderingConfig &&
            depthMode == newDepthMode && pipeline)
        {
            return;
        }

        renderingConfig = newRenderingConfig;
        depthMode = newDepthMode;
        pipeline.cleanup();
        createPipeline();
    }

    void ForwardLightingPass::cleanup()
    {
        pipeline.cleanup();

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
        globalDescriptorSet = nullptr;
        iblDescriptorSet = nullptr;
        ambientOcclusionDescriptorSets.clear();
        ambientOcclusionDescriptorViews.clear();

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
        if (device && globalDescriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(globalDescriptorSetLayout);
        }
        iblDescriptorSetLayout = nullptr;
        ambientOcclusionDescriptorSetLayout = nullptr;
        uboDescriptorSetLayout = nullptr;
        globalDescriptorSetLayout = nullptr;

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

        renderSceneInput = {};
        iblResource = {};
        lightDescriptorSetLayout = nullptr;
        shadowDescriptorSetLayout = nullptr;
        renderingConfig = {};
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
        std::array<vk::DescriptorBindingFlags, 3> bindingFlags{};
        bindingFlags.fill(vk::DescriptorBindingFlagBits::ePartiallyBound);
        vk::DescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsInfo{};
        bindingFlagsInfo.setBindingFlags(bindingFlags);

        std::array<vk::DescriptorSetLayoutBinding, 3> globalBindings{};
        globalBindings[0]
            .setBinding(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        globalBindings[1]
            .setBinding(1)
            .setDescriptorType(vk::DescriptorType::eSampledImage)
            .setDescriptorCount(MaxTextureTableSize)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        globalBindings[2]
            .setBinding(2)
            .setDescriptorType(vk::DescriptorType::eSampler)
            .setDescriptorCount(MaxSamplerTableSize)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo globalLayoutInfo{};
        globalLayoutInfo.setBindings(globalBindings)
            .setPNext(&bindingFlagsInfo);
        auto [globalResult, globalLayout] =
            device.createDescriptorSetLayout(globalLayoutInfo);
        VK_CHECK(globalResult);
        globalDescriptorSetLayout = globalLayout;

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
        aoLayoutInfo.setBindings(aoBinding);
        auto [aoResult, aoLayout] =
            device.createDescriptorSetLayout(aoLayoutInfo);
        VK_CHECK(aoResult);
        ambientOcclusionDescriptorSetLayout = aoLayout;

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            globalDescriptorSetLayout,
            "Forward.Global.DescriptorSetLayout");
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
                vk::DescriptorType::eStorageBuffer,
                1,
            },
            vk::DescriptorPoolSize{
                vk::DescriptorType::eSampledImage,
                MaxTextureTableSize,
            },
            vk::DescriptorPoolSize{
                vk::DescriptorType::eSampler,
                MaxSamplerTableSize,
            },
            vk::DescriptorPoolSize{
                vk::DescriptorType::eUniformBuffer,
                frameCount,
            },
            vk::DescriptorPoolSize{
                vk::DescriptorType::eCombinedImageSampler,
                3 + frameCount,
            },
        };

        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSizes)
            .setMaxSets(frameCount * 2 + 2);
        auto [poolResult, createdPool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        descriptorPool = createdPool;

        // Allocate descriptor sets for global resources, per-frame UBOs,
        // IBL resources, and per-frame ambient occlusion resources
        std::vector<vk::DescriptorSetLayout> setLayouts;
        setLayouts.reserve(frameCount * 2 + 2);
        setLayouts.push_back(globalDescriptorSetLayout);
        setLayouts.insert(
            setLayouts.end(),
            frameCount,
            uboDescriptorSetLayout);
        setLayouts.push_back(iblDescriptorSetLayout);
        setLayouts.insert(
            setLayouts.end(),
            frameCount,
            ambientOcclusionDescriptorSetLayout);

        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(descriptorPool)
            .setSetLayouts(setLayouts);
        auto [allocateResult, descriptorSets] =
            device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(allocateResult);

        globalDescriptorSet = descriptorSets.front();
        for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
        {
            frames[frameIndex].descriptorSet = descriptorSets[frameIndex + 1];
        }
        iblDescriptorSet = descriptorSets[frameCount + 1];
        ambientOcclusionDescriptorSets.assign(
            descriptorSets.begin() + frameCount + 2,
            descriptorSets.end());
        ambientOcclusionDescriptorViews.assign(frameCount, nullptr);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(descriptorPool, "Forward.DescriptorPool");
        debugUtils.setObjectName(globalDescriptorSet, "Forward.Global.DescriptorSet");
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
        }
    }

    void ForwardLightingPass::writeGlobalDescriptors()
    {
        vk::DescriptorBufferInfo materialBufferInfo{};
        materialBufferInfo.setBuffer(renderSceneInput.materialTableBuffer)
            .setOffset(0)
            .setRange(renderSceneInput.materialTableBufferSize);
        vk::WriteDescriptorSet materialWrite{};
        materialWrite.setDstSet(globalDescriptorSet)
            .setDstBinding(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setBufferInfo(materialBufferInfo);
        device.updateDescriptorSets(materialWrite, {});

        RM_ASSERT(
            renderSceneInput.images.size() <= MaxTextureTableSize,
            "Scene textures exceed the global texture table capacity.");
        for (uint32_t imageIndex = 0; imageIndex < renderSceneInput.images.size(); ++imageIndex)
        {
            vk::DescriptorImageInfo imageInfo{};
            imageInfo.setImageView(renderSceneInput.images[imageIndex].imageView)
                .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
            vk::WriteDescriptorSet imageWrite{};
            imageWrite.setDstSet(globalDescriptorSet)
                .setDstBinding(1)
                .setDstArrayElement(imageIndex)
                .setDescriptorType(vk::DescriptorType::eSampledImage)
                .setImageInfo(imageInfo);
            device.updateDescriptorSets(imageWrite, {});
        }

        RM_ASSERT(
            renderSceneInput.samplers.size() <= MaxSamplerTableSize,
            "Scene samplers exceed the global sampler table capacity.");
        for (uint32_t samplerIndex = 0;
             samplerIndex < renderSceneInput.samplers.size();
             ++samplerIndex)
        {
            vk::DescriptorImageInfo samplerInfo{};
            samplerInfo.setSampler(renderSceneInput.samplers[samplerIndex].sampler);
            vk::WriteDescriptorSet samplerWrite{};
            samplerWrite.setDstSet(globalDescriptorSet)
                .setDstBinding(2)
                .setDstArrayElement(samplerIndex)
                .setDescriptorType(vk::DescriptorType::eSampler)
                .setImageInfo(samplerInfo);
            device.updateDescriptorSets(samplerWrite, {});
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

    void ForwardLightingPass::invalidateAmbientOcclusionDescriptorCache()
    {
        std::fill(
            ambientOcclusionDescriptorViews.begin(),
            ambientOcclusionDescriptorViews.end(),
            vk::ImageView{});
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

    void ForwardLightingPass::createPipeline()
    {
        const std::array setLayouts = {
            uboDescriptorSetLayout,
            globalDescriptorSetLayout,
            iblDescriptorSetLayout,
            lightDescriptorSetLayout,
            shadowDescriptorSetLayout,
            ambientOcclusionDescriptorSetLayout,
        };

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
            VulkanManager::getInstance().createShaderModule("shaders/pbr_forward.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(forwardVert)
            .setPName("main");
        shaderStages[1]
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(forwardFrag)
            .setPName("main");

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
            .setCullMode(vk::CullModeFlagBits::eNone)
            .setFrontFace(vk::FrontFace::eCounterClockwise)
            .setDepthBiasEnable(false)
            .setLineWidth(1.0f);

        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setSampleShadingEnable(false)
            .setRasterizationSamples(
                renderingConfig.rasterizationSamples);

        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(depthMode == DepthMode::WriteLess)
            .setDepthCompareOp(
                depthMode == DepthMode::ReadEqual
                    ? vk::CompareOp::eEqual
                    : vk::CompareOp::eLess)
            .setDepthBoundsTestEnable(false)
            .setStencilTestEnable(false);

        vk::PipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment
            .setColorWriteMask(
                vk::ColorComponentFlagBits::eR |
                vk::ColorComponentFlagBits::eG |
                vk::ColorComponentFlagBits::eB |
                vk::ColorComponentFlagBits::eA)
            .setBlendEnable(false);

        const std::vector<vk::Format> &colorFormats =
            renderingConfig.colorAttachmentFormats;
        std::vector<vk::PipelineColorBlendAttachmentState>
            colorBlendAttachments(
                colorFormats.size(),
                colorBlendAttachment);

        vk::PipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.setLogicOpEnable(false)
            .setLogicOp(vk::LogicOp::eCopy)
            .setAttachments(colorBlendAttachments)
            .setBlendConstants({0.0f, 0.0f, 0.0f, 0.0f});

        vk::PipelineRenderingCreateInfo renderingInfo{};
        renderingInfo.setColorAttachmentFormats(colorFormats)
            .setDepthAttachmentFormat(
                renderingConfig.depthAttachmentFormat)
            .setStencilAttachmentFormat(
                renderingConfig.stencilAttachmentFormat)
            .setViewMask(renderingConfig.viewMask);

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
        debugUtils.setObjectName(pipelineLayout, "Forward.PipelineLayout");
        debugUtils.setObjectName(createdPipeline, "Forward.Pipeline");
        pipeline.adopt(device, createdPipeline, pipelineLayout);    // Adopt the created pipeline and layout into the GraphicsPipeline wrapper
    }
} // namespace rmRenderer
