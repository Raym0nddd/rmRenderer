#pragma once

#include "renderer/passes/sssr_pass.hpp"

#include "macro.hpp"
#include "upload_manager.hpp"
#include "vulkan_manager.hpp"

#include <string>

namespace rmRenderer::reflection_pass_util
{
    inline vk::Pipeline createReflectionComputePipeline(vk::Device device,
        vk::PipelineLayout layout, const char *path)
    {
        const vk::ShaderModule module = VulkanManager::getInstance().createShaderModule(path);
        vk::PipelineShaderStageCreateInfo stage({}, vk::ShaderStageFlagBits::eCompute, module, "main");
        auto [result, pipeline] = device.createComputePipeline(nullptr,
            vk::ComputePipelineCreateInfo().setStage(stage).setLayout(layout));
        VK_CHECK(result);
        device.destroyShaderModule(module);
        VulkanManager::getInstance().getDebugUtils().setObjectName(pipeline, path);
        return pipeline;
    }

    inline vk::Sampler createReflectionSampler(vk::Device device, vk::Filter filter)
    {
        vk::SamplerCreateInfo info{};
        info.setMagFilter(filter).setMinFilter(filter)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
            .setMaxLod(VK_LOD_CLAMP_NONE);
        auto [result, sampler] = device.createSampler(info);
        VK_CHECK(result);
        return sampler;
    }

    inline void createReflectionUniform(VmaAllocator allocator, GPUBuffer &buffer,
        void *&mapped, const std::string &name)
    {
        UploadManager::createBuffer(allocator, sizeof(ReflectionFrameData),
            vk::BufferUsageFlagBits::eUniformBuffer,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_HOST, buffer.buffer, buffer.allocation, name);
        VK_CHECK(vmaMapMemory(allocator, buffer.allocation, &mapped));
    }
}
