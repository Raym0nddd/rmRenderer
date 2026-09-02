#include "renderer/passes/fxaa_pass.hpp"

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
    void FXAAPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        renderingConfig = setupInfo.renderingConfig;
        encodeOutputSrgbInShader =
            setupInfo.encodeOutputSrgbInShader;

        RM_ASSERT(
            device,
            "FXAAPass requires a valid Vulkan device.");
        RM_ASSERT(
            setupInfo.frameCount > 0,
            "FXAAPass requires at least one frame slot.");
        RM_ASSERT(
            renderingConfig.colorAttachmentFormats.size() == 1 &&
                renderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "FXAAPass requires exactly one valid color attachment format.");

        createDescriptorResources();
        createInputDescriptorSets(setupInfo.frameCount);
        createPipeline();
    }

    void FXAAPass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !pipeline ||
            recordInfo.frameIndex >= descriptorSets.size() ||
            !recordInfo.input || !recordInfo.output.image)
        {
            RM_ASSERT(false, "FXAAPass received invalid record state.");
            return;
        }

        RM_ASSERT(
            recordInfo.input.layout ==
                vk::ImageLayout::eShaderReadOnlyOptimal,
            "FXAAPass input must be shader read-only.");
        RM_ASSERT(
            recordInfo.output.image.format ==
                renderingConfig.colorAttachmentFormats[0] &&
                recordInfo.output.image.samples ==
                    renderingConfig.rasterizationSamples,
            "FXAAPass output is incompatible with its pipeline.");

        updateInputDescriptor(
            recordInfo.frameIndex,
            recordInfo.input);

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "PostProcess.FXAA",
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
                static_cast<float>(recordInfo.input.extent.width),
            .inverseHeight =
                1.0f /
                static_cast<float>(recordInfo.input.extent.height),
            .edgeThreshold =
                recordInfo.settings.edgeThreshold,
            .edgeThresholdMin =
                recordInfo.settings.edgeThresholdMin,
            .subpixelQuality =
                recordInfo.settings.subpixelQuality,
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

    void FXAAPass::rebuildPipeline(
        const PipelineRenderingConfig &newRenderingConfig,
        bool newEncodeOutputSrgbInShader)
    {
        RM_ASSERT(
            newRenderingConfig.colorAttachmentFormats.size() == 1 &&
                newRenderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "FXAAPass requires exactly one valid color attachment format.");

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

    void FXAAPass::invalidateInputDescriptorCache()
    {
        std::fill(
            descriptorImageViews.begin(),
            descriptorImageViews.end(),
            nullptr);
    }

    void FXAAPass::cleanup()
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
        encodeOutputSrgbInShader = false;
        device = nullptr;
    }

    void FXAAPass::createDescriptorResources()
    {
        vk::DescriptorSetLayoutBinding colorInputBinding{};
        colorInputBinding.setBinding(0)
            .setDescriptorType(
                vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(colorInputBinding);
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
            .setBorderColor(
                vk::BorderColor::eFloatOpaqueBlack)
            .setUnnormalizedCoordinates(false);
        auto [samplerResult, createdSampler] =
            device.createSampler(samplerInfo);
        VK_CHECK(samplerResult);
        colorSampler = createdSampler;

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            descriptorSetLayout,
            "PostProcess.FXAA.DescriptorSetLayout");
        debugUtils.setObjectName(
            colorSampler,
            "PostProcess.FXAA.ColorSampler");
    }

    void FXAAPass::createInputDescriptorSets(
        uint32_t frameCount)
    {
        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(
            vk::DescriptorType::eCombinedImageSampler)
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
            "PostProcess.FXAA.DescriptorPool");
        for (uint32_t frameIndex = 0;
             frameIndex < descriptorSets.size();
             ++frameIndex)
        {
            debugUtils.setObjectName(
                descriptorSets[frameIndex],
                "PostProcess.FXAA.DescriptorSet[" +
                    std::to_string(frameIndex) + "]");
        }
    }

    void FXAAPass::updateInputDescriptor(
        uint32_t frameIndex,
        const PassImageBinding &input)
    {
        RM_ASSERT(
            frameIndex < descriptorSets.size(),
            "FXAAPass frame index is out of range.");

        RM_ASSERT(
            frameIndex < descriptorImageViews.size(),
            "FXAAPass descriptor cache index is out of range.");

        if (descriptorImageViews[frameIndex] == input.imageView)
        {
            return;
        }

        vk::DescriptorImageInfo imageInfo{};
        imageInfo
            .setSampler(colorSampler)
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

    void FXAAPass::createPipeline()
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
        vk::ShaderModule fxaaFrag =
            VulkanManager::getInstance().createShaderModule(
                "shaders/fxaa.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2>
            shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(fullscreenVert)
            .setPName("main");
        shaderStages[1]
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(fxaaFrag)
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
        multisampling.setSampleShadingEnable(false)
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
        device.destroyShaderModule(fxaaFrag);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            pipelineLayout,
            "PostProcess.FXAA.PipelineLayout");
        debugUtils.setObjectName(
            createdPipeline,
            "PostProcess.FXAA.Pipeline");
        pipeline.adopt(
            device,
            createdPipeline,
            pipelineLayout);
    }
} // namespace rmRenderer
