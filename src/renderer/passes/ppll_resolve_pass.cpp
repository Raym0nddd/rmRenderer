#include "renderer/passes/ppll_resolve_pass.hpp"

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
    void PpllResolvePass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        renderingConfig = setupInfo.renderingConfig;
        maxSortedFragments = setupInfo.maxSortedFragments;
        RM_ASSERT(device && setupInfo.frameCount > 0,
            "PpllResolvePass requires a device and frame slots.");
        // Resolve owns its descriptors; the Renderer owns all referenced images and buffers.
        descriptorSetLayout = createPpllDescriptorSetLayout(
            device, "Transparency.PpllResolve.DescriptorSetLayout");
        const uint32_t frameCount = setupInfo.frameCount;
        const std::array poolSizes = {
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageImage, 2 * frameCount),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageBuffer, 2 * frameCount),
        };
        auto [poolResult, pool] = device.createDescriptorPool(
            vk::DescriptorPoolCreateInfo().setPoolSizes(poolSizes).setMaxSets(frameCount));
        VK_CHECK(poolResult);
        descriptorPool = pool;
        const std::vector<vk::DescriptorSetLayout> layouts(frameCount, descriptorSetLayout);
        auto [setResult, sets] = device.allocateDescriptorSets(
            vk::DescriptorSetAllocateInfo().setDescriptorPool(descriptorPool).setSetLayouts(layouts));
        VK_CHECK(setResult);
        descriptorSets = std::move(sets);
        const DebugUtils &debug = VulkanManager::getInstance().getDebugUtils();
        debug.setObjectName(descriptorPool, "Transparency.PpllResolve.DescriptorPool");
        for (uint32_t frame = 0; frame < frameCount; ++frame)
        {
            debug.setObjectName(descriptorSets[frame],
                "Transparency.PpllResolve.DescriptorSet[" + std::to_string(frame) + "]");
        }
        if (!renderingConfig.colorAttachmentFormats.empty())
        {
            createPipeline();
        }
    }

    void PpllResolvePass::writeFrameResourceDescriptors(
        uint32_t frameIndex, const PpllFrameBinding &binding)
    {
        RM_ASSERT(frameIndex < descriptorSets.size(),
            "PPLL resolve received an invalid descriptor frame slot.");
        writePpllFrameDescriptors(device, descriptorSets[frameIndex], binding);
    }

    void PpllResolvePass::record(const RecordInfo &recordInfo)
    {
        // Validate the borrowed storage and color targets against the active single/MSAA pipeline.
        RM_ASSERT(recordInfo.commandBuffer && pipeline && recordInfo.input &&
                recordInfo.frameIndex < descriptorSets.size(),
            "PPLL resolve requires an active pipeline and complete frame bindings.");
        RM_ASSERT(recordInfo.hdrOutput.image &&
                recordInfo.hdrOutput.image.samples == renderingConfig.rasterizationSamples &&
                recordInfo.hdrOutput.image.format == renderingConfig.colorAttachmentFormats[0] &&
                recordInfo.hdrOutput.image.layout == vk::ImageLayout::eColorAttachmentOptimal &&
                recordInfo.hdrOutput.image.extent == recordInfo.input.head.extent &&
                recordInfo.input.head.samples == vk::SampleCountFlagBits::e1 &&
                recordInfo.input.pixelStatus.samples == vk::SampleCountFlagBits::e1,
            "PPLL output must match the pipeline and the single-sample head extent.");
        const bool multisampled = renderingConfig.rasterizationSamples != vk::SampleCountFlagBits::e1;
        RM_ASSERT(multisampled == bool(recordInfo.hdrOutput.resolveImage) &&
                (!multisampled || (recordInfo.hdrOutput.resolveMode == vk::ResolveModeFlagBits::eAverage &&
                    recordInfo.hdrOutput.resolveImage.samples == vk::SampleCountFlagBits::e1 &&
                    recordInfo.hdrOutput.resolveImage.extent == recordInfo.hdrOutput.image.extent &&
                    recordInfo.hdrOutput.resolveImage.format == recordInfo.hdrOutput.image.format)),
            "MSAA PPLL requires a matching final Average resolve target.");
        RM_ASSERT(bool(recordInfo.reactiveOutput.image) == (renderingConfig.colorAttachmentFormats.size() == 2),
            "PPLL reactive attachment must match the TAA pipeline.");

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "Transparency.PpllResolve",
            DebugLabelColor::Forward);

        // LOAD preserves opaque HDR for premultiplied blending; optional reactive starts cleared.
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

        // Cover the output extent with a fullscreen triangle; MSAA invokes Resolve for each sample.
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

        // Bind stable storage references and push the current capacity/diagnostic settings.
        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getPipeline());
        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getLayout(),
            0,
            descriptorSets[recordInfo.frameIndex],
            {});

        const PushConstants constants{
            recordInfo.input.nodeCapacity,
            static_cast<uint32_t>(recordInfo.settings.debugView),
            recordInfo.settings.maxTraversalNodes,
            recordInfo.settings.inspectedLayer,
        };
        recordInfo.commandBuffer.pushConstants(
            pipeline.getLayout(), vk::ShaderStageFlagBits::eFragment,
            0, sizeof(constants), &constants);
        recordInfo.commandBuffer.draw(3, 1, 0, 0);
    }

    void PpllResolvePass::rebuildPipeline(const PipelineRenderingConfig &config, uint32_t sortedCapacity)
    {
        if (renderingConfig == config && maxSortedFragments == sortedCapacity &&
            (pipeline || config.colorAttachmentFormats.empty()))
        {
            return;
        }
        pipeline.cleanup();
        renderingConfig = config;
        maxSortedFragments = sortedCapacity;
        if (!renderingConfig.colorAttachmentFormats.empty())
        {
            createPipeline();
        }
    }

    void PpllResolvePass::cleanup()
    {
        pipeline.cleanup();
        descriptorSets.clear();
        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
        }
        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
        }
        descriptorPool = nullptr;
        descriptorSetLayout = nullptr;
        renderingConfig = {};
        device = nullptr;
    }

    void PpllResolvePass::createPipeline()
    {
        RM_ASSERT(renderingConfig.colorAttachmentFormats.size() >= 1 &&
                renderingConfig.colorAttachmentFormats.size() <= 2 &&
                renderingConfig.depthAttachmentFormat == vk::Format::eUndefined,
            "PPLL resolve requires HDR and optional reactive color attachments, without depth.");
        RM_ASSERT(renderingConfig.rasterizationSamples == vk::SampleCountFlagBits::e1 ||
                VulkanManager::getInstance().isSampleRateShadingEnabled(),
            "Multisample OIT shader requires enabled sampleRateShading.");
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
        vk::ShaderModule compositeFrag =
            VulkanManager::getInstance().createShaderModule(
                renderingConfig.rasterizationSamples == vk::SampleCountFlagBits::e1
                    ? "shaders/ppll_resolve.frag"
                    : "shaders/ppll_resolve_msaa.frag");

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

        const vk::SpecializationMapEntry sortedEntry(0, 0, sizeof(maxSortedFragments));
        const vk::SpecializationInfo sortedInfo(1, &sortedEntry, sizeof(maxSortedFragments), &maxSortedFragments);
        shaderStages[1].setPSpecializationInfo(&sortedInfo);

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
        // Identical premultiplied blend state also writes coverage to a cleared reactive mask.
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
            "Transparency.PpllResolve.PipelineLayout");
        debugUtils.setObjectName(
            createdPipeline,
            "Transparency.PpllResolve.Pipeline");
        pipeline.adopt(
            device,
            createdPipeline,
            pipelineLayout);
    }
} // namespace rmRenderer
