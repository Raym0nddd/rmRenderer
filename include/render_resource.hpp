#pragma once

#include "my_vulkan.hpp"
#include "my_glm.hpp"

#include <vma/vk_mem_alloc.h>
#include <vector>
#include <memory>

namespace rmRenderer
{
    #pragma region CPU Resources Abstraction
    // CPU-side texture reference loaded by asset loaders.
    struct Texture
    {
        int imageIndex;   // Index of the image in the GLTF model, used for caching
        int samplerIndex; // Index of the sampler in the GLTF model, used for caching
    };

    // TODO:only support PBR material for now, other types of material can be added later
    struct PBRMaterial
    {
        glm::vec4 baseColorFactor; // RGBA
        float metallicFactor;
        float roughnessFactor;

        Texture baseColorTexture;         
        Texture metallicRoughnessTexture; 
        Texture normalTexture;
        Texture emissiveTexture;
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
        } format;

        std::string name;
        std::string uri; // used for debugging, not used for loading

        size_t width;
        size_t height;
        size_t componentCount;
        size_t bitsPerComponent;

        bool isSRGB; // Whether the image is in sRGB color space
        bool isHDR;  // Whether the image is in HDR format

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

        glm::vec4 tangent;   // Optional, can be calculated if not provided
    };

    struct MeshPrimitive
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        int32_t materialIndex; // Placeholder for material reference
    };

    struct Mesh
    {
        std::vector<MeshPrimitive> primitives;
    };

    struct Renderable
    {
        int32_t meshIndex; // Index of the mesh in the scene
        glm::mat4 transform; // World transform of the renderable
    };

    #pragma endregion

    #pragma region GPU Resources Abstraction
    struct GPUImageDesc
    {
        uint32_t width;
        uint32_t height;
        uint32_t depth;

        uint32_t mipLevels;
        uint32_t arrayLayers;
        
        vk::Format format;
        vk::ImageType imageType;
        vk::ImageViewType viewType;
        vk::ImageUsageFlags usage;
        vk::ImageCreateFlags flags;
    };

    struct GPUImage
    {
        vk::Image image;
        VmaAllocation allocation;
        vk::ImageView imageView;

        // meta information for resource management
        GPUImageDesc desc;
    };

    struct GPUSampler
    {
        vk::SamplerCreateInfo samplerInfo;
        vk::Sampler sampler;
    };

    struct GPUBuffer
    {
        vk::Buffer buffer;
        VmaAllocation allocation;
    };

    struct GPUMesh
    {
        GPUBuffer vertexBuffer;
        GPUBuffer indexBuffer;
        uint32_t vertexCount;
        uint32_t indexCount;

        uint32_t vertexBufferOffset; // Offset in bytes for the vertex buffer
        uint32_t indexBufferOffset;  // Offset in bytes for the index buffer
    };
    #pragma endregion
} // namespace rmRenderer
