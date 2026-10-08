#include "renderer/passes/oit_composite_pass.hpp"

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
    void OitCompositePass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        renderingConfig = setupInfo.renderingConfig;
        RM_ASSERT(device && setupInfo.frameCount > 0,
            "OitCompositePass requires a device and frame slots.");
        createDescriptorResources(setupInfo.frameCount);
        if (!renderingConfig.colorAttachmentFormats.empty())
        {
            createPipeline();
        }
    }

    void OitCompositePass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !pipeline ||
            recordInfo.frameIndex >= descriptorSets.size() ||
            !recordInfo.accumulation || !recordInfo.revealage || !recordInfo.hdrOutput.image)
        {
            RM_ASSERT(false, "OitCompositePass received invalid record state.");
            return;
        }

        RM_ASSERT(recordInfo.accumulation.layout == vk::ImageLayout::eShaderReadOnlyOptimal &&
                recordInfo.revealage.layout == vk::ImageLayout::eShaderReadOnlyOptimal,
            "OIT inputs must be shader read-only.");
        RM_ASSERT(recordInfo.accumulation.samples == renderingConfig.rasterizationSamples &&
                recordInfo.revealage.samples == renderingConfig.rasterizationSamples &&
                recordInfo.hdrOutput.image.samples == renderingConfig.rasterizationSamples,
            "OIT input and output sample counts must match the pipeline.");
        RM_ASSERT(recordInfo.accumulation.extent == recordInfo.hdrOutput.image.extent &&
                recordInfo.revealage.extent == recordInfo.hdrOutput.image.extent &&
                recordInfo.hdrOutput.image.format == renderingConfig.colorAttachmentFormats[0],
            "OIT image extents and HDR format must match.");
        RM_ASSERT(recordInfo.hdrOutput.image.layout == vk::ImageLayout::eColorAttachmentOptimal,
            "OIT HDR output must be a color attachment.");
        const bool multisampled = renderingConfig.rasterizationSamples != vk::SampleCountFlagBits::e1;
        RM_ASSERT(multisampled == bool(recordInfo.hdrOutput.resolveImage),
            "Multisample OIT requires a final HDR resolve target.");
        if (multisampled)
        {
            const PassImageBinding &resolve = recordInfo.hdrOutput.resolveImage;
            RM_ASSERT(resolve.samples == vk::SampleCountFlagBits::e1 &&
                    resolve.extent == recordInfo.hdrOutput.image.extent &&
                    resolve.format == recordInfo.hdrOutput.image.format &&
                    resolve.layout == vk::ImageLayout::eColorAttachmentOptimal &&
                    recordInfo.hdrOutput.resolveMode == vk::ResolveModeFlagBits::eAverage,
                "OIT requires a matching single-sample Average resolve target.");
        }
        RM_ASSERT(bool(recordInfo.reactiveOutput.image) ==
                (renderingConfig.colorAttachmentFormats.size() == 2),
            "OIT reactive attachment must match the pipeline.");
        if (recordInfo.reactiveOutput.image)
        {
            RM_ASSERT(recordInfo.reactiveOutput.image.format == renderingConfig.colorAttachmentFormats[1] &&
                    recordInfo.reactiveOutput.image.samples == vk::SampleCountFlagBits::e1 &&
                    recordInfo.reactiveOutput.image.extent == recordInfo.hdrOutput.image.extent &&
                    recordInfo.reactiveOutput.image.layout == vk::ImageLayout::eColorAttachmentOptimal,
                "OIT reactive output requires the single-sample TAA format.");
        }
        updateInputDescriptors(recordInfo);

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "Transparency.WboitComposite",
            DebugLabelColor::Forward);

        std::vector<PassColorAttachmentBinding> colorAttachments = {recordInfo.hdrOutput};
        if (recordInfo.reactiveOutput.image)
        {
            colorAttachments.push_back(recordInfo.reactiveOutput);
        }
        DynamicRenderingScope renderingScope(
            recordInfo.commandBuffer,
            {
                .renderArea =
                    vk::Rect2D{
                        {0, 0},
                        recordInfo.hdrOutput.image.extent,
                    },
                .colorAttachments = colorAttachments,
            });

        vk::Viewport viewport{};
        viewport.setX(0.0f)
            .setY(0.0f)
            .setWidth(static_cast<float>(
                recordInfo.hdrOutput.image.extent.width))
            .setHeight(static_cast<float>(
                recordInfo.hdrOutput.image.extent.height))
            .setMinDepth(0.0f)
            .setMaxDepth(1.0f);
        recordInfo.commandBuffer.setViewport(0, viewport);

        vk::Rect2D scissor{};
        scissor.setOffset({0, 0})
            .setExtent(recordInfo.hdrOutput.image.extent);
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

        const uint32_t debugView = static_cast<uint32_t>(recordInfo.debugView);
        recordInfo.commandBuffer.pushConstants(
            pipeline.getLayout(), vk::ShaderStageFlagBits::eFragment,
            0, sizeof(debugView), &debugView);
        recordInfo.commandBuffer.draw(3, 1, 0, 0);
    }

    void OitCompositePass::rebuildPipeline(const PipelineRenderingConfig &config)
    {
        if (renderingConfig == config && (pipeline || config.colorAttachmentFormats.empty()))
        {
            return;
        }
        pipeline.cleanup();
        renderingConfig = config;
        if (!renderingConfig.colorAttachmentFormats.empty())
        {
            createPipeline();
        }
    }

    void OitCompositePass::invalidateInputDescriptorCache()
    {
        std::fill(descriptorImageViews.begin(), descriptorImageViews.end(),
            std::array<vk::ImageView, 2>{});
    }

    void OitCompositePass::cleanup()
    {
        pipeline.cleanup();
        descriptorSets.clear();
        descriptorImageViews.clear();

        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
        }
        if (device && colorSampler)
        {
            device.destroySampler(colorSampler);
        }
        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
        }

        descriptorPool = nullptr;
        colorSampler = nullptr;
        descriptorSetLayout = nullptr;
        renderingConfig = {};
        device = nullptr;
    }

    void OitCompositePass::createDescriptorResources(uint32_t frameCount)
    {
        std::array<vk::DescriptorSetLayoutBinding, 2> bindings{};
        for (uint32_t binding = 0; binding < bindings.size(); ++binding)
        {
            bindings[binding].setBinding(binding)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
                .setDescriptorCount(1)
                .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        }
        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(bindings);
        auto [layoutResult, layout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(layoutResult);
        descriptorSetLayout = layout;

        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.setMagFilter(vk::Filter::eNearest)
            .setMinFilter(vk::Filter::eNearest)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
            .setMinLod(0.0f).setMaxLod(0.0f);
        auto [samplerResult, sampler] = device.createSampler(samplerInfo);
        VK_CHECK(samplerResult);
        colorSampler = sampler;

        vk::DescriptorPoolSize poolSize(vk::DescriptorType::eCombinedImageSampler, 2 * frameCount);
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize).setMaxSets(frameCount);
        auto [poolResult, pool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        descriptorPool = pool;
        std::vector<vk::DescriptorSetLayout> layouts(frameCount, descriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(descriptorPool).setSetLayouts(layouts);
        auto [setResult, sets] = device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(setResult);
        descriptorSets = std::move(sets);
        descriptorImageViews.resize(frameCount);
        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(descriptorSetLayout, "Transparency.WboitComposite.DescriptorLayout");
        debugUtils.setObjectName(descriptorPool, "Transparency.WboitComposite.DescriptorPool");
        debugUtils.setObjectName(colorSampler, "Transparency.WboitComposite.Sampler");
        for (uint32_t frame = 0; frame < frameCount; ++frame)
        {
            debugUtils.setObjectName(descriptorSets[frame],
                "Transparency.WboitComposite.DescriptorSet[" + std::to_string(frame) + "]");
        }
    }

    void OitCompositePass::updateInputDescriptors(const RecordInfo &recordInfo)
    {
        const std::array inputs = {recordInfo.accumulation, recordInfo.revealage};
        for (uint32_t binding = 0; binding < inputs.size(); ++binding)
        {
            if (descriptorImageViews[recordInfo.frameIndex][binding] == inputs[binding].imageView)
            {
                continue;
            }
            const vk::DescriptorImageInfo imageInfo(colorSampler,
                inputs[binding].imageView, inputs[binding].layout);
            vk::WriteDescriptorSet write{};
            write.setDstSet(descriptorSets[recordInfo.frameIndex]).setDstBinding(binding)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(imageInfo);
            device.updateDescriptorSets(write, {});
            descriptorImageViews[recordInfo.frameIndex][binding] = inputs[binding].imageView;
        }
    }

    void OitCompositePass::createPipeline()
    {
        RM_ASSERT(renderingConfig.colorAttachmentFormats.size() >= 1 &&
                renderingConfig.colorAttachmentFormats.size() <= 2 &&
                renderingConfig.depthAttachmentFormat == vk::Format::eUndefined,
            "OIT composite requires HDR and optional reactive color attachments, without depth.");
        RM_ASSERT(renderingConfig.rasterizationSamples == vk::SampleCountFlagBits::e1 ||
                VulkanManager::getInstance().isSampleRateShadingEnabled(),
            "Multisample OIT shader requires enabled sampleRateShading.");
        vk::PushConstantRange pushConstantRange{};
        pushConstantRange
            .setStageFlags(vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(uint32_t));

        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(descriptorSetLayout)
            .setPushConstantRanges(pushConstantRange);
        auto [layoutResult, pipelineLayout] =
            device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);

        vk::ShaderModule fullscreenVert =
            VulkanManager::getInstance().createShaderModule(
                "shaders/fullscreen_triangle.vert");
        vk::ShaderModule compositeFrag =
            VulkanManager::getInstance().createShaderModule(
                renderingConfig.rasterizationSamples == vk::SampleCountFlagBits::e1
                    ? "shaders/oit_composite.frag"
                    : "shaders/oit_composite_msaa.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2>
            shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(fullscreenVert)
            .setPName("main");
        shaderStages[1]
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(compositeFrag)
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
            .setFrontFace(
                vk::FrontFace::eCounterClockwise)
            .setDepthBiasEnable(false)
            .setLineWidth(1.0f);

        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setSampleShadingEnable(
                renderingConfig.rasterizationSamples != vk::SampleCountFlagBits::e1)
            .setMinSampleShading(1.0f)
            .setAlphaToCoverageEnable(false)
            .setRasterizationSamples(
                renderingConfig.rasterizationSamples);

        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(false)
            .setDepthWriteEnable(false)
            .setDepthBoundsTestEnable(false)
            .setStencilTestEnable(false);

        vk::PipelineColorBlendAttachmentState
            colorBlendAttachment{};
        colorBlendAttachment.setColorWriteMask(
            vk::ColorComponentFlagBits::eR |
            vk::ColorComponentFlagBits::eG |
            vk::ColorComponentFlagBits::eB |
            vk::ColorComponentFlagBits::eA)
            .setBlendEnable(true)
            .setSrcColorBlendFactor(vk::BlendFactor::eOne)
            .setDstColorBlendFactor(vk::BlendFactor::eOneMinusSrcAlpha)
            .setColorBlendOp(vk::BlendOp::eAdd)
            .setSrcAlphaBlendFactor(vk::BlendFactor::eOne)
            .setDstAlphaBlendFactor(vk::BlendFactor::eOneMinusSrcAlpha)
            .setAlphaBlendOp(vk::BlendOp::eAdd);
        std::vector<vk::PipelineColorBlendAttachmentState> blendAttachments(
            renderingConfig.colorAttachmentFormats.size(), colorBlendAttachment);
        if (blendAttachments.size() == 2)
        {
            blendAttachments[1].setBlendEnable(false)
                .setColorWriteMask(vk::ColorComponentFlagBits::eR);
        }
        vk::PipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.setLogicOpEnable(false)
            .setAttachments(blendAttachments);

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
        device.destroyShaderModule(compositeFrag);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            pipelineLayout,
            "Transparency.WboitComposite.PipelineLayout");
        debugUtils.setObjectName(
            createdPipeline,
            "Transparency.WboitComposite.Pipeline");
        pipeline.adopt(
            device,
            createdPipeline,
            pipelineLayout);
    }
} // namespace rmRenderer
