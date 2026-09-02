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
        renderSceneInput = setupInfo.renderSceneInput;
        shadowResources = setupInfo.shadowResources;

        RM_ASSERT(device, "ShadowPass requires a valid Vulkan device.");
        RM_ASSERT(shadowResources, "ShadowPass requires valid shadow resources.");
        RM_ASSERT(renderSceneInput.vertexBuffer, "ShadowPass requires a valid scene vertex buffer.");
        RM_ASSERT(renderSceneInput.indexBuffer, "ShadowPass requires a valid scene index buffer.");

        createPipeline();
    }

    void ShadowPass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !pipeline || !shadowResources)
        {
            RM_ASSERT(false, "ShadowPass received invalid record state.");
            return;
        }

        recordDirectionalShadows(recordInfo.commandBuffer, recordInfo.directionalLights);
        recordPointShadows(recordInfo.commandBuffer, recordInfo.pointLights);
        recordSpotShadows(recordInfo.commandBuffer, recordInfo.spotLights);
    }

    void ShadowPass::cleanup()
    {
        pipeline.cleanup();
        shadowResources = nullptr;
        renderSceneInput = {};
        device = nullptr;
    }

    void ShadowPass::createPipeline()
    {
        constexpr const char *vertexShaderPath = "shaders/shadow_depth.vert";

        vk::PushConstantRange pushConstantRange{};
        pushConstantRange.setStageFlags(vk::ShaderStageFlagBits::eVertex)
            .setOffset(0)
            .setSize(sizeof(PushConstants));

        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setPushConstantRanges(pushConstantRange);

        auto [layoutResult, pipelineLayout] = device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            pipelineLayout,
            "Shadow.PipelineLayout");

        vk::ShaderModule shadowVert =
            VulkanManager::getInstance().createShaderModule(vertexShaderPath);

        vk::PipelineShaderStageCreateInfo shaderStage{};
        shaderStage.setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(shadowVert)
            .setPName("main");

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

        vertexInputInfo.setVertexBindingDescriptions(bindingDescription)
            .setVertexAttributeDescriptions(positionAttribute);

        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.setTopology(vk::PrimitiveTopology::eTriangleList)
            .setPrimitiveRestartEnable(false);

        const std::array dynamicStates = {
            vk::DynamicState::eViewport,
            vk::DynamicState::eScissor,
            vk::DynamicState::eDepthBias,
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
        pipelineInfo.setStages(shaderStage)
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

        VulkanManager::getInstance().getDebugUtils().setObjectName(
            createdPipeline,
            "Shadow.Pipeline");
        pipeline.adopt(device, createdPipeline, pipelineLayout);
    }

    void ShadowPass::recordDirectionalShadows(
        vk::CommandBuffer commandBuffer,
        std::span<const DirectionalLight> directionalLights)
    {
        for (const DirectionalLight &light : directionalLights)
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
                    commandBuffer,
                    slot->resource,
                    cascadeIndex,
                    slot->resource.attachmentViews[cascadeIndex],
                    extent,
                    slot->settings,
                    shadowResources->gpuShadowData
                        .directionalShadows[light.shadowIndex]
                        .lightViewProj[cascadeIndex],
                    "Shadow.Directional[" + std::to_string(light.shadowIndex) +
                        "].Cascade[" + std::to_string(cascadeIndex) + "]");
            }
        }
    }

    void ShadowPass::recordPointShadows(
        vk::CommandBuffer commandBuffer,
        std::span<const PointLight> pointLights)
    {
        for (const PointLight &light : pointLights)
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
                    commandBuffer,
                    slot->resource,
                    faceIndex,
                    slot->resource.attachmentViews[faceIndex],
                    extent,
                    slot->settings,
                    shadowResources->gpuShadowData
                        .pointShadows[light.shadowIndex]
                        .lightViewProj[faceIndex],
                    "Shadow.Point[" + std::to_string(light.shadowIndex) +
                        "].Face[" + std::to_string(faceIndex) + "]");
            }
        }
    }

    void ShadowPass::recordSpotShadows(
        vk::CommandBuffer commandBuffer,
        std::span<const SpotLight> spotLights)
    {
        for (const SpotLight &light : spotLights)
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
                commandBuffer,
                slot->resource,
                0,
                slot->resource.attachmentViews[0],
                vk::Extent2D{slot->resource.width, slot->resource.height},
                slot->settings,
                shadowResources->gpuShadowData.spotShadows[light.shadowIndex].lightViewProj,
                "Shadow.Spot[" + std::to_string(light.shadowIndex) + "]");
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
        std::string_view debugLabel)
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
        commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline.getPipeline());
        recordShadowCasters(commandBuffer, lightViewProj);
        commandBuffer.endRendering();

        transitionShadowLayer(
            commandBuffer,
            resource,
            layerIndex,
            vk::ImageLayout::eShaderReadOnlyOptimal);
    }

    void ShadowPass::recordShadowCasters(
        vk::CommandBuffer commandBuffer,
        const glm::mat4 &lightViewProj)
    {
        commandBuffer.bindVertexBuffers(0, renderSceneInput.vertexBuffer, vk::DeviceSize{0});
        commandBuffer.bindIndexBuffer(
            renderSceneInput.indexBuffer,
            0,
            renderSceneInput.indexType);

        for (const Renderable &renderable : renderSceneInput.renderables)
        {
            if (!renderable.visible ||
                !renderable.castsShadow ||
                renderable.mesh >= renderSceneInput.meshes.size())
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
            pushConstants.lightViewProj = lightViewProj;
            commandBuffer.pushConstants(
                pipeline.getLayout(),
                vk::ShaderStageFlagBits::eVertex,
                0,
                sizeof(PushConstants),
                &pushConstants);

            for (uint32_t submeshOffset = 0; submeshOffset < lod.submeshCount; ++submeshOffset)
            {
                const uint32_t submeshIndex = lod.firstSubmesh + submeshOffset;
                if (submeshIndex >= renderSceneInput.submeshes.size())
                {
                    continue;
                }

                const Submesh &submesh = renderSceneInput.submeshes[submeshIndex];
                commandBuffer.drawIndexed(
                    submesh.indexCount,
                    1,
                    submesh.firstIndex,
                    submesh.vertexOffset,
                    0);
            }
        }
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
