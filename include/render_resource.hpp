#pragma once

#include "aabb.hpp"
#include "my_glm.hpp"
#include "my_vulkan.hpp"

#include <vma/vk_mem_alloc.h>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace rmRenderer
{
    inline constexpr uint32_t MaxMaterialTableSize = 64;
    inline constexpr uint32_t MaxTextureTableSize = 128;
    inline constexpr uint32_t MaxSamplerTableSize = 32;
    inline constexpr int32_t InvalidMaterialIndex = -1;

    enum class MaterialAlphaMode : uint32_t
    {
        Opaque = 0,
        Mask = 1,
        Blend = 2,
    };

    enum MaterialRenderFlagBits : uint32_t
    {
        MaterialRenderFlagDoubleSided = 1u << 0u,
    };

    using MeshHandle = uint32_t;
    using RenderableHandle = uint32_t;
    inline constexpr MeshHandle InvalidMeshHandle = std::numeric_limits<MeshHandle>::max();

#pragma region CPU Resources Abstraction
    // CPU-side texture reference loaded by asset loaders.
    struct Texture
    {
        int imageIndex = -1;
        int samplerIndex = -1;
        glm::vec2 offset{0.0f};
        glm::vec2 scale{1.0f};
        float rotation = 0.0f; // KHR_texture_transform, radians; only TEXCOORD_0 is available.
    };

    // TODO: Add another material representation only when a non-PBR path is implemented.
    struct PBRMaterial
    {
        glm::vec4 baseColorFactor{1.0f};
        float metallicFactor = 0.0f;
        float roughnessFactor = 1.0f;
        float occlusionStrength = 1.0f;
        float alphaCutoff = 0.5f;
        MaterialAlphaMode alphaMode = MaterialAlphaMode::Opaque;
        bool doubleSided = false;

        Texture baseColorTexture;
        Texture metallicRoughnessTexture;
        Texture normalTexture;
        Texture emissiveTexture;
        Texture occlusionTexture;
    };

    struct Image
    {
        enum class Format
        {
            Unknown,
            R8,
            RG8,
            RGB8,
            RGBA8,
            R16,
            RG16,
            RGB16,
            RGBA16,
            RGBA16F,
            RGBA32F
        } format = Format::Unknown;

        std::string name;
        std::string uri; // used for debugging, not used for loading

        size_t width = 0;
        size_t height = 0;
        size_t componentCount = 0;
        size_t bitsPerComponent = 0;

        bool isSRGB = false;
        bool isHDR = false;

        std::vector<uint8_t> data;
    };

    // CPU-side equivalent of Vulkan VK_LOD_CLAMP_NONE.
    static constexpr float SamplerLodClampNone = VK_LOD_CLAMP_NONE;

    struct Sampler
    {
        enum class Filter
        {
            Nearest,
            Linear
        };

        Filter minFilter = Filter::Linear;
        Filter magFilter = Filter::Linear;

        enum class WrapMode
        {
            Repeat,
            MirroredRepeat,
            ClampToEdge
        };

        WrapMode wrapS = WrapMode::Repeat;
        WrapMode wrapT = WrapMode::Repeat;
        WrapMode wrapR = WrapMode::Repeat;

        enum class MipmapMode
        {
            None,
            Nearest,
            Linear
        };

        MipmapMode mipmapMode = MipmapMode::Linear;

        float minLod = 0.0f;
        float maxLod = SamplerLodClampNone;
    };

    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec2 texCoord;

        glm::vec4 tangent;
    };

    struct SubmeshData
    {
        uint32_t firstIndex = 0;
        uint32_t indexCount = 0;
        int32_t vertexOffset = 0;
        uint32_t vertexCount = 0;

        int32_t materialIndex = InvalidMaterialIndex;
        AABB localBounds{};
    };

    struct MeshLodData
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<SubmeshData> submeshes;

        AABB localBounds{};
    };

    struct MeshData
    {
        std::vector<MeshLodData> lods;
        AABB localBounds{};
    };

    struct RenderableData
    {
        uint32_t meshIndex = 0;
        glm::mat4 worldTransform{1.0f};
        bool castsShadow = true;
    };

    /// @brief A collection of render assets that can be added to a RenderScene.
    struct RenderAssetData
    {
        std::vector<MeshData> meshes;
        std::vector<PBRMaterial> materials;
        std::vector<Image> images;
        std::vector<Sampler> samplers;
        std::vector<RenderableData> renderables;
    };

#pragma endregion

#pragma region Runtime Render Data
    struct Mesh
    {
        uint32_t firstLod = 0;
        uint32_t lodCount = 0;
        AABB localBounds{};
    };

    struct MeshLod
    {
        uint32_t firstSubmesh = 0;
        uint32_t submeshCount = 0;
        AABB localBounds{};
    };

    struct Submesh
    {
        uint32_t firstIndex = 0;
        uint32_t indexCount = 0;
        int32_t vertexOffset = 0;

        uint32_t materialIndex = 0;
        AABB localBounds{};
    };

    struct Renderable
    {
        MeshHandle mesh = InvalidMeshHandle;
        glm::mat4 worldTransform{1.0f};
        AABB worldBounds{};
        bool visible = true;
        bool castsShadow = true;
    };
#pragma endregion

#pragma region GPU Resources Abstraction
    struct GPUImageDesc
    {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t depth = 0;

        uint32_t mipLevels = 0;
        uint32_t arrayLayers = 0;

        vk::Format format = vk::Format::eUndefined;
        vk::ImageType imageType = vk::ImageType::e2D;
        vk::ImageViewType viewType = vk::ImageViewType::e2D;
        vk::SampleCountFlagBits samples =
            vk::SampleCountFlagBits::e1;
        vk::ImageAspectFlags viewAspect =
            vk::ImageAspectFlagBits::eColor;
        vk::ImageUsageFlags usage{};
        vk::ImageCreateFlags flags{};
    };

    struct GPUImage
    {
        vk::Image image = nullptr;
        VmaAllocation allocation = nullptr;
        vk::ImageView imageView = nullptr;

        // meta information for resource management
        GPUImageDesc desc;
    };

    struct GPUSampler
    {
        vk::SamplerCreateInfo samplerInfo{};
        vk::Sampler sampler = nullptr;
    };

    struct GPUBuffer
    {
        vk::Buffer buffer = nullptr;
        VmaAllocation allocation = nullptr;
    };

#pragma endregion
} // namespace rmRenderer
