#include "renderer/forward_renderer.hpp"

#include "macro.hpp"
#include "util/debug_utils.hpp"
#include "util/image_util.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmRenderer
{
    bool ForwardRenderer::usesReflections() const
    {
        return activeReflectionSettings.mode != ReflectionMode::None;
    }

    bool ForwardRenderer::usesPrepass() const
    {
        return usesAmbientOcclusion() || usesReflections();
    }

    bool ForwardRenderer::usesMotion() const
    {
        // The reflection MRT occupies location 2, after the existing motion output.
        return usesTaa() || usesReflections();
    }

    void ForwardRenderer::setReflectionSettings(const ReflectionSettings &settings)
    {
        requestedReflectionSettings = settings;
        if (!device)
        {
            return;
        }

        auto [resolvedSettings, fallbackReason] =
            resolveReflectionSettings(requestedReflectionSettings, activeAntiAliasingSettings.mode);
        reflectionFallbackReason = std::move(fallbackReason);
        if (resolvedSettings == activeReflectionSettings)
        {
            return;
        }

        const bool wasEnabled = usesReflections();
        activeReflectionSettings = resolvedSettings;
        if (wasEnabled != usesReflections())
        {
            VulkanManager::getInstance().waitIdle();
            destroySceneFrameTargets();
            createSceneFrameTargets();
            rebuildDependentPipelines();
        }
        invalidateTemporalHistory();
    }

    std::pair<ReflectionSettings, std::string> ForwardRenderer::resolveReflectionSettings(
        const ReflectionSettings &requestedSettings, AntiAliasingMode activeAaMode) const
    {
        ReflectionSettings settings = requestedSettings;
        const auto finite = [](float value, float fallback)
        {
            return std::isfinite(value) ? value : fallback;
        };
        settings.maxDistance = std::clamp(finite(settings.maxDistance, 40.0f), 0.1f, 1000.0f);
        settings.thickness = std::clamp(finite(settings.thickness, 0.15f), 0.001f, 10.0f);
        settings.normalBias = std::clamp(finite(settings.normalBias, 0.015f), 0.0f, 1.0f);
        settings.roughnessThreshold = std::clamp(finite(settings.roughnessThreshold, 0.7f), 0.05f, 1.0f);
        settings.historyWeight = std::clamp(finite(settings.historyWeight, 0.9f), 0.0f, 0.98f);
        settings.maxSteps = std::clamp(settings.maxSteps, 8u, 1024u);
        if (settings.mode == ReflectionMode::None)
        {
            return {settings, {}};
        }
        const auto disable = [&](const char *reason) -> std::pair<ReflectionSettings, std::string>
        {
            settings.mode = ReflectionMode::None;
            LOG_WARN("Screen-space reflections disabled: {}", reason);
            return {settings, reason};
        };
        if (activeAaMode == AntiAliasingMode::Msaa)
        {
            return disable("MSAA is active; reflections require a single-sample surface cache");
        }
        const auto &manager = VulkanManager::getInstance();
        const auto sampledStorage = vk::FormatFeatureFlagBits::eSampledImage |
            vk::FormatFeatureFlagBits::eStorageImage;
        if (manager.getDeviceLimits().maxColorAttachments < 3 ||
            !manager.supportsOptimalTilingFeatures(ForwardColorFormat,
                sampledStorage | vk::FormatFeatureFlagBits::eColorAttachment |
                    vk::FormatFeatureFlagBits::eSampledImageFilterLinear) ||
            !manager.supportsOptimalTilingFeatures(vk::Format::eR32Sfloat, sampledStorage) ||
            !manager.supportsOptimalTilingFeatures(ForwardDepthFormat,
                vk::FormatFeatureFlagBits::eSampledImage | vk::FormatFeatureFlagBits::eDepthStencilAttachment) ||
            !manager.supportsOptimalTilingFeatures(MotionFormat,
                vk::FormatFeatureFlagBits::eSampledImage | vk::FormatFeatureFlagBits::eColorAttachment))
        {
            return disable("required MRT, sampled depth or storage image formats are unavailable");
        }
        return {settings, {}};
    }

    void ForwardRenderer::createReflectionTargets(vk::Extent2D extent)
    {
        reflectionFrameIndex = 0;
        previousReflectionDepthFrameIndex = 0;
        reflectionHistoryValid = false;
        if (!usesReflections())
        {
            return;
        }
        const auto create = [&](GPUImage &image, vk::Format format, uint32_t mips,
            vk::ImageUsageFlags extraUsage, const std::string &name)
        {
            ImageUtil::createImage(allocator, {.width = extent.width, .height = extent.height,
                .depth = 1, .mipLevels = mips, .arrayLayers = 1, .format = format,
                .imageType = vk::ImageType::e2D, .viewType = vk::ImageViewType::e2D,
                .samples = vk::SampleCountFlagBits::e1, .viewAspect = vk::ImageAspectFlagBits::eColor,
                .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eStorage | extraUsage},
                image, name);
        };
        uint32_t mipCount = 1;
        for (uint32_t size = std::max(extent.width, extent.height);
             size > 1 && mipCount < DepthNormalPrepass::MaxDepthMipCount; size >>= 1)
        {
            ++mipCount;
        }
        for (uint32_t frame = 0; frame < sceneFrameTargets.size(); ++frame)
        {
            auto &targets = sceneFrameTargets[frame];
            const std::string suffix = "[Frame" + std::to_string(frame) + "]";
            create(targets.opaqueBase, ForwardColorFormat, 1,
                vk::ImageUsageFlagBits::eColorAttachment, "SSSR.OpaqueBase" + suffix);
            create(targets.specularResponse, ForwardColorFormat, 1,
                vk::ImageUsageFlagBits::eColorAttachment, "SSSR.SpecularResponse" + suffix);
            create(targets.depthPyramid, vk::Format::eR32Sfloat, mipCount, {}, "SSSR.HiZ" + suffix);
            targets.depthPyramidMipCount = mipCount;
            for (uint32_t mip = 0; mip < mipCount; ++mip)
            {
                auto [result, view] = device.createImageView(vk::ImageViewCreateInfo{}
                    .setImage(targets.depthPyramid.image).setViewType(vk::ImageViewType::e2D)
                    .setFormat(vk::Format::eR32Sfloat).setSubresourceRange(
                        vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, mip, 1, 0, 1)));
                VK_CHECK(result);
                targets.depthPyramidMipViews[mip] = view;
            }
            create(targets.rawReflection, ForwardColorFormat, 1, {}, "SSSR.Raw" + suffix);
            create(targets.rayLength, vk::Format::eR32Sfloat, 1, {}, "SSSR.RayLength" + suffix);
            create(targets.reprojectedReflection, ForwardColorFormat, 1, {}, "SSSR.Reprojected" + suffix);
            create(targets.filteredReflection, ForwardColorFormat, 1, {}, "SSSR.Filtered" + suffix);
        }
        for (uint32_t i = 0; i < reflectionHistoryTargets.size(); ++i)
        {
            create(reflectionHistoryTargets[i].radiance, ForwardColorFormat, 1, {},
                "SSSR.History[" + std::to_string(i) + "]");
            create(reflectionHistoryTargets[i].moments, ForwardColorFormat, 1, {},
                "SSSR.Moments[" + std::to_string(i) + "]");
        }
    }

    void ForwardRenderer::destroyReflectionTargets()
    {
        for (auto &targets : sceneFrameTargets)
        {
            for (auto &view : targets.depthPyramidMipViews)
            {
                if (device && view)
                {
                    device.destroyImageView(view);
                }
                view = nullptr;
            }
            targets.depthPyramidMipCount = 0;
            ImageUtil::destroyImage(device, allocator, targets.opaqueBase);
            ImageUtil::destroyImage(device, allocator, targets.specularResponse);
            ImageUtil::destroyImage(device, allocator, targets.depthPyramid);
            ImageUtil::destroyImage(device, allocator, targets.rawReflection);
            ImageUtil::destroyImage(device, allocator, targets.rayLength);
            ImageUtil::destroyImage(device, allocator, targets.reprojectedReflection);
            ImageUtil::destroyImage(device, allocator, targets.filteredReflection);
            targets.opaqueBaseLayout = vk::ImageLayout::eUndefined;
            targets.specularResponseLayout = vk::ImageLayout::eUndefined;
            targets.depthPyramidLayout = vk::ImageLayout::eUndefined;
            targets.rawReflectionLayout = vk::ImageLayout::eUndefined;
            targets.rayLengthLayout = vk::ImageLayout::eUndefined;
            targets.reprojectedReflectionLayout = vk::ImageLayout::eUndefined;
            targets.filteredReflectionLayout = vk::ImageLayout::eUndefined;
        }
        for (auto &history : reflectionHistoryTargets)
        {
            ImageUtil::destroyImage(device, allocator, history.radiance);
            ImageUtil::destroyImage(device, allocator, history.moments);
            history.radianceLayout = vk::ImageLayout::eUndefined;
            history.momentsLayout = vk::ImageLayout::eUndefined;
        }
        reflectionHistoryValid = false;
        reflectionFrameIndex = 0;
    }

    void ForwardRenderer::recordReflections(vk::CommandBuffer commandBuffer,
        uint32_t frameIndex, const glm::mat4 &projection)
    {
        ScopedDebugLabel label(VulkanManager::getInstance().getDebugUtils(),
            commandBuffer, "SSSR.All", DebugLabelColor::Forward);
        auto &targets = sceneFrameTargets[frameIndex];
        const vk::Extent2D extent{targets.depth.desc.width, targets.depth.desc.height};
        const uint32_t writeIndex = static_cast<uint32_t>(reflectionFrameIndex % 2);
        auto &historyWrite = reflectionHistoryTargets[writeIndex];
        auto &historyRead = reflectionHistoryTargets[1 - writeIndex];
        auto &previous = sceneFrameTargets[reflectionHistoryValid
            ? previousReflectionDepthFrameIndex : frameIndex];
        const glm::mat4 view = camera.getViewMatrix();
        const glm::mat4 rasterViewProjection = projection * view;
        const ReflectionFrameData frameData{
            .projection = projection, .inverseProjection = glm::inverse(projection),
            .view = view, .inverseView = glm::inverse(view),
            .previousRasterViewProjection = reflectionHistoryValid
                ? previousReflectionRasterViewProjection : rasterViewProjection,
            .previousView = reflectionHistoryValid ? previousReflectionView : view,
            .previousInverseRasterViewProjection = glm::inverse(reflectionHistoryValid
                ? previousReflectionRasterViewProjection : rasterViewProjection),
            .viewport = glm::vec4(extent.width, extent.height, 1.0f / extent.width, 1.0f / extent.height),
            .traceParams = {activeReflectionSettings.maxDistance, activeReflectionSettings.thickness,
                activeReflectionSettings.normalBias, activeReflectionSettings.roughnessThreshold},
            .denoiseParams = {activeReflectionSettings.historyWeight, reflectionHistoryValid ? 1.0f : 0.0f,
                activeReflectionSettings.temporalDenoising ? 1.0f : 0.0f, 0.0f},
            .frameParams = {static_cast<uint32_t>(reflectionFrameIndex),
                static_cast<uint32_t>(activeReflectionSettings.mode), activeReflectionSettings.maxSteps,
                static_cast<uint32_t>(activeReflectionSettings.debugView)},
            .environmentParams = {static_cast<float>(iblResource.prefilteredMapMipLevels), 0, 0, 0}};
        sssrPass.writeFrameData(frameIndex, frameData);
        reflectionCompositePass.writeFrameData(frameIndex, frameData);
        const auto binding = [&](GPUImage &image, vk::ImageLayout layout)
        {
            return PassImageBinding{.image = image.image, .imageView = image.imageView,
                .subresource = {image.desc.viewAspect, 0, image.desc.mipLevels, 0, 1},
                .format = image.desc.format, .extent = extent, .layout = layout,
                .stages = vk::PipelineStageFlagBits2::eComputeShader,
                .access = vk::AccessFlagBits2::eShaderSampledRead};
        };
        // Explicitly order color/compute producers, earlier submissions' readers, and reused history writes.
        const auto transition = [&](GPUImage &image, vk::ImageLayout &layout,
            vk::ImageLayout next, vk::PipelineStageFlags2 stages, vk::AccessFlags2 access)
        {
            const auto barrier = vk::ImageMemoryBarrier2{}
                .setSrcStageMask(layout == vk::ImageLayout::eUndefined
                    ? vk::PipelineStageFlagBits2::eNone : vk::PipelineStageFlagBits2::eAllCommands)
                .setSrcAccessMask(layout == vk::ImageLayout::eUndefined ? vk::AccessFlags2{}
                    : vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite)
                .setDstStageMask(stages).setDstAccessMask(access)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED).setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
                .setOldLayout(layout).setNewLayout(next).setImage(image.image)
                .setSubresourceRange({image.desc.viewAspect, 0, image.desc.mipLevels, 0, 1});
            commandBuffer.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
            layout = next;
        };
        const auto prepareOutput = [&](GPUImage &image, vk::ImageLayout &layout)
        {
            transition(image, layout, vk::ImageLayout::eGeneral, vk::PipelineStageFlagBits2::eComputeShader,
                vk::AccessFlagBits2::eShaderStorageWrite);
        };
        const auto sampleOutput = [&](GPUImage &image, vk::ImageLayout &layout)
        {
            transition(image, layout, vk::ImageLayout::eGeneral, vk::PipelineStageFlagBits2::eComputeShader,
                vk::AccessFlagBits2::eShaderSampledRead);
        };
        transition(targets.opaqueBase, targets.opaqueBaseLayout, vk::ImageLayout::eShaderReadOnlyOptimal,
            vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderSampledRead);
        transition(targets.specularResponse, targets.specularResponseLayout, vk::ImageLayout::eShaderReadOnlyOptimal,
            vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderSampledRead);
        prepareOutput(targets.nativeHdr, targets.nativeHdrLayout);
        prepareOutput(targets.rawReflection, targets.rawReflectionLayout);
        prepareOutput(targets.rayLength, targets.rayLengthLayout);
        prepareOutput(targets.reprojectedReflection, targets.reprojectedReflectionLayout);
        prepareOutput(targets.filteredReflection, targets.filteredReflectionLayout);
        prepareOutput(historyWrite.radiance, historyWrite.radianceLayout);
        prepareOutput(historyWrite.moments, historyWrite.momentsLayout);
        sampleOutput(historyRead.radiance, historyRead.radianceLayout);
        sampleOutput(historyRead.moments, historyRead.momentsLayout);

        ReflectionCompositePass::RecordInfo composite{.commandBuffer = commandBuffer, .frameIndex = frameIndex,
            .baseColor = binding(targets.opaqueBase, targets.opaqueBaseLayout),
            .depth = binding(targets.depth, targets.depthLayout),
            .surface = binding(targets.normalRoughness, targets.normalRoughnessLayout),
            .specularResponse = binding(targets.specularResponse, targets.specularResponseLayout),
            .reflection = binding(targets.opaqueBase, targets.opaqueBaseLayout),
            .rayLength = binding(targets.rayLength, targets.rayLengthLayout),
            .output = binding(targets.nativeHdr, targets.nativeHdrLayout)};
        reflectionCompositePass.recordPrepareOpaqueRadiance(composite);

        sampleOutput(targets.nativeHdr, targets.nativeHdrLayout);
        SssrPass::RecordInfo trace{.commandBuffer = commandBuffer, .frameIndex = frameIndex,
            .stage = SssrPass::Stage::Trace,
            .inputs = {binding(targets.depth, targets.depthLayout),
                binding(targets.normalRoughness, targets.normalRoughnessLayout),
                binding(targets.depthPyramid, targets.depthPyramidLayout),
                binding(targets.nativeHdr, targets.nativeHdrLayout),
                binding(targets.rawReflection, targets.rawReflectionLayout),
                binding(targets.rayLength, targets.rayLengthLayout),
                binding(historyRead.radiance, historyRead.radianceLayout),
                binding(previous.depth, previous.depthLayout),
                binding(previous.normalRoughness, previous.normalRoughnessLayout),
                binding(historyRead.moments, historyRead.momentsLayout),
                binding(targets.reprojectedReflection, targets.reprojectedReflectionLayout),
                binding(targets.filteredReflection, targets.filteredReflectionLayout)},
            .radianceOutput = binding(targets.rawReflection, targets.rawReflectionLayout),
            .momentsOutput = binding(historyWrite.moments, historyWrite.momentsLayout),
            .rayLengthOutput = binding(targets.rayLength, targets.rayLengthLayout)};
        sssrPass.record(trace);
        // reproject
        sampleOutput(targets.rawReflection, targets.rawReflectionLayout);
        sampleOutput(targets.rayLength, targets.rayLengthLayout);
        trace.stage = SssrPass::Stage::Reproject;
        trace.radianceOutput = binding(targets.reprojectedReflection, targets.reprojectedReflectionLayout);
        sssrPass.record(trace);
        // prefilter
        sampleOutput(targets.reprojectedReflection, targets.reprojectedReflectionLayout);
        trace.stage = SssrPass::Stage::Prefilter;
        trace.radianceOutput = binding(targets.filteredReflection, targets.filteredReflectionLayout);
        sssrPass.record(trace);
        // resolve
        sampleOutput(targets.filteredReflection, targets.filteredReflectionLayout);
        trace.stage = SssrPass::Stage::Resolve;
        trace.radianceOutput = binding(historyWrite.radiance, historyWrite.radianceLayout);
        sssrPass.record(trace);

        sampleOutput(historyWrite.radiance, historyWrite.radianceLayout);
        sampleOutput(historyWrite.moments, historyWrite.momentsLayout);
        // All hit-color reads have ended. Reuse that HDR image for the final composite, reading B from opaqueBase.
        prepareOutput(targets.nativeHdr, targets.nativeHdrLayout);
        composite.reflection = binding(historyWrite.radiance, historyWrite.radianceLayout);
        reflectionCompositePass.record(composite);
        transition(targets.nativeHdr, targets.nativeHdrLayout, vk::ImageLayout::eColorAttachmentOptimal,
            vk::PipelineStageFlagBits2::eColorAttachmentOutput | vk::PipelineStageFlagBits2::eFragmentShader,
            vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite |
                vk::AccessFlagBits2::eShaderSampledRead);
        previousReflectionRasterViewProjection = rasterViewProjection;
        previousReflectionView = view;
        previousReflectionDepthFrameIndex = frameIndex;
        reflectionHistoryValid = true;
        ++reflectionFrameIndex;
    }
}
