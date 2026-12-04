#include "renderer/passes/sssr_pass.hpp"

#include "reflection_pass_util.hpp"

#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <cstring>
#include <string>

namespace rmRenderer
{
    void SssrPass::setup(vk::Device newDevice, VmaAllocator newAllocator, uint32_t frameCount)
    {
        device = newDevice;
        allocator = newAllocator;
        nearestSampler = reflection_pass_util::createReflectionSampler(device, vk::Filter::eNearest);
        linearSampler = reflection_pass_util::createReflectionSampler(device, vk::Filter::eLinear);
        std::array<vk::DescriptorSetLayoutBinding, 16> bindings{};
        bindings[0] = {0, vk::DescriptorType::eUniformBuffer, 1, vk::ShaderStageFlagBits::eCompute};
        for (uint32_t i = 1; i <= 12; ++i)
        {
            bindings[i] = {i, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eCompute};
        }
        for (uint32_t i = 13; i <= 15; ++i)
        {
            bindings[i] = {i, vk::DescriptorType::eStorageImage, 1, vk::ShaderStageFlagBits::eCompute};
        }
        auto [layoutResult, layout] = device.createDescriptorSetLayout(
            vk::DescriptorSetLayoutCreateInfo().setBindings(bindings));
        VK_CHECK(layoutResult);
        descriptorSetLayout = layout;
        const uint32_t setCount = frameCount * 4;
        const std::array poolSizes = {
            vk::DescriptorPoolSize(vk::DescriptorType::eUniformBuffer, setCount),
            vk::DescriptorPoolSize(vk::DescriptorType::eCombinedImageSampler, setCount * 12),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageImage, setCount * 3),
        };
        auto [poolResult, pool] = device.createDescriptorPool(
            vk::DescriptorPoolCreateInfo().setMaxSets(setCount).setPoolSizes(poolSizes));
        VK_CHECK(poolResult);
        descriptorPool = pool;
        std::vector<vk::DescriptorSetLayout> layouts(setCount, descriptorSetLayout);
        auto [setResult, sets] = device.allocateDescriptorSets(
            vk::DescriptorSetAllocateInfo().setDescriptorPool(pool).setSetLayouts(layouts));
        VK_CHECK(setResult);
        frames.resize(frameCount);
        for (uint32_t i = 0; i < frameCount; ++i)
        {
            reflection_pass_util::createReflectionUniform(allocator, frames[i].uniform, frames[i].mapped,
                "SSSR.UBO[" + std::to_string(i) + "]");
            for (uint32_t phase = 0; phase < 4; ++phase)
            {
                frames[i].sets[phase] = sets[i * 4 + phase];
            }
        }
        auto [pipelineLayoutResult, createdLayout] = device.createPipelineLayout(
            vk::PipelineLayoutCreateInfo().setSetLayouts(descriptorSetLayout));
        VK_CHECK(pipelineLayoutResult);
        pipelineLayout = createdLayout;
        const std::array paths = {"shaders/sssr/sssr_trace.comp", "shaders/sssr/sssr_reproject.comp",
            "shaders/sssr/sssr_prefilter.comp", "shaders/sssr/sssr_resolve.comp"};
        for (uint32_t i = 0; i < pipelines.size(); ++i)
        {
            pipelines[i] = reflection_pass_util::createReflectionComputePipeline(device, pipelineLayout, paths[i]);
        }
    }

    void SssrPass::writeFrameData(uint32_t frameIndex, const ReflectionFrameData &data)
    {
        std::memcpy(frames.at(frameIndex).mapped, &data, sizeof(data));
        VK_CHECK(vmaFlushAllocation(allocator, frames[frameIndex].uniform.allocation, 0, sizeof(data)));
    }

    void SssrPass::record(const RecordInfo &info)
    {
        const uint32_t stage = static_cast<uint32_t>(info.stage);
        FrameData &frame = frames.at(info.frameIndex);
        const vk::DescriptorSet set = frame.sets.at(stage);
        const vk::DescriptorBufferInfo uniform(frame.uniform.buffer, 0, sizeof(ReflectionFrameData));
        std::array<vk::DescriptorImageInfo, 15> images{};
        std::array<vk::WriteDescriptorSet, 16> writes{};
        writes[0].setDstSet(set).setDstBinding(0).setDescriptorType(vk::DescriptorType::eUniformBuffer).setBufferInfo(uniform);
        for (uint32_t i = 0; i < info.inputs.size(); ++i)
        {
            const PassImageBinding &input = info.inputs[i];
            RM_ASSERT(input, "SSSR requires valid input bindings, including invalid-history fallbacks.");
            const bool linear = i == 3 || i == 6 || i == 9 || i == 10 || i == 11;
            images[i] = vk::DescriptorImageInfo(linear ? linearSampler : nearestSampler, input.imageView, input.layout);
            writes[i + 1].setDstSet(set).setDstBinding(i + 1)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(images[i]);
        }
        const std::array outputs = {info.radianceOutput, info.momentsOutput, info.rayLengthOutput};
        for (uint32_t i = 0; i < outputs.size(); ++i)
        {
            RM_ASSERT(outputs[i], "SSSR requires valid storage image bindings.");
            images[12 + i] = vk::DescriptorImageInfo(vk::Sampler{}, outputs[i].imageView, outputs[i].layout);
            writes[13 + i].setDstSet(set).setDstBinding(13 + i)
                .setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(images[12 + i]);
        }
        // Every recorded phase has its own set; later CPU writes cannot retarget an earlier dispatch.
        device.updateDescriptorSets(writes, {});
        const std::array labels = {"SSSR.Trace", "SSSR.Reproject", "SSSR.Prefilter", "SSSR.TemporalResolve"};
        ScopedDebugLabel label(VulkanManager::getInstance().getDebugUtils(), info.commandBuffer,
            labels[stage], DebugLabelColor::Forward);
        info.commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, pipelines[stage]);
        info.commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, pipelineLayout, 0, set, {});
        info.commandBuffer.dispatch((info.radianceOutput.extent.width + 7) / 8,
            (info.radianceOutput.extent.height + 7) / 8, 1);
    }

    void SssrPass::cleanup()
    {
        if (device)
        {
            for (vk::Pipeline &pipeline : pipelines)
            {
                device.destroyPipeline(pipeline);
                pipeline = nullptr;
            }
            device.destroyPipelineLayout(pipelineLayout);
            device.destroyDescriptorPool(descriptorPool);
            device.destroyDescriptorSetLayout(descriptorSetLayout);
            device.destroySampler(nearestSampler);
            device.destroySampler(linearSampler);
        }
        for (FrameData &frame : frames)
        {
            vmaUnmapMemory(allocator, frame.uniform.allocation);
            vmaDestroyBuffer(allocator, frame.uniform.buffer, frame.uniform.allocation);
        }
        frames.clear();
        pipelineLayout = nullptr;
        descriptorPool = nullptr;
        descriptorSetLayout = nullptr;
        nearestSampler = nullptr;
        linearSampler = nullptr;
        device = nullptr;
        allocator = nullptr;
    }
}
