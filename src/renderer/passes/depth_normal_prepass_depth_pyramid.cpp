#include "renderer/passes/depth_normal_prepass.hpp"

#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>

namespace rmRenderer
{
    void DepthNormalPrepass::createDepthPyramidResources()
    {
        const std::array bindings = {
            vk::DescriptorSetLayoutBinding(0, vk::DescriptorType::eCombinedImageSampler,
                1, vk::ShaderStageFlagBits::eCompute),
            vk::DescriptorSetLayoutBinding(1, vk::DescriptorType::eStorageImage,
                1, vk::ShaderStageFlagBits::eCompute),
        };
        auto [setResult, setLayout] = device.createDescriptorSetLayout(
            vk::DescriptorSetLayoutCreateInfo{}.setBindings(bindings));
        VK_CHECK(setResult);
        depthPyramidSetLayout = setLayout;
        const uint32_t setCount = frameCount * MaxDepthMipCount;
        const std::array sizes = {
            vk::DescriptorPoolSize(vk::DescriptorType::eCombinedImageSampler, setCount),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageImage, setCount),
        };
        auto [poolResult, pool] = device.createDescriptorPool(
            vk::DescriptorPoolCreateInfo{}.setMaxSets(setCount).setPoolSizes(sizes));
        VK_CHECK(poolResult);
        depthPyramidPool = pool;
        std::vector<vk::DescriptorSetLayout> layouts(setCount, depthPyramidSetLayout);
        auto [setsResult, sets] = device.allocateDescriptorSets(
            vk::DescriptorSetAllocateInfo{}.setDescriptorPool(pool).setSetLayouts(layouts));
        VK_CHECK(setsResult);
        depthPyramidSets.resize(frameCount);
        for (uint32_t frame = 0; frame < frameCount; ++frame)
        {
            for (uint32_t mip = 0; mip < MaxDepthMipCount; ++mip)
            {
                depthPyramidSets[frame][mip] = sets[frame * MaxDepthMipCount + mip];
            }
        }
        auto [samplerResult, sampler] = device.createSampler(vk::SamplerCreateInfo{}
            .setMagFilter(vk::Filter::eNearest).setMinFilter(vk::Filter::eNearest)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setMaxLod(static_cast<float>(MaxDepthMipCount)));
        VK_CHECK(samplerResult);
        depthSampler = sampler;
        const vk::PushConstantRange range(vk::ShaderStageFlagBits::eCompute, 0, 16);
        auto [layoutResult, pipelineLayout] = device.createPipelineLayout(
            vk::PipelineLayoutCreateInfo{}.setSetLayouts(depthPyramidSetLayout)
                .setPushConstantRanges(range));
        VK_CHECK(layoutResult);
        depthPyramidLayout = pipelineLayout;
        const vk::ShaderModule module = VulkanManager::getInstance().createShaderModule(
            "shaders/sssr/depth_pyramid.comp");
        auto [pipelineResult, pipeline] = device.createComputePipeline(nullptr,
            vk::ComputePipelineCreateInfo{}.setLayout(pipelineLayout).setStage(
                vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eCompute,
                    module, "main")));
        VK_CHECK(pipelineResult);
        depthPyramidPipeline = pipeline;
        device.destroyShaderModule(module);
    }

    void DepthNormalPrepass::recordDepthPyramid(const DepthPyramidRecordInfo &info)
    {
        RM_ASSERT(info.frameIndex < depthPyramidSets.size() && info.mipCount > 0 &&
            info.mipCount <= MaxDepthMipCount, "Invalid depth pyramid frame/mip count.");
        ScopedDebugLabel label(VulkanManager::getInstance().getDebugUtils(),
            info.commandBuffer, "Prepass.HiZ", DebugLabelColor::Forward);
        info.commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, depthPyramidPipeline);
        vk::Extent2D sourceExtent = info.sourceDepth.extent;
        for (uint32_t mip = 0; mip < info.mipCount; ++mip)
        {
            const vk::Extent2D extent{
                std::max(info.pyramid.extent.width >> mip, 1u),
                std::max(info.pyramid.extent.height >> mip, 1u)};
            const vk::DescriptorImageInfo source(depthSampler,
                mip == 0 ? info.sourceDepth.imageView : info.mipViews[mip - 1],
                mip == 0 ? info.sourceDepth.layout : vk::ImageLayout::eGeneral);
            const vk::DescriptorImageInfo target(vk::Sampler{}, info.mipViews[mip],
                vk::ImageLayout::eGeneral);
            std::array<vk::WriteDescriptorSet, 2> writes{};
            writes[0].setDstSet(depthPyramidSets[info.frameIndex][mip]).setDstBinding(0)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(source);
            writes[1].setDstSet(depthPyramidSets[info.frameIndex][mip]).setDstBinding(1)
                .setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(target);
            device.updateDescriptorSets(writes, {});
            info.commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                depthPyramidLayout, 0, depthPyramidSets[info.frameIndex][mip], {});
            const std::array<uint32_t, 4> dimensions{
                sourceExtent.width, sourceExtent.height, extent.width, extent.height};
            info.commandBuffer.pushConstants(depthPyramidLayout,
                vk::ShaderStageFlagBits::eCompute, 0, sizeof(dimensions), dimensions.data());
            info.commandBuffer.dispatch((extent.width + 7) / 8, (extent.height + 7) / 8, 1);
            // Each mip becomes the next dispatch's sampled source; no descriptor is rewritten in flight.
            const auto barrier = vk::ImageMemoryBarrier2{}
                .setSrcStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                .setSrcAccessMask(vk::AccessFlagBits2::eShaderStorageWrite)
                .setDstStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                .setDstAccessMask(vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(vk::ImageLayout::eGeneral).setNewLayout(vk::ImageLayout::eGeneral)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED).setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setImage(info.pyramid.image).setSubresourceRange(
                    vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, mip, 1, 0, 1));
            info.commandBuffer.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
            sourceExtent = extent;
        }
    }
}
