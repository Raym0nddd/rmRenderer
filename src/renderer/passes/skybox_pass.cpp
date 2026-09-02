#include "renderer/passes/skybox_pass.hpp"

#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <array>
#include <vector>

namespace rmRenderer
{
    void SkyboxPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        renderingConfig = setupInfo.renderingConfig;
        iblResource = setupInfo.iblResource;

        RM_ASSERT(device, "SkyboxPass requires a valid Vulkan device.");
        RM_ASSERT(
            !renderingConfig.colorAttachmentFormats.empty() &&
                renderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "SkyboxPass requires a valid color attachment format.");
        RM_ASSERT(
            renderingConfig.depthAttachmentFormat !=
                vk::Format::eUndefined,
            "SkyboxPass requires a valid depth format.");
        RM_ASSERT(
            iblResource.environmentCubemap.imageView && iblResource.cubeSampler,
            "SkyboxPass requires a valid environment cubemap.");

        createDescriptorResources();
        createPipeline();
    }

    void SkyboxPass::record(
        vk::CommandBuffer commandBuffer,
        const glm::mat4 &clipToWorldDirection,
        const glm::mat4 &currentToPreviousClip)
    {
        if (!commandBuffer || !pipeline || !descriptorSet)
        {
            RM_ASSERT(false, "SkyboxPass received invalid record state.");
            return;
        }

        ScopedDebugLabel passLabel(
            VulkanManager::getInstance().getDebugUtils(),
            commandBuffer,
            "Forward.Skybox",
            DebugLabelColor::Skybox);

        commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getPipeline());

        PushConstants pushConstants{};
        pushConstants.clipToWorldDirection = clipToWorldDirection;
        pushConstants.currentToPreviousClip = currentToPreviousClip;
        commandBuffer.pushConstants(
            pipeline.getLayout(),
            vk::ShaderStageFlagBits::eFragment,
            0,
            sizeof(PushConstants),
            &pushConstants);
        commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getLayout(),
            0,
            descriptorSet,
            {});
        commandBuffer.draw(3, 1, 0, 0);
    }

    void SkyboxPass::rebuildPipeline(
        const PipelineRenderingConfig &newRenderingConfig)
    {
        RM_ASSERT(
            !newRenderingConfig.colorAttachmentFormats.empty() &&
                newRenderingConfig.colorAttachmentFormats[0] !=
                    vk::Format::eUndefined,
            "SkyboxPass requires a valid color attachment format.");
        RM_ASSERT(
            newRenderingConfig.depthAttachmentFormat !=
                vk::Format::eUndefined,
            "SkyboxPass requires a valid depth format.");

        if (renderingConfig == newRenderingConfig && pipeline)
        {
            return;
        }

        renderingConfig = newRenderingConfig;
        pipeline.cleanup();
        createPipeline();
    }

    void SkyboxPass::cleanup()
    {
        pipeline.cleanup();

        if (device && descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
        }
        if (device && descriptorSetLayout)
        {
            device.destroyDescriptorSetLayout(descriptorSetLayout);
        }

        descriptorPool = nullptr;
        descriptorSet = nullptr;
        descriptorSetLayout = nullptr;
        iblResource = {};
        renderingConfig = {};
        device = nullptr;
    }

    void SkyboxPass::createDescriptorResources()
    {
        vk::DescriptorSetLayoutBinding textureBinding{};
        textureBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(textureBinding);
        auto [layoutResult, createdLayout] =
            device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(layoutResult);
        descriptorSetLayout = createdLayout;

        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1);
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize)
            .setMaxSets(1);
        auto [poolResult, createdPool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        descriptorPool = createdPool;

        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(descriptorPool)
            .setSetLayouts(descriptorSetLayout)
            .setDescriptorSetCount(1);
        auto [allocateResult, descriptorSets] =
            device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(allocateResult);
        descriptorSet = descriptorSets[0];

        vk::DescriptorImageInfo imageInfo{};
        imageInfo.setSampler(iblResource.cubeSampler)
            .setImageView(iblResource.environmentCubemap.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
        vk::WriteDescriptorSet descriptorWrite{};
        descriptorWrite.setDstSet(descriptorSet)
            .setDstBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setImageInfo(imageInfo);
        device.updateDescriptorSets(descriptorWrite, {});

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            descriptorSetLayout,
            "Forward.Skybox.DescriptorSetLayout");
        debugUtils.setObjectName(
            descriptorPool,
            "Forward.Skybox.DescriptorPool");
        debugUtils.setObjectName(
            descriptorSet,
            "Forward.Skybox.DescriptorSet");
    }

    void SkyboxPass::createPipeline()
    {
        vk::PushConstantRange pushConstantRange{};
        pushConstantRange.setStageFlags(vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(PushConstants));

        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(descriptorSetLayout)
            .setPushConstantRanges(pushConstantRange);
        auto [layoutResult, pipelineLayout] =
            device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);

        vk::ShaderModule skyboxVert =
            VulkanManager::getInstance().createShaderModule("shaders/fullscreen_triangle.vert");
        vk::ShaderModule skyboxFrag =
            VulkanManager::getInstance().createShaderModule("shaders/sky_box.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};
        shaderStages[0]
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(skyboxVert)
            .setPName("main");
        shaderStages[1]
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(skyboxFrag)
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
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(false)
            .setDepthCompareOp(vk::CompareOp::eLessOrEqual)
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
        device.destroyShaderModule(skyboxVert);
        device.destroyShaderModule(skyboxFrag);

        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            pipelineLayout,
            "Forward.Skybox.PipelineLayout");
        debugUtils.setObjectName(
            createdPipeline,
            "Forward.Skybox.Pipeline");
        pipeline.adopt(device, createdPipeline, pipelineLayout);
    }
} // namespace rmRenderer
