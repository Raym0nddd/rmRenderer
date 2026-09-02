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
        renderSceneInput = setupInfo.renderSceneInput;

        RM_ASSERT(device && allocator, "DepthNormalPrepass requires a device and allocator.");
        RM_ASSERT(frameCount > 0, "DepthNormalPrepass requires frame resources.");
        RM_ASSERT(normalFormat != vk::Format::eUndefined, "DepthNormalPrepass requires a normal format.");
        RM_ASSERT(depthFormat != vk::Format::eUndefined, "DepthNormalPrepass requires a depth format.");

        createFrameData();
        createDescriptors();
        createPipeline();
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
        if (!recordInfo.commandBuffer || !pipeline ||
            recordInfo.frameIndex >= frames.size())
        {
            RM_ASSERT(false, "DepthNormalPrepass received invalid record state.");
            return;
        }

        ScopedDebugLabel label(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            "AO.DepthNormalPrepass",
            DebugLabelColor::Forward);

        const vk::PipelineLayout layout = pipeline.getLayout();
        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eGraphics,
            pipeline.getPipeline());
        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            layout,
            0,
            frames[recordInfo.frameIndex].descriptorSet,
            {});
        recordInfo.commandBuffer.bindVertexBuffers(
            0,
            renderSceneInput.vertexBuffer,
            vk::DeviceSize{0});
        recordInfo.commandBuffer.bindIndexBuffer(
            renderSceneInput.indexBuffer,
            0,
            renderSceneInput.indexType);

        for (const Renderable &renderable : renderSceneInput.renderables)
        {
            if (!renderable.visible || renderable.mesh >= renderSceneInput.meshes.size())
            {
                continue;
            }

            const Mesh &mesh = renderSceneInput.meshes[renderable.mesh];
            if (mesh.lodCount == 0 || mesh.firstLod >= renderSceneInput.meshLods.size())
            {
                continue;
            }
            const MeshLod &lod = renderSceneInput.meshLods[mesh.firstLod];
            const PushConstants pushConstants{.model = renderable.worldTransform};
            recordInfo.commandBuffer.pushConstants(
                layout,
                vk::ShaderStageFlagBits::eVertex,
                0,
                sizeof(pushConstants),
                &pushConstants);

            for (uint32_t submeshOffset = 0; submeshOffset < lod.submeshCount; ++submeshOffset)
            {
                const uint32_t submeshIndex = lod.firstSubmesh + submeshOffset;
                if (submeshIndex >= renderSceneInput.submeshes.size())
                {
                    continue;
                }
                const Submesh &submesh = renderSceneInput.submeshes[submeshIndex];
                recordInfo.commandBuffer.drawIndexed(
                    submesh.indexCount,
                    1,
                    submesh.firstIndex,
                    submesh.vertexOffset,
                    0);
            }
        }
    }

    void DepthNormalPrepass::cleanup()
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
        renderSceneInput = {};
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

    void DepthNormalPrepass::createPipeline()
    {
        vk::PushConstantRange pushRange{};
        pushRange.setStageFlags(vk::ShaderStageFlagBits::eVertex)
            .setOffset(0)
            .setSize(sizeof(PushConstants));
        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(descriptorSetLayout).setPushConstantRanges(pushRange);
        auto [layoutResult, pipelineLayout] = device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);

        const vk::ShaderModule vertexModule =
            VulkanManager::getInstance().createShaderModule("shaders/depth_normal_prepass.vert");
        const vk::ShaderModule fragmentModule =
            VulkanManager::getInstance().createShaderModule("shaders/depth_normal_prepass.frag");
        const std::array shaderStages = {
            vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eVertex, vertexModule, "main"),
            vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eFragment, fragmentModule, "main"),
        };

        const vk::VertexInputBindingDescription vertexBinding{
            0,
            sizeof(Vertex),
            vk::VertexInputRate::eVertex,
        };
        const std::array vertexAttributes = {
            vk::VertexInputAttributeDescription(0, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, position)),
            vk::VertexInputAttributeDescription(1, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, normal)),
        };
        vk::PipelineVertexInputStateCreateInfo vertexInput{};
        vertexInput.setVertexBindingDescriptions(vertexBinding)
            .setVertexAttributeDescriptions(vertexAttributes);
        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.setTopology(vk::PrimitiveTopology::eTriangleList);
        const std::array dynamicStates = {vk::DynamicState::eViewport, vk::DynamicState::eScissor};
        vk::PipelineDynamicStateCreateInfo dynamicState{};
        dynamicState.setDynamicStates(dynamicStates);
        vk::PipelineViewportStateCreateInfo viewportState{};
        viewportState.setViewportCount(1).setScissorCount(1);
        vk::PipelineRasterizationStateCreateInfo rasterization{};
        rasterization.setPolygonMode(vk::PolygonMode::eFill)
            .setCullMode(vk::CullModeFlagBits::eNone)
            .setFrontFace(vk::FrontFace::eCounterClockwise)
            .setLineWidth(1.0f);
        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setRasterizationSamples(vk::SampleCountFlagBits::e1);
        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(true)
            .setDepthCompareOp(vk::CompareOp::eLess);
        vk::PipelineColorBlendAttachmentState colorAttachment{};
        colorAttachment.setColorWriteMask(
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG);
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
        pipeline.adopt(device, createdPipeline, pipelineLayout);
    }
} // namespace rmRenderer
