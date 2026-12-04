#include "renderer/passes/depth_normal_prepass.hpp"

#include "macro.hpp"
#include "upload_manager.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <array>
#include <cstddef>
#include <cstring>
#include <string>

namespace rmRenderer
{
    void DepthNormalPrepass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        allocator = setupInfo.allocator;
        frameCount = setupInfo.frameCount;
        normalFormat = setupInfo.normalFormat;
        depthFormat = setupInfo.depthFormat;
        materialDescriptorSetLayout = setupInfo.materialDescriptorSetLayout;

        RM_ASSERT(device && allocator, "DepthNormalPrepass requires a device and allocator.");
        RM_ASSERT(frameCount > 0, "DepthNormalPrepass requires frame resources.");
        RM_ASSERT(normalFormat != vk::Format::eUndefined, "DepthNormalPrepass requires a normal format.");
        RM_ASSERT(depthFormat != vk::Format::eUndefined, "DepthNormalPrepass requires a depth format.");
        RM_ASSERT(
            materialDescriptorSetLayout,
            "DepthNormalPrepass requires the material descriptor set layout.");

        createFrameData();
        createDescriptors();
        createPipelines();
        createDepthPyramidResources();
    }

    void DepthNormalPrepass::updateFrameData(
        uint32_t frameIndex,
        const glm::mat4 &view,
        const glm::mat4 &projection)
    {
        if (frameIndex >= frames.size() || !frames[frameIndex].mappedPtr)
        {
            RM_ASSERT(false, "DepthNormalPrepass received invalid frame state.");
            return;
        }

        const UBOData data{
            .view = view,
            .projection = projection,
        };
        std::memcpy(frames[frameIndex].mappedPtr, &data, sizeof(data));
        VK_CHECK(vmaFlushAllocation(
            allocator,
            frames[frameIndex].allocation,
            0,
            sizeof(data)));
    }

    void DepthNormalPrepass::record(const RecordInfo &recordInfo)
    {
        if (!recordInfo.commandBuffer || !opaquePipeline || !maskPipeline ||
            recordInfo.frameIndex >= frames.size() || !recordInfo.scene ||
            !recordInfo.opaqueDraws || !recordInfo.maskedDraws ||
            !recordInfo.materialDescriptorSet)
        {
            RM_ASSERT(false, "DepthNormalPrepass received invalid record state.");
            return;
        }

        ScopedDebugLabel label(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "Prepass.DepthNormalRoughness",
            DebugLabelColor::Forward);

        recordInfo.commandBuffer.bindVertexBuffers(
            0,
            recordInfo.scene->vertexBuffer,
            vk::DeviceSize{0});
        recordInfo.commandBuffer.bindIndexBuffer(
            recordInfo.scene->indexBuffer,
            0,
            recordInfo.scene->indexType);

        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            opaquePipeline.getPipeline());
        const std::array descriptorSets = {
            frames[recordInfo.frameIndex].descriptorSet,
            recordInfo.materialDescriptorSet,
        };
        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            opaquePipeline.getLayout(),
            0,
            descriptorSets,
            {});
        recordDrawBucket(
            recordInfo.commandBuffer,
            opaquePipeline.getLayout(),
            *recordInfo.opaqueDraws);

        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            maskPipeline.getPipeline());
        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            maskPipeline.getLayout(),
            0,
            descriptorSets,
            {});
        recordDrawBucket(
            recordInfo.commandBuffer,
            maskPipeline.getLayout(),
            *recordInfo.maskedDraws);
    }

    void DepthNormalPrepass::cleanup()
    {
        if (device)
        {
            device.destroyPipeline(depthPyramidPipeline);
            device.destroyPipelineLayout(depthPyramidLayout);
            device.destroyDescriptorPool(depthPyramidPool);
            device.destroyDescriptorSetLayout(depthPyramidSetLayout);
            device.destroySampler(depthSampler);
        }
        depthPyramidPipeline = nullptr;
        depthPyramidLayout = nullptr;
        depthPyramidPool = nullptr;
        depthPyramidSetLayout = nullptr;
        depthSampler = nullptr;
        depthPyramidSets.clear();
        maskPipeline.cleanup();
        opaquePipeline.cleanup();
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
        materialDescriptorSetLayout = nullptr;
        device = nullptr;
        allocator = nullptr;
        frameCount = 0;
    }

    void DepthNormalPrepass::createFrameData()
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
                "AO.DepthNormalPrepass.UBO[" + std::to_string(frameIndex) + "]");
            VK_CHECK(vmaMapMemory(allocator, frame.allocation, &frame.mappedPtr));
        }
    }

    void DepthNormalPrepass::createDescriptors()
    {
        const vk::DescriptorSetLayoutBinding binding{
            0,
            vk::DescriptorType::eUniformBuffer,
            1,
            vk::ShaderStageFlagBits::eVertex,
        };
        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(binding);
        auto [layoutResult, layout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(layoutResult);
        descriptorSetLayout = layout;

        const vk::DescriptorPoolSize poolSize{
            vk::DescriptorType::eUniformBuffer,
            frameCount,
        };
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize).setMaxSets(frameCount);
        auto [poolResult, pool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolResult);
        descriptorPool = pool;

        std::vector<vk::DescriptorSetLayout> layouts(frameCount, descriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocateInfo{};
        allocateInfo.setDescriptorPool(descriptorPool).setSetLayouts(layouts);
        auto [allocateResult, sets] = device.allocateDescriptorSets(allocateInfo);
        VK_CHECK(allocateResult);
        for (uint32_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
        {
            frames[frameIndex].descriptorSet = sets[frameIndex];
            const vk::DescriptorBufferInfo bufferInfo{
                frames[frameIndex].buffer,
                0,
                sizeof(UBOData),
            };
            vk::WriteDescriptorSet write{};
            write.setDstSet(sets[frameIndex])
                .setDstBinding(0)
                .setDescriptorType(vk::DescriptorType::eUniformBuffer)
                .setBufferInfo(bufferInfo);
            device.updateDescriptorSets(write, {});
        }
    }

    void DepthNormalPrepass::recordDrawBucket(
        vk::CommandBuffer commandBuffer,
        vk::PipelineLayout pipelineLayout,
        const SceneDrawBucket &drawBucket)
    {
        const auto recordDrawItems = [&](
                                         std::span<const SceneDrawItem> drawItems,
                                         vk::CullModeFlags cullMode)
        {
            if (drawItems.empty())
            {
                return;
            }

            commandBuffer.setCullMode(cullMode);
            for (const SceneDrawItem &drawItem : drawItems)
            {
                const PushConstants pushConstants{
                    .model = drawItem.model,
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

    void DepthNormalPrepass::createPipelines()
    {
        createPipeline(
            false,
            opaquePipeline,
            "AO.DepthNormalPrepass.Opaque.Pipeline");
        createPipeline(
            true,
            maskPipeline,
            "AO.DepthNormalPrepass.Mask.Pipeline");
    }

    void DepthNormalPrepass::createPipeline(
        bool masked,
        GraphicsPipeline &outPipeline,
        const char *debugName)
    {
        vk::PushConstantRange pushRange{};
        pushRange.setStageFlags(
            vk::ShaderStageFlagBits::eVertex |
            vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(PushConstants));
        const std::array setLayouts = {
            descriptorSetLayout,
            materialDescriptorSetLayout,
        };
        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(setLayouts).setPushConstantRanges(pushRange);
        auto [layoutResult, pipelineLayout] = device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);

        const vk::ShaderModule vertexModule =
            VulkanManager::getInstance().createShaderModule("shaders/depth_normal_prepass.vert");
        const vk::ShaderModule fragmentModule =
            VulkanManager::getInstance().createShaderModule(
                "shaders/depth_normal_prepass.frag");
        std::array shaderStages = {
            vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eVertex, vertexModule, "main"),
            vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eFragment, fragmentModule, "main"),
        };
        const uint32_t maskedPassValue = masked ? 1u : 0u;
        const vk::SpecializationMapEntry maskedPassEntry(
            0,
            0,
            sizeof(maskedPassValue));
        vk::SpecializationInfo specializationInfo{};
        specializationInfo
            .setMapEntryCount(1)
            .setPMapEntries(&maskedPassEntry)
            .setDataSize(sizeof(maskedPassValue))
            .setPData(&maskedPassValue);
        shaderStages[1].setPSpecializationInfo(&specializationInfo);

        const vk::VertexInputBindingDescription vertexBinding{
            0,
            sizeof(Vertex),
            vk::VertexInputRate::eVertex,
        };
        const std::array vertexAttributes = {
            vk::VertexInputAttributeDescription(0, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, position)),
            vk::VertexInputAttributeDescription(1, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, normal)),
            vk::VertexInputAttributeDescription(2, 0, vk::Format::eR32G32Sfloat, offsetof(Vertex, texCoord)),
            vk::VertexInputAttributeDescription(3, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(Vertex, tangent)),
        };
        vk::PipelineVertexInputStateCreateInfo vertexInput{};
        vertexInput.setVertexBindingDescriptions(vertexBinding)
            .setVertexAttributeDescriptions(vertexAttributes);
        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.setTopology(vk::PrimitiveTopology::eTriangleList);
        const std::array dynamicStates = {
            vk::DynamicState::eViewport,
            vk::DynamicState::eScissor,
            vk::DynamicState::eCullMode,
        };
        vk::PipelineDynamicStateCreateInfo dynamicState{};
        dynamicState.setDynamicStates(dynamicStates);
        vk::PipelineViewportStateCreateInfo viewportState{};
        viewportState.setViewportCount(1).setScissorCount(1);
        vk::PipelineRasterizationStateCreateInfo rasterization{};
        rasterization.setPolygonMode(vk::PolygonMode::eFill)
            .setCullMode(vk::CullModeFlagBits::eBack)
            .setFrontFace(vk::FrontFace::eCounterClockwise)
            .setLineWidth(1.0f);
        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setRasterizationSamples(vk::SampleCountFlagBits::e1);
        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(true)
            .setDepthCompareOp(vk::CompareOp::eLessOrEqual);
        vk::PipelineColorBlendAttachmentState colorAttachment{};
        colorAttachment.setColorWriteMask(
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
            vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA);
        vk::PipelineColorBlendStateCreateInfo colorBlend{};
        colorBlend.setAttachments(colorAttachment);
        vk::PipelineRenderingCreateInfo renderingInfo{};
        renderingInfo.setColorAttachmentFormats(normalFormat)
            .setDepthAttachmentFormat(depthFormat);
        vk::GraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.setStages(shaderStages)
            .setPVertexInputState(&vertexInput)
            .setPInputAssemblyState(&inputAssembly)
            .setPViewportState(&viewportState)
            .setPRasterizationState(&rasterization)
            .setPMultisampleState(&multisampling)
            .setPDepthStencilState(&depthStencil)
            .setPColorBlendState(&colorBlend)
            .setPDynamicState(&dynamicState)
            .setLayout(pipelineLayout)
            .setPNext(&renderingInfo);
        auto [pipelineResult, createdPipeline] =
            device.createGraphicsPipeline(nullptr, pipelineInfo);
        VK_CHECK(pipelineResult);
        device.destroyShaderModule(vertexModule);
        device.destroyShaderModule(fragmentModule);
        const DebugUtils &debugUtils =
            VulkanManager::getInstance().getDebugUtils();
        debugUtils.setObjectName(
            pipelineLayout,
            std::string(debugName) + ".Layout");
        debugUtils.setObjectName(createdPipeline, debugName);
        outPipeline.adopt(device, createdPipeline, pipelineLayout);
    }
} // namespace rmRenderer
