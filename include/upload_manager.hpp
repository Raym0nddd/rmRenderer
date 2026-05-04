#pragma once

#include "render_resource.hpp"
#include "util/singleton_template.hpp"

#include "my_vulkan.hpp"
#include <vma/vk_mem_alloc.h>
#include <vector>

namespace rmRenderer
{
    class UploadManager : public Singleton<UploadManager>
    {
    public:
        UploadManager() = default;
        ~UploadManager() = default;

        void init();
        void cleanup();

        void cacheImage(const Image& image);
        void cacheSampler(const Sampler& sampler);
        void cacheImage(Image&& image);
        void cacheSampler(Sampler&& sampler);

        bool uploadAllImagesToGPU();
        bool uploadAllSamplersToGPU();

        // image must contain data and GPUImage must be allocated
        void transferImageData(
            const Image& image, 
            const GPUImage& gpuImage,
            vk::ImageLayout currentLayout = vk::ImageLayout::eUndefined,
            vk::ImageLayout targetLayout = vk::ImageLayout::eShaderReadOnlyOptimal);

        static void createBuffer(
            VmaAllocator allocator,
            size_t size,
            vk::BufferUsageFlags usage,
            VmaAllocationCreateFlags flags,
            VmaMemoryUsage memoryUsage,
            vk::Buffer &buffer,
            VmaAllocation &allocation);

        static void createImage(
            VmaAllocator allocator,
            const Image& image,
            vk::ImageUsageFlags usage,
            vk::Image &vkImage,
            vk::ImageCreateInfo &imageInfo,
            VmaAllocation &allocation);
        
        void createSampler(
            const Sampler& sampler,
            GPUSampler &gpuSampler);

        static void tryMapAndTransferBufferData(
            VmaAllocator allocator,
            VmaAllocation allocation,
            const void *data,
            size_t size);

    private:
        void resizeStagingBuffer(size_t newSize);
        void startSingleTimeCommands(vk::CommandBuffer &commandBuffer);
        void endSingleTimeCommands(vk::CommandBuffer &commandBuffer);

        vk::Device device;
        VmaAllocator allocator;
        vk::Queue transferQueue;
        vk::CommandPool transferCommandPool;
        vk::CommandBuffer transferCommandBuffer;
        vk::Fence transferFence;

        // temporary storage for loaded images and samplers, put them into SceneMgr later
        inline static std::vector<Image> loadedImages;
        inline static std::vector<Sampler> loadedSamplers;

        // temporary storage for GPU resources, maybe need some better management strategy
        std::vector<GPUImage> gpuImages;
        std::vector<GPUSampler> gpuSamplers;
        
        // Staging Buffer
        GPUBuffer stagingBuffer;
        size_t stagingBufferSize = 0;   // in bytes
    };
} // namespace rmRenderer
