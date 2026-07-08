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
        void init();
        void cleanup();

        bool uploadImageToGPU(
            const Image &image,
            GPUImage &gpuImage);
        bool uploadAllImagesToGPU(
            const std::vector<Image> &images, 
            std::vector<GPUImage> &gpuImages);
        bool uploadSamplerToGPU(
            const Sampler &sampler,
            GPUSampler &gpuSampler);
        bool uploadAllSamplersToGPU(
            const std::vector<Sampler> &samplers, 
            std::vector<GPUSampler> &gpuSamplers);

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

        static void tryMapAndTransferBufferData(
            VmaAllocator allocator,
            VmaAllocation allocation,
            const void *data,
            size_t size);

    private:
        friend class Singleton<UploadManager>;

        UploadManager() = default;
        ~UploadManager() = default;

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
        
        // Staging Buffer
        GPUBuffer stagingBuffer;
        size_t stagingBufferSize = 0;   // in bytes
    };
} // namespace rmRenderer

