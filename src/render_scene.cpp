#include "render_scene.hpp"

#include "macro.hpp"
#include "upload_manager.hpp"
#include "vulkan_manager.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <utility>

namespace
{
    constexpr uint32_t MaterialTextureFlagBaseColor = 0x1u;
    constexpr uint32_t MaterialTextureFlagMetallicRoughness = 0x2u;
    constexpr uint32_t MaterialTextureFlagNormal = 0x4u;
    constexpr uint32_t MaterialTextureFlagEmissive = 0x8u;
    constexpr uint32_t MaterialTextureFlagOcclusion = 0x10u;

    struct alignas(16) GlobalMaterialTableItem
    {
        glm::vec4 baseColorFactor;
        glm::vec4 materialFactors;
        glm::uvec4 textureIndices0;
        glm::uvec4 textureIndices1;
        glm::uvec4 textureIndices2;
        glm::uvec4 textureFlags;
    };

    static_assert(sizeof(GlobalMaterialTableItem) == 96, "Material table item must match GLSL std430 stride.");
    static_assert(alignof(GlobalMaterialTableItem) == 16, "Material table item must be 16-byte aligned.");

    bool hasTexture(const rmRenderer::Texture &texture)
    {
        return texture.imageIndex >= 0;
    }

    uint32_t resolveTextureIndex(const rmRenderer::Texture &texture, const rmRenderer::Texture &fallback)
    {
        return static_cast<uint32_t>(texture.imageIndex >= 0 ? texture.imageIndex : fallback.imageIndex);
    }

    uint32_t resolveSamplerIndex(const rmRenderer::Texture &texture, const rmRenderer::Texture &fallback)
    {
        return static_cast<uint32_t>(texture.samplerIndex >= 0 ? texture.samplerIndex : fallback.samplerIndex);
    }

    void offsetTextureIndices(rmRenderer::Texture &texture, uint32_t imageOffset, uint32_t samplerOffset)
    {
        if (texture.imageIndex >= 0)
        {
            texture.imageIndex += static_cast<int>(imageOffset);
        }
        if (texture.samplerIndex >= 0)
        {
            texture.samplerIndex += static_cast<int>(samplerOffset);
        }
    }

    void rebuildMeshDataBounds(rmRenderer::MeshData &mesh)
    {
        mesh.localBounds = {};
        for (rmRenderer::MeshLodData &lod : mesh.lods)
        {
            lod.localBounds = {};
            for (rmRenderer::SubmeshData &submesh : lod.submeshes)
            {
                submesh.localBounds = {};
                const uint64_t firstVertex = static_cast<uint64_t>(std::max(0, submesh.vertexOffset));
                const uint64_t endVertex = firstVertex + submesh.vertexCount;
                if (endVertex > lod.vertices.size())
                {
                    continue;
                }

                for (uint64_t vertexIndex = firstVertex; vertexIndex < endVertex; ++vertexIndex)
                {
                    submesh.localBounds.expand(lod.vertices[vertexIndex].position);
                }
                lod.localBounds.expand(submesh.localBounds);
            }
            mesh.localBounds.expand(lod.localBounds);
        }
    }
}

namespace rmRenderer
{
    void RenderScene::init(vk::Device inDevice, VmaAllocator inAllocator, UploadManager &inUploadManager)
    {
        device = inDevice;
        allocator = inAllocator;
        uploadManager = &inUploadManager;
        initialized = true;
    }

    void RenderScene::cleanup()
    {
        if (!initialized)
        {
            return;
        }

        auto res = device.waitIdle();
        VK_CHECK(res);

        destroyMeshResources();
        destroyMaterialResources();
        destroyImageResources();
        destroySamplerResources();

        meshData.clear();
        materials.clear();
        images.clear();
        samplers.clear();
        meshes.clear();
        meshLods.clear();
        submeshes.clear();
        renderables.clear();

        defaultWhiteTexture = {};
        defaultMaterialIndex = 0;
        hasDefaultResources = false;
        meshResourcesDirty = false;
        materialResourcesDirty = false;
        imageResourcesDirty = false;
        samplerResourcesDirty = false;

        uploadManager = nullptr;
        allocator = nullptr;
        device = nullptr;
        initialized = false;
    }

    bool RenderScene::addRenderAsset(RenderAssetData &&assetData)
    {
        if (!initialized)
        {
            LOG_ERROR("RenderScene must be initialized before adding render assets.");
            return false;
        }

        // check for index overflow
        if (meshData.size() + assetData.meshes.size() > std::numeric_limits<uint32_t>::max() ||
            materials.size() + assetData.materials.size() > std::numeric_limits<uint32_t>::max() ||
            images.size() + assetData.images.size() > std::numeric_limits<uint32_t>::max() ||
            samplers.size() + assetData.samplers.size() > std::numeric_limits<uint32_t>::max())
        {
            LOG_ERROR("Render asset exceeds RenderScene index capacity.");
            return false;
        }

        // check for table overflow
        const size_t defaultResourceCount = hasDefaultResources ? 0 : 1;
        if (materials.size() + assetData.materials.size() + defaultResourceCount > MaxMaterialTableSize ||
            images.size() + assetData.images.size() + defaultResourceCount > MaxTextureTableSize ||
            samplers.size() + assetData.samplers.size() + defaultResourceCount > MaxSamplerTableSize)
        {
            LOG_ERROR("Render asset exceeds a RenderScene material, texture, or sampler table capacity.");
            return false;
        }

        const uint32_t meshOffset = static_cast<uint32_t>(meshData.size());
        const uint32_t materialOffset = static_cast<uint32_t>(materials.size());
        const uint32_t imageOffset = static_cast<uint32_t>(images.size());
        const uint32_t samplerOffset = static_cast<uint32_t>(samplers.size());

        // update local material texture indices to account for global table offsets
        for (PBRMaterial &material : assetData.materials)
        {
            offsetTextureIndices(material.baseColorTexture, imageOffset, samplerOffset);
            offsetTextureIndices(material.metallicRoughnessTexture, imageOffset, samplerOffset);
            offsetTextureIndices(material.normalTexture, imageOffset, samplerOffset);
            offsetTextureIndices(material.emissiveTexture, imageOffset, samplerOffset);
            offsetTextureIndices(material.occlusionTexture, imageOffset, samplerOffset);
        }

        // update local submesh material indices to account for global table offsets
        for (MeshData &mesh : assetData.meshes)
        {
            for (MeshLodData &lod : mesh.lods)
            {
                for (SubmeshData &submesh : lod.submeshes)
                {
                    if (submesh.materialIndex >= 0)
                    {
                        submesh.materialIndex += static_cast<int32_t>(materialOffset);
                    }
                }
            }

            // update the mesh's bounding box
            rebuildMeshDataBounds(mesh);
        }

        // validate renderables
        for (const RenderableData &renderableData : assetData.renderables)
        {
            if (renderableData.meshIndex >= assetData.meshes.size())
            {
                LOG_ERROR("Render asset contains invalid mesh index {}.", renderableData.meshIndex);
                return false;
            }
        }

        const bool addedMeshes = !assetData.meshes.empty();
        const bool addedMaterials = !assetData.materials.empty();
        const bool addedImages = !assetData.images.empty();
        const bool addedSamplers = !assetData.samplers.empty();

        images.insert(images.end(), std::make_move_iterator(assetData.images.begin()), std::make_move_iterator(assetData.images.end()));
        samplers.insert(samplers.end(), std::make_move_iterator(assetData.samplers.begin()), std::make_move_iterator(assetData.samplers.end()));
        materials.insert(materials.end(), std::make_move_iterator(assetData.materials.begin()), std::make_move_iterator(assetData.materials.end()));
        meshData.insert(meshData.end(), std::make_move_iterator(assetData.meshes.begin()), std::make_move_iterator(assetData.meshes.end()));

        for (const RenderableData &renderableData : assetData.renderables)
        {
            Renderable renderable{};
            renderable.mesh = meshOffset + renderableData.meshIndex;    // offset the mesh index
            renderable.worldTransform = renderableData.worldTransform;
            renderable.castsShadow = renderableData.castsShadow;

            updateRenderableWorldBounds(renderable);
            renderables.push_back(renderable);
        }

        meshResourcesDirty |= addedMeshes;
        materialResourcesDirty |= addedMaterials;
        imageResourcesDirty |= addedImages;
        samplerResourcesDirty |= addedSamplers;
        return true;
    }

    MeshHandle RenderScene::addMesh(MeshData &&mesh)
    {
        RM_ASSERT(meshData.size() < std::numeric_limits<uint32_t>::max(), "RenderScene mesh capacity exceeded.");
        rebuildMeshDataBounds(mesh);

        const MeshHandle handle = static_cast<MeshHandle>(meshData.size());
        meshData.push_back(std::move(mesh));

        meshResourcesDirty = true;
        return handle;
    }

    uint32_t RenderScene::addMaterial(PBRMaterial &&material)
    {
        const size_t defaultResourceCount = hasDefaultResources ? 0 : 1;
        RM_ASSERT(materials.size() + defaultResourceCount < MaxMaterialTableSize, "RenderScene material capacity exceeded.");

        const uint32_t index = static_cast<uint32_t>(materials.size());
        materials.push_back(std::move(material));

        materialResourcesDirty = true;
        return index;
    }

    uint32_t RenderScene::addImage(Image &&image)
    {
        const size_t defaultResourceCount = hasDefaultResources ? 0 : 1;
        RM_ASSERT(images.size() + defaultResourceCount < MaxTextureTableSize, "RenderScene image capacity exceeded.");

        const uint32_t index = static_cast<uint32_t>(images.size());
        images.push_back(std::move(image));

        imageResourcesDirty = true;
        return index;
    }

    uint32_t RenderScene::addSampler(Sampler &&sampler)
    {
        const size_t defaultResourceCount = hasDefaultResources ? 0 : 1;
        RM_ASSERT(samplers.size() + defaultResourceCount < MaxSamplerTableSize, "RenderScene sampler capacity exceeded.");

        const uint32_t index = static_cast<uint32_t>(samplers.size());
        samplers.push_back(std::move(sampler));

        samplerResourcesDirty = true;
        return index;
    }

    RenderableHandle RenderScene::addRenderable(const Renderable &sourceRenderable)
    {
        RM_ASSERT(sourceRenderable.mesh < meshData.size(), "Renderable references an invalid mesh handle.");
        RM_ASSERT(renderables.size() < std::numeric_limits<uint32_t>::max(), "RenderScene renderable capacity exceeded.");

        Renderable renderable = sourceRenderable;
        updateRenderableWorldBounds(renderable);

        const RenderableHandle handle = static_cast<RenderableHandle>(renderables.size());
        renderables.push_back(renderable);
        return handle;
    }

    bool RenderScene::updateRenderableTransform(RenderableHandle handle, const glm::mat4 &worldTransform)
    {
        if (handle >= renderables.size())
        {
            LOG_ERROR("Invalid RenderableHandle {}.", handle);
            return false;
        }

        Renderable &renderable = renderables[handle];
        renderable.worldTransform = worldTransform;
        updateRenderableWorldBounds(renderable);
        return true;
    }

    /// @brief Uploads all pending render resources to the GPU
    /// @return True if successful, false otherwise
    bool RenderScene::uploadPendingResources()
    {
        if (!initialized || uploadManager == nullptr)
        {
            LOG_ERROR("RenderScene is not initialized.");
            return false;
        }

        if (!ensureDefaultResources())
        {
            return false;
        }

        if (imageResourcesDirty && !uploadAllSceneImages())
        {
            return false;
        }

        if (samplerResourcesDirty && !createAllSceneSamplers())
        {
            return false;
        }

        // material should update after images and samplers, since it depends on them
        if (materialResourcesDirty && !rebuildMaterialTableBuffer())
        {
            return false;
        }

        // mesh resources should update after materials, since submeshes may reference materials
        if (meshResourcesDirty && !rebuildMeshResources())
        {
            return false;
        }

        return true;
    }

    RenderSceneInput RenderScene::getRenderInput() const
    {
        RenderSceneInput input{};
        input.vertexBuffer = vertexBuffer.buffer;
        input.indexBuffer = indexBuffer.buffer;
        input.meshes = meshes;
        input.meshLods = meshLods;
        input.submeshes = submeshes;
        input.renderables = renderables;
        input.materialTableBuffer = materialTableBuffer.buffer;
        input.materialTableBufferSize = materialTableBufferSize;
        input.images = gpuImages;
        input.samplers = gpuSamplers;
        return input;
    }

    // make sure default resources (image, sampler, material) exist, create them if they don't
    bool RenderScene::ensureDefaultResources()
    {
        if (hasDefaultResources)
        {
            return true;
        }

        if (images.size() >= MaxTextureTableSize || samplers.size() >= MaxSamplerTableSize || materials.size() >= MaxMaterialTableSize)
        {
            LOG_ERROR("RenderScene has no capacity for default render resources.");
            return false;
        }

        Image image{};
        image.format = Image::Format::RGBA8;
        image.name = "__default_white_1x1";
        image.uri = "__generated";
        image.width = 1;
        image.height = 1;
        image.componentCount = 4;
        image.bitsPerComponent = 8;
        image.data = {255, 255, 255, 255};

        Sampler sampler{};
        sampler.mipmapMode = Sampler::MipmapMode::Linear;
        sampler.maxLod = SamplerLodClampNone;

        defaultWhiteTexture.imageIndex = static_cast<int>(images.size());
        defaultWhiteTexture.samplerIndex = static_cast<int>(samplers.size());
        images.push_back(std::move(image));
        samplers.push_back(std::move(sampler));

        defaultMaterialIndex = static_cast<uint32_t>(materials.size());
        materials.push_back(PBRMaterial{});

        imageResourcesDirty = true;
        samplerResourcesDirty = true;
        materialResourcesDirty = true;
        hasDefaultResources = true;
        return true;
    }

    /// @brief Rebuilds the mesh resources(vertex and index buffers)
    /// @return
    bool RenderScene::rebuildMeshResources()
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        if (!rebuildMeshMetadata(vertices, indices))
        {
            return false;
        }

        // since currently only static mesh, we can just destroy and recreate the buffers
        // TODO: create a fixed size buffer to handle frequently updated meshes, and use staging buffer to update the data
        destroyMeshResources();
        if (vertices.empty() || indices.empty())
        {
            meshResourcesDirty = false;
            return true;
        }

        const vk::DeviceSize vertexBufferSize = sizeof(Vertex) * vertices.size();
        const vk::DeviceSize indexBufferSize = sizeof(uint32_t) * indices.size();
        const VmaAllocationCreateFlags allocationFlags =
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;

        UploadManager::createBuffer(
            allocator,
            vertexBufferSize,
            vk::BufferUsageFlagBits::eVertexBuffer,
            allocationFlags,
            VMA_MEMORY_USAGE_AUTO,
            vertexBuffer.buffer,
            vertexBuffer.allocation,
            "RenderScene.VertexBuffer");
        UploadManager::createBuffer(
            allocator,
            indexBufferSize,
            vk::BufferUsageFlagBits::eIndexBuffer,
            allocationFlags,
            VMA_MEMORY_USAGE_AUTO,
            indexBuffer.buffer,
            indexBuffer.allocation,
            "RenderScene.IndexBuffer");

        UploadManager::tryMapAndTransferBufferData(
            allocator,
            vertexBuffer.allocation,
            vertices.data(),
            vertexBufferSize);
        UploadManager::tryMapAndTransferBufferData(
            allocator,
            indexBuffer.allocation,
            indices.data(),
            indexBufferSize);

        LOG_MESH_TRACE(
            "Rebuilt RenderScene mesh buffers: {} vertices ({} bytes), {} indices ({} bytes), {} meshes, {} submeshes.",
            vertices.size(),
            vertexBufferSize,
            indices.size(),
            indexBufferSize,
            meshes.size(),
            submeshes.size());

        meshResourcesDirty = false;
        return true;
    }

    /// @brief Rebuilds the mesh metadata based on the current mesh data(lods, submeshes, etc.)
    /// @param outVertices
    /// @param outIndices
    /// @return
    bool RenderScene::rebuildMeshMetadata(std::vector<Vertex> &outVertices, std::vector<uint32_t> &outIndices)
    {
        meshes.clear();
        meshLods.clear();
        submeshes.clear();
        outVertices.clear();
        outIndices.clear();

        for (const MeshData &sourceMesh : meshData)
        {
            Mesh mesh{};
            mesh.firstLod = static_cast<uint32_t>(meshLods.size());
            mesh.lodCount = static_cast<uint32_t>(sourceMesh.lods.size());
            mesh.localBounds = sourceMesh.localBounds;

            for (const MeshLodData &sourceLod : sourceMesh.lods)
            {
                if (outVertices.size() + sourceLod.vertices.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max()) ||
                    outIndices.size() + sourceLod.indices.size() > std::numeric_limits<uint32_t>::max())
                {
                    LOG_ERROR("RenderScene mesh buffers exceed drawIndexed offset capacity.");
                    return false;
                }

                const uint32_t globalVertexOffset = static_cast<uint32_t>(outVertices.size());
                const uint32_t globalIndexOffset = static_cast<uint32_t>(outIndices.size());
                outVertices.insert(outVertices.end(), sourceLod.vertices.begin(), sourceLod.vertices.end());
                outIndices.insert(outIndices.end(), sourceLod.indices.begin(), sourceLod.indices.end());

                MeshLod lod{};
                lod.firstSubmesh = static_cast<uint32_t>(submeshes.size());
                lod.submeshCount = static_cast<uint32_t>(sourceLod.submeshes.size());
                lod.localBounds = sourceLod.localBounds;

                for (const SubmeshData &sourceSubmesh : sourceLod.submeshes)
                {
                    const uint64_t endVertex = static_cast<uint64_t>(std::max(0, sourceSubmesh.vertexOffset)) + sourceSubmesh.vertexCount;
                    if (sourceSubmesh.vertexOffset < 0 || endVertex > sourceLod.vertices.size())
                    {
                        LOG_ERROR("Submesh vertex range is outside its MeshLodData vertex array.");
                        return false;
                    }

                    Submesh submesh{};
                    submesh.vertexOffset = static_cast<int32_t>(globalVertexOffset) + sourceSubmesh.vertexOffset;
                    submesh.localBounds = sourceSubmesh.localBounds;
                    submesh.materialIndex = sourceSubmesh.materialIndex >= 0    // use default material index if its invalid
                        ? static_cast<uint32_t>(sourceSubmesh.materialIndex)
                        : defaultMaterialIndex;
                    if (submesh.materialIndex >= materials.size())
                    {
                        LOG_ERROR("Submesh references invalid material index {}.", submesh.materialIndex);
                        return false;
                    }

                    if (sourceLod.indices.empty())
                    {
                        submesh.firstIndex = static_cast<uint32_t>(outIndices.size());
                        submesh.indexCount = sourceSubmesh.vertexCount;
                        for (uint32_t index = 0; index < sourceSubmesh.vertexCount; ++index)
                        {
                            outIndices.push_back(index);
                        }
                    }
                    else
                    {
                        const uint64_t endIndex = static_cast<uint64_t>(sourceSubmesh.firstIndex) + sourceSubmesh.indexCount;
                        if (endIndex > sourceLod.indices.size())
                        {
                            LOG_ERROR("Submesh index range is outside its MeshLodData index array.");
                            return false;
                        }
                        for (uint64_t index = sourceSubmesh.firstIndex; index < endIndex; ++index)
                        {
                            if (sourceLod.indices[index] >= sourceSubmesh.vertexCount)
                            {
                                LOG_ERROR("Submesh contains an index outside its local vertex range.");
                                return false;
                            }
                        }
                        submesh.firstIndex = globalIndexOffset + sourceSubmesh.firstIndex;
                        submesh.indexCount = sourceSubmesh.indexCount;
                    }
                    submeshes.push_back(submesh);
                }

                meshLods.push_back(lod);
            }
            meshes.push_back(mesh);
        }

        for (Renderable &renderable : renderables)
        {
            updateRenderableWorldBounds(renderable);
        }
        return true;
    }

    /// @brief Creates the material table buffer if needed, then uploads the current material data
    /// @return
    bool RenderScene::rebuildMaterialTableBuffer()
    {
        if (materials.size() > MaxMaterialTableSize)
        {
            LOG_ERROR("Number of scene materials {} exceeds table capacity {}.", materials.size(), MaxMaterialTableSize);
            return false;
        }

        // only create the buffer if it doesn't exist
        if (!materialTableBuffer.buffer)
        {
            materialTableBufferSize = sizeof(GlobalMaterialTableItem) * MaxMaterialTableSize;
            UploadManager::createBuffer(
                allocator,
                materialTableBufferSize,
                vk::BufferUsageFlagBits::eStorageBuffer,
                VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                    VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                    VMA_ALLOCATION_CREATE_MAPPED_BIT,
                VMA_MEMORY_USAGE_AUTO,
                materialTableBuffer.buffer,
                materialTableBuffer.allocation,
                "RenderScene.MaterialTableBuffer");
        }

        void *mappedData = nullptr;
        auto res = vmaMapMemory(allocator, materialTableBuffer.allocation, &mappedData);
        VK_CHECK(res);

        GlobalMaterialTableItem *materialTable = static_cast<GlobalMaterialTableItem *>(mappedData);
        std::fill_n(materialTable, MaxMaterialTableSize, GlobalMaterialTableItem{});
        for (uint32_t index = 0; index < materials.size(); ++index)
        {
            const PBRMaterial &material = materials[index];

            // Missing texture slots are represented by textureFlags and are not sampled by the shader:
            // base color falls back to white multiplied by baseColorFactor, metallic-roughness falls back
            // to the material factors with AO 1.0, normal falls back to the interpolated vertex normal,
            // and emissive falls back to black. defaultWhiteTexture provides valid fallback indices and
            // its sampler is also used when an image exists without an explicit sampler.
            uint32_t textureFlags = 0;
            textureFlags |= hasTexture(material.baseColorTexture) ? MaterialTextureFlagBaseColor : 0u;
            textureFlags |= hasTexture(material.metallicRoughnessTexture) ? MaterialTextureFlagMetallicRoughness : 0u;
            textureFlags |= hasTexture(material.normalTexture) ? MaterialTextureFlagNormal : 0u;
            textureFlags |= hasTexture(material.emissiveTexture) ? MaterialTextureFlagEmissive : 0u;
            textureFlags |= hasTexture(material.occlusionTexture) ? MaterialTextureFlagOcclusion : 0u;

            GlobalMaterialTableItem item{};
            item.baseColorFactor = material.baseColorFactor;
            item.materialFactors = glm::vec4(
                material.metallicFactor,
                material.roughnessFactor,
                material.occlusionStrength,
                0.0f);
            item.textureIndices0 = glm::uvec4(
                resolveTextureIndex(material.baseColorTexture, defaultWhiteTexture),
                resolveSamplerIndex(material.baseColorTexture, defaultWhiteTexture),
                resolveTextureIndex(material.metallicRoughnessTexture, defaultWhiteTexture),
                resolveSamplerIndex(material.metallicRoughnessTexture, defaultWhiteTexture));
            item.textureIndices1 = glm::uvec4(
                resolveTextureIndex(material.normalTexture, defaultWhiteTexture),
                resolveSamplerIndex(material.normalTexture, defaultWhiteTexture),
                resolveTextureIndex(material.emissiveTexture, defaultWhiteTexture),
                resolveSamplerIndex(material.emissiveTexture, defaultWhiteTexture));
            item.textureIndices2 = glm::uvec4(
                resolveTextureIndex(material.occlusionTexture, defaultWhiteTexture),
                resolveSamplerIndex(material.occlusionTexture, defaultWhiteTexture),
                0u,
                0u);
            item.textureFlags = glm::uvec4(textureFlags, 0u, 0u, 0u);
            materialTable[index] = item;

            LOG_MATERIAL_TRACE(
                "Material table[{}]: flags {:#x}, texture/sampler indices [{}, {}, {}, {}, {}, {}, {}, {}, {}, {}].",
                index,
                textureFlags,
                item.textureIndices0.x,
                item.textureIndices0.y,
                item.textureIndices0.z,
                item.textureIndices0.w,
                item.textureIndices1.x,
                item.textureIndices1.y,
                item.textureIndices1.z,
                item.textureIndices1.w,
                item.textureIndices2.x,
                item.textureIndices2.y);
        }

        vmaFlushAllocation(allocator, materialTableBuffer.allocation, 0, materialTableBufferSize);
        vmaUnmapMemory(allocator, materialTableBuffer.allocation);
        materialResourcesDirty = false;
        return true;
    }

    bool RenderScene::uploadAllSceneImages()
    {
        if (images.size() > MaxTextureTableSize)
        {
            LOG_ERROR("Number of scene images {} exceeds table capacity {}.", images.size(), MaxTextureTableSize);
            return false;
        }

        destroyImageResources();
        if (!uploadManager->uploadAllImagesToGPU(images, gpuImages))
        {
            LOG_ERROR("Failed to upload RenderScene images.");
            return false;
        }

        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        for (size_t imageIndex = 0; imageIndex < gpuImages.size(); ++imageIndex)
        {
            const std::string sourceName = images[imageIndex].name.empty() ? "Unnamed" : images[imageIndex].name;
            const std::string imageName =
                "RenderScene.Image[" + std::to_string(imageIndex) + "]." + sourceName;
            debugUtils.setObjectName(gpuImages[imageIndex].image, imageName);
            debugUtils.setObjectName(gpuImages[imageIndex].imageView, imageName + ".View");
        }

        imageResourcesDirty = false;
        return true;
    }

    bool RenderScene::createAllSceneSamplers()
    {
        if (samplers.size() > MaxSamplerTableSize)
        {
            LOG_ERROR("Number of scene samplers {} exceeds table capacity {}.", samplers.size(), MaxSamplerTableSize);
            return false;
        }

        destroySamplerResources();
        if (!uploadManager->uploadAllSamplersToGPU(samplers, gpuSamplers))
        {
            LOG_ERROR("Failed to create RenderScene samplers.");
            return false;
        }

        const DebugUtils &debugUtils = VulkanManager::getInstance().getDebugUtils();
        for (size_t samplerIndex = 0; samplerIndex < gpuSamplers.size(); ++samplerIndex)
        {
            debugUtils.setObjectName(
                gpuSamplers[samplerIndex].sampler,
                "RenderScene.Sampler[" + std::to_string(samplerIndex) + "]");
        }

        samplerResourcesDirty = false;
        return true;
    }

    /// @brief Destroys the mesh vertex and index buffers
    void RenderScene::destroyMeshResources()
    {
        if (vertexBuffer.buffer)
        {
            vmaDestroyBuffer(allocator, vertexBuffer.buffer, vertexBuffer.allocation);
            vertexBuffer = {};
        }
        if (indexBuffer.buffer)
        {
            vmaDestroyBuffer(allocator, indexBuffer.buffer, indexBuffer.allocation);
            indexBuffer = {};
        }
    }

    /// @brief Destroys the material table buffer
    void RenderScene::destroyMaterialResources()
    {
        if (materialTableBuffer.buffer)
        {
            vmaDestroyBuffer(allocator, materialTableBuffer.buffer, materialTableBuffer.allocation);
            materialTableBuffer = {};
            materialTableBufferSize = 0;
        }
    }

    void RenderScene::destroyImageResources()
    {
        for (const GPUImage &gpuImage : gpuImages)
        {
            if (gpuImage.imageView)
            {
                device.destroyImageView(gpuImage.imageView);
            }
            if (gpuImage.image && gpuImage.allocation)
            {
                vmaDestroyImage(allocator, gpuImage.image, gpuImage.allocation);
            }
        }
        gpuImages.clear();
    }

    void RenderScene::destroySamplerResources()
    {
        for (const GPUSampler &gpuSampler : gpuSamplers)
        {
            if (gpuSampler.sampler)
            {
                device.destroySampler(gpuSampler.sampler);
            }
        }
        gpuSamplers.clear();
    }

    /// @brief Updates the world-space bounding box.
    void RenderScene::updateRenderableWorldBounds(Renderable &renderable) const
    {
        if (renderable.mesh >= meshData.size())
        {
            renderable.worldBounds = {};
            return;
        }

        renderable.worldBounds = meshData[renderable.mesh].localBounds.transformed(renderable.worldTransform);
    }
}
