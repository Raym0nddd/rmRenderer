#include "vulkan_manager.hpp"
#include "macro.hpp"
#include "renderer/forward_renderer.hpp"

#include <GLFW/glfw3.h>

// vertex data for a rectangle
struct Vertex
{
    float pos[2];
    float color[3];
};
std::array<Vertex, 4> vertices = {
    Vertex{{-0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}},
    Vertex{{0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
    Vertex{{0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
    Vertex{{-0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}},
};
std::array<uint16_t, 6> indices = {
    0,
    1,
    2,
    2,
    3,
    0,
};

struct UBOData
{
    glm::mat4 view;
    glm::mat4 proj;
};

void createBuffer(
    VmaAllocator allocator,
    size_t size,
    vk::BufferUsageFlags usage,
    VmaAllocationCreateFlags flags,
    VmaMemoryUsage memoryUsage,
    vk::Buffer &buffer,
    VmaAllocation &allocation)
{
    vk::BufferCreateInfo bufferInfo{};
    bufferInfo.setSize(size)
        .setUsage(usage)
        .setSharingMode(vk::SharingMode::eExclusive);
    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = memoryUsage;
    allocInfo.flags = flags;
    auto res = vmaCreateBuffer(
        allocator,
        reinterpret_cast<const VkBufferCreateInfo *>(&bufferInfo),
        &allocInfo,
        reinterpret_cast<VkBuffer *>(&buffer),
        &allocation,
        nullptr);
    VK_CHECK(res);
}

void tryMapAndTransferData(
    VmaAllocator allocator,
    VmaAllocation allocation,
    const void *data,
    size_t size)
{
    void *bufferPtr = nullptr;
    auto res = vmaMapMemory(allocator, allocation, &bufferPtr);
    VK_CHECK(res);

    if (!bufferPtr)
        LOG_ERROR("Failed to map memory for data transfer!");

    memcpy(bufferPtr, data, size);
    vmaFlushAllocation(allocator, allocation, 0, size);
    vmaUnmapMemory(allocator, allocation);
}

namespace rmRenderer
{
    void ForwardRenderer::setup()
    {
        // set up for basic vulkan objects
        Renderer::setup();

        auto extent = VulkanManager::getManager().getSwapchainExtent();
        camera = Camera(glm::radians(45.0f), static_cast<float>(extent.width) / extent.height, 0.1f, 100.0f)
                     .setPosition(glm::vec3(0.0f, 0.0f, 2.0f))
                     .setTarget(glm::vec3(0.0f, 0.0f, 0.0f))
                     .setUp(glm::vec3(0.0f, 1.0f, 0.0f));

        // Mesh data
        vk::DeviceSize vbSize = sizeof(vertices[0]) * vertices.size(),
                       ibSize = sizeof(indices[0]) * indices.size(),
                       ubSize = sizeof(UBOData);

        createBuffer(allocator, vbSize,
                     vk::BufferUsageFlagBits::eVertexBuffer,
                     VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                         VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                         VMA_ALLOCATION_CREATE_MAPPED_BIT,
                     VMA_MEMORY_USAGE_AUTO, vertexBuffer, vbAlloc);

        createBuffer(allocator, ibSize,
                     vk::BufferUsageFlagBits::eIndexBuffer,
                     VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                         VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                         VMA_ALLOCATION_CREATE_MAPPED_BIT,
                     VMA_MEMORY_USAGE_AUTO, indexBuffer, ibAlloc);

        tryMapAndTransferData(allocator, vbAlloc, vertices.data(), vbSize);
        tryMapAndTransferData(allocator, ibAlloc, indices.data(), ibSize);

        // Uniform Buffer
        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            createBuffer(allocator, ubSize,
                         vk::BufferUsageFlagBits::eUniformBuffer,
                         VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                             VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                             VMA_ALLOCATION_CREATE_MAPPED_BIT,
                         VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, uboHandles[i].buffer, uboHandles[i].ubAlloc);

            // map the uniform buffer once and keep it mapped for the entire duration of the program
            auto res = vmaMapMemory(allocator, uboHandles[i].ubAlloc, &uboHandles[i].mappedPtr);
            VK_CHECK(res);
        }

        // depth image
        auto createDepthResources = [&]()
        {
            vk::Extent2D swapchainExtent = VulkanManager::getManager().getSwapchainExtent();
            vk::Format depthFormat = vk::Format::eD32Sfloat;
            if (!VulkanManager::getManager().validateDepthFormat(depthFormat))
            {
                LOG_ERROR("Selected depth format {} is not supported!", vk::to_string(depthFormat));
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
        };
        auto cleanupDepthResources = [&]()
        {
            device.destroyImageView(depthImageView);
            vmaDestroyImage(allocator, depthImage, depthImageAlloc);
        };

        createDepthRescoureCallbackId =
            VulkanManager::getManager().registerCreateSwapchainCallback(createDepthResources);
        destroyDepthResourceCallbackId =
            VulkanManager::getManager().registerDestroySwapchainCallback(cleanupDepthResources);
        createDepthResources();

        // decriptor set layout & descriptor set
        vk::DescriptorSetLayoutBinding uboLayoutBinding{};
        uboLayoutBinding.setBinding(0)
            .setDescriptorType(vk::DescriptorType::eUniformBuffer)
            .setDescriptorCount(1)
            .setStageFlags(vk::ShaderStageFlagBits::eVertex);
        vk::DescriptorSetLayoutCreateInfo layoutInfo{};
        layoutInfo.setBindings(uboLayoutBinding);
        auto [res2, descriptorSetLayout] = device.createDescriptorSetLayout(layoutInfo);
        VK_CHECK(res2);
        this->descriptorSetLayout = descriptorSetLayout;

        vk::DescriptorPoolSize poolSize{};
        poolSize.setType(vk::DescriptorType::eUniformBuffer)
            .setDescriptorCount(MaxFramesInFlight);
        vk::DescriptorPoolCreateInfo poolInfo{};
        poolInfo.setPoolSizes(poolSize)
            .setMaxSets(MaxFramesInFlight);
        auto [res3, descriptorPool] = device.createDescriptorPool(poolInfo);
        VK_CHECK(res3);
        this->descriptorPool = descriptorPool;

        std::vector<vk::DescriptorSetLayout> setLayouts(MaxFramesInFlight, descriptorSetLayout);
        vk::DescriptorSetAllocateInfo allocInfoDS{};
        allocInfoDS.setDescriptorPool(descriptorPool)
            .setSetLayouts(setLayouts)
            .setDescriptorSetCount(MaxFramesInFlight);
        auto [res4, descriptorSets] = device.allocateDescriptorSets(allocInfoDS);
        VK_CHECK(res4);
        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            uboHandles[i].descriptorSet = descriptorSets[i];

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

        // Pipeline
        createGraphicsPipeline();
    }

    void ForwardRenderer::recordCmd(vk::CommandBuffer commandBuffer, uint32_t imageIndex)
    {
        static UBOData uboData{};
        static vk::Extent2D swapchainExtent;

        auto res = commandBuffer.reset();
        VK_CHECK(res);

        vk::CommandBufferBeginInfo beginInfo{};
        res = commandBuffer.begin(beginInfo);
        VK_CHECK(res);

        // 0. update ubo data & swapchain extent of current frame
        uboData.view = camera.getViewMatrix();
        uboData.proj = camera.getProjectionMatrix();
        memcpy(uboHandles[currentFrame].mappedPtr, &uboData, sizeof(UBOData));
        swapchainExtent = VulkanManager::getManager().getSwapchainExtent();
        // vmaFlushAllocation(allocator, uboHandles[currentFrame].ubAlloc, 0, sizeof(UBO));

        // 1. barrier before rendering (color and depth attachment)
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

        // 2. start dynamic rendering
        vk::RenderingAttachmentInfo colorAttachment{};
        colorAttachment.setImageView(swapchainImageViews[imageIndex])
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eStore)
            .setClearValue(vk::ClearValue().setColor(std::array<float, 4>{0.12f, 0.16f, 0.24f, 1.0f}));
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
        commandBuffer.beginRendering(renderingInfo);

        // 3. set dynamic state and bind pipeline, vertex/index buffers, descriptor sets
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

        commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline_rect);

        commandBuffer.bindVertexBuffers(0, vertexBuffer, {0});
        commandBuffer.bindIndexBuffer(indexBuffer, 0, vk::IndexType::eUint16);
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 0, uboHandles[currentFrame].descriptorSet, {});

        // 4. draw call
        commandBuffer.drawIndexed(static_cast<uint32_t>(indices.size()), 1, 0, 0, 0);

        // 5. end dynamic rendering and set Present Barrier
        commandBuffer.endRendering();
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
        VulkanManager::getManager().waitIdle();

        vmaDestroyBuffer(allocator, vertexBuffer, vbAlloc);
        vmaDestroyBuffer(allocator, indexBuffer, ibAlloc);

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

        device.destroyPipeline(pipeline_rect);
        device.destroyPipelineLayout(pipelineLayout_rect);
        device.destroyDescriptorPool(descriptorPool);
        device.destroyDescriptorSetLayout(descriptorSetLayout);

        // unregister callbacks
        VulkanManager::getManager().unregisterCreateSwapchainCallback(createDepthRescoureCallbackId);
        VulkanManager::getManager().unregisterDestroySwapchainCallback(destroyDepthResourceCallbackId);

        Renderer::cleanup();
    }

    void ForwardRenderer::createGraphicsPipeline()
    {
        // shader modules
        forward_vert = VulkanManager::getManager().createShaderModule("shaders/test.vert");
        forward_frag = VulkanManager::getManager().createShaderModule("shaders/test.frag");

        // pipeline layout
        vk::PipelineLayoutCreateInfo pipelineLayoutInfo{};
        pipelineLayoutInfo.setSetLayouts(descriptorSetLayout);
        auto [res, pipelineLayout] = device.createPipelineLayout(pipelineLayoutInfo);
        VK_CHECK(res);
        this->pipelineLayout_rect = pipelineLayout;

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
        std::array<vk::VertexInputAttributeDescription, 2> attributeDescriptions{};
        attributeDescriptions[0].setBinding(0).setLocation(0).setFormat(vk::Format::eR32G32Sfloat).setOffset(offsetof(Vertex, pos));
        attributeDescriptions[1].setBinding(0).setLocation(1).setFormat(vk::Format::eR32G32B32Sfloat).setOffset(offsetof(Vertex, color));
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
        vk::Format swapchainImageFormat[] = {VulkanManager::getManager().getSwapchainImageFormat()};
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
    }

} // namespace rmRenderer
