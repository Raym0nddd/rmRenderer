#include "renderer/passes/reflection_composite_pass.hpp"

#include "reflection_pass_util.hpp"

#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <cstring>
#include <string>

namespace rmRenderer
{
    void ReflectionCompositePass::setup(vk::Device newDevice, VmaAllocator newAllocator,
        uint32_t frameCount, const IBLResource &resources)
    {
        device = newDevice;
        allocator = newAllocator;
        ibl = resources;
        sampler = reflection_pass_util::createReflectionSampler(device, vk::Filter::eNearest);
        std::array<vk::DescriptorSetLayoutBinding, 9> bindings{};
        bindings[0] = {0, vk::DescriptorType::eUniformBuffer, 1, vk::ShaderStageFlagBits::eCompute};
        for (uint32_t i = 1; i <= 6; ++i)
        {
            bindings[i] = {i, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eCompute};
        }
        bindings[7] = {7, vk::DescriptorType::eStorageImage, 1, vk::ShaderStageFlagBits::eCompute};
        bindings[8] = {8, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eCompute};
        auto [layoutResult, layout] = device.createDescriptorSetLayout(
            vk::DescriptorSetLayoutCreateInfo().setBindings(bindings));
        VK_CHECK(layoutResult);
        descriptorSetLayout = layout;
        const uint32_t count = frameCount * 2;
        const std::array poolSizes = {
            vk::DescriptorPoolSize(vk::DescriptorType::eUniformBuffer, count),
            vk::DescriptorPoolSize(vk::DescriptorType::eCombinedImageSampler, count * 7),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageImage, count),
        };
        auto [poolResult, pool] = device.createDescriptorPool(
            vk::DescriptorPoolCreateInfo().setMaxSets(count).setPoolSizes(poolSizes));
        VK_CHECK(poolResult);
        descriptorPool = pool;
        std::vector<vk::DescriptorSetLayout> layouts(count, descriptorSetLayout);
        auto [setResult, sets] = device.allocateDescriptorSets(
            vk::DescriptorSetAllocateInfo().setDescriptorPool(pool).setSetLayouts(layouts));
        VK_CHECK(setResult);
        frames.resize(frameCount);
        for (uint32_t i = 0; i < frameCount; ++i)
        {
            reflection_pass_util::createReflectionUniform(allocator, frames[i].uniform, frames[i].mapped,
                "ReflectionComposite.UBO[" + std::to_string(i) + "]");
            frames[i].sets = {sets[i * 2], sets[i * 2 + 1]};
        }
        const vk::PushConstantRange range(vk::ShaderStageFlagBits::eCompute, 0, sizeof(uint32_t));
        auto [pipelineLayoutResult, createdLayout] = device.createPipelineLayout(
            vk::PipelineLayoutCreateInfo().setSetLayouts(descriptorSetLayout).setPushConstantRanges(range));
        VK_CHECK(pipelineLayoutResult);
        pipelineLayout = createdLayout;
        pipeline = reflection_pass_util::createReflectionComputePipeline(device, pipelineLayout, "shaders/sssr/reflection_composite.comp");
    }

    void ReflectionCompositePass::writeFrameData(uint32_t frameIndex, const ReflectionFrameData &data)
    {
        std::memcpy(frames.at(frameIndex).mapped, &data, sizeof(data));
        VK_CHECK(vmaFlushAllocation(allocator, frames[frameIndex].uniform.allocation, 0, sizeof(data)));
    }

    void ReflectionCompositePass::recordPrepareOpaqueRadiance(const RecordInfo &info)
    {
        dispatch(info, true);
    }

    void ReflectionCompositePass::record(const RecordInfo &info)
    {
        dispatch(info, false);
    }

    void ReflectionCompositePass::dispatch(const RecordInfo &info, bool prepareSource)
    {
        FrameData &frame = frames.at(info.frameIndex);
        const vk::DescriptorSet set = frame.sets[prepareSource ? 0 : 1];
        const vk::DescriptorBufferInfo uniform(frame.uniform.buffer, 0, sizeof(ReflectionFrameData));
        const std::array inputs = {info.baseColor, info.depth, info.surface, info.specularResponse, info.reflection};
        std::array<vk::DescriptorImageInfo, 8> images{};
        std::array<vk::WriteDescriptorSet, 9> writes{};
        writes[0].setDstSet(set).setDstBinding(0).setDescriptorType(vk::DescriptorType::eUniformBuffer).setBufferInfo(uniform);
        for (uint32_t i = 0; i < inputs.size(); ++i)
        {
            images[i] = vk::DescriptorImageInfo(sampler, inputs[i].imageView, inputs[i].layout);
        }
        images[5] = vk::DescriptorImageInfo(ibl.cubeSampler, ibl.prefilteredMap.imageView,
            vk::ImageLayout::eShaderReadOnlyOptimal);
        images[6] = vk::DescriptorImageInfo(vk::Sampler{}, info.output.imageView, info.output.layout);
        images[7] = vk::DescriptorImageInfo(sampler, info.rayLength.imageView, info.rayLength.layout);
        for (uint32_t i = 0; i < images.size(); ++i)
        {
            writes[i + 1].setDstSet(set).setDstBinding(i + 1)
                .setDescriptorType(i == 6 ? vk::DescriptorType::eStorageImage : vk::DescriptorType::eCombinedImageSampler)
                .setImageInfo(images[i]);
        }
        device.updateDescriptorSets(writes, {});
        ScopedDebugLabel label(VulkanManager::getInstance().getDebugUtils(), info.commandBuffer,
            prepareSource ? "SSSR.PrepareOpaqueRadiance" : "SSSR.Composite", DebugLabelColor::Forward);
        info.commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, pipeline);
        info.commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, pipelineLayout, 0, set, {});
        const uint32_t phase = prepareSource ? 1u : 0u;
        info.commandBuffer.pushConstants(pipelineLayout, vk::ShaderStageFlagBits::eCompute, 0, sizeof(phase), &phase);
        info.commandBuffer.dispatch((info.output.extent.width + 7) / 8, (info.output.extent.height + 7) / 8, 1);
    }

    void ReflectionCompositePass::cleanup()
    {
        if (device)
        {
            device.destroyPipeline(pipeline);
            device.destroyPipelineLayout(pipelineLayout);
            device.destroyDescriptorPool(descriptorPool);
            device.destroyDescriptorSetLayout(descriptorSetLayout);
            device.destroySampler(sampler);
        }
        for (FrameData &frame : frames)
        {
            vmaUnmapMemory(allocator, frame.uniform.allocation);
            vmaDestroyBuffer(allocator, frame.uniform.buffer, frame.uniform.allocation);
        }
        frames.clear();
        pipeline = nullptr;
        pipelineLayout = nullptr;
        descriptorPool = nullptr;
        descriptorSetLayout = nullptr;
        sampler = nullptr;
        device = nullptr;
        allocator = nullptr;
    }
}
