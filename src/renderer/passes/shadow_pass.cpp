#include "renderer/passes/shadow_pass.hpp"

#include "light/shadow_resources.hpp"
#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace rmRenderer
{
    namespace
    {
        uint32_t clampCascadeCount(uint32_t cascadeCount)
        {
            return std::clamp(cascadeCount, 1u, MaxShadowCascades);
        }
    } // namespace

    void ShadowPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        shadowResources = setupInfo.shadowResources;
        materialDescriptorSetLayout = setupInfo.materialDescriptorSetLayout;

        RM_ASSERT(device, "ShadowPass requires a valid Vulkan device.");
        RM_ASSERT(shadowResources, "ShadowPass requires valid shadow resources.");
        RM_ASSERT(
            materialDescriptorSetLayout,
            "ShadowPass requires the material descriptor set layout.");

        createPipelines();
    }

    void ShadowPass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !opaquePipeline || !maskPipeline ||
            !shadowResources || !recordInfo.scene ||
            !recordInfo.opaqueDraws || !recordInfo.maskedDraws ||
            !recordInfo.materialDescriptorSet)
        {
            RM_ASSERT(false, "ShadowPass received invalid record state.");
            return;
        }

        recordDirectionalShadows(recordInfo);
        recordPointShadows(recordInfo);
        recordSpotShadows(recordInfo);
    }

    void ShadowPass::cleanup()
    {
        maskPipeline.cleanup();
        opaquePipeline.cleanup();
        shadowResources = nullptr;
        materialDescriptorSetLayout = nullptr;
        device = nullptr;
    }

    void ShadowPass::createPipelines()
    {
        createPipeline(
            false,
            opaquePipeline,
            "Shadow.Opaque.Pipeline");
        createPipeline(
            true,
            maskPipeline,
            "Shadow.Mask.Pipeline");
    }

    void ShadowPass::createPipeline(
        bool masked,
        GraphicsPipeline &outPipeline,
        const char *debugName)
    {
        constexpr const char *vertexShaderPath = "shaders/shadow_depth.vert";

        vk::PushConstantRange pushConstantRange{};
        pushConstantRange.setStageFlags(
            vk::ShaderStageFlagBits::eVertex |
            vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(PushConstants));

        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(materialDescriptorSetLayout)
            .setPushConstantRanges(pushConstantRange);

        auto [layoutResult, pipelineLayout] = device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            pipelineLayout,
            std::string(debugName) + ".Layout");

        vk::ShaderModule shadowVert =
            VulkanManager::getInstance().createShaderModule(vertexShaderPath);

        std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(shadowVert)
            .setPName("main");
        vk::ShaderModule shadowFrag = nullptr;
        uint32_t shaderStageCount = 1;
        if (masked)
        {
            shadowFrag = VulkanManager::getInstance().createShaderModule(
                "shaders/shadow_mask.frag");
            shaderStages[1]
                .setStage(vk::ShaderStageFlagBits::eFragment)
                .setModule(shadowFrag)
                .setPName("main");
            shaderStageCount = 2;
        }

        vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
        vk::VertexInputBindingDescription bindingDescription{};
        bindingDescription.setBinding(0)
            .setStride(sizeof(Vertex))
            .setInputRate(vk::VertexInputRate::eVertex);

        vk::VertexInputAttributeDescription positionAttribute{};
        positionAttribute.setBinding(0)
            .setLocation(0)
            .setFormat(vk::Format::eR32G32B32Sfloat)
            .setOffset(offsetof(Vertex, position));

        vk::VertexInputAttributeDescription texCoordAttribute{};
        texCoordAttribute.setBinding(0)
            .setLocation(1)
            .setFormat(vk::Format::eR32G32Sfloat)
            .setOffset(offsetof(Vertex, texCoord));

        const std::array vertexAttributes = {
            positionAttribute,
            texCoordAttribute,
        };

        vertexInputInfo.setVertexBindingDescriptions(bindingDescription)
            .setVertexAttributeDescriptions(vertexAttributes);

        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.setTopology(vk::PrimitiveTopology::eTriangleList)
            .setPrimitiveRestartEnable(false);

        const std::array dynamicStates = {
            vk::DynamicState::eViewport,
            vk::DynamicState::eScissor,
            vk::DynamicState::eDepthBias,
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
            .setDepthBiasEnable(true)
            .setLineWidth(1.0f);

        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setSampleShadingEnable(false)
            .setRasterizationSamples(vk::SampleCountFlagBits::e1);

        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(true)
            .setDepthCompareOp(vk::CompareOp::eLessOrEqual)
            .setDepthBoundsTestEnable(false)
            .setStencilTestEnable(false);

        vk::PipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.setLogicOpEnable(false)
            .setAttachmentCount(0);

        vk::PipelineRenderingCreateInfo renderingInfo{};
        renderingInfo.setDepthAttachmentFormat(vk::Format::eD32Sfloat);

        vk::GraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.setStageCount(shaderStageCount)
            .setPStages(shaderStages.data())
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
        device.destroyShaderModule(shadowVert);
        if (shadowFrag)
        {
            device.destroyShaderModule(shadowFrag);
        }

        VulkanManager::getInstance().getDebugUtils().setObjectName(
            createdPipeline,
            debugName);
        outPipeline.adopt(device, createdPipeline, pipelineLayout);
    }

    void ShadowPass::recordDirectionalShadows(
        const RecordInfo &recordInfo)
    {
        for (const DirectionalLight &light : recordInfo.directionalLights)
        {
            if (!light.shadow.enabled ||
                light.shadow.type != ShadowType::CSM ||
                light.shadowIndex == InvalidShadowIndex)
            {
                continue;
            }

            ShadowMapSlot *slot = shadowResources->getMutableShadowSlot(
                ShadowResources::ShadowSlotKind::Directional,
                light.shadowIndex);
            if (!slot || !slot->occupied)
            {
                continue;
            }

            const uint32_t cascadeCount = clampCascadeCount(light.shadow.cascadeCount);
            const vk::Extent2D extent{slot->resource.width, slot->resource.height};
            for (uint32_t cascadeIndex = 0; cascadeIndex < cascadeCount; ++cascadeIndex)
            {
                if (cascadeIndex >= slot->resource.attachmentViews.size())
                {
                    break;
                }

                recordSingleShadow(
                    recordInfo.commandBuffer,
                    slot->resource,
                    cascadeIndex,
                    slot->resource.attachmentViews[cascadeIndex],
                    extent,
                    slot->settings,
                    shadowResources->gpuShadowData
                        .directionalShadows[light.shadowIndex]
                        .lightViewProj[cascadeIndex],
                    "Shadow.Directional[" + std::to_string(light.shadowIndex) +
                        "].Cascade[" + std::to_string(cascadeIndex) + "]",
                    recordInfo);
            }
        }
    }

    void ShadowPass::recordPointShadows(
        const RecordInfo &recordInfo)
    {
        for (const PointLight &light : recordInfo.pointLights)
        {
            if (!light.shadow.enabled ||
                light.shadow.type != ShadowType::ShadowCubemap ||
                light.shadowIndex == InvalidShadowIndex)
            {
                continue;
            }

            ShadowMapSlot *slot = shadowResources->getMutableShadowSlot(
                ShadowResources::ShadowSlotKind::Point,
                light.shadowIndex);
            if (!slot || !slot->occupied)
            {
                continue;
            }

            const vk::Extent2D extent{slot->resource.width, slot->resource.height};
            for (uint32_t faceIndex = 0; faceIndex < ShadowCubemapFaceCount; ++faceIndex)
            {
                if (faceIndex >= slot->resource.attachmentViews.size())
                {
                    break;
                }

                recordSingleShadow(
                    recordInfo.commandBuffer,
                    slot->resource,
                    faceIndex,
                    slot->resource.attachmentViews[faceIndex],
                    extent,
                    slot->settings,
                    shadowResources->gpuShadowData
                        .pointShadows[light.shadowIndex]
                        .lightViewProj[faceIndex],
                    "Shadow.Point[" + std::to_string(light.shadowIndex) +
                        "].Face[" + std::to_string(faceIndex) + "]",
                    recordInfo);
            }
        }
    }

    void ShadowPass::recordSpotShadows(
        const RecordInfo &recordInfo)
    {
        for (const SpotLight &light : recordInfo.spotLights)
        {
            if (!light.shadow.enabled ||
                light.shadow.type != ShadowType::ShadowMap2D ||
                light.shadowIndex == InvalidShadowIndex)
            {
                continue;
            }

            ShadowMapSlot *slot = shadowResources->getMutableShadowSlot(
                ShadowResources::ShadowSlotKind::Spot,
                light.shadowIndex);
            if (!slot || !slot->occupied || slot->resource.attachmentViews.empty())
            {
                continue;
            }

            recordSingleShadow(
                recordInfo.commandBuffer,
                slot->resource,
                0,
                slot->resource.attachmentViews[0],
                vk::Extent2D{slot->resource.width, slot->resource.height},
                slot->settings,
                shadowResources->gpuShadowData.spotShadows[light.shadowIndex].lightViewProj,
                "Shadow.Spot[" + std::to_string(light.shadowIndex) + "]",
                recordInfo);
        }
    }

    void ShadowPass::recordSingleShadow(
        vk::CommandBuffer commandBuffer,
        GPUShadowMapResource &resource,
        uint32_t layerIndex,
        vk::ImageView attachmentView,
        vk::Extent2D extent,
        const ShadowSettings &settings,
        const glm::mat4 &lightViewProj,
        std::string_view debugLabel,
        const RecordInfo &recordInfo)
    {
        if (!resource.image.image || !attachmentView ||
            extent.width == 0u || extent.height == 0u)
        {
            RM_ASSERT(false, "ShadowPass received invalid shadow target state.");
            return;
        }

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            commandBuffer,
            debugLabel,
            DebugLabelColor::Shadow);

        transitionShadowLayer(
            commandBuffer,
            resource,
            layerIndex,
            vk::ImageLayout::eDepthStencilAttachmentOptimal);

        vk::RenderingAttachmentInfo depthAttachment{};
        depthAttachment.setImageView(attachmentView)
            .setImageLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eStore)
            .setClearValue(vk::ClearValue().setDepthStencil({1.0f, 0}));

        vk::RenderingInfo renderingInfo{};
        renderingInfo.setRenderArea(vk::Rect2D{{0, 0}, extent})
            .setLayerCount(1)
            .setPDepthAttachment(&depthAttachment);
        commandBuffer.beginRendering(renderingInfo);

        vk::Viewport viewport{};
        viewport.setX(0.0f)
            .setY(0.0f)
            .setWidth(static_cast<float>(extent.width))
            .setHeight(static_cast<float>(extent.height))
            .setMinDepth(0.0f)
            .setMaxDepth(1.0f);
        commandBuffer.setViewport(0, viewport);

        vk::Rect2D scissor{};
        scissor.setOffset({0, 0})
            .setExtent(extent);
        commandBuffer.setScissor(0, scissor);

        commandBuffer.setDepthBias(settings.depthBias, 0.0f, 0.0f);
        recordShadowCasters(
            commandBuffer,
            lightViewProj,
            recordInfo);
        commandBuffer.endRendering();

        transitionShadowLayer(
            commandBuffer,
            resource,
            layerIndex,
            vk::ImageLayout::eShaderReadOnlyOptimal);
    }

    void ShadowPass::recordShadowCasters(
        vk::CommandBuffer commandBuffer,
        const glm::mat4 &lightViewProj,
        const RecordInfo &recordInfo)
    {
        commandBuffer.bindVertexBuffers(
            0,
            recordInfo.scene->vertexBuffer,
            vk::DeviceSize{0});
        commandBuffer.bindIndexBuffer(
            recordInfo.scene->indexBuffer,
            0,
            recordInfo.scene->indexType);

        // opaque pipeline
        commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            opaquePipeline.getPipeline());
        recordDrawBucket(
            commandBuffer,
            opaquePipeline.getLayout(),
            lightViewProj,
            *recordInfo.opaqueDraws);

        // mask pipeline
        commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            maskPipeline.getPipeline());
        commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            maskPipeline.getLayout(),
            0,
            recordInfo.materialDescriptorSet,
            {});
        recordDrawBucket(
            commandBuffer,
            maskPipeline.getLayout(),
            lightViewProj,
            *recordInfo.maskedDraws);
    }

    void ShadowPass::recordDrawBucket(
        vk::CommandBuffer commandBuffer,
        vk::PipelineLayout pipelineLayout,
        const glm::mat4 &lightViewProj,
        const SceneDrawBucket &drawBucket)
    {
        const auto recordDrawItems = [&](
                                         std::span<const SceneDrawItem> drawItems,
                                         vk::CullModeFlags cullMode)
        {
            bool cullModeSet = false;
            for (const SceneDrawItem &drawItem : drawItems)
            {
                if (!drawItem.castsShadow)
                {
                    continue;
                }
                if (!cullModeSet)
                {
                    commandBuffer.setCullMode(cullMode);
                    cullModeSet = true;
                }

                const PushConstants pushConstants{
                    .lightViewProjectionModel =
                        lightViewProj * drawItem.model,
                    .materialIndex = drawItem.materialIndex,
                };
                commandBuffer.pushConstants(
                    pipelineLayout,
                    vk::ShaderStageFlagBits::eVertex |
                        vk::ShaderStageFlagBits::eFragment,
                    0,
                    sizeof(pushConstants),
                    &pushConstants);
                commandBuffer.drawIndexed(
                    drawItem.indexCount,
                    1,
                    drawItem.firstIndex,
                    drawItem.vertexOffset,
                    0);
            }
        };

        recordDrawItems(
            drawBucket.oneSided,
            vk::CullModeFlagBits::eBack);
        recordDrawItems(
            drawBucket.doubleSided,
            vk::CullModeFlags{});
    }

    void ShadowPass::transitionShadowLayer(
        vk::CommandBuffer commandBuffer,
        GPUShadowMapResource &resource,
        uint32_t layerIndex,
        vk::ImageLayout newLayout)
    {
        if (!resource.image.image || layerIndex >= resource.layerLayouts.size())
        {
            RM_ASSERT(false, "ShadowPass received invalid layer transition state.");
            return;
        }

        const vk::ImageLayout oldLayout = resource.layerLayouts[layerIndex];
        if (oldLayout == newLayout)
        {
            return;
        }

        vk::PipelineStageFlags2 srcStage = vk::PipelineStageFlagBits2::eNone;
        vk::AccessFlags2 srcAccess = vk::AccessFlagBits2::eNone;
        vk::PipelineStageFlags2 dstStage = vk::PipelineStageFlagBits2::eNone;
        vk::AccessFlags2 dstAccess = vk::AccessFlagBits2::eNone;

        if (newLayout == vk::ImageLayout::eDepthStencilAttachmentOptimal)
        {
            if (oldLayout == vk::ImageLayout::eShaderReadOnlyOptimal)
            {
                srcStage = vk::PipelineStageFlagBits2::eFragmentShader;
                srcAccess = vk::AccessFlagBits2::eShaderSampledRead;
            }

            dstStage =
                vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                vk::PipelineStageFlagBits2::eLateFragmentTests;
            dstAccess =
                vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                vk::AccessFlagBits2::eDepthStencilAttachmentWrite;
        }
        else if (newLayout == vk::ImageLayout::eShaderReadOnlyOptimal)
        {
            srcStage = vk::PipelineStageFlagBits2::eLateFragmentTests;
            srcAccess = vk::AccessFlagBits2::eDepthStencilAttachmentWrite;
            dstStage = vk::PipelineStageFlagBits2::eFragmentShader;
            dstAccess = vk::AccessFlagBits2::eShaderSampledRead;
        }

        vk::ImageMemoryBarrier2 barrier{};
        barrier.setSrcStageMask(srcStage)
            .setSrcAccessMask(srcAccess)
            .setDstStageMask(dstStage)
            .setDstAccessMask(dstAccess)
            .setOldLayout(oldLayout)
            .setNewLayout(newLayout)
            .setImage(resource.image.image)
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eDepth,
                0,
                1,
                layerIndex,
                1,
            });

        vk::DependencyInfo dependencyInfo{};
        dependencyInfo.setImageMemoryBarriers(barrier);
        commandBuffer.pipelineBarrier2(dependencyInfo);
        resource.layerLayouts[layerIndex] = newLayout;
    }
} // namespace rmRenderer
