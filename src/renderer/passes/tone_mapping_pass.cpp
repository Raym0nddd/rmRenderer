#include "renderer/passes/tone_mapping_pass.hpp"

#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <array>
#include <string>
#include <utility>

namespace rmRenderer
{
    void ToneMappingPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        outputFormat = setupInfo.outputFormat;
        outputColorSpace = setupInfo.outputColorSpace;

        RM_ASSERT(
            device,
            "ToneMappingPass requires a valid Vulkan device.");
        RM_ASSERT(
            outputFormat != vk::Format::eUndefined,
            "ToneMappingPass requires a valid output format.");
        RM_ASSERT(
            outputColorSpace == vk::ColorSpaceKHR::eSrgbNonlinear,
            "ToneMappingPass currently supports only an sRGB nonlinear "
            "swapchain color space.");
        RM_ASSERT(
            !setupInfo.hdrInputViews.empty(),
            "ToneMappingPass requires at least one HDR input view.");

        encodeOutputSrgb = requiresManualSrgbEncoding(
            outputFormat,
            outputColorSpace);

        createDescriptorResources();
        createInputDescriptorSets(setupInfo.hdrInputViews);
        createPipeline();
    }

    void ToneMappingPass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer ||
            !pipeline ||
            recordInfo.imageIndex >= descriptorSets.size() ||
            recordInfo.extent.width == 0 ||
            recordInfo.extent.height == 0)
        {
            return;
        }

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "PostProcess.ToneMapping",
            DebugLabelColor::PostProcess);

        vk::Viewport viewport{};
        viewport.setX(0.0f)
            .setY(0.0f)
            .setWidth(static_cast<float>(recordInfo.extent.width))
            .setHeight(static_cast<float>(recordInfo.extent.height))
            .setMinDepth(0.0f)
            .setMaxDepth(1.0f);
        recordInfo.commandBuffer.setViewport(0, viewport);

        vk::Rect2D scissor{};
        scissor.setOffset({0, 0})
            .setExtent(recordInfo.extent);
        recordInfo.commandBuffer.setScissor(0, scissor);

        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getPipeline());
        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getLayout(),
            0,
            descriptorSets[recordInfo.imageIndex],
            {});

        const PushConstants pushConstants{
            .exposureEV = recordInfo.exposureEV,
            .encodeOutputSrgb = encodeOutputSrgb ? 1u : 0u,
        };
        recordInfo.commandBuffer.pushConstants(
            pipeline.getLayout(),
            vk::ShaderStageFlagBits::eFragment,
            0,
            sizeof(PushConstants),
            &pushConstants);
        recordInfo.commandBuffer.draw(3, 1, 0, 0);
    }

    void ToneMappingPass::rebuildInputDescriptors(
        std::span<const vk::ImageView> hdrInputViews)
    {
        RM_ASSERT(
            !hdrInputViews.empty(),
            "ToneMappingPass requires at least one HDR input view.");

        releaseInputDescriptors();
        createInputDescriptorSets(hdrInputViews);
    }

    void ToneMappingPass::releaseInputDescriptors()
    {
        descriptorSets.clear();
        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
        }
        descriptorPool = nullptr;
    }

    void ToneMappingPass::rebuildOutput(
        vk::Format newOutputFormat,
        vk::ColorSpaceKHR newOutputColorSpace)
    {
        RM_ASSERT(
            newOutputFormat != vk::Format::eUndefined,
            "ToneMappingPass requires a valid output format.");
        RM_ASSERT(
            newOutputColorSpace == vk::ColorSpaceKHR::eSrgbNonlinear,
            "ToneMappingPass currently supports only an sRGB nonlinear "
            "swapchain color space.");

        const bool formatChanged = outputFormat != newOutputFormat;
        outputFormat = newOutputFormat;
        outputColorSpace = newOutputColorSpace;
        encodeOutputSrgb = requiresManualSrgbEncoding(
            outputFormat,
            outputColorSpace);

        if (!formatChanged && pipeline)
        {
            return;
        }

        pipeline.cleanup();
        createPipeline();
    }

    void ToneMappingPass::cleanup()
    {
        pipeline.cleanup();
        releaseInputDescriptors();

        if (device && hdrSampler)
        {
            device.destroySampler(hdrSampler);
        }
        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
        }

        hdrSampler = nullptr;
        descriptorSetLayout = nullptr;
        outputFormat = vk::Format::eUndefined;
        outputColorSpace = vk::ColorSpaceKHR::eSrgbNonlinear;
        encodeOutputSrgb = false;
        device = nullptr;
    }

    bool ToneMappingPass::isSrgbFormat(vk::Format format)
    {
        return format == vk::Format::eB8G8R8A8Srgb ||
               format == vk::Format::eR8G8B8A8Srgb;
    }

    bool ToneMappingPass::requiresManualSrgbEncoding(
        vk::Format format,
        vk::ColorSpaceKHR colorSpace)
    {
        RM_ASSERT(
            colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear,
            "Manual output encoding is defined only for an sRGB nonlinear "
            "swapchain color space.");
        return !isSrgbFormat(format);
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
        std::span<const vk::ImageView> hdrInputViews)
    {
        const uint32_t descriptorCount =
            static_cast<uint32_t>(hdrInputViews.size());

        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(descriptorCount);
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize)
            .setMaxSets(descriptorCount);
        auto [poolResult, createdPool] =
            device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        descriptorPool = createdPool;

        std::vector<vk::DescriptorSetLayout> setLayouts(
            descriptorCount,
            descriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(descriptorPool)
            .setSetLayouts(setLayouts);
        auto [allocateResult, allocatedSets] =
            device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(allocateResult);
        descriptorSets = std::move(allocatedSets);

        std::vector<vk::DescriptorImageInfo> imageInfos(descriptorCount);
        std::vector<vk::WriteDescriptorSet> descriptorWrites(
            descriptorCount);
        for (uint32_t imageIndex = 0;
             imageIndex < descriptorCount;
             ++imageIndex)
        {
            RM_ASSERT(
                hdrInputViews[imageIndex],
                "ToneMappingPass received an invalid HDR input view.");

            imageInfos[imageIndex]
                .setSampler(hdrSampler)
                .setImageView(hdrInputViews[imageIndex])
                .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
            descriptorWrites[imageIndex]
                .setDstSet(descriptorSets[imageIndex])
                .setDstBinding(0)
                .setDescriptorType(
                    vk::DescriptorType::eCombinedImageSampler)
                .setImageInfo(imageInfos[imageIndex]);
        }
        device.updateDescriptorSets(descriptorWrites, {});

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
            .setRasterizationSamples(vk::SampleCountFlagBits::e1);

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
        renderingInfo.setColorAttachmentFormats(outputFormat);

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
