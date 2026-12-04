#include "renderer/forward_renderer.hpp"

#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"
#include "renderer/passes/dynamic_rendering_scope.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

#include <array>
#include <vector>

namespace rmRenderer
{
    void ForwardRenderer::recordWboit(
        vk::CommandBuffer commandBuffer,
        uint32_t frameIndex,
        const PassImageBinding &ambientOcclusion)
    {
        SceneFrameTargets &targets = sceneFrameTargets[frameIndex];
        const vk::Extent2D extent = VulkanManager::getInstance().getSwapchainExtent();
        const vk::ImageSubresourceRange colorRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1);
        const vk::ImageSubresourceRange depthRange(vk::ImageAspectFlagBits::eDepth, 0, 1, 0, 1);
        const auto colorStage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
        const auto fragmentStage = vk::PipelineStageFlagBits2::eFragmentShader;
        const vk::PipelineStageFlags2 depthStages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
            vk::PipelineStageFlagBits2::eLateFragmentTests;
        const vk::AccessFlags2 colorReadWrite = vk::AccessFlagBits2::eColorAttachmentRead |
            vk::AccessFlagBits2::eColorAttachmentWrite;

        // Transition reused accumulation/revealage and opaque depth for the Gather scope.
        std::vector<vk::ImageMemoryBarrier2> barriers;
        const auto appendBarrier = [&barriers](vk::Image image,
            vk::ImageSubresourceRange range, vk::ImageLayout oldLayout, vk::ImageLayout newLayout,
            vk::PipelineStageFlags2 srcStages, vk::AccessFlags2 srcAccess,
            vk::PipelineStageFlags2 dstStages, vk::AccessFlags2 dstAccess)
        {
            vk::ImageMemoryBarrier2 barrier{};
            barrier.setImage(image).setSubresourceRange(range)
                .setOldLayout(oldLayout).setNewLayout(newLayout)
                .setSrcStageMask(srcStages).setSrcAccessMask(srcAccess)
                .setDstStageMask(dstStages).setDstAccessMask(dstAccess)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED);
            barriers.push_back(barrier);
        };
        const auto prepareGatherImage = [&](const GPUImage &image, vk::ImageLayout oldLayout)
        {
            const bool previouslyRead = oldLayout == vk::ImageLayout::eShaderReadOnlyOptimal;
            appendBarrier(image.image, colorRange, oldLayout, vk::ImageLayout::eColorAttachmentOptimal,
                previouslyRead ? vk::PipelineStageFlags2(fragmentStage) : vk::PipelineStageFlags2{},
                previouslyRead ? vk::AccessFlags2(vk::AccessFlagBits2::eShaderSampledRead) : vk::AccessFlags2{},
                colorStage, colorReadWrite);
        };
        prepareGatherImage(targets.oitAccumulation, targets.oitAccumulationLayout);
        prepareGatherImage(targets.oitRevealage, targets.oitRevealageLayout);
        appendBarrier(targets.depth.image, depthRange, targets.depthLayout,
            vk::ImageLayout::eDepthStencilReadOnlyOptimal, depthStages,
            vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
            depthStages, vk::AccessFlagBits2::eDepthStencilAttachmentRead);
        commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(barriers));
        targets.depthLayout = vk::ImageLayout::eDepthStencilReadOnlyOptimal;
        targets.oitAccumulationLayout = vk::ImageLayout::eColorAttachmentOptimal;
        targets.oitRevealageLayout = vk::ImageLayout::eColorAttachmentOptimal;

        const auto imageBinding = [&](const GPUImage &image, vk::ImageSubresourceRange range,
            vk::ImageLayout layout, vk::PipelineStageFlags2 stages, vk::AccessFlags2 access)
        {
            return PassImageBinding{
                .image = image.image,
                .imageView = image.imageView,
                .subresource = range,
                .format = image.desc.format,
                .extent = extent,
                .samples = image.desc.samples,
                .layout = layout,
                .stages = stages,
                .access = access,
            };
        };
        // Clear accumulation to zero and revealage to one before shading transparent geometry.
        const std::array gatherColors = {
            PassColorAttachmentBinding{
                .image = imageBinding(targets.oitAccumulation, colorRange,
                    targets.oitAccumulationLayout, colorStage, colorReadWrite),
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{0, 0, 0, 0}),
            },
            PassColorAttachmentBinding{
                .image = imageBinding(targets.oitRevealage, colorRange,
                    targets.oitRevealageLayout, colorStage, colorReadWrite),
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{1, 1, 1, 1}),
            },
        };
        const PassDepthAttachmentBinding gatherDepth{
            .image = imageBinding(targets.depth, depthRange, targets.depthLayout,
                depthStages, vk::AccessFlagBits2::eDepthStencilAttachmentRead),
            .loadOp = vk::AttachmentLoadOp::eLoad,
            .storeOp = vk::AttachmentStoreOp::eStore,
        };
        {
            ScopedDebugLabel gatherLabel(VulkanManager::getInstance().getDebugUtils(),
                commandBuffer, "Transparency.WboitGather", DebugLabelColor::Forward);
            DynamicRenderingScope gatherScope(commandBuffer, {
                .renderArea = vk::Rect2D{{0, 0}, extent},
                .colorAttachments = gatherColors,
                .depthAttachment = &gatherDepth,
            });
            commandBuffer.setViewport(0, vk::Viewport(0, 0,
                static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1));
            commandBuffer.setScissor(0, vk::Rect2D{{0, 0}, extent});
            if (activeTransparencySettings.enabled)
            {
                lightingPass.recordWeightedBlend({
                    .commandBuffer = commandBuffer,
                    .frameIndex = frameIndex,
                    .materialDescriptorSet = materialDescriptorSet,
                    .lightDescriptorSet = lightResources.getDescriptorSet(),
                    .shadowDescriptorSet = shadowResources.getDescriptorSet(frameIndex),
                    .ambientOcclusion = ambientOcclusion,
                    .scene = &renderSceneInput,
                    .draws = sceneDrawLists.transparent,
                }, activeTransparencySettings.wboit,
                    activeTransparencySettings.debugView == WboitDebugView::Weight,
                    activeTransparencySettings.useBaseColorForValidation);
            }
        }

        // Publish Gather attachments for sampled reads, preserving opaque HDR for composite Blend.
        barriers.clear();
        for (const GPUImage *image : {&targets.oitAccumulation, &targets.oitRevealage})
        {
            appendBarrier(image->image, colorRange, vk::ImageLayout::eColorAttachmentOptimal,
                vk::ImageLayout::eShaderReadOnlyOptimal, colorStage,
                vk::AccessFlagBits2::eColorAttachmentWrite,
                fragmentStage, vk::AccessFlagBits2::eShaderSampledRead);
        }
        GPUImage &hdr = usesMultisampleResolve() ? targets.multisampleHdr : targets.nativeHdr;
        const vk::ImageLayout hdrLayout = usesMultisampleResolve()
            ? targets.multisampleHdrLayout : targets.nativeHdrLayout;
        appendBarrier(hdr.image, colorRange, hdrLayout, vk::ImageLayout::eColorAttachmentOptimal,
            colorStage, vk::AccessFlagBits2::eColorAttachmentWrite, colorStage, colorReadWrite);
        if (usesTaa())
        {
            const bool previouslyRead = targets.reactiveMaskLayout == vk::ImageLayout::eShaderReadOnlyOptimal;
            appendBarrier(targets.reactiveMask.image, colorRange, targets.reactiveMaskLayout,
                vk::ImageLayout::eColorAttachmentOptimal,
                previouslyRead ? vk::PipelineStageFlags2(fragmentStage) : vk::PipelineStageFlags2{},
                previouslyRead ? vk::AccessFlags2(vk::AccessFlagBits2::eShaderSampledRead) : vk::AccessFlags2{},
                colorStage, vk::AccessFlagBits2::eColorAttachmentWrite);
            targets.reactiveMaskLayout = vk::ImageLayout::eColorAttachmentOptimal;
        }
        commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(barriers));
        targets.oitAccumulationLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
        targets.oitRevealageLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

        PassColorAttachmentBinding hdrOutput{
            .image = imageBinding(hdr, colorRange, vk::ImageLayout::eColorAttachmentOptimal,
                colorStage, colorReadWrite),
            .loadOp = vk::AttachmentLoadOp::eLoad,
            .storeOp = usesMultisampleResolve() ? vk::AttachmentStoreOp::eDontCare : vk::AttachmentStoreOp::eStore,
        };
        if (usesMultisampleResolve())
        {
            // Resolve only after normalization and blending have completed for each sample.
            hdrOutput.resolveImage = imageBinding(targets.nativeHdr, colorRange,
                targets.nativeHdrLayout, colorStage, vk::AccessFlagBits2::eColorAttachmentWrite);
            hdrOutput.resolveMode = vk::ResolveModeFlagBits::eAverage;
        }
        PassColorAttachmentBinding reactiveOutput{};
        if (usesTaa())
        {
            reactiveOutput = {
                .image = imageBinding(targets.reactiveMask, colorRange, targets.reactiveMaskLayout,
                    colorStage, vk::AccessFlagBits2::eColorAttachmentWrite),
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{0, 0, 0, 0}),
            };
        }
        // Composite normalizes per sample, blends HDR/reactive, and ends with the final MSAA resolve.
        oitCompositePass.record({
            .commandBuffer = commandBuffer,
            .frameIndex = frameIndex,
            .accumulation = imageBinding(targets.oitAccumulation, colorRange,
                targets.oitAccumulationLayout, fragmentStage, vk::AccessFlagBits2::eShaderSampledRead),
            .revealage = imageBinding(targets.oitRevealage, colorRange,
                targets.oitRevealageLayout, fragmentStage, vk::AccessFlagBits2::eShaderSampledRead),
            .hdrOutput = hdrOutput,
            .reactiveOutput = reactiveOutput,
            .debugView = activeTransparencySettings.debugView,
        });
    }
}
