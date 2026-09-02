#include "renderer/passes/tone_mapping_pass.hpp"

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
    void ToneMappingPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        renderingConfig = setupInfo.renderingConfig;
        encodeOutputSrgbInShader =
            setupInfo.encodeOutputSrgbInShader;

        RM_ASSERT(
            device,
            "ToneMappingPass requires a valid Vulkan device.");
        RM_ASSERT(
            setupInfo.frameCount > 0,
            "ToneMappingPass requires at least one frame slot.");
        RM_ASSERT(
            renderingConfig.colorAttachmentFormats.size() == 1 &&
                renderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "ToneMappingPass requires exactly one valid color attachment format.");
        createDescriptorResources();
        createInputDescriptorSets(setupInfo.frameCount);
        createPipeline();
    }

    void ToneMappingPass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !pipeline ||
            recordInfo.frameIndex >= descriptorSets.size() ||
            !recordInfo.input || !recordInfo.output.image)
        {
            RM_ASSERT(false, "ToneMappingPass received invalid record state.");
            return;
        }
        RM_ASSERT(
            recordInfo.input.layout ==
                vk::ImageLayout::eShaderReadOnlyOptimal,
            "ToneMappingPass input must be shader read-only.");
        RM_ASSERT(
            recordInfo.output.image.format ==
                renderingConfig.colorAttachmentFormats[0] &&
                recordInfo.output.image.samples ==
                    renderingConfig.rasterizationSamples,
            "ToneMappingPass output is incompatible with its pipeline.");

        updateInputDescriptor(
            recordInfo.frameIndex,
            recordInfo.input);

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "PostProcess.ToneMapping",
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
            .exposureEV = recordInfo.exposureEV,
            .encodeOutputSrgb =
                encodeOutputSrgbInShader ? 1u : 0u,
        };
        recordInfo.commandBuffer.pushConstants(
            pipeline.getLayout(),
            vk::ShaderStageFlagBits::eFragment,
            0,
            sizeof(PushConstants),
            &pushConstants);
        recordInfo.commandBuffer.draw(3, 1, 0, 0);
    }

    void ToneMappingPass::rebuildPipeline(
        const PipelineRenderingConfig &newRenderingConfig,
        bool newEncodeOutputSrgbInShader)
    {
        RM_ASSERT(
            newRenderingConfig.colorAttachmentFormats.size() == 1 &&
                newRenderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "ToneMappingPass requires exactly one valid color attachment format.");

        const bool pipelineChanged =
            renderingConfig != newRenderingConfig;
        renderingConfig = newRenderingConfig;
        encodeOutputSrgbInShader =
            newEncodeOutputSrgbInShader;

        if (!pipelineChanged && pipeline)
        {
            return;
        }

        pipeline.cleanup();
        createPipeline();
    }

    void ToneMappingPass::invalidateInputDescriptorCache()
    {
        std::fill(
            descriptorImageViews.begin(),
            descriptorImageViews.end(),
            nullptr);
    }

    void ToneMappingPass::cleanup()
    {
        pipeline.cleanup();

        descriptorSets.clear();
        descriptorImageViews.clear();
        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
        }
        if (device && hdrSampler)
        {
            device.destroySampler(hdrSampler);
        }
        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
        }

        descriptorPool = nullptr;
        hdrSampler = nullptr;
        descriptorSetLayout = nullptr;
        renderingConfig = {};
        encodeOutputSrgbInShader = false;
        device = nullptr;
    }

    void ToneMappingPass::createDescriptorResources()
    {
        vk::DescriptorSetLayoutBinding hdrInputBinding{};
        hdrInputBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(hdrInputBinding);
        auto [layoutResult, createdLayout] =
            device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(layoutResult);
        descriptorSetLayout = createdLayout;

        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.setMagFilter(vk::Filter::eLinear)
            .setMinFilter(vk::Filter::eLinear)
            .setMipmapMode(vk::SamplerMipmapMode::eLinear)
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
        auto [samplerResult, createdSampler] =
            device.createSampler(samplerInfo);
        VK_CHECK(samplerResult);
        hdrSampler = createdSampler;

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            descriptorSetLayout,
            "PostProcess.ToneMapping.DescriptorSetLayout");
        debugUtils.setObjectName(
            hdrSampler,
            "PostProcess.ToneMapping.HDRSampler");
    }

    void ToneMappingPass::createInputDescriptorSets(
        uint32_t frameCount)
    {
        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(frameCount);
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
        descriptorImageViews.assign(frameCount, nullptr);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            descriptorPool,
            "PostProcess.ToneMapping.DescriptorPool");
        for (uint32_t imageIndex = 0;
             imageIndex < descriptorSets.size();
             ++imageIndex)
        {
            debugUtils.setObjectName(
                descriptorSets[imageIndex],
                "PostProcess.ToneMapping.DescriptorSet[" +
                    std::to_string(imageIndex) + "]");
        }
    }

    void ToneMappingPass::updateInputDescriptor(
        uint32_t frameIndex,
        const PassImageBinding &input)
    {
        RM_ASSERT(
            frameIndex < descriptorSets.size(),
            "ToneMappingPass frame index is out of range.");

        RM_ASSERT(
            frameIndex < descriptorImageViews.size(),
            "ToneMappingPass descriptor cache index is out of range.");

        // if the input image view hasn't changed, we can skip updating the descriptor set
        if (descriptorImageViews[frameIndex] == input.imageView)
        {
            return;
        }

        vk::DescriptorImageInfo imageInfo{};
        imageInfo
            .setSampler(hdrSampler)
            .setImageView(input.imageView)
            .setImageLayout(input.layout);

        vk::WriteDescriptorSet descriptorWrite{};
        descriptorWrite
            .setDstSet(descriptorSets[frameIndex])
            .setDstBinding(0)
            .setDescriptorType(
                vk::DescriptorType::eCombinedImageSampler)
            .setImageInfo(imageInfo);
        device.updateDescriptorSets(descriptorWrite, {});
        descriptorImageViews[frameIndex] = input.imageView;
    }

    void ToneMappingPass::createPipeline()
    {
        vk::PushConstantRange pushConstantRange{};
        pushConstantRange.setStageFlags(
            vk::ShaderStageFlagBits::eFragment)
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
        vk::ShaderModule toneMappingFrag =
            VulkanManager::getInstance().createShaderModule(
                "shaders/tone_mapping.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(fullscreenVert)
            .setPName("main");
        shaderStages[1]
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(toneMappingFrag)
            .setPName("main");

        vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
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
            device.createGraphicsPipeline(VK_NULL_HANDLE, pipelineInfo);
        VK_CHECK(pipelineResult);
        device.destroyShaderModule(fullscreenVert);
        device.destroyShaderModule(toneMappingFrag);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            pipelineLayout,
            "PostProcess.ToneMapping.PipelineLayout");
        debugUtils.setObjectName(
            createdPipeline,
            "PostProcess.ToneMapping.Pipeline");
        pipeline.adopt(device, createdPipeline, pipelineLayout);
    }
} // namespace rmRenderer
