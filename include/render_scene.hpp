#pragma once

#include "render_resource.hpp"

#include <span>
#include <vector>

namespace rmRenderer
{
    class UploadManager;

    /// @brief A scene representation that holds renderable objects, meshes, materials, textures, and samplers.
    struct RenderSceneInput
    {
        vk::Buffer vertexBuffer = nullptr;
        vk::Buffer indexBuffer = nullptr;
        vk::IndexType indexType = vk::IndexType::eUint32;

        // read-only
        // be careful when rendering data is updated
        std::span<const Mesh> meshes;
        std::span<const MeshLod> meshLods;
        std::span<const Submesh> submeshes;
        std::span<const Renderable> renderables;

        vk::Buffer materialTableBuffer = nullptr;
        vk::DeviceSize materialTableBufferSize = 0;

        // read-only
        std::span<const GPUImage> images;
        std::span<const GPUSampler> samplers;
    };

    class RenderScene
    {
    public:
        RenderScene() = default;
        ~RenderScene() = default;

        RenderScene(const RenderScene &) = delete;
        RenderScene &operator=(const RenderScene &) = delete;

        void init(vk::Device device, VmaAllocator allocator, UploadManager &uploadManager);
        void cleanup();

        bool addRenderAsset(RenderAssetData &&assetData);
        MeshHandle addMesh(MeshData &&mesh);
        uint32_t addMaterial(PBRMaterial &&material);
        uint32_t addImage(Image &&image);
        uint32_t addSampler(Sampler &&sampler);
        RenderableHandle addRenderable(const Renderable &renderable);
        bool updateRenderableTransform(RenderableHandle handle, const glm::mat4 &worldTransform);

        bool uploadPendingResources();
        RenderSceneInput getRenderInput() const;

    private:
        bool ensureDefaultResources();
        bool rebuildMeshResources();
        bool rebuildMeshMetadata(std::vector<Vertex> &outVertices, std::vector<uint32_t> &outIndices);
        bool rebuildMaterialTableBuffer();
        bool uploadAllSceneImages();
        bool createAllSceneSamplers();

        void destroyMeshResources();
        void destroyMaterialResources();
        void destroyImageResources();
        void destroySamplerResources();

        void updateRenderableWorldBounds(Renderable &renderable) const;

        vk::Device device = nullptr;
        VmaAllocator allocator = nullptr;
        UploadManager *uploadManager = nullptr;
        bool initialized = false;

        // cpu-side resources
        std::vector<MeshData> meshData;
        std::vector<PBRMaterial> materials;
        std::vector<Image> images;
        std::vector<Sampler> samplers;

        // gpu resources
        std::vector<Mesh> meshes;
        std::vector<MeshLod> meshLods;
        std::vector<Submesh> submeshes;
        std::vector<Renderable> renderables;

        GPUBuffer vertexBuffer{};
        GPUBuffer indexBuffer{};
        GPUBuffer materialTableBuffer{};
        vk::DeviceSize materialTableBufferSize = 0;

        std::vector<GPUImage> gpuImages;
        std::vector<GPUSampler> gpuSamplers;

        Texture defaultWhiteTexture{};
        uint32_t defaultMaterialIndex = 0;
        bool hasDefaultResources = false;

        bool meshResourcesDirty = false;
        bool materialResourcesDirty = false;
        bool imageResourcesDirty = false;
        bool samplerResourcesDirty = false;
    };
} // namespace rmRenderer
