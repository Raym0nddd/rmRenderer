#include "renderer/forward_renderer.hpp"

#include "renderer/passes/dynamic_rendering_scope.hpp"
#include "util/debug_utils.hpp"
#include "vulkan_manager.hpp"

namespace rmRenderer
{
    PassImageBinding ForwardRenderer::recordPrepassAndAmbientOcclusion(
        vk::CommandBuffer commandBuffer, uint32_t frameIndex, const glm::mat4 &jitteredProjection)
    {
        SceneFrameTargets &frameTargets = sceneFrameTargets[frameIndex];
        const vk::Extent2D extent = VulkanManager::getInstance().getSwapchainExtent();
        const vk::ImageSubresourceRange colorSubresource{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
        const vk::ImageSubresourceRange depthSubresource{vk::ImageAspectFlagBits::eDepth, 0, 1, 0, 1};
        const auto colorBinding = [&](GPUImage &image, vk::ImageLayout layout)
        {
            return PassImageBinding{.image = image.image, .imageView = image.imageView,
                .subresource = {vk::ImageAspectFlagBits::eColor, 0, image.desc.mipLevels, 0, 1},
                .format = image.desc.format, .extent = extent, .layout = layout,
                .stages = vk::PipelineStageFlagBits2::eComputeShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead};
        };
        // Include prior submissions: the previous frame can still sample this slot's depth/normal history.
        const auto transition = [&](GPUImage &image, vk::ImageLayout &layout,
            vk::ImageLayout next, vk::PipelineStageFlags2 stages, vk::AccessFlags2 access, bool depth = false)
        {
            const auto barrier = vk::ImageMemoryBarrier2{}
                .setSrcStageMask(layout == vk::ImageLayout::eUndefined
                    ? vk::PipelineStageFlagBits2::eNone : vk::PipelineStageFlagBits2::eAllCommands)
                .setSrcAccessMask(layout == vk::ImageLayout::eUndefined ? vk::AccessFlags2{}
                    : vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite)
                .setDstStageMask(stages).setDstAccessMask(access).setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED).setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setOldLayout(layout).setNewLayout(next)
                .setImage(image.image).setSubresourceRange(depth ? depthSubresource
                    : vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, image.desc.mipLevels, 0, 1));
            commandBuffer.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
            layout = next;
        };
        if (usesPrepass())
        {
            GPUImage &aoDepth = usesMultisampleResolve() ? frameTargets.aoDepth : frameTargets.depth;
            vk::ImageLayout &aoDepthLayout = usesMultisampleResolve()
                ? frameTargets.aoDepthLayout : frameTargets.depthLayout;
            transition(aoDepth, aoDepthLayout, vk::ImageLayout::eDepthStencilAttachmentOptimal,
                vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
                vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite, true);
            transition(frameTargets.normalRoughness, frameTargets.normalRoughnessLayout,
                vk::ImageLayout::eColorAttachmentOptimal, vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                vk::AccessFlagBits2::eColorAttachmentWrite);
            const PassColorAttachmentBinding normalAttachment{
                .image = {
                    .image = frameTargets.normalRoughness.image,
                    .imageView = frameTargets.normalRoughness.imageView,
                    .subresource = colorSubresource,
                    .format = frameTargets.normalRoughness.desc.format,
                    .extent = extent,
                    .samples = vk::SampleCountFlagBits::e1,
                    .layout = vk::ImageLayout::eColorAttachmentOptimal,
                    .stages = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    .access = vk::AccessFlagBits2::eColorAttachmentWrite,
                },
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f}),
            };
            const PassDepthAttachmentBinding aoDepthAttachment{
                .image = {
                    .image = aoDepth.image,
                    .imageView = aoDepth.imageView,
                    .subresource = depthSubresource,
                    .format = aoDepth.desc.format,
                    .extent = extent,
                    .samples = vk::SampleCountFlagBits::e1,
                    .layout = vk::ImageLayout::eDepthStencilAttachmentOptimal,
                    .stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                        vk::PipelineStageFlagBits2::eLateFragmentTests,
                    .access = vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                        vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                },
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setDepthStencil({1.0f, 0}),
            };
            {
                const std::array normalAttachments = {normalAttachment};
                DynamicRenderingScope prepassScope(
                    commandBuffer,
                    {
                        .renderArea = vk::Rect2D{{0, 0}, extent},
                        .colorAttachments = normalAttachments,
                        .depthAttachment = &aoDepthAttachment,
                    });
                commandBuffer.setViewport(
                    0,
                    vk::Viewport(0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.0f, 1.0f));
                commandBuffer.setScissor(
                    0,
                    vk::Rect2D(vk::Offset2D{0, 0}, extent));
                depthNormalPrepass.record({
                    .commandBuffer = commandBuffer,
                    .frameIndex = frameIndex,
                    .scene = &renderSceneInput,
                    .opaqueDraws = &sceneDrawLists.opaque,
                    .maskedDraws = &sceneDrawLists.masked,
                    .materialDescriptorSet = materialDescriptorSet,
                });
            }

            transition(aoDepth, aoDepthLayout, vk::ImageLayout::eDepthStencilReadOnlyOptimal,
                vk::PipelineStageFlagBits2::eComputeShader | vk::PipelineStageFlagBits2::eFragmentShader |
                    vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
                vk::AccessFlagBits2::eShaderSampledRead | vk::AccessFlagBits2::eDepthStencilAttachmentRead, true);
            transition(frameTargets.normalRoughness, frameTargets.normalRoughnessLayout,
                vk::ImageLayout::eShaderReadOnlyOptimal,
                vk::PipelineStageFlagBits2::eComputeShader | vk::PipelineStageFlagBits2::eFragmentShader,
                vk::AccessFlagBits2::eShaderSampledRead);
            if (usesReflections())
            {
                transition(frameTargets.depthPyramid, frameTargets.depthPyramidLayout, vk::ImageLayout::eGeneral,
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite | vk::AccessFlagBits2::eShaderSampledRead);
                depthNormalPrepass.recordDepthPyramid({.commandBuffer = commandBuffer, .frameIndex = frameIndex,
                    .sourceDepth = {.image = aoDepth.image, .imageView = aoDepth.imageView,
                        .subresource = depthSubresource, .format = ForwardDepthFormat, .extent = extent,
                        .layout = aoDepthLayout},
                    .pyramid = colorBinding(frameTargets.depthPyramid, vk::ImageLayout::eGeneral),
                    .mipViews = frameTargets.depthPyramidMipViews, .mipCount = frameTargets.depthPyramidMipCount});
            }
        }
        PassImageBinding ambientOcclusionBinding{};
        if (usesAmbientOcclusion())
        {
            GPUImage &aoDepth = usesMultisampleResolve() ? frameTargets.aoDepth : frameTargets.depth;
            transition(frameTargets.linearDepth, frameTargets.linearDepthLayout, vk::ImageLayout::eGeneral,
                vk::PipelineStageFlagBits2::eComputeShader,
                vk::AccessFlagBits2::eShaderSampledRead | vk::AccessFlagBits2::eShaderStorageWrite);
            transition(frameTargets.rawAo, frameTargets.rawAoLayout, vk::ImageLayout::eGeneral,
                vk::PipelineStageFlagBits2::eComputeShader,
                vk::AccessFlagBits2::eShaderSampledRead | vk::AccessFlagBits2::eShaderStorageWrite);
            transition(frameTargets.filteredAo, frameTargets.filteredAoLayout, vk::ImageLayout::eGeneral,
                vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageWrite);
            const PassImageBinding aoDepthBinding{.image = aoDepth.image, .imageView = aoDepth.imageView,
                .subresource = depthSubresource, .format = ForwardDepthFormat, .extent = extent,
                .layout = vk::ImageLayout::eDepthStencilReadOnlyOptimal};
            ambientOcclusionPass.record({
                .commandBuffer = commandBuffer,
                .frameIndex = frameIndex,
                .noiseIndex = usesTaa()
                    ? static_cast<uint32_t>(temporalFrameIndex % 64u)
                    : 0u,
                .depth = aoDepthBinding,
                .normal = colorBinding(frameTargets.normalRoughness, vk::ImageLayout::eShaderReadOnlyOptimal),
                .linearDepth = colorBinding(frameTargets.linearDepth, vk::ImageLayout::eGeneral),
                .linearDepthMipViews = frameTargets.linearDepthMipViews,
                .linearDepthMipCount = frameTargets.linearDepthMipCount,
                .rawAo = colorBinding(frameTargets.rawAo, vk::ImageLayout::eGeneral),
                .filteredAo = colorBinding(frameTargets.filteredAo, vk::ImageLayout::eGeneral),
                .projection = jitteredProjection,
                .inverseProjection = glm::inverse(jitteredProjection),
                .view = camera.getViewMatrix(),
                .settings = activeAmbientOcclusionSettings,
            });
            const vk::ImageMemoryBarrier2 filteredAoBarrier = vk::ImageMemoryBarrier2()
                .setSrcStageMask(vk::PipelineStageFlagBits2::eComputeShader)
                .setSrcAccessMask(vk::AccessFlagBits2::eShaderStorageWrite)
                .setDstStageMask(vk::PipelineStageFlagBits2::eFragmentShader)
                .setDstAccessMask(vk::AccessFlagBits2::eShaderSampledRead)
                .setOldLayout(vk::ImageLayout::eGeneral)
                .setNewLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                .setImage(frameTargets.filteredAo.image)
                .setSubresourceRange(colorSubresource);
            commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(filteredAoBarrier));
            frameTargets.filteredAoLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
            ambientOcclusionBinding = colorBinding(
                frameTargets.filteredAo,
                vk::ImageLayout::eShaderReadOnlyOptimal);
            ambientOcclusionBinding.stages = vk::PipelineStageFlagBits2::eFragmentShader;
            ambientOcclusionBinding.access = vk::AccessFlagBits2::eShaderSampledRead;
        }
        else
        {
            if (whiteAmbientOcclusionLayout == vk::ImageLayout::eUndefined)
            {
                vk::ImageMemoryBarrier2 toClear{};
                toClear.setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
                    .setDstStageMask(vk::PipelineStageFlagBits2::eTransfer)
                    .setDstAccessMask(vk::AccessFlagBits2::eTransferWrite)
                    .setOldLayout(vk::ImageLayout::eUndefined)
                    .setNewLayout(vk::ImageLayout::eTransferDstOptimal)
                    .setImage(whiteAmbientOcclusion.image)
                    .setSubresourceRange(colorSubresource);
                commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(toClear));
                commandBuffer.clearColorImage(
                    whiteAmbientOcclusion.image,
                    vk::ImageLayout::eTransferDstOptimal,
                    vk::ClearColorValue(std::array<float, 4>{1.0f, 0.0f, 0.0f, 0.0f}),
                    colorSubresource);
                vk::ImageMemoryBarrier2 toSample{};
                toSample.setSrcStageMask(vk::PipelineStageFlagBits2::eTransfer)
                    .setSrcAccessMask(vk::AccessFlagBits2::eTransferWrite)
                    .setDstStageMask(vk::PipelineStageFlagBits2::eFragmentShader)
                    .setDstAccessMask(vk::AccessFlagBits2::eShaderSampledRead)
                    .setOldLayout(vk::ImageLayout::eTransferDstOptimal)
                    .setNewLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                    .setImage(whiteAmbientOcclusion.image)
                    .setSubresourceRange(colorSubresource);
                commandBuffer.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(toSample));
                whiteAmbientOcclusionLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
            }
            ambientOcclusionBinding = {
                .image = whiteAmbientOcclusion.image,
                .imageView = whiteAmbientOcclusion.imageView,
                .subresource = colorSubresource,
                .format = whiteAmbientOcclusion.desc.format,
                .extent = {1, 1},
                .layout = vk::ImageLayout::eShaderReadOnlyOptimal,
                .stages = vk::PipelineStageFlagBits2::eFragmentShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead,
            };
        }
        return ambientOcclusionBinding;
    }
}
