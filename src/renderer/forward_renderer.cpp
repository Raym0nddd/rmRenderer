#include "vulkan_manager.hpp"
#include "macro.hpp"
#include "renderer/forward_renderer.hpp"
#include "upload_manager.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"

#include <GLFW/glfw3.h>

#include <array>
#include <cstring>

struct RenderablePushConstants
{
    glm::mat4 model;
    uint32_t materialIndex; // index into the global material table, -1 if not used
};

struct UBOData // std140 compliant
{
    glm::vec3 cameraPos;
    alignas(16) glm::mat4 view;
    alignas(16) glm::mat4 proj;
    alignas(16) uint32_t iblPrefilterMipLevels;
};

struct SkyboxPushConstants
{
    glm::mat4 invView;
    glm::mat4 invProjection;
};

RenderablePushConstants pushConstants{};
UBOData uboData{};

namespace rmRenderer
{
    void ForwardRenderer::setup()
    {
        // set up for basic vulkan objects
        Renderer::setup();

        RM_ASSERT(renderSceneInput.vertexBuffer, "ForwardRenderer requires a valid scene vertex buffer.");
        RM_ASSERT(renderSceneInput.indexBuffer, "ForwardRenderer requires a valid scene index buffer.");
        RM_ASSERT(renderSceneInput.materialTableBuffer, "ForwardRenderer requires a valid scene material table buffer.");

        auto extent = VulkanManager::getInstance().getSwapchainExtent();
        camera = Camera(glm::radians(60.0f), static_cast<float>(extent.width) / extent.height, 0.1f, 80.0f)
                     .setPosition(glm::vec3(0.0f, 5.0f, 18.0f))
                     .setTarget(glm::vec3(0.0f, 4.0f, 0.0f))
                     .setUp(glm::vec3(0.0f, 1.0f, 0.0f))
                     .setMode(Camera::Mode::Free);

        // IBL resources
        ibl.init("assets/studio_small_09_4k.exr");
        RM_ASSERT(ibl.getIBLResource(iblResource), "Failed to get processed IBL resources!");

        // Uniform Buffer - frames in flight
        vk::DeviceSize ubSize = sizeof(UBOData);
        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            UploadManager::createBuffer(
                allocator,
                ubSize,
                vk::BufferUsageFlagBits::eUniformBuffer,
                VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                    VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                    VMA_ALLOCATION_CREATE_MAPPED_BIT,
                VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
                uboHandles[i].buffer,
                uboHandles[i].ubAlloc,
                "Forward.UBO[" + std::to_string(i) + "]");

            // map the uniform buffer once and keep it mapped for the entire duration of the program
            auto res = vmaMapMemory(allocator, uboHandles[i].ubAlloc, &uboHandles[i].mappedPtr);
            VK_CHECK(res);
        }

        // depth image
        auto createDepthResources = [&]()
        {
            vk::Extent2D swapchainExtent = VulkanManager::getInstance().getSwapchainExtent();
            vk::Format depthFormat = vk::Format::eD32Sfloat;
            if (!VulkanManager::getInstance().validateDepthFormat(depthFormat))
            {
                LOG_ERROR("Selected depth format {} is not supported!", vk::to_string(depthFormat));
                RM_DEBUG_BREAK("Selected depth format is not supported");
            }

            vk::ImageCreateInfo imageInfo{};
            imageInfo.setImageType(vk::ImageType::e2D)
                .setFormat(depthFormat)
                .setExtent({swapchainExtent.width, swapchainExtent.height, 1})
                .setMipLevels(1)
                .setArrayLayers(1)
                .setSamples(vk::SampleCountFlagBits::e1)
                .setTiling(vk::ImageTiling::eOptimal)
                .setUsage(vk::ImageUsageFlagBits::eDepthStencilAttachment)
                .setSharingMode(vk::SharingMode::eExclusive)
                .setInitialLayout(vk::ImageLayout::eUndefined);
            VmaAllocationCreateInfo allocInfo{};
            allocInfo.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
            allocInfo.usage = VMA_MEMORY_USAGE_AUTO;
            auto res = vmaCreateImage(
                allocator,
                reinterpret_cast<const VkImageCreateInfo *>(&imageInfo),
                &allocInfo,
                reinterpret_cast<VkImage *>(&depthImage),
                &depthImageAlloc,
                nullptr);
            VK_CHECK(res);
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                depthImage,
                "Forward.Depth.Image");

            vk::ImageViewCreateInfo viewInfo{};
            viewInfo.setImage(depthImage)
                .setViewType(vk::ImageViewType::e2D)
                .setFormat(depthFormat)
                .setSubresourceRange(vk::ImageSubresourceRange{
                    vk::ImageAspectFlagBits::eDepth,
                    0,
                    1,
                    0,
                    1,
                });
            auto [res1, depthImageView] = device.createImageView(viewInfo);
            VK_CHECK(res1);
            this->depthImageView = depthImageView;
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                depthImageView,
                "Forward.Depth.View");
        };
        auto cleanupDepthResources = [&]()
        {
            device.destroyImageView(depthImageView);
            vmaDestroyImage(allocator, depthImage, depthImageAlloc);
        };

        createDepthRescoureCallbackId =
            VulkanManager::getInstance().registerCreateSwapchainCallback(createDepthResources);
        destroyDepthResourceCallbackId =
            VulkanManager::getInstance().registerDestroySwapchainCallback(cleanupDepthResources);
        createDepthResources();

        // decriptor set layout
        createDescriptorSetLayout();

        // descriptor set
        createDescriptorSet();
        
        // IBL descriptor set
        createIBLDescriptorSet();

        // Pipeline
        createGraphicsPipeline();

        // skybox pipeline
        createSkyboxPipeline();
    }

    void ForwardRenderer::recordCmd(vk::CommandBuffer commandBuffer, uint32_t imageIndex)
    {
        static vk::Extent2D swapchainExtent;
        auto res = commandBuffer.reset();
        VK_CHECK(res);

        vk::CommandBufferBeginInfo beginInfo{};
        res = commandBuffer.begin(beginInfo);
        VK_CHECK(res);

        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        const std::string frameLabelName =
            "Frame[" + std::to_string(currentFrame) + "].SwapchainImage[" + std::to_string(imageIndex) + "]";
        debugUtils.beginCommandLabel(commandBuffer, frameLabelName, DebugLabelColor::Frame);

        // 0. Update per-frame shadow data and record shadow passes.
        shadowResources.updateFrameShadowData(
            lightResources.getDirectionalLights(),
            lightResources.getPointLights(),
            lightResources.getSpotLights(),
            camera,
            currentFrame);
        debugUtils.beginCommandLabel(commandBuffer, "Shadow.All", DebugLabelColor::Shadow);
        shadowResources.recordShadowPasses(
            commandBuffer,
            currentFrame,
            lightResources.getDirectionalLights(),
            lightResources.getPointLights(),
            lightResources.getSpotLights(),
            [this](
                vk::CommandBuffer shadowCommandBuffer,
                vk::PipelineLayout shadowPipelineLayout,
                const glm::mat4 &lightViewProj)
            {
                recordShadowCasters(shadowCommandBuffer, shadowPipelineLayout, lightViewProj);
            });
        debugUtils.endCommandLabel(commandBuffer);

        // 1. update ubo data & swapchain extent of current frame
        uboData.cameraPos = camera.getPosition();
        uboData.view = camera.getViewMatrix();
        uboData.proj = camera.getProjectionMatrix();
        uboData.iblPrefilterMipLevels = iblResource.prefilteredMapMipLevels;
        memcpy(uboHandles[currentFrame].mappedPtr, &uboData, sizeof(UBOData));
        swapchainExtent = VulkanManager::getInstance().getSwapchainExtent();
        // vmaFlushAllocation(allocator, uboHandles[currentFrame].ubAlloc, 0, sizeof(UBO));

        // 2. barrier before rendering (color and depth attachment)
        std::array<vk::ImageMemoryBarrier2, 2> preRenderBarriers{};
        preRenderBarriers[0]
            .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(vk::AccessFlagBits2::eNone)
            .setDstStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setDstAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
            .setOldLayout(vk::ImageLayout::eUndefined)
            .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setImage(swapchainImages[imageIndex])
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eColor,
                0,
                1,
                0,
                1,
            });
        preRenderBarriers[1]
            .setSrcStageMask(vk::PipelineStageFlagBits2::eNone)
            .setSrcAccessMask(vk::AccessFlagBits2::eNone)
            .setDstStageMask(vk::PipelineStageFlagBits2::eEarlyFragmentTests)
            .setDstAccessMask(vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
            .setOldLayout(vk::ImageLayout::eUndefined)
            .setNewLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
            .setImage(depthImage)
            .setSubresourceRange(vk::ImageSubresourceRange{
                vk::ImageAspectFlagBits::eDepth,
                0,
                1,
                0,
                1,
            });
        vk::DependencyInfo depPreRender{};
        depPreRender.setImageMemoryBarriers(preRenderBarriers)
            .setImageMemoryBarrierCount(static_cast<uint32_t>(preRenderBarriers.size()));
        commandBuffer.pipelineBarrier2(depPreRender);

        // 3. start dynamic rendering
        vk::RenderingAttachmentInfo colorAttachment{};
        colorAttachment.setImageView(swapchainImageViews[imageIndex])
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eStore)
            .setClearValue(vk::ClearValue().setColor(std::array<float, 4>{0.7765f, 0.9608f, 0.9059f, 1.0f}));
        vk::RenderingAttachmentInfo depthAttachment{};
        depthAttachment.setImageView(depthImageView)
            .setImageLayout(vk::ImageLayout::eDepthStencilAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eDontCare)
            .setClearValue(vk::ClearValue().setDepthStencil({1.0f, 0}));
        vk::RenderingInfo renderingInfo{};
        renderingInfo.setRenderArea(vk::Rect2D{{0, 0}, {swapchainExtent.width, swapchainExtent.height}})
            .setLayerCount(1)
            .setColorAttachments(colorAttachment)
            .setPDepthAttachment(&depthAttachment);
        debugUtils.beginCommandLabel(commandBuffer, "Forward.Main", DebugLabelColor::Forward);
        commandBuffer.beginRendering(renderingInfo);

        // 4. set dynamic state and bind pipeline, vertex/index buffers, descriptor sets
        vk::Viewport viewport{};
        viewport.setX(0.0f)
            .setY(0.0f)
            .setWidth(static_cast<float>(swapchainExtent.width))
            .setHeight(static_cast<float>(swapchainExtent.height))
            .setMinDepth(0.0f)
            .setMaxDepth(1.0f);
        commandBuffer.setViewport(0, viewport);
        vk::Rect2D scissor{};
        scissor.setOffset({0, 0})
            .setExtent({swapchainExtent.width, swapchainExtent.height});
        commandBuffer.setScissor(0, scissor);

        debugUtils.beginCommandLabel(commandBuffer, "Forward.Opaque", DebugLabelColor::Forward);
        commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline_rect);
        commandBuffer.bindVertexBuffers(0, renderSceneInput.vertexBuffer, vk::DeviceSize{0});
        commandBuffer.bindIndexBuffer(renderSceneInput.indexBuffer, 0, renderSceneInput.indexType);

        // 5. bind global tables, IBL, light and shadow descriptor sets
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 1, globalDescriptorSet, {});
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 2, iblDescriptorSet, {});
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 3, lightResources.getDescriptorSet(), {});
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 4, shadowResources.getDescriptorSet(currentFrame), {});

        // 6. draw every visible renderable with LOD 0 until LOD selection is introduced
        for (const Renderable &renderable : renderSceneInput.renderables)
        {
            if (!renderable.visible || renderable.mesh >= renderSceneInput.meshes.size())
            {
                continue;
            }

            const Mesh &mesh = renderSceneInput.meshes[renderable.mesh];
            if (mesh.lodCount == 0 || mesh.firstLod >= renderSceneInput.meshLods.size())
            {
                continue;
            }
            const MeshLod &lod = renderSceneInput.meshLods[mesh.firstLod];

            // 6.1 bind ubo descriptor set for current frame
            commandBuffer.bindDescriptorSets(
                vk::PipelineBindPoint::eGraphics, 
                pipelineLayout_rect, 0, 
                uboHandles[currentFrame].descriptorSet, 
                {});

            pushConstants.model = renderable.worldTransform;
            for (uint32_t submeshOffset = 0; submeshOffset < lod.submeshCount; ++submeshOffset)
            {
                const uint32_t submeshIndex = lod.firstSubmesh + submeshOffset;
                if (submeshIndex >= renderSceneInput.submeshes.size())
                {
                    continue;
                }

                const Submesh &submesh = renderSceneInput.submeshes[submeshIndex];

                // 6.2 push constants for current renderable and submesh
                pushConstants.materialIndex = submesh.materialIndex;
                commandBuffer.pushConstants(
                    pipelineLayout_rect, 
                    vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 
                    0, 
                    sizeof(RenderablePushConstants), 
                    &pushConstants);

                // 6.3 draw indexed for current submesh
                commandBuffer.drawIndexed(
                    submesh.indexCount,
                    1,
                    submesh.firstIndex,
                    submesh.vertexOffset,
                    0);
            }
        }
        debugUtils.endCommandLabel(commandBuffer);

        // 7. skybox pipeline rendering
        debugUtils.beginCommandLabel(commandBuffer, "Forward.Skybox", DebugLabelColor::Skybox);
        commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, skyboxPipeline);

        SkyboxPushConstants skyboxPushConstants{};
        skyboxPushConstants.invView = glm::inverse(camera.getViewMatrix());
        skyboxPushConstants.invProjection = glm::inverse(camera.getProjectionMatrix());
        commandBuffer.pushConstants(
            skyboxPipelineLayout,
            vk::ShaderStageFlagBits::eFragment,
            0,
            sizeof(SkyboxPushConstants),
            &skyboxPushConstants);

        commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            skyboxPipelineLayout,
            0,
            skyboxDescriptorSet,
            {});
        commandBuffer.draw(3, 1, 0, 0);
        debugUtils.endCommandLabel(commandBuffer);

        // 8. end dynamic rendering and set Present Barrier
        commandBuffer.endRendering();
        debugUtils.endCommandLabel(commandBuffer);
        std::array<vk::ImageMemoryBarrier2, 1> postRenderBarriers{};
        postRenderBarriers[0].setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput).setSrcAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite).setDstStageMask(vk::PipelineStageFlagBits2::eNone).setDstAccessMask(vk::AccessFlagBits2::eNone).setOldLayout(vk::ImageLayout::eColorAttachmentOptimal).setNewLayout(vk::ImageLayout::ePresentSrcKHR).setImage(swapchainImages[imageIndex]).setSubresourceRange(vk::ImageSubresourceRange{
            vk::ImageAspectFlagBits::eColor,
            0,
            1,
            0,
            1,
        });
        vk::DependencyInfo depPostRender{};
        depPostRender.setImageMemoryBarriers(postRenderBarriers)
            .setImageMemoryBarrierCount(static_cast<uint32_t>(postRenderBarriers.size()));
        commandBuffer.pipelineBarrier2(depPostRender);
        debugUtils.endCommandLabel(commandBuffer);

        res = commandBuffer.end();
        VK_CHECK(res);
    }

    void ForwardRenderer::drawFrame()
    {
        // calculate delta time for camera update
        static float lastFrameTime = 0.0f;
        float currentFrameTime = static_cast<float>(glfwGetTime());
        float deltaTime = currentFrameTime - lastFrameTime;
        lastFrameTime = currentFrameTime;

        Renderer::drawFrame();

        // update camera
        camera.update(deltaTime);
    }

    void ForwardRenderer::cleanup()
    {
        VulkanManager::getInstance().waitIdle();

        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            vmaUnmapMemory(allocator, uboHandles[i].ubAlloc);
            vmaDestroyBuffer(allocator, uboHandles[i].buffer, uboHandles[i].ubAlloc);
        }

        if (depthImage)
        {
            device.destroyImageView(depthImageView);
            vmaDestroyImage(allocator, depthImage, depthImageAlloc);
        }

        device.destroyShaderModule(forward_vert);
        device.destroyShaderModule(forward_frag);

        device.destroyPipeline(skyboxPipeline);
        device.destroyPipelineLayout(skyboxPipelineLayout);
        device.destroyDescriptorPool(skyboxDescriptorPool);
        device.destroyDescriptorSetLayout(skyboxDescriptorSetLayout);

        device.destroyPipeline(pipeline_rect);
        device.destroyPipelineLayout(pipelineLayout_rect);
        device.destroyDescriptorPool(uboDescriptorPool);
        device.destroyDescriptorSetLayout(uboDescriptorSetLayout);
        device.destroyDescriptorPool(globalDescriptorPool);
        device.destroyDescriptorSetLayout(globalDescriptorSetLayout);
        device.destroyDescriptorPool(iblDescriptorPool);
        device.destroyDescriptorSetLayout(iblDescriptorSetLayout);
        ibl.cleanup();

        // unregister callbacks
        VulkanManager::getInstance().unregisterCreateSwapchainCallback(createDepthRescoureCallbackId);
        VulkanManager::getInstance().unregisterDestroySwapchainCallback(destroyDepthResourceCallbackId);

        Renderer::cleanup();
    }

    void ForwardRenderer::createDescriptorSetLayout()
    {
        // 1. global descriptor set layout (material, texture, sampler)
        std::array<vk::DescriptorBindingFlags, 3> bindingFlags{};
        bindingFlags.fill(vk::DescriptorBindingFlagBits::ePartiallyBound);
        vk::DescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsCreateInfo{};
        bindingFlagsCreateInfo.setBindingCount(static_cast<uint32_t>(bindingFlags.size()))
            .setBindingFlags(bindingFlags);

        // 1.1. for global material table
        vk::DescriptorSetLayoutBinding materialTableLayoutBinding{};
        materialTableLayoutBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        // 1.2. for global texture table
        vk::DescriptorSetLayoutBinding textureTableLayoutBinding{};
        textureTableLayoutBinding.setBinding(1)
            .setDescriptorType(vk::DescriptorType::eSampledImage)
            .setDescriptorCount(MaxTextureTableSize)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        // 1.3. for global sampler table
        vk::DescriptorSetLayoutBinding samplerTableLayoutBinding{};
        samplerTableLayoutBinding.setBinding(2)
            .setDescriptorType(vk::DescriptorType::eSampler)
            .setDescriptorCount(MaxSamplerTableSize)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        std::vector<vk::DescriptorSetLayoutBinding> bindings = {
            materialTableLayoutBinding,
            textureTableLayoutBinding,
            samplerTableLayoutBinding};
        vk::DescriptorSetLayoutCreateInfo globalLayoutInfo{};
        globalLayoutInfo.setBindings(bindings)
            .setBindingCount(3)
            .setPNext(&bindingFlagsCreateInfo);
        auto [res1, globalDescriptorSetLayout] = device.createDescriptorSetLayout(globalLayoutInfo);
        VK_CHECK(res1);
        this->globalDescriptorSetLayout = globalDescriptorSetLayout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            globalDescriptorSetLayout,
            "Forward.Global.DescriptorSetLayout");

        // 2. for per-frame UBO( camera, lights, etc. )
        vk::DescriptorSetLayoutBinding uboLayoutBinding{};
        uboLayoutBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eUniformBuffer)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(uboLayoutBinding)
            .setBindingCount(1);

        auto [res2, uboDescriptorSetLayout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(res2);
        this->uboDescriptorSetLayout = uboDescriptorSetLayout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            uboDescriptorSetLayout,
            "Forward.UBO.DescriptorSetLayout");

        // 3. IBL descriptor set layout for forward shading
        vk::DescriptorSetLayoutBinding irradianceMapBinding{};
        irradianceMapBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutBinding prefilterMapBinding{};
        prefilterMapBinding.setBinding(1)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutBinding brdfLUTBinding{};
        brdfLUTBinding.setBinding(2)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        std::array<vk::DescriptorSetLayoutBinding, 3> iblBindings = {
            irradianceMapBinding,
            prefilterMapBinding,
            brdfLUTBinding,
        };
        vk::DescriptorSetLayoutCreateInfo iblLayoutInfo{};
        iblLayoutInfo.setBindings(iblBindings);

        auto [res3, iblDescriptorSetLayout] = device.createDescriptorSetLayout(iblLayoutInfo);
        VK_CHECK(res3);
        this->iblDescriptorSetLayout = iblDescriptorSetLayout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            iblDescriptorSetLayout,
            "Forward.IBL.DescriptorSetLayout");
    }

    void ForwardRenderer::createDescriptorSet()
    {
        // 1. three for global material/texture/sampler tables
        std::vector<vk::DescriptorPoolSize> globalPoolSize{};
        globalPoolSize.push_back(vk::DescriptorPoolSize{}
                                     .setType(vk::DescriptorType::eStorageBuffer)
                                     .setDescriptorCount(1)); // global material table
        globalPoolSize.push_back(vk::DescriptorPoolSize{}
                                     .setType(vk::DescriptorType::eSampledImage)
                                     .setDescriptorCount(MaxTextureTableSize)); // global texture table
        globalPoolSize.push_back(vk::DescriptorPoolSize{}
                                     .setType(vk::DescriptorType::eSampler)
                                     .setDescriptorCount(MaxSamplerTableSize)); // global sampler table

        vk::DescriptorPoolCreateInfo globalPoolInfo{};
        globalPoolInfo.setPoolSizes(globalPoolSize)
            .setMaxSets(1); // global one
        auto [res3, globalDescriptorPool] = device.createDescriptorPool(globalPoolInfo);
        VK_CHECK(res3);
        this->globalDescriptorPool = globalDescriptorPool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            globalDescriptorPool,
            "Forward.Global.DescriptorPool");

        vk::DescriptorSetAllocateInfo allocInfoGlobal{};
        allocInfoGlobal.setDescriptorPool(globalDescriptorPool)
            .setSetLayouts(globalDescriptorSetLayout)
            .setDescriptorSetCount(1);
        auto [res4, globalDescriptorSet] = device.allocateDescriptorSets(allocInfoGlobal);
        VK_CHECK(res4);
        this->globalDescriptorSet = globalDescriptorSet[0];
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            this->globalDescriptorSet,
            "Forward.Global.DescriptorSet");

        // 1.1 write global material table
        vk::DescriptorBufferInfo bufferInfo{};
        bufferInfo.setBuffer(renderSceneInput.materialTableBuffer)
            .setOffset(0)
            .setRange(renderSceneInput.materialTableBufferSize);
        vk::WriteDescriptorSet descriptorWrite{};
        descriptorWrite.setDstSet(this->globalDescriptorSet)
            .setDstBinding(0) // binding 0 for global material table
            .setDstArrayElement(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setBufferInfo(bufferInfo);
        device.updateDescriptorSets(descriptorWrite, {});

        // 1.2 write global texture table
        RM_ASSERT(renderSceneInput.images.size() <= MaxTextureTableSize, "Scene textures exceed the global texture table capacity.");
        for (uint32_t i = 0; i < renderSceneInput.images.size(); i++)
        {
            vk::DescriptorImageInfo imageInfo{};
            imageInfo.setImageView(renderSceneInput.images[i].imageView)
                .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
            vk::WriteDescriptorSet descriptorWrite{};
            descriptorWrite.setDstSet(this->globalDescriptorSet)
                .setDstBinding(1) // binding 1 for global texture table
                .setDstArrayElement(i)
                .setDescriptorType(vk::DescriptorType::eSampledImage)
                .setImageInfo(imageInfo);
            device.updateDescriptorSets(descriptorWrite, {});
        }

        // 1.3 write global sampler table
        RM_ASSERT(renderSceneInput.samplers.size() <= MaxSamplerTableSize, "Scene samplers exceed the global sampler table capacity.");
        vk::DescriptorImageInfo samplerInfo{};
        for (uint32_t i = 0; i < renderSceneInput.samplers.size(); i++)
        {
            samplerInfo.setSampler(renderSceneInput.samplers[i].sampler);
            vk::WriteDescriptorSet descriptorWrite{};
            descriptorWrite.setDstSet(this->globalDescriptorSet)
                .setDstBinding(2) // binding 2 for global sampler table
                .setDstArrayElement(i)
                .setDescriptorType(vk::DescriptorType::eSampler)
                .setImageInfo(samplerInfo);
            device.updateDescriptorSets(descriptorWrite, {});
        }

        // 2.each one for per-frame UBO, totally MaxFramesInFlight
        vk::DescriptorPoolSize uboPoolSize{};
        uboPoolSize.setType(vk::DescriptorType::eUniformBuffer)
            .setDescriptorCount(MaxFramesInFlight);

        vk::DescriptorPoolCreateInfo uboPoolInfo{};
        uboPoolInfo.setPoolSizes(uboPoolSize)
            .setMaxSets(MaxFramesInFlight);

        auto [res5, uboDescriptorPool] = device.createDescriptorPool(uboPoolInfo);
        VK_CHECK(res5);
        this->uboDescriptorPool = uboDescriptorPool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            uboDescriptorPool,
            "Forward.UBO.DescriptorPool");

        std::vector<vk::DescriptorSetLayout> setLayouts(MaxFramesInFlight, uboDescriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocInfoDS{};
        allocInfoDS.setDescriptorPool(uboDescriptorPool)
            .setSetLayouts(setLayouts)
            .setDescriptorSetCount(MaxFramesInFlight);
        auto [res6, descriptorSets] = device.allocateDescriptorSets(allocInfoDS);
        VK_CHECK(res6);
        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            uboHandles[i].descriptorSet = descriptorSets[i];
            VulkanManager::getInstance().getDebugUtils().setObjectName(
                descriptorSets[i],
                "Forward.UBO.DescriptorSet[" + std::to_string(i) + "]");

            vk::DescriptorBufferInfo bufferInfo{};
            bufferInfo.setBuffer(uboHandles[i].buffer)
                .setOffset(0)
                .setRange(sizeof(UBOData));
            vk::WriteDescriptorSet descriptorWrite{};
            descriptorWrite.setDstSet(uboHandles[i].descriptorSet)
                .setDstBinding(0)
                .setDstArrayElement(0)
                .setDescriptorType(vk::DescriptorType::eUniformBuffer)
                .setBufferInfo(bufferInfo);
            device.updateDescriptorSets(descriptorWrite, {});
        }
    }

    bool ForwardRenderer::createIBLDescriptorSet()
    {
        if (!iblResource.irradianceMap.imageView ||
            !iblResource.prefilteredMap.imageView ||
            !iblResource.brdfLUT.imageView ||
            !iblResource.cubeSampler ||
            !iblResource.brdfLUTSampler)
        {
            LOG_ERROR("Invalid IBL resources for forward renderer descriptor set!");
            return false;
        }

        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(3);

        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize)
            .setMaxSets(1);

        auto [poolRes, descriptorPool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(poolRes);
        iblDescriptorPool = descriptorPool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            iblDescriptorPool,
            "Forward.IBL.DescriptorPool");

        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(iblDescriptorPool)
            .setSetLayouts(iblDescriptorSetLayout)
            .setDescriptorSetCount(1);

        auto [allocRes, descriptorSets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        iblDescriptorSet = descriptorSets[0];
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            iblDescriptorSet,
            "Forward.IBL.DescriptorSet");

        std::array<vk::DescriptorImageInfo, 3> imageInfos{};
        imageInfos[0].setSampler(iblResource.cubeSampler)
            .setImageView(iblResource.irradianceMap.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
        imageInfos[1].setSampler(iblResource.cubeSampler)
            .setImageView(iblResource.prefilteredMap.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
        imageInfos[2].setSampler(iblResource.brdfLUTSampler)
            .setImageView(iblResource.brdfLUT.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

        std::array<vk::WriteDescriptorSet, 3> descriptorWrites{};
        for (uint32_t i = 0; i < descriptorWrites.size(); ++i)
        {
            descriptorWrites[i].setDstSet(iblDescriptorSet)
                .setDstBinding(i)
                .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
                .setImageInfo(imageInfos[i]);
        }

        device.updateDescriptorSets(descriptorWrites, {});
        return true;
    }

    void ForwardRenderer::createGraphicsPipeline()
    {
        // shader modules
        forward_vert = VulkanManager::getInstance().createShaderModule("shaders/pbr_forward.vert");
        forward_frag = VulkanManager::getInstance().createShaderModule("shaders/pbr_forward.frag");

        // pipeline layout
        vk::PipelineLayoutCreateInfo pipelineLayoutInfo{};
        vk::DescriptorSetLayout setLayouts[] = {
            uboDescriptorSetLayout,
            globalDescriptorSetLayout,
            iblDescriptorSetLayout,
            lightResources.getDescriptorSetLayout(),
            shadowResources.getDescriptorSetLayout(),
        };
        vk::PushConstantRange renderablePushConstantRange{};
        renderablePushConstantRange.setStageFlags(vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(RenderablePushConstants));
        pipelineLayoutInfo.setSetLayoutCount(static_cast<uint32_t>(sizeof(setLayouts) / sizeof(setLayouts[0])))
            .setSetLayouts(setLayouts)
            .setPushConstantRangeCount(1)
            .setPPushConstantRanges(&renderablePushConstantRange);

        auto [res, pipelineLayout] = device.createPipelineLayout(pipelineLayoutInfo);
        VK_CHECK(res);
        this->pipelineLayout_rect = pipelineLayout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            pipelineLayout_rect,
            "Forward.PipelineLayout");

        // pipeline
        std::vector<vk::PipelineShaderStageCreateInfo> shaderStages(2);
        shaderStages[0].setStage(vk::ShaderStageFlagBits::eVertex).setModule(forward_vert).setPName("main");
        shaderStages[1].setStage(vk::ShaderStageFlagBits::eFragment).setModule(forward_frag).setPName("main");

        // pipeline-vertex
        vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
        vk::VertexInputBindingDescription bindingDescription{};
        bindingDescription.setBinding(0)
            .setStride(sizeof(Vertex))
            .setInputRate(vk::VertexInputRate::eVertex);
        std::array<vk::VertexInputAttributeDescription, 4> attributeDescriptions{};
        attributeDescriptions[0].setBinding(0).setLocation(0).setFormat(vk::Format::eR32G32B32Sfloat).setOffset(offsetof(Vertex, position));
        attributeDescriptions[1].setBinding(0).setLocation(1).setFormat(vk::Format::eR32G32B32Sfloat).setOffset(offsetof(Vertex, normal));
        attributeDescriptions[2].setBinding(0).setLocation(2).setFormat(vk::Format::eR32G32Sfloat).setOffset(offsetof(Vertex, texCoord));
        attributeDescriptions[3].setBinding(0).setLocation(3).setFormat(vk::Format::eR32G32B32A32Sfloat).setOffset(offsetof(Vertex, tangent));
        vertexInputInfo.setVertexBindingDescriptions(bindingDescription)
            .setVertexAttributeDescriptions(attributeDescriptions);

        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.setTopology(vk::PrimitiveTopology::eTriangleList)
            .setPrimitiveRestartEnable(false);

        // pipeline-dynamic-state
        vk::PipelineDynamicStateCreateInfo dynamicState{};
        std::array<vk::DynamicState, 2> dynamicStates = {
            vk::DynamicState::eViewport,
            vk::DynamicState::eScissor,
        };
        dynamicState.setDynamicStates(dynamicStates);

        // pipeline-viewport
        vk::PipelineViewportStateCreateInfo viewportState{};
        viewportState.setViewportCount(1)
            .setScissorCount(1);

        // pipeline-rasterization
        vk::PipelineRasterizationStateCreateInfo rasterizer{};
        rasterizer.setDepthClampEnable(false)
            .setRasterizerDiscardEnable(false)
            .setPolygonMode(vk::PolygonMode::eFill)
            .setCullMode(vk::CullModeFlagBits::eNone)
            .setFrontFace(vk::FrontFace::eCounterClockwise)
            .setDepthBiasEnable(false)
            .setLineWidth(1.0f);

        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setSampleShadingEnable(false)
            .setRasterizationSamples(vk::SampleCountFlagBits::e1);

        // pipeline-depth-stencil
        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(true)
            .setDepthCompareOp(vk::CompareOp::eLess)
            .setDepthBoundsTestEnable(false)
            .setStencilTestEnable(false);

        vk::PipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment.setColorWriteMask(
                                vk::ColorComponentFlagBits::eR |
                                vk::ColorComponentFlagBits::eG |
                                vk::ColorComponentFlagBits::eB |
                                vk::ColorComponentFlagBits::eA)
            .setBlendEnable(false);

        vk::PipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.setLogicOpEnable(false)
            .setLogicOp(vk::LogicOp::eCopy)
            .setAttachments(colorBlendAttachment)
            .setBlendConstants({0.0f, 0.0f, 0.0f, 0.0f});

        // dynamic rendering info
        vk::PipelineRenderingCreateInfo renderingInfo{};
        vk::Format swapchainImageFormat[] = {VulkanManager::getInstance().getSwapchainImageFormat()};
        renderingInfo.setColorAttachmentFormats(swapchainImageFormat)
            .setDepthAttachmentFormat(vk::Format::eD32Sfloat);

        vk::GraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.setStages(shaderStages)
            .setPVertexInputState(&vertexInputInfo)
            .setPInputAssemblyState(&inputAssembly)
            .setPViewportState(&viewportState)
            .setPRasterizationState(&rasterizer)
            .setPMultisampleState(&multisampling)
            .setPDepthStencilState(&depthStencil)
            .setPColorBlendState(&colorBlending)
            .setPDynamicState(&dynamicState)
            .setLayout(pipelineLayout_rect)
            .setPNext(&renderingInfo);

        auto [res1, pipeline] = device.createGraphicsPipeline(VK_NULL_HANDLE, pipelineInfo);
        VK_CHECK(res1);
        this->pipeline_rect = pipeline;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            pipeline_rect,
            "Forward.Pipeline");
    }

    void ForwardRenderer::recordShadowCasters(
        vk::CommandBuffer commandBuffer,
        vk::PipelineLayout shadowPipelineLayout,
        const glm::mat4 &lightViewProj)
    {
        commandBuffer.bindVertexBuffers(0, renderSceneInput.vertexBuffer, vk::DeviceSize{0});
        commandBuffer.bindIndexBuffer(renderSceneInput.indexBuffer, 0, renderSceneInput.indexType);

        for (const Renderable &renderable : renderSceneInput.renderables)
        {
            if (!renderable.visible || !renderable.castsShadow || renderable.mesh >= renderSceneInput.meshes.size())
            {
                continue;
            }

            const Mesh &mesh = renderSceneInput.meshes[renderable.mesh];
            if (mesh.lodCount == 0 || mesh.firstLod >= renderSceneInput.meshLods.size())
            {
                continue;
            }
            const MeshLod &lod = renderSceneInput.meshLods[mesh.firstLod];

            ShadowPassPushConstants shadowPushConstants{};
            shadowPushConstants.model = renderable.worldTransform;
            shadowPushConstants.lightViewProj = lightViewProj;
            commandBuffer.pushConstants(
                shadowPipelineLayout,
                vk::ShaderStageFlagBits::eVertex,
                0,
                sizeof(ShadowPassPushConstants),
                &shadowPushConstants);

            for (uint32_t submeshOffset = 0; submeshOffset < lod.submeshCount; ++submeshOffset)
            {
                const uint32_t submeshIndex = lod.firstSubmesh + submeshOffset;
                if (submeshIndex >= renderSceneInput.submeshes.size())
                {
                    continue;
                }
                const Submesh &submesh = renderSceneInput.submeshes[submeshIndex];
                commandBuffer.drawIndexed(
                    submesh.indexCount,
                    1,
                    submesh.firstIndex,
                    submesh.vertexOffset,
                    0);
            }
        }
    }

    void ForwardRenderer::createSkyboxPipeline()
    {
        // 1. create sky box descriptor set layout
        vk::DescriptorSetLayoutBinding skyboxTextureBinding{};
        skyboxTextureBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        vk::DescriptorSetLayoutCreateInfo descriptorSetLayoutInfo{};
        descriptorSetLayoutInfo.setBindings(skyboxTextureBinding);

        auto [layoutRes, descriptorSetLayout] = device.createDescriptorSetLayout(descriptorSetLayoutInfo);
        VK_CHECK(layoutRes);
        skyboxDescriptorSetLayout = descriptorSetLayout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            skyboxDescriptorSetLayout,
            "Forward.Skybox.DescriptorSetLayout");

        // 2. create sky box decriptor pool and descriptor set, and write IBL resources
        if (!iblResource.environmentCubemap.imageView || !iblResource.cubeSampler)
        {
            LOG_ERROR("Invalid IBL environment cubemap resources for skybox!");
            return;
        }

        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eCombinedImageSampler)
            .setDescriptorCount(1);

        vk::DescriptorPoolCreateInfo descriptorPoolInfo{};
        descriptorPoolInfo.setPoolSizes(poolSize)
            .setMaxSets(1);

        auto [poolRes, descriptorPool] = device.createDescriptorPool(descriptorPoolInfo);
        VK_CHECK(poolRes);
        skyboxDescriptorPool = descriptorPool;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            skyboxDescriptorPool,
            "Forward.Skybox.DescriptorPool");

        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(skyboxDescriptorPool)
            .setSetLayouts(skyboxDescriptorSetLayout)
            .setDescriptorSetCount(1);

        auto [allocRes, descriptorSets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        skyboxDescriptorSet = descriptorSets[0];
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            skyboxDescriptorSet,
            "Forward.Skybox.DescriptorSet");

        vk::DescriptorImageInfo imageInfo{};    // write descriptor for sky box cubemap
        imageInfo.setSampler(iblResource.cubeSampler)
            .setImageView(iblResource.environmentCubemap.imageView)
            .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

        vk::WriteDescriptorSet descriptorWrite{};
        descriptorWrite.setDstSet(skyboxDescriptorSet)
            .setDstBinding(0)
            .setDescriptorType(vk::DescriptorType::eCombinedImageSampler)
            .setImageInfo(imageInfo);
        device.updateDescriptorSets(descriptorWrite, {});

        // 3. create sky box pipeline layout and pipeline
        vk::PushConstantRange pushConstantRange{};
        pushConstantRange.setStageFlags(vk::ShaderStageFlagBits::eFragment)
            .setOffset(0)
            .setSize(sizeof(SkyboxPushConstants));

        vk::PipelineLayoutCreateInfo pipelineLayoutInfo{};
        pipelineLayoutInfo.setSetLayouts(skyboxDescriptorSetLayout)
            .setPushConstantRangeCount(1)
            .setPPushConstantRanges(&pushConstantRange);

        auto [pipelineLayoutRes, pipelineLayout] = device.createPipelineLayout(pipelineLayoutInfo);
        VK_CHECK(pipelineLayoutRes);
        skyboxPipelineLayout = pipelineLayout;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            skyboxPipelineLayout,
            "Forward.Skybox.PipelineLayout");

        vk::ShaderModule skyboxVert = VulkanManager::getInstance().createShaderModule("shaders/fullscreen_triangle.vert");
        vk::ShaderModule skyboxFrag = VulkanManager::getInstance().createShaderModule("shaders/sky_box.frag");

        std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};
        shaderStages[0].setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(skyboxVert)
            .setPName("main");
        shaderStages[1].setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(skyboxFrag)
            .setPName("main");

        vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};

        vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.setTopology(vk::PrimitiveTopology::eTriangleList)
            .setPrimitiveRestartEnable(false);

        std::array<vk::DynamicState, 2> dynamicStates = {
            vk::DynamicState::eViewport,
            vk::DynamicState::eScissor,
        };
        vk::PipelineDynamicStateCreateInfo dynamicState{};
        dynamicState.setDynamicStates(dynamicStates);

        vk::PipelineViewportStateCreateInfo viewportState{};
        viewportState.setViewportCount(1)
            .setScissorCount(1);

        vk::PipelineRasterizationStateCreateInfo rasterizer{};
        rasterizer.setDepthClampEnable(false)
            .setRasterizerDiscardEnable(false)
            .setPolygonMode(vk::PolygonMode::eFill)
            .setCullMode(vk::CullModeFlagBits::eNone)
            .setFrontFace(vk::FrontFace::eCounterClockwise)
            .setDepthBiasEnable(false)
            .setLineWidth(1.0f);

        vk::PipelineMultisampleStateCreateInfo multisampling{};
        multisampling.setSampleShadingEnable(false)
            .setRasterizationSamples(vk::SampleCountFlagBits::e1);

        vk::PipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.setDepthTestEnable(true)
            .setDepthWriteEnable(false)
            .setDepthCompareOp(vk::CompareOp::eLessOrEqual)
            .setDepthBoundsTestEnable(false)
            .setStencilTestEnable(false);

        vk::PipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment.setColorWriteMask(
                                vk::ColorComponentFlagBits::eR |
                                vk::ColorComponentFlagBits::eG |
                                vk::ColorComponentFlagBits::eB |
                                vk::ColorComponentFlagBits::eA)
            .setBlendEnable(false);

        vk::PipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.setLogicOpEnable(false)
            .setLogicOp(vk::LogicOp::eCopy)
            .setAttachments(colorBlendAttachment)
            .setBlendConstants({0.0f, 0.0f, 0.0f, 0.0f});

        // dynamic rendering info
        vk::PipelineRenderingCreateInfo renderingInfo{};
        vk::Format swapchainImageFormat[] = {VulkanManager::getInstance().getSwapchainImageFormat()};
        renderingInfo.setColorAttachmentFormats(swapchainImageFormat)
            .setDepthAttachmentFormat(vk::Format::eD32Sfloat);

        vk::GraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.setStages(shaderStages)
            .setPVertexInputState(&vertexInputInfo)
            .setPInputAssemblyState(&inputAssembly)
            .setPViewportState(&viewportState)
            .setPRasterizationState(&rasterizer)
            .setPMultisampleState(&multisampling)
            .setPDepthStencilState(&depthStencil)
            .setPColorBlendState(&colorBlending)
            .setPDynamicState(&dynamicState)
            .setLayout(skyboxPipelineLayout)
            .setPNext(&renderingInfo);

        auto [pipelineRes, pipeline] = device.createGraphicsPipeline(VK_NULL_HANDLE, pipelineInfo);
        VK_CHECK(pipelineRes);
        skyboxPipeline = pipeline;
        VulkanManager::getInstance().getDebugUtils().setObjectName(
            skyboxPipeline,
            "Forward.Skybox.Pipeline");

        device.destroyShaderModule(skyboxVert);
        device.destroyShaderModule(skyboxFrag);
    }

} // namespace rmRenderer
