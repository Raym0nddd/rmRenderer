#include "renderer/passes/ambient_occlusion_pass.hpp"

#include "macro.hpp"
#include "upload_manager.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>

namespace rmRenderer
{
    namespace
    {
        uint32_t divideRoundUp(uint32_t value, uint32_t divisor)
        {
            return (value + divisor - 1) / divisor;
        }

        vk::ImageMemoryBarrier2 computeBarrier(
            vk::Image image,
            const vk::ImageSubresourceRange &subresource,
            vk::AccessFlags2 sourceAccess,
            vk::AccessFlags2 destinationAccess)
        {
            return vk::ImageMemoryBarrier2()
                .setSrcStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                .setSrcAccessMask(sourceAccess)
                .setDstStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                .setDstAccessMask(destinationAccess)
                .setOldLayout(vk::ImageLayout::eGeneral)
                .setNewLayout(vk::ImageLayout::eGeneral)
                .setImage(image)
                .setSubresourceRange(subresource);
        }
    } // namespace

    void AmbientOcclusionPass::setup(const SetupInfo &setupInfo)
    {
        device = setupInfo.device;
        allocator = setupInfo.allocator;
        frameCount = setupInfo.frameCount;
        RM_ASSERT(device && allocator, "AmbientOcclusionPass requires a device and allocator.");
        RM_ASSERT(frameCount > 0, "AmbientOcclusionPass requires frame resources.");

        vk::SamplerCreateInfo samplerInfo{};
        samplerInfo.setMagFilter(vk::Filter::eNearest)
            .setMinFilter(vk::Filter::eNearest)
            .setMipmapMode(vk::SamplerMipmapMode::eNearest)
            .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
            .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
            .setMinLod(0.0f)
            .setMaxLod(static_cast<float>(MaxDepthMipCount - 1));
        auto [samplerResult, sampler] = device.createSampler(samplerInfo);
        VK_CHECK(samplerResult);
        nearestSampler = sampler;

        createFrameData();
        createDescriptors();
        createPipelines();
    }

    void AmbientOcclusionPass::record(const RecordInfo &recordInfo)
    {
        const bool usesSsao = recordInfo.settings.mode == AmbientOcclusionMode::Ssao;
        const bool usesGtao = recordInfo.settings.mode == AmbientOcclusionMode::Gtao;
        if (!recordInfo.commandBuffer ||
            recordInfo.frameIndex >= frames.size() ||
            !recordInfo.depth || !recordInfo.normal ||
            !recordInfo.linearDepth || !recordInfo.rawAo ||
            !recordInfo.filteredAo ||
            recordInfo.linearDepthMipCount == 0 ||
            !pipelineLayout || !preparePipeline ||
            !filterPipeline ||
            (usesSsao && !ssaoPipeline) ||
            (usesGtao && (!downsamplePipeline || !gtaoPipeline)) ||
            (!usesSsao && !usesGtao))
        {
            RM_ASSERT(false, "AmbientOcclusionPass received invalid record state.");
            return;
        }

        const uint32_t mipCount = std::min(recordInfo.linearDepthMipCount, MaxDepthMipCount);
        const vk::Extent2D extent = recordInfo.linearDepth.extent;
        UBOData data{
            .projection = recordInfo.projection,
            .inverseProjection = recordInfo.inverseProjection,
            .view = recordInfo.view,
            .viewport = glm::vec4(
                static_cast<float>(extent.width),
                static_cast<float>(extent.height),
                1.0f / static_cast<float>(extent.width),
                1.0f / static_cast<float>(extent.height)),
        };
        if (usesSsao)
        {
            const SsaoSettings settings = sanitizeSsaoSettings(recordInfo.settings.ssao);
            data.params = glm::vec4(
                settings.radius,
                settings.falloffStart,
                settings.bias,
                settings.intensity);
            data.sampleParams = glm::uvec4(
                settings.sampleCount,
                0u,
                recordInfo.noiseIndex,
                mipCount);
        }
        else
        {
            const GtaoSettings settings = sanitizeGtaoSettings(recordInfo.settings.gtao);
            data.params = glm::vec4(
                settings.radius,
                settings.falloffStart,
                settings.thickness,
                settings.intensity);
            data.sampleParams = glm::uvec4(
                settings.sliceCount,
                settings.stepsPerSlice,
                recordInfo.noiseIndex,
                mipCount);
        }
        FrameData &frame = frames[recordInfo.frameIndex];
        std::memcpy(frame.mappedPtr, &data, sizeof(data));
        VK_CHECK(vmaFlushAllocation(allocator, frame.allocation, 0, sizeof(data)));
        updateDescriptors(recordInfo);

        ScopedDebugLabel label(
            VulkanManager::getInstance().getDebugUtils(),
            recordInfo.commandBuffer,
            usesSsao ? "AO.SSAO" : "AO.GTAO",
            DebugLabelColor::Forward);

        recordInfo.commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eCompute,
            pipelineLayout,
            0,
            frame.descriptorSet,
            {});

        PushConstants push{
            .width = extent.width,
            .height = extent.height,
        };
        recordInfo.commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, preparePipeline);
        recordInfo.commandBuffer.pushConstants(
            pipelineLayout,
            vk::ShaderStageFlagBits::eCompute,
            0,
            sizeof(push),
            &push);
        recordInfo.commandBuffer.dispatch(divideRoundUp(extent.width, 8), divideRoundUp(extent.height, 8), 1);

        vk::ImageSubresourceRange mipSubresource{
            vk::ImageAspectFlagBits::eColor,
            0,
            1,
            0,
            1,
        };
        vk::ImageMemoryBarrier2 barrier = computeBarrier(
            recordInfo.linearDepth.image,
            mipSubresource,
            vk::AccessFlagBits2::eShaderStorageWrite,
            vk::AccessFlagBits2::eShaderSampledRead);
        recordInfo.commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(barrier));

        if (usesGtao)
        {
            recordInfo.commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, downsamplePipeline);
            uint32_t mipWidth = extent.width;
            uint32_t mipHeight = extent.height;
            for (uint32_t destinationMip = 1; destinationMip < mipCount; ++destinationMip)
            {
                mipWidth = std::max(1u, mipWidth / 2);
                mipHeight = std::max(1u, mipHeight / 2);
                push = {
                    .sourceMip = destinationMip - 1,
                    .destinationMip = destinationMip,
                    .width = mipWidth,
                    .height = mipHeight,
                };
                recordInfo.commandBuffer.pushConstants(
                    pipelineLayout,
                    vk::ShaderStageFlagBits::eCompute,
                    0,
                    sizeof(push),
                    &push);
                recordInfo.commandBuffer.dispatch(divideRoundUp(mipWidth, 8), divideRoundUp(mipHeight, 8), 1);
                mipSubresource.baseMipLevel = destinationMip;
                barrier = computeBarrier(
                    recordInfo.linearDepth.image,
                    mipSubresource,
                    vk::AccessFlagBits2::eShaderStorageWrite,
                    vk::AccessFlagBits2::eShaderSampledRead);
                recordInfo.commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(barrier));
            }
        }

        push = {.width = extent.width, .height = extent.height};
        recordInfo.commandBuffer.bindPipeline(
            vk::PipelineBindPoint::eCompute,
            usesSsao ? ssaoPipeline : gtaoPipeline);
        recordInfo.commandBuffer.pushConstants(
            pipelineLayout,
            vk::ShaderStageFlagBits::eCompute,
            0,
            sizeof(push),
            &push);
        recordInfo.commandBuffer.dispatch(divideRoundUp(extent.width, 8), divideRoundUp(extent.height, 8), 1);

        const vk::ImageMemoryBarrier2 rawAoBarrier = computeBarrier(
            recordInfo.rawAo.image,
            recordInfo.rawAo.subresource,
            vk::AccessFlagBits2::eShaderStorageWrite,
            vk::AccessFlagBits2::eShaderSampledRead);
        recordInfo.commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(rawAoBarrier));

        recordInfo.commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, filterPipeline);
        recordInfo.commandBuffer.dispatch(divideRoundUp(extent.width, 8), divideRoundUp(extent.height, 8), 1);
    }

    void AmbientOcclusionPass::cleanup()
    {
        if (device)
        {
            device.destroyPipeline(filterPipeline);
            device.destroyPipeline(gtaoPipeline);
            device.destroyPipeline(ssaoPipeline);
            device.destroyPipeline(downsamplePipeline);
            device.destroyPipeline(preparePipeline);
            device.destroyPipelineLayout(pipelineLayout);
            device.destroyDescriptorPool(descriptorPool);
            device.destroyDescriptorSetLayout(descriptorSetLayout);
            device.destroySampler(nearestSampler);
        }
        filterPipeline = nullptr;
        gtaoPipeline = nullptr;
        ssaoPipeline = nullptr;
        downsamplePipeline = nullptr;
        preparePipeline = nullptr;
        pipelineLayout = nullptr;
        descriptorPool = nullptr;
        descriptorSetLayout = nullptr;
        nearestSampler = nullptr;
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
        }
        frames.clear();
        device = nullptr;
        allocator = nullptr;
        frameCount = 0;
    }

    void AmbientOcclusionPass::createFrameData()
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
                "AO.UBO[" + std::to_string(frameIndex) + "]");
            VK_CHECK(vmaMapMemory(allocator, frame.allocation, &frame.mappedPtr));
        }
    }

    void AmbientOcclusionPass::createDescriptors()
    {
        std::array<vk::DescriptorSetLayoutBinding, 8> bindings{};
        bindings[0] = {0, vk::DescriptorType::eUniformBuffer, 1, vk::ShaderStageFlagBits::eCompute};
        bindings[1] = {1, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eCompute};
        bindings[2] = {2, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eCompute};
        bindings[3] = {3, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eCompute};
        bindings[4] = {4, vk::DescriptorType::eStorageImage, MaxDepthMipCount, vk::ShaderStageFlagBits::eCompute};
        bindings[5] = {5, vk::DescriptorType::eStorageImage, 1, vk::ShaderStageFlagBits::eCompute};
        bindings[6] = {6, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eCompute};
        bindings[7] = {7, vk::DescriptorType::eStorageImage, 1, vk::ShaderStageFlagBits::eCompute};
        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(bindings);
        auto [layoutResult, layout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(layoutResult);
        descriptorSetLayout = layout;

        const std::array poolSizes = {
            vk::DescriptorPoolSize(vk::DescriptorType::eUniformBuffer, frameCount),
            vk::DescriptorPoolSize(vk::DescriptorType::eCombinedImageSampler, frameCount * 4),
            vk::DescriptorPoolSize(vk::DescriptorType::eStorageImage, frameCount * (MaxDepthMipCount + 2)),
        };
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSizes).setMaxSets(frameCount);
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
            const vk::DescriptorBufferInfo bufferInfo(frames[frameIndex].buffer, 0, sizeof(UBOData));
            vk::WriteDescriptorSet write{};
            write.setDstSet(sets[frameIndex])
                .setDstBinding(0)
                .setDescriptorType(vk::DescriptorType::eUniformBuffer)
                .setBufferInfo(bufferInfo);
            device.updateDescriptorSets(write, {});
        }
    }

    vk::Pipeline AmbientOcclusionPass::createComputePipeline(const char *shaderPath)
    {
        const vk::ShaderModule module = VulkanManager::getInstance().createShaderModule(shaderPath);
        vk::PipelineShaderStageCreateInfo stage{};
        stage.setStage(vk::ShaderStageFlagBits::eCompute).setModule(module).setPName("main");
        vk::ComputePipelineCreateInfo pipelineInfo{};
        pipelineInfo.setStage(stage).setLayout(pipelineLayout);
        auto [result, pipeline] = device.createComputePipeline(nullptr, pipelineInfo);
        VK_CHECK(result);
        device.destroyShaderModule(module);
        return pipeline;
    }

    void AmbientOcclusionPass::createPipelines()
    {
        vk::PushConstantRange pushRange{};
        pushRange.setStageFlags(vk::ShaderStageFlagBits::eCompute)
            .setOffset(0)
            .setSize(sizeof(PushConstants));
        vk::PipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.setSetLayouts(descriptorSetLayout).setPushConstantRanges(pushRange);
        auto [layoutResult, layout] = device.createPipelineLayout(layoutInfo);
        VK_CHECK(layoutResult);
        pipelineLayout = layout;
        preparePipeline = createComputePipeline("shaders/ao/ao_linearize_depth.comp");
        downsamplePipeline = createComputePipeline("shaders/ao/gtao_downsample.comp");
        ssaoPipeline = createComputePipeline("shaders/ao/ssao.comp");
        gtaoPipeline = createComputePipeline("shaders/ao/gtao.comp");
        filterPipeline = createComputePipeline("shaders/ao/ao_bilateral.comp");
    }

    void AmbientOcclusionPass::updateDescriptors(const RecordInfo &recordInfo)
    {
        FrameData &frame = frames[recordInfo.frameIndex];
        std::array<vk::DescriptorImageInfo, MaxDepthMipCount> mipInfos{};
        const uint32_t lastMip = std::max(1u, recordInfo.linearDepthMipCount) - 1;
        for (uint32_t mip = 0; mip < MaxDepthMipCount; ++mip)
        {
            mipInfos[mip].setImageView(recordInfo.linearDepthMipViews[std::min(mip, lastMip)])
                .setImageLayout(vk::ImageLayout::eGeneral);
        }
        const std::array imageInfos = {
            vk::DescriptorImageInfo(nearestSampler, recordInfo.depth.imageView, recordInfo.depth.layout),
            vk::DescriptorImageInfo(nearestSampler, recordInfo.normal.imageView, recordInfo.normal.layout),
            vk::DescriptorImageInfo(nearestSampler, recordInfo.linearDepth.imageView, vk::ImageLayout::eGeneral),
            vk::DescriptorImageInfo(vk::Sampler{}, recordInfo.rawAo.imageView, vk::ImageLayout::eGeneral),
            vk::DescriptorImageInfo(nearestSampler, recordInfo.rawAo.imageView, vk::ImageLayout::eGeneral),
            vk::DescriptorImageInfo(vk::Sampler{}, recordInfo.filteredAo.imageView, vk::ImageLayout::eGeneral),
        };
        std::array<vk::WriteDescriptorSet, 7> writes{};
        writes[0].setDstSet(frame.descriptorSet).setDstBinding(1).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(imageInfos[0]);
        writes[1].setDstSet(frame.descriptorSet).setDstBinding(2).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(imageInfos[1]);
        writes[2].setDstSet(frame.descriptorSet).setDstBinding(3).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(imageInfos[2]);
        writes[3].setDstSet(frame.descriptorSet).setDstBinding(4).setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(mipInfos);
        writes[4].setDstSet(frame.descriptorSet).setDstBinding(5).setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(imageInfos[3]);
        writes[5].setDstSet(frame.descriptorSet).setDstBinding(6).setDescriptorType(vk::DescriptorType::eCombinedImageSampler).setImageInfo(imageInfos[4]);
        writes[6].setDstSet(frame.descriptorSet).setDstBinding(7).setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(imageInfos[5]);
        device.updateDescriptorSets(writes, {});
    }
} // namespace rmRenderer
