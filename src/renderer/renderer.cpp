#include "renderer/renderer.hpp"
#include "debug/render_debug_panel.hpp"
#include "util/image_util.hpp"
#include "vulkan_manager.hpp"

#include <stb_image_write.h>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace rmRenderer
{
    namespace
    {
        constexpr vk::ImageSubresourceRange ColorRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};

        void checkResult(vk::Result result, const char *operation)
        {
            if (result != vk::Result::eSuccess)
            {
                throw std::runtime_error(std::string(operation) + ": " + vk::to_string(result));
            }
        }

        RenderOutputInfo getSwapchainOutputInfo()
        {
            const auto &manager = VulkanManager::getInstance();
            if (manager.getSwapchainColorSpace() != vk::ColorSpaceKHR::eSrgbNonlinear)
            {
                throw std::runtime_error("Expected an sRGB nonlinear swapchain.");
            }
            const auto format = manager.getSwapchainImageFormat();
            return {
                .extent = manager.getSwapchainExtent(),
                .colorFormat = format,
                .encodeSrgbInShader = format != vk::Format::eB8G8R8A8Srgb &&
                    format != vk::Format::eR8G8B8A8Srgb,
            };
        }
    }

    void Renderer::createFrameResources()
    {
        auto &manager = VulkanManager::getInstance();
        device = manager.getDevice();
        allocator = manager.getAllocator();
        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            auto &frame = frameSlots[i];
            auto [result, buffers] = device.allocateCommandBuffers(
                vk::CommandBufferAllocateInfo(manager.getCommandPool(), vk::CommandBufferLevel::ePrimary, 1));
            checkResult(result, "Allocate frame commands");
            frame.commandBuffer = buffers.front();
            auto [fenceResult, fence] = device.createFence(
                vk::FenceCreateInfo(vk::FenceCreateFlagBits::eSignaled));
            checkResult(fenceResult, "Create frame fence");
            frame.fence = fence;
            const auto suffix = "[" + std::to_string(i) + "]";
            manager.getDebugUtils().setObjectName(frame.commandBuffer, "Frame.CommandBuffer" + suffix);
            manager.getDebugUtils().setObjectName(frame.fence, "Frame.InFlightFence" + suffix);
        }
    }

    void Renderer::setup()
    {
        createFrameResources();
        auto &manager = VulkanManager::getInstance();
        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            auto [result, semaphore] = device.createSemaphore({});
            checkResult(result, "Create image available semaphore");
            imageAvailable[i] = semaphore;
            manager.getDebugUtils().setObjectName(semaphore,
                "Frame.ImageAvailableSemaphore[" + std::to_string(i) + "]");
        }
        createSwapchainResources();
        forwardRenderer.setup(getSwapchainOutputInfo());
        sceneInitialized = true;
        createCallbackId = manager.registerCreateSwapchainCallback([this]()
        {
            createSwapchainResources();
            forwardRenderer.rebuildOutputTargets(getSwapchainOutputInfo());
        });
        destroyCallbackId = manager.registerDestroySwapchainCallback([this]()
        {
            destroySwapchainResources();
        });
    }

    void Renderer::createSwapchainResources()
    {
        const auto &manager = VulkanManager::getInstance();
        const auto images = manager.getSwapchainImages();
        const auto views = manager.getSwapchainImageViews();
        renderFinished.resize(images.size());
        swapchainOutputs.resize(images.size());
        for (size_t i = 0; i < images.size(); ++i)
        {
            auto [result, semaphore] = device.createSemaphore({});
            checkResult(result, "Create render finished semaphore");
            renderFinished[i] = semaphore;
            manager.getDebugUtils().setObjectName(semaphore,
                "Swapchain.RenderFinishedSemaphore[" + std::to_string(i) + "]");
            // Discard old pixels, chaining the first transition to the acquire wait.
            swapchainOutputs[i] = PassImageBinding{
                .image = images[i],
                .imageView = views.at(i),
                .subresource = ColorRange,
                .format = manager.getSwapchainImageFormat(),
                .extent = manager.getSwapchainExtent(),
                .stages = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            };
        }
    }

    void Renderer::destroySwapchainResources()
    {
        for (auto semaphore : renderFinished)
        {
            device.destroySemaphore(semaphore);
        }
        renderFinished.clear();
        swapchainOutputs.clear();
    }

    void Renderer::setupOffscreen(vk::Extent2D extent)
    {
        createFrameResources();
        createOffscreenResources(extent);
        forwardRenderer.setup({extent, offscreen.color.desc.format});
        sceneInitialized = true;
    }

    void Renderer::createOffscreenResources(vk::Extent2D extent)
    {
        constexpr auto format = vk::Format::eR8G8B8A8Srgb;
        constexpr auto usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc;
        const auto &manager = VulkanManager::getInstance();
        const auto limits = manager.getDeviceLimits();
        auto [result, properties] = manager.getPhysicalDevice().getImageFormatProperties(
            format, vk::ImageType::e2D, vk::ImageTiling::eOptimal, usage, {});
        checkResult(result, "Query offscreen image support");
        // stb uses signed int offsets, including the filter byte at the start of each row.
        if (!extent.width || !extent.height || extent.width > properties.maxExtent.width ||
            extent.height > properties.maxExtent.height || extent.width > limits.maxFramebufferWidth ||
            extent.height > limits.maxFramebufferHeight ||
            (uint64_t(extent.width) * 4 + 1) > std::numeric_limits<int>::max() / extent.height)
        {
            throw std::invalid_argument("Unsupported offscreen image size.");
        }
        ImageUtil::createImage(allocator, {
            .width = extent.width, .height = extent.height, .depth = 1,
            .mipLevels = 1, .arrayLayers = 1, .format = format, .usage = usage,
        }, offscreen.color, "Offscreen.Color");

        offscreen.readbackSize = vk::DeviceSize(extent.width) * extent.height * 4;
        const vk::BufferCreateInfo bufferInfo({}, offscreen.readbackSize, vk::BufferUsageFlagBits::eTransferDst);
        VmaAllocationCreateInfo allocation{};
        allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
        allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo info{};
        VkBuffer buffer = VK_NULL_HANDLE;
        const auto status = vmaCreateBuffer(allocator, reinterpret_cast<const VkBufferCreateInfo *>(&bufferInfo),
            &allocation, &buffer, &offscreen.readback.allocation, &info);
        checkResult(static_cast<vk::Result>(status), "Allocate offscreen readback");
        offscreen.readback.buffer = buffer;
        offscreen.mappedReadback = info.pMappedData;
        manager.getDebugUtils().setObjectName(offscreen.readback.buffer, "Offscreen.Readback");
        if (!offscreen.mappedReadback)
        {
            throw std::runtime_error("Offscreen readback mapping failed.");
        }
    }

    void Renderer::destroyOffscreenResources()
    {
        if (offscreen.readback.buffer)
        {
            vmaDestroyBuffer(allocator, offscreen.readback.buffer, offscreen.readback.allocation);
        }
        ImageUtil::destroyImage(device, allocator, offscreen.color);
        offscreen = {};
    }

    void Renderer::beginFrameCommands(const FrameSlot &frame)
    {
        checkResult(frame.commandBuffer.reset(), "Reset frame commands");
        checkResult(frame.commandBuffer.begin(vk::CommandBufferBeginInfo{}), "Begin frame commands");
        VulkanManager::getInstance().getDebugUtils().beginCommandLabel(
            frame.commandBuffer, "Frame[" + std::to_string(currentFrame) + "]", DebugLabelColor::Frame);
    }

    void Renderer::submitFrame(const FrameSlot &frame, vk::SubmitInfo submit)
    {
        auto &manager = VulkanManager::getInstance();
        manager.getDebugUtils().endCommandLabel(frame.commandBuffer);
        checkResult(frame.commandBuffer.end(), "End frame commands");
        submit.setCommandBuffers(frame.commandBuffer);
        // Only reset when the slot is about to be submitted. A skipped acquire leaves it signaled.
        checkResult(device.resetFences(frame.fence), "Reset frame fence");
        checkResult(manager.submitCmd(submit, frame.fence), "Submit frame");
        currentFrame = (currentFrame + 1) % MaxFramesInFlight;
    }

    void Renderer::drawFrame(RenderDebugPanel &panel)
    {
        auto &manager = VulkanManager::getInstance();
        int width, height;
        glfwGetFramebufferSize(manager.getWindow(), &width, &height);
        if (!width || !height)
        {
            return;
        }

        const auto &frame = frameSlots[currentFrame];
        checkResult(device.waitForFences(frame.fence, VK_TRUE, UINT64_MAX), "Wait for frame slot");
        const auto &available = imageAvailable[currentFrame];
        auto [result, index] = manager.acquireSwapchainImage(available);
        if (result == vk::Result::eErrorOutOfDateKHR)
        {
            return;
        }
        const bool suboptimal = result == vk::Result::eSuboptimalKHR;
        if (!suboptimal)
        {
            checkResult(result, "Acquire swapchain image");
        }
        currentImageIndex = index;
        beginFrameCommands(frame);
        auto color = forwardRenderer.recordScene(frame.commandBuffer, currentFrame, swapchainOutputs.at(index));
        color = panel.recordOverlay(frame.commandBuffer, color);
        recordPresentTransition(frame.commandBuffer, color);

        const vk::PipelineStageFlags stage = vk::PipelineStageFlagBits::eColorAttachmentOutput;
        const auto &finished = renderFinished[index];
        submitFrame(frame, vk::SubmitInfo{}.setWaitSemaphores(available)
            .setWaitDstStageMask(stage).setSignalSemaphores(finished));
        const auto swapchain = manager.getSwapchain();
        manager.presentImage(vk::PresentInfoKHR{}.setWaitSemaphores(finished)
            .setSwapchains(swapchain).setImageIndices(currentImageIndex), suboptimal);
    }

    void Renderer::recordPresentTransition(vk::CommandBuffer cmd, const PassImageBinding &source)
    {
        const auto barrier = vk::ImageMemoryBarrier2{}
            .setSrcStageMask(source.stages).setSrcAccessMask(source.access)
            .setOldLayout(source.layout).setNewLayout(vk::ImageLayout::ePresentSrcKHR)
            .setImage(source.image).setSubresourceRange(source.subresource);
        cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(barrier));
    }

    void Renderer::drawOffscreenFrame(bool capture)
    {
        const auto &frame = frameSlots[currentFrame];
        const auto &image = offscreen.color;
        // Every previous offscreen submission has completed. The final pass overwrites all pixels.
        const PassImageBinding output{
            .image = image.image, .imageView = image.imageView, .subresource = ColorRange,
            .format = image.desc.format, .extent = {image.desc.width, image.desc.height},
        };
        offscreen.ready = false;
        beginFrameCommands(frame);
        const auto color = forwardRenderer.recordScene(frame.commandBuffer, currentFrame, output);
        if (capture)
        {
            recordOffscreenReadback(frame.commandBuffer, color);
        }
        submitFrame(frame, {});
        checkResult(device.waitForFences(frame.fence, VK_TRUE, UINT64_MAX), "Wait for offscreen rendering");
        offscreen.ready = capture;
    }

    void Renderer::recordOffscreenReadback(vk::CommandBuffer cmd, const PassImageBinding &source)
    {
        const auto &debug = VulkanManager::getInstance().getDebugUtils();
        ScopedDebugLabel label(debug, cmd, "Offscreen.Readback", DebugLabelColor::PostProcess);
        const auto toCopy = vk::ImageMemoryBarrier2{}
            .setSrcStageMask(source.stages).setSrcAccessMask(source.access)
            .setDstStageMask(vk::PipelineStageFlagBits2::eCopy)
            .setDstAccessMask(vk::AccessFlagBits2::eTransferRead)
            .setOldLayout(source.layout).setNewLayout(vk::ImageLayout::eTransferSrcOptimal)
            .setImage(source.image).setSubresourceRange(source.subresource);
        cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(toCopy));

        vk::BufferImageCopy region{};
        region.setImageSubresource({vk::ImageAspectFlagBits::eColor, 0, 0, 1})
            .setImageExtent({source.extent.width, source.extent.height, 1});
        cmd.copyImageToBuffer(source.image, vk::ImageLayout::eTransferSrcOptimal,
            offscreen.readback.buffer, region);

        const auto toHost = vk::BufferMemoryBarrier2{}
            .setSrcStageMask(vk::PipelineStageFlagBits2::eCopy)
            .setSrcAccessMask(vk::AccessFlagBits2::eTransferWrite)
            .setDstStageMask(vk::PipelineStageFlagBits2::eHost)
            .setDstAccessMask(vk::AccessFlagBits2::eHostRead)
            .setBuffer(offscreen.readback.buffer).setSize(offscreen.readbackSize);
        cmd.pipelineBarrier2(vk::DependencyInfo{}.setBufferMemoryBarriers(toHost));
    }

    void Renderer::saveOffscreenPng(const std::filesystem::path &path) const
    {
        if (!offscreen.ready)
        {
            throw std::logic_error("Offscreen copy has not completed.");
        }
        checkResult(static_cast<vk::Result>(vmaInvalidateAllocation(
            allocator, offscreen.readback.allocation, 0, offscreen.readbackSize)), "Invalidate readback");
        const auto &desc = offscreen.color.desc;
        std::ofstream output(path, std::ios::binary);
        if (!output)
        {
            throw std::runtime_error("Cannot open PNG output: " + path.string());
        }
        auto writeBytes = [](void *stream, void *data, int bytes)
        {
            static_cast<std::ofstream *>(stream)->write(static_cast<const char *>(data), bytes);
        };
        // The sRGB attachment already encoded RGB. Copy the tightly packed rows directly.
        const int encoded = stbi_write_png_to_func(writeBytes, &output, desc.width, desc.height,
            4, offscreen.mappedReadback, desc.width * 4);
        output.close();
        if (!encoded || !output)
        {
            throw std::runtime_error("Failed to write PNG: " + path.string());
        }
    }

#if RMRENDERER_ENABLE_RDC_DEBUG
    RdcDebugFrameSnapshot Renderer::getRdcDebugFrameSnapshot(uint64_t applicationFrameIndex) const
    {
        const auto &manager = VulkanManager::getInstance();
        auto snapshot = forwardRenderer.getRdcDebugFrameSnapshot(applicationFrameIndex);
        snapshot.frameInFlightIndex = currentFrame;
        snapshot.swapchainFormat = vk::to_string(manager.getSwapchainImageFormat());
        snapshot.swapchainColorSpace = vk::to_string(manager.getSwapchainColorSpace());
        return snapshot;
    }
#endif

    void Renderer::cleanup()
    {
        auto &manager = VulkanManager::getInstance();
        manager.waitIdle();
        if (createCallbackId != IdAllocator::InvalidId)
        {
            manager.unregisterCreateSwapchainCallback(createCallbackId);
        }
        if (destroyCallbackId != IdAllocator::InvalidId)
        {
            manager.unregisterDestroySwapchainCallback(destroyCallbackId);
        }
        if (sceneInitialized)
        {
            forwardRenderer.cleanup();
            sceneInitialized = false;
        }
        destroySwapchainResources();
        destroyOffscreenResources();
        for (auto semaphore : imageAvailable)
        {
            device.destroySemaphore(semaphore);
        }
        for (const auto &frame : frameSlots)
        {
            device.destroyFence(frame.fence);
            if (frame.commandBuffer)
            {
                device.freeCommandBuffers(manager.getCommandPool(), frame.commandBuffer);
            }
        }
    }
} // namespace rmRenderer
