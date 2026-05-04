#pragma once

#include "my_vulkan.hpp"
#include "my_glm.hpp"

#include <vma/vk_mem_alloc.h>
#include <vector>
#include <memory>

namespace rmRenderer
{
    #pragma region CPU Resources Abstraction
    // TODO: only support RGBA8 format for now, other formats can be added later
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

        Texture baseColorTexture;         // Optional
        Texture metallicRoughnessTexture; // Optional
    };

    struct Image
    {
        size_t width;
        size_t height;
        size_t componentCount;
        size_t bitsPerComponent;

        std::vector<uint8_t> data;
    };

    struct Sampler
    {
        enum class Filter
        {
            Nearest,
            Linear,
            NearestMipmapNearest,
            LinearMipmapNearest,
            NearestMipmapLinear,
            LinearMipmapLinear
        } minFilter,
            magFilter;

        enum class WrapMode
        {
            Repeat,
            MirroredRepeat,
            ClampToEdge
        } wrapS,
            wrapT;
    };

    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec2 texCoord;

        glm::vec3 tangent;   // Optional, can be calculated if not provided
        glm::vec3 bitangent; // Optional, can be calculated if not provided
    };

    struct MeshPrimitive
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        PBRMaterial material; // Placeholder for material reference
    };

    struct Mesh
    {
        std::vector<MeshPrimitive> primitives;
    };
    #pragma endregion

    #pragma region GPU Resources Abstraction
    struct GPUImage
    {
        vk::Image image;
        VmaAllocation allocation;
        vk::ImageView imageView;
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


    #pragma endregion
} // namespace rmRenderer
