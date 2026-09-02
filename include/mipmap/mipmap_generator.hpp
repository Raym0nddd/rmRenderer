#pragma once
#include "util/singleton_template.hpp"
#include "render_resource.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace rmRenderer
{
    // Supports compute-based cubemap mipmap generation and transfer-blit Image2D mipmap generation.
    // TODO: Evaluate SPD if mipmap generation becomes a measured bottleneck.
    class MipmapGenerator : public Singleton<MipmapGenerator>
    {
    public:
        enum class MipmapType
        {
            Cubemap = 0,
            Image2D,
            Count
        };

        bool init();
        bool cleanup();

        // Cubemap images must include eSampled and eStorage usage.
        // Image2D mipmap generation uses transfer blits and requires eSampled, eTransferSrc and eTransferDst usage.
        void generateMipmaps(GPUImage &image);
        void generateMipmaps(
            GPUImage &image,
            vk::ImageLayout currentLayout,
            vk::ImageLayout targetLayout);

        static uint32_t calculateMipLevels(uint32_t width, uint32_t height)
        {
            if (width == 0 || height == 0)
                return 1; // at least one mip level for valid images

            return static_cast<uint32_t>(std::floor(std::log2(std::max(width, height)))) + 1;
        }

        static uint32_t calculateMipLevels(uint32_t size)
        {
            return calculateMipLevels(size, size);
        }

    private:
        friend class Singleton<MipmapGenerator>;

        MipmapGenerator() = default;
        ~MipmapGenerator() = default;

        struct PushConstantsGenerateMipmap
        {
            uint32_t srcWidth;
            uint32_t srcHeight;
            uint32_t dstWidth;
            uint32_t dstHeight;
        };

        static constexpr uint32_t MipmapLocalSizeX = 16;
        static constexpr uint32_t MipmapLocalSizeY = 16;
        static constexpr uint32_t CubemapLayerCount = 6;
        static constexpr uint32_t MaxMipmapDescriptorSets = 64;

        vk::Device device;
        VmaAllocator allocator;

        // pipelines and descriptor sets for mipmap generation
        vk::DescriptorSetLayout descriptorSetLayoutCubemap;
        vk::DescriptorPool descriptorPoolCubemap;
        std::vector<vk::DescriptorSet> descriptorSetsCubemap;
        vk::PipelineLayout pipelineLayoutCubemap;
        vk::Pipeline pipelineCubemap;
        vk::Sampler samplerCubemap;

        // pipeline for 2D Image mipmap generation
        // ...

        bool initialized = false; // lazy initialization
        bool ensureInitialized();

        bool createDescriptorSetLayout();
        bool createDescriptorSet();
        bool createPipelineLayout();
        bool createPipeline();
        bool createSampler();

        bool isCubemap(const GPUImage &image) const;
        bool isImage2D(const GPUImage &image) const;
        void generateCubemapMipmaps(
            GPUImage &image,
            vk::ImageLayout currentLayout,
            vk::ImageLayout targetLayout);
        void generateImage2DMipmaps(
            GPUImage &image,
            vk::ImageLayout currentLayout,
            vk::ImageLayout targetLayout);

        uint32_t mipDimension(uint32_t baseDimension, uint32_t mipLevel)
        {
            return std::max(1u, baseDimension >> mipLevel);
        }
    };
} // namespace rmRenderer

