#include "renderer/passes/taa_pass.hpp"

#include "macro.hpp"
#include "renderer/passes/dynamic_rendering_scope.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace rmRenderer
{
    void TaaPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        renderingConfig = setupInfo.renderingConfig;

        RM_ASSERT(device, "TaaPass requires a valid Vulkan device.");
        RM_ASSERT(
            setupInfo.frameCount > 0,
            "TaaPass requires at least one frame slot.");
        RM_ASSERT(
            renderingConfig.colorAttachmentFormats.size() == 1 &&
                renderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "TaaPass requires exactly one valid color attachment format.");

        createDescriptorResources();
        createInputDescriptorSets(setupInfo.frameCount);
        createPipeline();
    }

    void TaaPass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !pipeline ||
            recordInfo.frameIndex >= descriptorSets.size() ||
            !recordInfo.currentColor || !recordInfo.motion ||
            !recordInfo.depth || !recordInfo.previousHistory ||
            !recordInfo.previousDepth || !recordInfo.reactiveMask ||
            !recordInfo.output.image ||
            recordInfo.previousDepth.layout !=
                vk::ImageLayout::eDepthStencilReadOnlyOptimal)
        {
            RM_ASSERT(false, "TaaPass received invalid record state.");
            return;
        }

        RM_ASSERT(
            recordInfo.currentColor.layout ==
                    vk::ImageLayout::eShaderReadOnlyOptimal &&
                recordInfo.motion.layout ==
                    vk::ImageLayout::eShaderReadOnlyOptimal &&
                recordInfo.depth.layout ==
                    vk::ImageLayout::eDepthStencilReadOnlyOptimal &&
                recordInfo.previousHistory.layout ==
                    vk::ImageLayout::eShaderReadOnlyOptimal &&
                recordInfo.reactiveMask.layout ==
                    vk::ImageLayout::eShaderReadOnlyOptimal,
            "TaaPass inputs must be in sampled image layouts.");
        RM_ASSERT(
            recordInfo.output.image.format ==
                    renderingConfig.colorAttachmentFormats[0] &&
                recordInfo.output.image.samples ==
                    renderingConfig.rasterizationSamples,
            "TaaPass output is incompatible with its pipeline.");

        updateInputDescriptors(recordInfo.frameIndex, recordInfo);

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "PostProcess.TAA",
            DebugLabelColor::PostProcess);

        const std::array colorAttachments = {
            recordInfo.output,
        };
        DynamicRenderingScope renderingScope(
            recordInfo.commandBuffer,
            {
                .renderArea =
                    vk::Rect2D{
                        {0, 0},
                        recordInfo.output.image.extent,
                    },
                .colorAttachments = colorAttachments,
            });

        vk::Viewport viewport{};
        viewport.setX(0.0f)
            .setY(0.0f)
            .setWidth(static_cast<float>(
                recordInfo.output.image.extent.width))
            .setHeight(static_cast<float>(
                recordInfo.output.image.extent.height))
            .setMinDepth(0.0f)
            .setMaxDepth(1.0f);
        recordInfo.commandBuffer.setViewport(0, viewport);

        vk::Rect2D scissor{};
        scissor.setOffset({0, 0})
            .setExtent(recordInfo.output.image.extent);
        recordInfo.commandBuffer.setScissor(0, scissor);

        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getPipeline());
        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getLayout(),
            0,
            descriptorSets[recordInfo.frameIndex],
            {});

        const PushConstants pushConstants{
            .inverseWidth =
                1.0f /
                static_cast<float>(recordInfo.currentColor.extent.width),
            .inverseHeight =
                1.0f /
                static_cast<float>(recordInfo.currentColor.extent.height),
            .historyWeight = std::clamp(
                recordInfo.settings.historyWeight,
                0.0f,
                1.0f),
            .reactiveStrength = std::clamp(
                recordInfo.settings.reactiveStrength,
                0.0f,
                1.0f),
            .historyValid = recordInfo.historyValid ? 1u : 0u,
        };
        recordInfo.commandBuffer.pushConstants(
            pipeline.getLayout(),
            vk::ShaderStageFlagBits::eFragment,
            0,
            sizeof(PushConstants),
            &pushConstants);
        recordInfo.commandBuffer.draw(3, 1, 0, 0);
    }

    void TaaPass::invalidateInputDescriptorCache()
    {
        for (auto &imageViews : descriptorImageViews)
        {
            imageViews.fill(nullptr);
        }
    }

    void TaaPass::cleanup()
    {
        pipeline.cleanup();
        descriptorSets.clear();
        descriptorImageViews.clear();

        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
        }
        if (device && nearestSampler)
        {
            device.destroySampler(nearestSampler);
        }
        if (device && linearSampler)
        {
            device.destroySampler(linearSampler);
        }
        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
        }

        descriptorPool = nullptr;
        nearestSampler = nullptr;
        linearSampler = nullptr;
        descriptorSetLayout = nullptr;
        renderingConfig = {};
        device = nullptr;
    }

    void TaaPass::createDescriptorResources()
    {
        std::array<vk::DescriptorSetLayoutBinding, 6> bindings{};
        for (uint32_t bindingIndex = 0;
             bindingIndex < bindings.size();
             ++bindingIndex)
        {
            bindings[bindingIndex]
                .setBinding(bindingIndex)
                .setDescriptorType(
                    vk::DescriptorType::eCombinedImageSampler)
                .setDescriptorCount(1)
                .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        }

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(bindings);
        auto [layoutResult, createdLayout] =
            device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(layoutResult);
        descriptorSetLayout = createdLayout;

        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.setMagFilter(vk::Filter::eLinear)
            .setMinFilter(vk::Filter::eLinear)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
            .setMipLodBias(0.0f)
            .setAnisotropyEnable(false)
            .setCompareEnable(false)
            .setMinLod(0.0f)
            .setMaxLod(0.0f)
            .setBorderColor(vk::BorderColor::eFloatOpaqueBlack)
            .setUnnormalizedCoordinates(false);
        auto [linearResult, createdLinearSampler] =
            device.createSampler(samplerInfo);
        VK_CHECK(linearResult);
        linearSampler = createdLinearSampler;

        samplerInfo.setMagFilter(vk::Filter::eNearest)
            .setMinFilter(vk::Filter::eNearest);
        auto [nearestResult, createdNearestSampler] =
            device.createSampler(samplerInfo);
        VK_CHECK(nearestResult);
        nearestSampler = createdNearestSampler;

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            descriptorSetLayout,
            "PostProcess.TAA.DescriptorSetLayout");
        debugUtils.setObjectName(
            linearSampler,
            "PostProcess.TAA.LinearSampler");
        debugUtils.setObjectName(
            nearestSampler,
            "PostProcess.TAA.NearestSampler");
    }

    void TaaPass::createInputDescriptorSets(uint32_t frameCount)
    {
        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(frameCount * 6);
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize)
            .setMaxSets(frameCount);
        auto [poolResult, createdPool] =
            device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        descriptorPool = createdPool;

        std::vector<vk::DescriptorSetLayout> setLayouts(
            frameCount,
            descriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(descriptorPool)
            .setSetLayouts(setLayouts);
        auto [allocateResult, allocatedSets] =
            device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(allocateResult);
        descriptorSets = std::move(allocatedSets);
        descriptorImageViews.resize(frameCount);
        invalidateInputDescriptorCache();

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            descriptorPool,
            "PostProcess.TAA.DescriptorPool");
        for (uint32_t frameIndex = 0;
             frameIndex < descriptorSets.size();
             ++frameIndex)
        {
            debugUtils.setObjectName(
                descriptorSets[frameIndex],
                "PostProcess.TAA.DescriptorSet[" +
                    std::to_string(frameIndex) + "]");
        }
    }

    void TaaPass::updateInputDescriptors(
        uint32_t frameIndex,
        const RecordInfo &recordInfo)
    {
        const std::array inputs = {
            recordInfo.currentColor,
            recordInfo.motion,
            recordInfo.depth,
            recordInfo.previousHistory,
            recordInfo.previousDepth,
            recordInfo.reactiveMask,
        };
        const std::array samplers = {
            linearSampler,
            nearestSampler,
            nearestSampler,
            linearSampler,
            nearestSampler,
            nearestSampler,
        };

        bool descriptorsChanged = false;
        for (uint32_t bindingIndex = 0;
             bindingIndex < inputs.size();
             ++bindingIndex)
        {
            descriptorsChanged =
                descriptorsChanged ||
                descriptorImageViews[frameIndex][bindingIndex] !=
                    inputs[bindingIndex].imageView;
        }
        if (!descriptorsChanged)
        {
            return;
        }

        std::array<vk::DescriptorImageInfo, 6> imageInfos{};
        std::array<vk::WriteDescriptorSet, 6> writes{};
        for (uint32_t bindingIndex = 0;
             bindingIndex < inputs.size();
             ++bindingIndex)
        {
            imageInfos[bindingIndex]
                .setSampler(samplers[bindingIndex])
                .setImageView(inputs[bindingIndex].imageView)
                .setImageLayout(inputs[bindingIndex].layout);
            writes[bindingIndex]
                .setDstSet(descriptorSets[frameIndex])
                .setDstBinding(bindingIndex)
                .setDescriptorType(
                    vk::DescriptorType::eCombinedImageSampler)
                .setImageInfo(imageInfos[bindingIndex]);
            descriptorImageViews[frameIndex][bindingIndex] =
                inputs[bindingIndex].imageView;
        }
        device.updateDescriptorSets(writes, {});
    }

    void TaaPass::createPipeline()
    {
        vk::PushConstantRange pushConstantRange{};
        pushConstantRange
            .setStageFlags(vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(PushConstants));

        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(descriptorSetLayout)
            .setPushConstantRanges(pushConstantRange);
        auto [layoutResult, pipelineLayout] =
            device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);

        vk::ShaderModule fullscreenVert =
            VulkanManager::getInstance().createShaderModule(
                "shaders/fullscreen_triangle.vert");
        vk::ShaderModule taaFrag =
            VulkanManager::getInstance().createShaderModule(
                "shaders/taa.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2>
            shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(fullscreenVert)
            .setPName("main");
        shaderStages[1]
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(taaFrag)
            .setPName("main");

        vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly
            .setTopology(vk::PrimitiveTopology::eTriangleList)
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
        depthStencil.setDepthTestEnable(false)
            .setDepthWriteEnable(false)
            .setDepthBoundsTestEnable(false)
            .setStencilTestEnable(false);

        vk::PipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment.setColorWriteMask(
            vk::ColorComponentFlagBits::eR |
            vk::ColorComponentFlagBits::eG |
            vk::ColorComponentFlagBits::eB |
            vk::ColorComponentFlagBits::eA)
            .setBlendEnable(false);
        vk::PipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.setLogicOpEnable(false)
            .setAttachments(colorBlendAttachment);

        vk::PipelineRenderingCreateInfo renderingInfo{};
        renderingInfo
            .setColorAttachmentFormats(
                renderingConfig.colorAttachmentFormats)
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
            device.createGraphicsPipeline(
                VK_NULL_HANDLE,
                pipelineInfo);
        VK_CHECK(pipelineResult);
        device.destroyShaderModule(fullscreenVert);
        device.destroyShaderModule(taaFrag);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            pipelineLayout,
            "PostProcess.TAA.PipelineLayout");
        debugUtils.setObjectName(
            createdPipeline,
            "PostProcess.TAA.Pipeline");
        pipeline.adopt(device, createdPipeline, pipelineLayout);
    }
} // namespace rmRenderer
