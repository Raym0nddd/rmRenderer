#include "vulkan_manager.hpp"
#include "macro.hpp"
#include "renderer/forward_renderer.hpp"
#include "loader/gltf_loader.hpp"
#include "upload_manager.hpp"
#include "light/light_manager.hpp"
#include "light/shadow_manager.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

#define MAX_MATERIALS_TABLE_SIZE 64
#define MAX_TEXTURE_TABLE_SIZE 128
#define MAX_SAMPLER_TABLE_SIZE 32

constexpr uint32_t MaterialTextureFlagBaseColor = 1u << 0;
constexpr uint32_t MaterialTextureFlagMetallicRoughness = 1u << 1;
constexpr uint32_t MaterialTextureFlagNormal = 1u << 2;
constexpr uint32_t MaterialTextureFlagEmissive = 1u << 3;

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

struct alignas(16) GlobalMaterialTableItem // std430 compliant
{
    glm::vec4 baseColorFactor; // RGBA
    glm::vec4 materialFactors; // x: metallic, y: roughness
    glm::uvec4 textureIndices0; // x: base color texture, y: base color sampler, z: metallic roughness texture, w: metallic roughness sampler
    glm::uvec4 textureIndices1; // x: normal texture, y: normal sampler, z: emissive texture, w: emissive sampler
    glm::uvec4 textureFlags; // x: material texture flags
};

static_assert(sizeof(GlobalMaterialTableItem) == 80, "GlobalMaterialTableItem must match GLSL std430 stride.");
static_assert(alignof(GlobalMaterialTableItem) == 16, "GlobalMaterialTableItem must be 16-byte aligned.");

struct SkyboxPushConstants
{
    glm::mat4 invView;
    glm::mat4 invProjection;
};

// temp storage for loaded meshes and materials, put them into SceneMgr later
std::vector<rmRenderer::Renderable> sceneRenderables;
std::vector<rmRenderer::Mesh> sceneMeshes;
std::vector<rmRenderer::PBRMaterial> sceneMaterials;
std::vector<rmRenderer::Image> loadedImages;
std::vector<rmRenderer::Sampler> loadedSamplers;
std::vector<rmRenderer::GPUImage> gpuImages;
std::vector<rmRenderer::GPUSampler> gpuSamplers;
std::vector<rmRenderer::GPUMesh> gpuMeshes;
rmRenderer::Texture defaultWhiteTexture{-1, -1};
struct PrimitiveDrawInfo
{
    uint32_t vertexCount;
    uint32_t indexCount;
    uint32_t vertexOffset;
    uint32_t indexOffset;
    uint32_t materialIndex;
};
std::vector<std::vector<PrimitiveDrawInfo>> primitiveDrawInfos;

RenderablePushConstants pushConstants{};
UBOData uboData{};

static bool hasTexture(const rmRenderer::Texture &texture)
{
    return texture.imageIndex >= 0;
}

static uint32_t resolveTextureIndex(const rmRenderer::Texture &texture, const rmRenderer::Texture &fallbackTexture)
{
    return static_cast<uint32_t>(texture.imageIndex >= 0 ? texture.imageIndex : fallbackTexture.imageIndex);
}

static uint32_t resolveSamplerIndex(const rmRenderer::Texture &texture, const rmRenderer::Texture &fallbackTexture)
{
    return static_cast<uint32_t>(texture.samplerIndex >= 0 ? texture.samplerIndex : fallbackTexture.samplerIndex);
}

// append a default 1x1 white texture to the last of the loaded resource
static rmRenderer::Texture appendDefaultWhiteTexture(
    std::vector<rmRenderer::Image> &images,
    std::vector<rmRenderer::Sampler> &samplers)
{
    // default white texture
    rmRenderer::Image image{};
    image.format = rmRenderer::Image::Format::RGBA8;
    image.name = "__default_white_1x1";
    image.uri = "__generated";
    image.width = 1;
    image.height = 1;
    image.componentCount = 4;
    image.bitsPerComponent = 8;
    image.isSRGB = false;
    image.isHDR = false;
    image.data = {255, 255, 255, 255};

    // default sampler
    rmRenderer::Sampler sampler{};
    sampler.minFilter = rmRenderer::Sampler::Filter::Linear;
    sampler.magFilter = rmRenderer::Sampler::Filter::Linear;
    sampler.wrapS = rmRenderer::Sampler::WrapMode::Repeat;
    sampler.wrapT = rmRenderer::Sampler::WrapMode::Repeat;
    sampler.wrapR = rmRenderer::Sampler::WrapMode::Repeat;
    sampler.mipmapMode = rmRenderer::Sampler::MipmapMode::Linear;
    sampler.minLod = 0.0f;
    sampler.maxLod = rmRenderer::SamplerLodClampNone;

    rmRenderer::Texture texture{};
    texture.imageIndex = static_cast<int>(images.size());
    texture.samplerIndex = static_cast<int>(samplers.size());

    images.push_back(std::move(image));
    samplers.push_back(std::move(sampler));
    return texture;
}
static bool setupPrimitiveDrawInfos(
    const std::vector<rmRenderer::Mesh> &meshes,
    std::vector<std::vector<PrimitiveDrawInfo>> &primitiveDrawInfos,
    std::vector<rmRenderer::Vertex> &vertices,
    std::vector<uint32_t> &indices)
{
    primitiveDrawInfos.clear();
    vertices.clear();
    indices.clear();

    int vertexOffset = 0;
    int indexOffset = 0;
    int primitiveOffset = 0;
    for (const auto &mesh : meshes)
    {
        int meshVertexCount = 0;
        int meshIndexCount = 0;
        int primitiveCount = 0;

        std::vector<PrimitiveDrawInfo> primitiveDrawInfosForMesh;
        rmRenderer::GPUMesh gpuMesh{};
        gpuMesh.vertexBufferOffset = vertexOffset * sizeof(rmRenderer::Vertex);
        gpuMesh.indexBufferOffset = indexOffset * sizeof(uint32_t);

        for (const auto &primitive : mesh.primitives)
        {
            // buffer data
            vertices.insert(vertices.end(), primitive.vertices.begin(), primitive.vertices.end());
            indices.insert(indices.end(), primitive.indices.begin(), primitive.indices.end());

            PrimitiveDrawInfo drawInfo{};
            drawInfo.vertexCount = static_cast<uint32_t>(primitive.vertices.size());
            drawInfo.indexCount = static_cast<uint32_t>(primitive.indices.size());
            drawInfo.vertexOffset = static_cast<uint32_t>(meshVertexCount);
            drawInfo.indexOffset = static_cast<uint32_t>(meshIndexCount);
            drawInfo.materialIndex = std::max(0, primitive.materialIndex); // use the actual material index from the glTF primitive
            primitiveDrawInfosForMesh.push_back(drawInfo);

            vertexOffset += primitive.vertices.size();
            indexOffset += primitive.indices.size();
            meshVertexCount += primitive.vertices.size();
            meshIndexCount += primitive.indices.size();
            primitiveCount++;
        }

        primitiveDrawInfos.push_back(primitiveDrawInfosForMesh);
        gpuMesh.vertexCount = meshVertexCount;
        gpuMesh.indexCount = meshIndexCount;
        gpuMeshes.push_back(gpuMesh);
    }
    return true;
}

namespace rmRenderer
{
    void ForwardRenderer::setup()
    {
        // set up for basic vulkan objects
        Renderer::setup();

        LightManager::getInstance().init();
        ShadowManager::getInstance().init(MaxFramesInFlight);

        GLTFLoader::LoadGLTFModel(
            "assets/sponza-atrium-3/source/Sponza.gltf",
            sceneRenderables,
            sceneMeshes, sceneMaterials,
            loadedImages, loadedSamplers);
        defaultWhiteTexture = appendDefaultWhiteTexture(loadedImages, loadedSamplers);  // append a default white texture

        // upload all images and samplers to GPU
        RM_ASSERT(UploadManager::getInstance().uploadAllImagesToGPU(loadedImages, gpuImages), "Failed to upload images to GPU!");
        RM_ASSERT(UploadManager::getInstance().uploadAllSamplersToGPU(loadedSamplers, gpuSamplers), "Failed to upload samplers to GPU!");

        auto extent = VulkanManager::getInstance().getSwapchainExtent();
        camera = Camera(glm::radians(60.0f), static_cast<float>(extent.width) / extent.height, 0.1f, 80.0f)
                     .setPosition(glm::vec3(0.0f, 5.0f, 18.0f))
                     .setTarget(glm::vec3(0.0f, 4.0f, 0.0f))
                     .setUp(glm::vec3(0.0f, 1.0f, 0.0f))
                     .setMode(Camera::Mode::Free);

        // Mesh data
        std::vector<rmRenderer::Vertex> vertices;
        std::vector<uint32_t> indices;
        setupPrimitiveDrawInfos(sceneMeshes, primitiveDrawInfos, vertices, indices);

        // Upload to Vertex Buffer & Index Buffer
        uploadAllMeshes(vertices, indices, gpuMeshes);

        // Uniform Buffer - global material table
        createGlobalMaterialTableBuffer();

        // IBL resources
        ibl.init("assets/studio_small_09_4k.exr");
        RM_ASSERT(ibl.getIBLResource(iblResource), "Failed to get processed IBL resources!");

        // testing lights and shadows
        setupStaticLights();

        // Uniform Buffer - frames in flight
        vk::DeviceSize ubSize = sizeof(UBOData);
        for (uint32_t i = 0; i < MaxFramesInFlight; ++i)
        {
            UploadManager::createBuffer(allocator, ubSize,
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
            vk::Extent2D swapchainExtent = VulkanManager::getInstance().getSwapchainExtent();
            vk::Format depthFormat = vk::Format::eD32Sfloat;
            if (!VulkanManager::getInstance().validateDepthFormat(depthFormat))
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

        // updatel lighting data and record shadow passes
        LightManager &lightManager = LightManager::getInstance();
        ShadowManager &shadowManager = ShadowManager::getInstance();
        shadowManager.updateFrameShadowData(
            lightManager.getDirectionalLights(),
            lightManager.getPointLights(),
            lightManager.getSpotLights(),
            camera,
            currentFrame);
        shadowManager.recordShadowPasses(
            commandBuffer,
            currentFrame,
            lightManager.getDirectionalLights(),
            lightManager.getPointLights(),
            lightManager.getSpotLights(),
            [this](
                vk::CommandBuffer shadowCommandBuffer,
                vk::PipelineLayout shadowPipelineLayout,
                const glm::mat4 &lightViewProj)
            {
                recordShadowCasters(shadowCommandBuffer, shadowPipelineLayout, lightViewProj);
            });

        // 0. update ubo data & swapchain extent of current frame
        uboData.cameraPos = camera.getPosition();
        uboData.view = camera.getViewMatrix();
        uboData.proj = camera.getProjectionMatrix();
        uboData.iblPrefilterMipLevels = iblResource.prefilteredMapMipLevels;
        memcpy(uboHandles[currentFrame].mappedPtr, &uboData, sizeof(UBOData));
        swapchainExtent = VulkanManager::getInstance().getSwapchainExtent();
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

        // 4. bind global tables, IBL, light and shadow descriptor sets
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 1, globalDescriptorSet, {});
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 2, iblDescriptorSet, {});
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 3, lightManager.getDescriptorSet(), {});
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipelineLayout_rect, 4, shadowManager.getDescriptorSet(currentFrame), {});

        // 5. draw every renderable
        for (const Renderable &renderable : sceneRenderables)
        {
            // 5.1 bind ubo descriptor set for current frame
            commandBuffer.bindDescriptorSets(
                vk::PipelineBindPoint::eGraphics, 
                pipelineLayout_rect, 0, 
                uboHandles[currentFrame].descriptorSet, 
                {});

            // 5.1 bind vertex buffer and index buffer
            const GPUMesh& gpuMesh = gpuMeshes[renderable.meshIndex]; 
            commandBuffer.bindVertexBuffers(0, vertexBuffer, gpuMesh.vertexBufferOffset);   // TODO: maybe move offset to drawIndex?
            commandBuffer.bindIndexBuffer(indexBuffer, gpuMesh.indexBufferOffset, vk::IndexType::eUint32);
            pushConstants.model = renderable.transform;
            // 5.2.draw every primitive in the scene, for now we don't do any sorting or batching
            for (const auto &drawInfo : primitiveDrawInfos[renderable.meshIndex])
            {
                pushConstants.materialIndex = drawInfo.materialIndex;
                commandBuffer.pushConstants(
                    pipelineLayout_rect, 
                    vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 
                    0, 
                    sizeof(RenderablePushConstants), 
                    &pushConstants);
                commandBuffer.drawIndexed(drawInfo.indexCount, 1, drawInfo.indexOffset, drawInfo.vertexOffset, 0);
            }
        }

        // 6. skybox pipeline rendering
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

        // 7. end dynamic rendering and set Present Barrier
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
        VulkanManager::getInstance().waitIdle();

        vmaDestroyBuffer(allocator, vertexBuffer, vbAlloc);
        vmaDestroyBuffer(allocator, indexBuffer, ibAlloc);
        vmaDestroyBuffer(allocator, globalMaterialTableBuffer, globalMaterialTableAlloc);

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
        ShadowManager::getInstance().cleanup();
        LightManager::getInstance().cleanup();
        device.destroyDescriptorPool(uboDescriptorPool);
        device.destroyDescriptorSetLayout(uboDescriptorSetLayout);
        device.destroyDescriptorPool(globalDescriptorPool);
        device.destroyDescriptorSetLayout(globalDescriptorSetLayout);
        device.destroyDescriptorPool(iblDescriptorPool);
        device.destroyDescriptorSetLayout(iblDescriptorSetLayout);
        ibl.cleanup();

        // all temp GPU resources for loaded images and samplers will be released in UploadManager cleanup
        for (const auto &gpuImage : gpuImages)
        {
            if (gpuImage.imageView)
                device.destroyImageView(gpuImage.imageView);
            if (gpuImage.image && gpuImage.allocation)
                vmaDestroyImage(allocator, gpuImage.image, gpuImage.allocation);
        }

        for (const auto &gpuSampler : gpuSamplers)
        {
            if (gpuSampler.sampler)
                device.destroySampler(gpuSampler.sampler);
        }

        // unregister callbacks
        VulkanManager::getInstance().unregisterCreateSwapchainCallback(createDepthRescoureCallbackId);
        VulkanManager::getInstance().unregisterDestroySwapchainCallback(destroyDepthResourceCallbackId);

        Renderer::cleanup();
    }

    void ForwardRenderer::uploadAllMeshes(
        const std::vector<Vertex> &vertices,
        const std::vector<uint32_t> &indices,
        std::vector<GPUMesh> &gpuMeshes)
    {
        vk::DeviceSize vbSize = sizeof(Vertex) * vertices.size(),
                       ibSize = sizeof(uint32_t) * indices.size();

        UploadManager::createBuffer(allocator, vbSize,
                                    vk::BufferUsageFlagBits::eVertexBuffer,
                                    VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                        VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                                        VMA_ALLOCATION_CREATE_MAPPED_BIT,
                                    VMA_MEMORY_USAGE_AUTO, vertexBuffer, vbAlloc);

        UploadManager::createBuffer(allocator, ibSize,
                                    vk::BufferUsageFlagBits::eIndexBuffer,
                                    VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                        VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                                        VMA_ALLOCATION_CREATE_MAPPED_BIT,
                                    VMA_MEMORY_USAGE_AUTO, indexBuffer, ibAlloc);

        UploadManager::tryMapAndTransferBufferData(allocator, vbAlloc, vertices.data(), vbSize);
        UploadManager::tryMapAndTransferBufferData(allocator, ibAlloc, indices.data(), ibSize);

        // all meshes use one vertex buffer and index buffer, set the buffer handles and offsets for each mesh
        for (auto &mesh : gpuMeshes)
        {
            mesh.vertexBuffer.buffer = vertexBuffer;
            mesh.vertexBuffer.allocation = vbAlloc;
            mesh.indexBuffer.buffer = indexBuffer;
            mesh.indexBuffer.allocation = ibAlloc;
        }
    }

    void ForwardRenderer::createGlobalMaterialTableBuffer()
    {
        // create global material table buffer
        vk::DeviceSize bufferSize = sizeof(GlobalMaterialTableItem) * MAX_MATERIALS_TABLE_SIZE;
        UploadManager::createBuffer(allocator, bufferSize,
                                    vk::BufferUsageFlagBits::eStorageBuffer,
                                    VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                        VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                                        VMA_ALLOCATION_CREATE_MAPPED_BIT,
                                    VMA_MEMORY_USAGE_AUTO, globalMaterialTableBuffer, globalMaterialTableAlloc);

        // map and write data to the buffer
        void *mappedPtr;
        auto res = vmaMapMemory(allocator, globalMaterialTableAlloc, &mappedPtr);
        VK_CHECK(res);

        RM_ASSERT(sceneMaterials.size() <= MAX_MATERIALS_TABLE_SIZE, "Number of loaded materials exceeds the maximum size of global material table!");
        RM_ASSERT(defaultWhiteTexture.imageIndex >= 0 && defaultWhiteTexture.samplerIndex >= 0, "Default white texture is not initialized!");

        GlobalMaterialTableItem *materialTable = reinterpret_cast<GlobalMaterialTableItem *>(mappedPtr);
        std::fill_n(materialTable, MAX_MATERIALS_TABLE_SIZE, GlobalMaterialTableItem{});
        for (uint32_t i = 0; i < sceneMaterials.size(); i++)
        {
            const auto &mat = sceneMaterials[i];
            uint32_t textureFlags = 0;
            textureFlags |= hasTexture(mat.baseColorTexture) ? MaterialTextureFlagBaseColor : 0u;
            textureFlags |= hasTexture(mat.metallicRoughnessTexture) ? MaterialTextureFlagMetallicRoughness : 0u;
            textureFlags |= hasTexture(mat.normalTexture) ? MaterialTextureFlagNormal : 0u;
            textureFlags |= hasTexture(mat.emissiveTexture) ? MaterialTextureFlagEmissive : 0u;

            GlobalMaterialTableItem item{};
            item.baseColorFactor = mat.baseColorFactor;
            item.materialFactors = glm::vec4(mat.metallicFactor, mat.roughnessFactor, 0.0f, 0.0f);
            item.textureIndices0 = glm::uvec4(
                resolveTextureIndex(mat.baseColorTexture, defaultWhiteTexture),
                resolveSamplerIndex(mat.baseColorTexture, defaultWhiteTexture),
                resolveTextureIndex(mat.metallicRoughnessTexture, defaultWhiteTexture),
                resolveSamplerIndex(mat.metallicRoughnessTexture, defaultWhiteTexture));
            item.textureIndices1 = glm::uvec4(
                resolveTextureIndex(mat.normalTexture, defaultWhiteTexture),
                resolveSamplerIndex(mat.normalTexture, defaultWhiteTexture),
                resolveTextureIndex(mat.emissiveTexture, defaultWhiteTexture),
                resolveSamplerIndex(mat.emissiveTexture, defaultWhiteTexture));
            item.textureFlags = glm::uvec4(textureFlags, 0u, 0u, 0u);
            materialTable[i] = item;
        }

        vmaFlushAllocation(allocator, globalMaterialTableAlloc, 0, bufferSize);
        vmaUnmapMemory(allocator, globalMaterialTableAlloc);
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
            .setDescriptorCount(MAX_TEXTURE_TABLE_SIZE)
            .setStageFlags(vk::ShaderStageFlagBits::eFragment);

        // 1.3. for global sampler table
        vk::DescriptorSetLayoutBinding samplerTableLayoutBinding{};
        samplerTableLayoutBinding.setBinding(2)
            .setDescriptorType(vk::DescriptorType::eSampler)
            .setDescriptorCount(MAX_SAMPLER_TABLE_SIZE)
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
                                     .setDescriptorCount(MAX_TEXTURE_TABLE_SIZE)); // global texture table
        globalPoolSize.push_back(vk::DescriptorPoolSize{}
                                     .setType(vk::DescriptorType::eSampler)
                                     .setDescriptorCount(MAX_SAMPLER_TABLE_SIZE)); // global sampler table

        vk::DescriptorPoolCreateInfo globalPoolInfo{};
        globalPoolInfo.setPoolSizes(globalPoolSize)
            .setMaxSets(1); // global one
        auto [res3, globalDescriptorPool] = device.createDescriptorPool(globalPoolInfo);
        VK_CHECK(res3);
        this->globalDescriptorPool = globalDescriptorPool;

        vk::DescriptorSetAllocateInfo allocInfoGlobal{};
        allocInfoGlobal.setDescriptorPool(globalDescriptorPool)
            .setSetLayouts(globalDescriptorSetLayout)
            .setDescriptorSetCount(1);
        auto [res4, globalDescriptorSet] = device.allocateDescriptorSets(allocInfoGlobal);
        VK_CHECK(res4);
        this->globalDescriptorSet = globalDescriptorSet[0];

        // 1.1 write global material table
        vk::DescriptorBufferInfo bufferInfo{};
        bufferInfo.setBuffer(globalMaterialTableBuffer)
            .setOffset(0)
            .setRange(sizeof(GlobalMaterialTableItem) * MAX_MATERIALS_TABLE_SIZE);
        vk::WriteDescriptorSet descriptorWrite{};
        descriptorWrite.setDstSet(this->globalDescriptorSet)
            .setDstBinding(0) // binding 0 for global material table
            .setDstArrayElement(0)
            .setDescriptorType(vk::DescriptorType::eStorageBuffer)
            .setBufferInfo(bufferInfo);
        device.updateDescriptorSets(descriptorWrite, {});

        // 1.2 write global texture table
        RM_ASSERT(gpuImages.size() <= MAX_TEXTURE_TABLE_SIZE, "Number of loaded textures exceeds the maximum size of global texture table!");
        for (uint32_t i = 0; i < gpuImages.size(); i++)
        {
            vk::DescriptorImageInfo imageInfo{};
            imageInfo.setImageView(gpuImages[i].imageView)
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
        RM_ASSERT(gpuSamplers.size() <= MAX_SAMPLER_TABLE_SIZE, "Number of loaded samplers exceeds the maximum size of global sampler table!");
        vk::DescriptorImageInfo samplerInfo{};
        for (uint32_t i = 0; i < gpuSamplers.size(); i++)
        {
            samplerInfo.setSampler(gpuSamplers[i].sampler);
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

        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(iblDescriptorPool)
            .setSetLayouts(iblDescriptorSetLayout)
            .setDescriptorSetCount(1);

        auto [allocRes, descriptorSets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        iblDescriptorSet = descriptorSets[0];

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
            LightManager::getInstance().getDescriptorSetLayout(),
            ShadowManager::getInstance().getDescriptorSetLayout(),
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
    }

    void ForwardRenderer::setupStaticLights()
    {
        LightManager &lightManager = LightManager::getInstance();
        ShadowManager &shadowManager = ShadowManager::getInstance();

        lightManager.clearAllLights();

        DirectionalLight sunLight{};
        sunLight.direction = glm::vec3(-0.35f, -1.0f, -0.25f);
        sunLight.intensity = 4.0f;
        sunLight.color = glm::vec3(1.0f, 0.96f, 0.88f);
        sunLight.shadow.enabled = true;
        sunLight.shadow.type = ShadowType::CSM;
        sunLight.shadow.resolution = 2048;
        sunLight.shadow.cascadeCount = MaxShadowCascades;
        sunLight.shadow.depthBias = 0.0015f;
        sunLight.shadow.normalBias = 0.01f;
        lightManager.addDirectionalLight(sunLight);

        PointLight pointLight{};
        pointLight.position = glm::vec3(0.0f, 4.5f, 0.0f);
        pointLight.intensity = 450.0f;
        pointLight.color = glm::vec3(1.0f, 0.82f, 0.62f);
        pointLight.range = 16.0f;
        pointLight.shadow.enabled = true;
        pointLight.shadow.type = ShadowType::ShadowCubemap;
        pointLight.shadow.resolution = 1024;
        pointLight.shadow.nearPlane = 0.1f;
        pointLight.shadow.farPlane = pointLight.range;
        pointLight.shadow.depthBias = 0.003f;
        pointLight.shadow.normalBias = 0.02f;
        lightManager.addPointLight(pointLight);

        SpotLight spotLight{};
        spotLight.position = glm::vec3(-4.5f, 8.5f, 3.0f);
        spotLight.direction = glm::normalize(glm::vec3(0.45f, -1.0f, -0.25f));
        spotLight.intensity = 650.0f;
        spotLight.color = glm::vec3(0.78f, 0.88f, 1.0f);
        spotLight.innerConeAngle = glm::radians(18.0f);
        spotLight.outerConeAngle = glm::radians(30.0f);
        spotLight.range = 24.0f;
        spotLight.shadow.enabled = true;
        spotLight.shadow.type = ShadowType::ShadowMap2D;
        spotLight.shadow.resolution = 1024;
        spotLight.shadow.nearPlane = 0.1f;
        spotLight.shadow.farPlane = spotLight.range;
        spotLight.shadow.depthBias = 0.002f;
        spotLight.shadow.normalBias = 0.015f;
        lightManager.addSpotLight(spotLight);

        // upload light data to GPU and rebuild shadow data
        shadowManager.rebuildShadowData(
            lightManager.getMutableDirectionalLights(),
            lightManager.getMutablePointLights(),
            lightManager.getMutableSpotLights());
        lightManager.rebuildGPUData();
        lightManager.uploadGPUData();
    }

    // temp function to record shadow caster draw commands for all renderables in the scene
    // should be removed after mesh-input pipeline is refactored
    void ForwardRenderer::recordShadowCasters(
        vk::CommandBuffer commandBuffer,
        vk::PipelineLayout shadowPipelineLayout,
        const glm::mat4 &lightViewProj)
    {
        for (const Renderable &renderable : sceneRenderables)
        {
            const GPUMesh &gpuMesh = gpuMeshes[renderable.meshIndex];
            commandBuffer.bindVertexBuffers(0, vertexBuffer, gpuMesh.vertexBufferOffset);
            commandBuffer.bindIndexBuffer(indexBuffer, gpuMesh.indexBufferOffset, vk::IndexType::eUint32);

            ShadowPassPushConstants shadowPushConstants{};
            shadowPushConstants.model = renderable.transform;
            shadowPushConstants.lightViewProj = lightViewProj;
            commandBuffer.pushConstants(
                shadowPipelineLayout,
                vk::ShaderStageFlagBits::eVertex,
                0,
                sizeof(ShadowPassPushConstants),
                &shadowPushConstants);

            for (const PrimitiveDrawInfo &drawInfo : primitiveDrawInfos[renderable.meshIndex])
            {
                commandBuffer.drawIndexed(drawInfo.indexCount, 1, drawInfo.indexOffset, drawInfo.vertexOffset, 0);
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

        vk::DescriptorSetAllocateInfo allocInfo{};
        allocInfo.setDescriptorPool(skyboxDescriptorPool)
            .setSetLayouts(skyboxDescriptorSetLayout)
            .setDescriptorSetCount(1);

        auto [allocRes, descriptorSets] = device.allocateDescriptorSets(allocInfo);
        VK_CHECK(allocRes);
        skyboxDescriptorSet = descriptorSets[0];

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

        device.destroyShaderModule(skyboxVert);
        device.destroyShaderModule(skyboxFrag);
    }

} // namespace rmRenderer
