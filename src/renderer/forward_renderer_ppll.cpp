#include "renderer/forward_renderer.hpp"

#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"
#include "macro.hpp"
#include "renderer/passes/dynamic_rendering_scope.hpp"
#include "util/image_util.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace rmRenderer
{
    bool ForwardRenderer::usesPpll() const
    {
        return activeTransparencySettings.mode == TransparencyMode::PerPixelLinkedList;
    }

    bool ForwardRenderer::usesOit() const
    {
        return usesWboit() || usesPpll();
    }

    PipelineRenderingConfig ForwardRenderer::getPpllGatherPipelineRenderingConfig() const
    {
        if (!usesPpll())
        {
            return {};
        }
        return {
            .depthAttachmentFormat = ForwardDepthFormat,
            .rasterizationSamples = activeAntiAliasingSettings.msaaSamples,
        };
    }

    PipelineRenderingConfig ForwardRenderer::getPpllResolvePipelineRenderingConfig() const
    {
        if (!usesPpll())
        {
            return {};
        }
        PipelineRenderingConfig config = getTransparentPipelineRenderingConfig();
        config.depthAttachmentFormat = vk::Format::eUndefined;
        return config;
    }

    uint32_t ForwardRenderer::calculatePpllNodeCapacity() const
    {
        const vk::Extent2D extent = VulkanManager::getInstance().getSwapchainExtent();
        const PpllSettings &settings = activeTransparencySettings.ppll;
        const uint64_t pixels = uint64_t(extent.width) * extent.height;
        const uint64_t requested = pixels * settings.averageNodesPerPixel;
        const uint64_t budget = uint64_t(settings.poolBudgetMiB) * 1024 * 1024;
        const uint64_t range = VulkanManager::getInstance().getDeviceLimits().maxStorageBufferRange;
        return static_cast<uint32_t>(std::min({requested, budget / sizeof(PpllNode),
            range / sizeof(PpllNode), uint64_t(std::numeric_limits<uint32_t>::max() - 1)}));
    }

    bool ForwardRenderer::createPpllFrameResources(uint32_t frameIndex)
    {
        SceneFrameTargets &targets = sceneFrameTargets[frameIndex];
        targets.ppllNodeCapacity = ppllNodeCapacity;
        const std::string suffix = "[Frame" + std::to_string(frameIndex) + "]";
        // Device storage stays GPU-local; only the small statistics copy is host-visible and mapped.
        const auto createBuffer = [&](GPUBuffer &buffer, vk::DeviceSize bytes,
            vk::BufferUsageFlags usage, bool hostVisible, const char *name)
        {
            const vk::BufferCreateInfo info({}, bytes, usage, vk::SharingMode::eExclusive);
            VmaAllocationCreateInfo allocationInfo{};
            allocationInfo.usage = hostVisible ? VMA_MEMORY_USAGE_AUTO_PREFER_HOST : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            if (hostVisible)
            {
                allocationInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
            }
            VkBuffer handle = VK_NULL_HANDLE;
            VmaAllocationInfo allocatedInfo{};
            const VkResult result = vmaCreateBuffer(allocator,
                reinterpret_cast<const VkBufferCreateInfo *>(&info), &allocationInfo,
                &handle, &buffer.allocation, &allocatedInfo);
            if (result != VK_SUCCESS)
            {
                LOG_WARN("PPLL buffer allocation failed for {} ({} bytes): {}", name,
                    static_cast<uint64_t>(bytes), static_cast<int>(result));
                return false;
            }
            buffer.buffer = handle;
            VulkanManager::getInstance().getDebugUtils().setObjectName(buffer.buffer, std::string(name) + suffix);
            if (hostVisible)
            {
                targets.ppllMappedReadback = allocatedInfo.pMappedData;
            }
            return true;
        };
        if (!createBuffer(targets.ppllNodes, vk::DeviceSize(targets.ppllNodeCapacity) * sizeof(PpllNode),
                vk::BufferUsageFlagBits::eStorageBuffer, false, "PPLL.Nodes") ||
            !createBuffer(targets.ppllCounters, sizeof(PpllCounters), vk::BufferUsageFlagBits::eStorageBuffer |
                vk::BufferUsageFlagBits::eTransferDst | vk::BufferUsageFlagBits::eTransferSrc, false, "PPLL.Counters") ||
            !createBuffer(targets.ppllReadback, sizeof(PpllCounters), vk::BufferUsageFlagBits::eTransferDst, true, "PPLL.Readback"))
        {
            return false;
        }
        const vk::Extent2D extent = VulkanManager::getInstance().getSwapchainExtent();
        // Head and error flags are always single-sample integer storage, even for MSAA Gather.
        const GPUImageDesc desc{
            .width = extent.width,
            .height = extent.height,
            .depth = 1,
            .mipLevels = 1,
            .arrayLayers = 1,
            .format = vk::Format::eR32Uint,
            .imageType = vk::ImageType::e2D,
            .viewType = vk::ImageViewType::e2D,
            .samples = vk::SampleCountFlagBits::e1,
            .viewAspect = vk::ImageAspectFlagBits::eColor,
            .usage = vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eTransferDst,
        };
        // PPLL allocations are optional: unlike mandatory scene images, failure must roll back.
        const auto createStorageImage = [&](GPUImage &image, const char *name)
        {
            vk::ImageCreateInfo info{};
            info.setImageType(desc.imageType).setFormat(desc.format)
                .setExtent({desc.width, desc.height, desc.depth}).setMipLevels(1).setArrayLayers(1)
                .setSamples(desc.samples).setTiling(vk::ImageTiling::eOptimal).setUsage(desc.usage)
                .setSharingMode(vk::SharingMode::eExclusive).setInitialLayout(vk::ImageLayout::eUndefined);
            VmaAllocationCreateInfo allocationInfo{};
            allocationInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            VkImage handle = VK_NULL_HANDLE;
            const VkResult result = vmaCreateImage(allocator,
                reinterpret_cast<const VkImageCreateInfo *>(&info), &allocationInfo,
                &handle, &image.allocation, nullptr);
            if (result != VK_SUCCESS)
            {
                LOG_WARN("PPLL storage image allocation failed for {}: {}", name, static_cast<int>(result));
                return false;
            }
            image.image = handle;
            image.desc = desc;
            auto [viewResult, view] = device.createImageView(vk::ImageViewCreateInfo()
                .setImage(image.image).setViewType(desc.viewType).setFormat(desc.format)
                .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1}));
            if (viewResult != vk::Result::eSuccess)
            {
                LOG_WARN("PPLL image view creation failed for {}: {}", name, vk::to_string(viewResult));
                return false;
            }
            image.imageView = view;
            const DebugUtils &debug = VulkanManager::getInstance().getDebugUtils();
            debug.setObjectName(image.image, std::string(name) + suffix);
            debug.setObjectName(image.imageView, std::string(name) + suffix + ".View");
            return true;
        };
        if (!createStorageImage(targets.ppllHead, "PPLL.Head") ||
            !createStorageImage(targets.ppllPixelStatus, "PPLL.PixelStatus"))
        {
            return false;
        }
        // Report the actual budget after viewport, byte-budget, and storage-range limits.
        if (frameIndex == 0)
        {
            LOG_INFO("PPLL capacity: {} nodes, {} MiB/frame, target {} nodes/pixel; sort={}, traversal={}; MSAA uses shared nodes.",
                targets.ppllNodeCapacity, double(targets.ppllNodeCapacity) * sizeof(PpllNode) / (1024 * 1024),
                activeTransparencySettings.ppll.averageNodesPerPixel,
                activeTransparencySettings.ppll.maxSortedFragments, activeTransparencySettings.ppll.maxTraversalNodes);
        }
        return targets.ppllHead.image && targets.ppllPixelStatus.image && targets.ppllMappedReadback;
    }

    void ForwardRenderer::destroyPpllFrameResources(SceneFrameTargets &targets)
    {
        ImageUtil::destroyImage(device, allocator, targets.ppllHead);
        ImageUtil::destroyImage(device, allocator, targets.ppllPixelStatus);
        for (GPUBuffer *buffer : {&targets.ppllNodes, &targets.ppllCounters, &targets.ppllReadback})
        {
            if (allocator && buffer->buffer)
            {
                vmaDestroyBuffer(allocator, buffer->buffer, buffer->allocation);
            }
        }
        // VMA releases the persistent readback mapping with its allocation.
        targets.ppllNodes = {};
        targets.ppllCounters = {};
        targets.ppllReadback = {};
        targets.ppllMappedReadback = nullptr;
        targets.ppllStorageLayout = vk::ImageLayout::eUndefined;
        targets.ppllNodeCapacity = 0;
        targets.ppllFrameSerial = 0;
        targets.ppllStatisticsPending = false;
        targets.ppllReferenceOutput = false;
    }

    PpllFrameBinding ForwardRenderer::getPpllFrameBinding(uint32_t frameIndex) const
    {
        const SceneFrameTargets &targets = sceneFrameTargets[frameIndex];
        const auto storageImage = [](const GPUImage &image)
        {
            return PassImageBinding{
                .image = image.image,
                .imageView = image.imageView,
                .subresource = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
                .format = image.desc.format,
                .extent = {image.desc.width, image.desc.height},
                .samples = image.desc.samples,
                // This describes the layout at shader use; writing a descriptor does not transition it.
                .layout = vk::ImageLayout::eGeneral,
                .stages = vk::PipelineStageFlagBits2::eFragmentShader,
                .access = vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite,
            };
        };
        return {
            .head = storageImage(targets.ppllHead),
            .pixelStatus = storageImage(targets.ppllPixelStatus),
            .nodes = targets.ppllNodes.buffer,
            .counters = targets.ppllCounters.buffer,
            .nodeBytes = vk::DeviceSize(targets.ppllNodeCapacity) * sizeof(PpllNode),
            .nodeCapacity = targets.ppllNodeCapacity,
        };
    }

    void ForwardRenderer::refreshPpllFrameResourceDescriptors()
    {
        if (!passesInitialized || !usesPpll())
        {
            return;
        }
        // Only initial setup or an idle resource rebuild reaches this all-frames write.
        // Ordinary frame recording never mutates the PPLL descriptor sets.
        for (uint32_t frameIndex = 0; frameIndex < sceneFrameTargets.size(); ++frameIndex)
        {
            const PpllFrameBinding binding = getPpllFrameBinding(frameIndex);
            lightingPass.writePpllFrameResourceDescriptors(frameIndex, binding);
            ppllResolvePass.writeFrameResourceDescriptors(frameIndex, binding);
        }
    }

    void ForwardRenderer::consumePpllStatistics(uint32_t frameIndex)
    {
        SceneFrameTargets &targets = sceneFrameTargets[frameIndex];
        if (!targets.ppllStatisticsPending || !targets.ppllMappedReadback)
        {
            return;
        }
        // The slot fence proves the previous copy is finished; invalidate makes non-coherent data
        // visible to the CPU. Neither persistent mapping nor invalidate alone waits for the GPU.
        VK_CHECK(vmaInvalidateAllocation(allocator, targets.ppllReadback.allocation, 0, sizeof(PpllCounters)));
        // Publish the originating serial and output mode with the copied counters.
        const bool wasAvailable = ppllStatistics.available;
        const bool wasValid = ppllStatistics.isReferenceValid();
        std::memcpy(&ppllStatistics.counters, targets.ppllMappedReadback, sizeof(PpllCounters));
        ppllStatistics.nodeCapacity = targets.ppllNodeCapacity;
        ppllStatistics.frameSerial = targets.ppllFrameSerial;
        ppllStatistics.available = true;
        ppllStatistics.referenceOutput = targets.ppllReferenceOutput;
        targets.ppllStatisticsPending = false;
        // Log validity transitions, not one line per frame; R can inspect the latest completed serial.
        if (!wasAvailable || wasValid != ppllStatistics.isReferenceValid())
        {
            const PpllCounters &c = ppllStatistics.counters;
            LOG_INFO("PPLL reference serial {}: {}, nodes={}/{}, attempts={}, maxChain={}, poolPixels={}, sortPixels={}, traversalPixels={}, badLinks={}, badValues={}.",
                ppllStatistics.frameSerial, !ppllStatistics.referenceOutput ? "DiagnosticOrDisabledOutput" :
                    (ppllStatistics.isReferenceValid() ? "ValidWithinSamplingModel" : "Invalid"),
                std::min(c.allocatedNodes, targets.ppllNodeCapacity), targets.ppllNodeCapacity,
                c.allocatedNodes, c.maxChainLength, c.poolOverflowPixels,
                c.sortOverflowPixels, c.traversalOverflowPixels, c.invalidLinkPixels, c.invalidValuePixels);
        }
    }

    void ForwardRenderer::recordPpll(vk::CommandBuffer cmd, uint32_t frameIndex,
        const PassImageBinding &ambientOcclusion)
    {
        SceneFrameTargets &targets = sceneFrameTargets[frameIndex];
        const vk::Extent2D extent = VulkanManager::getInstance().getSwapchainExtent();
        const vk::ImageSubresourceRange colorRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1);
        const vk::ImageSubresourceRange depthRange(vk::ImageAspectFlagBits::eDepth, 0, 1, 0, 1);
        const auto fragment = vk::PipelineStageFlagBits2::eFragmentShader;
        const auto transfer = vk::PipelineStageFlagBits2::eTransfer;
        const auto color = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
        const vk::PipelineStageFlags2 depthStages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
            vk::PipelineStageFlagBits2::eLateFragmentTests;
        const vk::AccessFlags2 storageReadWrite = vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite;
        const vk::AccessFlags2 colorReadWrite = vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite;
        // Collect explicit barriers on the graphics queue; every flush is outside a rendering scope.
        std::vector<vk::ImageMemoryBarrier2> images;
        std::vector<vk::BufferMemoryBarrier2> buffers;
        const auto imageBarrier = [&](vk::Image image, vk::ImageSubresourceRange range,
            vk::ImageLayout oldLayout, vk::ImageLayout newLayout,
            vk::PipelineStageFlags2 srcStage, vk::AccessFlags2 srcAccess,
            vk::PipelineStageFlags2 dstStage, vk::AccessFlags2 dstAccess)
        {
            images.push_back(vk::ImageMemoryBarrier2().setImage(image).setSubresourceRange(range)
                .setOldLayout(oldLayout).setNewLayout(newLayout).setSrcStageMask(srcStage).setSrcAccessMask(srcAccess)
                .setDstStageMask(dstStage).setDstAccessMask(dstAccess)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED).setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED));
        };
        const auto bufferBarrier = [&](vk::Buffer buffer, vk::PipelineStageFlags2 srcStage,
            vk::AccessFlags2 srcAccess, vk::PipelineStageFlags2 dstStage, vk::AccessFlags2 dstAccess)
        {
            buffers.push_back(vk::BufferMemoryBarrier2().setBuffer(buffer).setOffset(0).setSize(VK_WHOLE_SIZE)
                .setSrcStageMask(srcStage).setSrcAccessMask(srcAccess).setDstStageMask(dstStage).setDstAccessMask(dstAccess)
                .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED).setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED));
        };
        const auto flushBarriers = [&]()
        {
            cmd.pipelineBarrier2(vk::DependencyInfo().setImageMemoryBarriers(images).setBufferMemoryBarriers(buffers));
            images.clear();
            buffers.clear();
        };
        const auto bindImage = [&](const GPUImage &image, vk::ImageSubresourceRange range,
            vk::ImageLayout layout, vk::PipelineStageFlags2 stage, vk::AccessFlags2 access)
        {
            return PassImageBinding{
                .image = image.image, .imageView = image.imageView, .subresource = range,
                .format = image.desc.format, .extent = extent, .samples = image.desc.samples,
                .layout = layout, .stages = stage, .access = access,
            };
        };
        targets.ppllFrameSerial = ++ppllFrameSerial;
        ScopedDebugLabel frameLabel(VulkanManager::getInstance().getDebugUtils(), cmd,
            "PPLL.Serial[" + std::to_string(targets.ppllFrameSerial) + "]", DebugLabelColor::Forward);
        {
            // Reuse this slot: previous fragment accesses/counter-copy reads must finish before clear.
            // Nodes need no clear because only nodes reachable from the new heads will be consumed.
            ScopedDebugLabel clearLabel(VulkanManager::getInstance().getDebugUtils(), cmd,
                "Transparency.PpllClear", DebugLabelColor::Forward);
            for (const GPUImage *image : {&targets.ppllHead, &targets.ppllPixelStatus})
            {
                const bool used = targets.ppllStorageLayout != vk::ImageLayout::eUndefined;
                imageBarrier(image->image, colorRange, targets.ppllStorageLayout, vk::ImageLayout::eTransferDstOptimal,
                    used ? vk::PipelineStageFlags2(fragment) : vk::PipelineStageFlags2{},
                    used ? storageReadWrite : vk::AccessFlags2{}, transfer, vk::AccessFlagBits2::eTransferWrite);
            }
            bufferBarrier(targets.ppllCounters.buffer, fragment | transfer,
                storageReadWrite | vk::AccessFlagBits2::eTransferRead, transfer, vk::AccessFlagBits2::eTransferWrite);
            flushBarriers();
            const vk::ClearColorValue endValue(std::array<uint32_t, 4>{0xffffffffu, 0, 0, 0});
            const vk::ClearColorValue zeroValue(std::array<uint32_t, 4>{0, 0, 0, 0});
            cmd.clearColorImage(targets.ppllHead.image, vk::ImageLayout::eTransferDstOptimal, endValue, colorRange);
            cmd.clearColorImage(targets.ppllPixelStatus.image, vk::ImageLayout::eTransferDstOptimal, zeroValue, colorRange);
            cmd.fillBuffer(targets.ppllCounters.buffer, 0, sizeof(PpllCounters), 0);
        }

        // Clear transfer writes -> Gather storage access; opaque depth writes -> early/late depth reads.
        // GENERAL below is the descriptor's use-time layout, not a descriptor update operation.
        for (const GPUImage *image : {&targets.ppllHead, &targets.ppllPixelStatus})
        {
            imageBarrier(image->image, colorRange, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eGeneral,
                transfer, vk::AccessFlagBits2::eTransferWrite, fragment, storageReadWrite);
        }
        bufferBarrier(targets.ppllCounters.buffer, transfer, vk::AccessFlagBits2::eTransferWrite, fragment, storageReadWrite);
        // Include previous writes as well: a truncated Resolve may not have read every node.
        bufferBarrier(targets.ppllNodes.buffer, fragment, storageReadWrite,
            fragment, vk::AccessFlagBits2::eShaderStorageWrite);
        imageBarrier(targets.depth.image, depthRange, targets.depthLayout, vk::ImageLayout::eDepthStencilReadOnlyOptimal,
            depthStages, vk::AccessFlagBits2::eDepthStencilAttachmentWrite, depthStages, vk::AccessFlagBits2::eDepthStencilAttachmentRead);
        flushBarriers();
        targets.ppllStorageLayout = vk::ImageLayout::eGeneral;
        targets.depthLayout = vk::ImageLayout::eDepthStencilReadOnlyOptimal;
        const PpllFrameBinding input = getPpllFrameBinding(frameIndex);
        const PassDepthAttachmentBinding gatherDepth{
            .image = bindImage(targets.depth, depthRange, targets.depthLayout, depthStages,
                vk::AccessFlagBits2::eDepthStencilAttachmentRead),
            .loadOp = vk::AttachmentLoadOp::eLoad, .storeOp = vk::AttachmentStoreOp::eStore,
        };
        {
            // Gather shades scene BLEND draws using opaque depth, without any color attachment.
            ScopedDebugLabel gatherLabel(VulkanManager::getInstance().getDebugUtils(), cmd,
                "Transparency.PpllGather", DebugLabelColor::Forward);
            DynamicRenderingScope scope(cmd, {
                .renderArea = vk::Rect2D{{0, 0}, extent}, .depthAttachment = &gatherDepth,
            });
            cmd.setViewport(0, vk::Viewport(0, 0, float(extent.width), float(extent.height), 0, 1));
            cmd.setScissor(0, vk::Rect2D{{0, 0}, extent});
            if (activeTransparencySettings.enabled)
            {
                lightingPass.recordPpllGather({
                    .commandBuffer = cmd, .frameIndex = frameIndex, .materialDescriptorSet = materialDescriptorSet,
                    .lightDescriptorSet = lightResources.getDescriptorSet(),
                    .shadowDescriptorSet = shadowResources.getDescriptorSet(frameIndex), .ambientOcclusion = ambientOcclusion,
                    .scene = &renderSceneInput, .draws = sceneDrawLists.transparent,
                }, input, activeTransparencySettings.useBaseColorForValidation);
            }
        }

        // Gather storage writes -> Resolve reads/atomics; opaque HDR writes -> attachment LOAD/Blend.
        // Resolve owns its rendering scope and optionally clears/writes the TAA reactive target.
        imageBarrier(targets.ppllHead.image, colorRange, targets.ppllStorageLayout, targets.ppllStorageLayout,
            fragment, vk::AccessFlagBits2::eShaderStorageWrite, fragment, vk::AccessFlagBits2::eShaderStorageRead);
        imageBarrier(targets.ppllPixelStatus.image, colorRange, targets.ppllStorageLayout, targets.ppllStorageLayout,
            fragment, vk::AccessFlagBits2::eShaderStorageWrite, fragment, storageReadWrite);
        bufferBarrier(targets.ppllNodes.buffer, fragment, vk::AccessFlagBits2::eShaderStorageWrite,
            fragment, vk::AccessFlagBits2::eShaderStorageRead);
        bufferBarrier(targets.ppllCounters.buffer, fragment, vk::AccessFlagBits2::eShaderStorageWrite, fragment, storageReadWrite);
        GPUImage &hdr = usesMultisampleResolve() ? targets.multisampleHdr : targets.nativeHdr;
        imageBarrier(hdr.image, colorRange, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::eColorAttachmentOptimal,
            color, vk::AccessFlagBits2::eColorAttachmentWrite, color, colorReadWrite);
        if (usesTaa())
        {
            const bool previouslyRead = targets.reactiveMaskLayout == vk::ImageLayout::eShaderReadOnlyOptimal;
            imageBarrier(targets.reactiveMask.image, colorRange, targets.reactiveMaskLayout, vk::ImageLayout::eColorAttachmentOptimal,
                previouslyRead ? vk::PipelineStageFlags2(fragment) : vk::PipelineStageFlags2{},
                previouslyRead ? vk::AccessFlags2(vk::AccessFlagBits2::eShaderSampledRead) : vk::AccessFlags2{}, color, colorReadWrite);
            targets.reactiveMaskLayout = vk::ImageLayout::eColorAttachmentOptimal;
        }
        flushBarriers();
        PassColorAttachmentBinding output{
            .image = bindImage(hdr, colorRange, vk::ImageLayout::eColorAttachmentOptimal, color, colorReadWrite),
            .loadOp = vk::AttachmentLoadOp::eLoad,
            .storeOp = usesMultisampleResolve() ? vk::AttachmentStoreOp::eDontCare : vk::AttachmentStoreOp::eStore,
        };
        if (usesMultisampleResolve())
        {
            output.resolveImage = bindImage(targets.nativeHdr, colorRange, targets.nativeHdrLayout,
                color, vk::AccessFlagBits2::eColorAttachmentWrite);
            output.resolveMode = vk::ResolveModeFlagBits::eAverage;
        }
        PassColorAttachmentBinding reactive{};
        if (usesTaa())
        {
            reactive = {
                .image = bindImage(targets.reactiveMask, colorRange, targets.reactiveMaskLayout, color, colorReadWrite),
                .loadOp = vk::AttachmentLoadOp::eClear, .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = vk::ClearValue().setColor(std::array<float, 4>{0, 0, 0, 0}),
            };
        }
        // Per-sample Blend finishes before the final hardware Average resolve to native HDR.
        ppllResolvePass.record({
            .commandBuffer = cmd, .frameIndex = frameIndex, .input = input,
            .hdrOutput = output, .reactiveOutput = reactive, .settings = activeTransparencySettings.ppll,
        });

        // Completed Gather/Resolve counter writes -> copy reads, then readback copy writes -> host reads.
        // The CPU consumes this snapshot only after the same slot's fence, before submitting its reuse.
        bufferBarrier(targets.ppllCounters.buffer, fragment, vk::AccessFlagBits2::eShaderStorageWrite,
            transfer, vk::AccessFlagBits2::eTransferRead);
        flushBarriers();
        cmd.copyBuffer(targets.ppllCounters.buffer, targets.ppllReadback.buffer, vk::BufferCopy(0, 0, sizeof(PpllCounters)));
        bufferBarrier(targets.ppllReadback.buffer, transfer, vk::AccessFlagBits2::eTransferWrite,
            vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead);
        flushBarriers();
        targets.ppllReferenceOutput = activeTransparencySettings.enabled &&
            activeTransparencySettings.ppll.debugView == PpllDebugView::None;
        targets.ppllStatisticsPending = true;
    }
}
