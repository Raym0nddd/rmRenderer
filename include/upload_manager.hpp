#pragma once

#include "render_resource.hpp"
#include "my_vulkan.hpp"
#include <vma/vk_mem_alloc.h>

namespace rmRenderer
{
    class UploadManager
    {
    public:
        // temporary storage for loaded images and samplers, put them into SceneMgr later
        inline static std::vector<Image> loadedImages;
        inline static std::vector<Sampler> loadedSamplers;

        static void createBuffer(
            VmaAllocator allocator,
            size_t size,
            vk::BufferUsageFlags usage,
            VmaAllocationCreateFlags flags,
            VmaMemoryUsage memoryUsage,
            vk::Buffer &buffer,
            VmaAllocation &allocation);

        static void tryMapAndTransferData(
            VmaAllocator allocator,
            VmaAllocation allocation,
            const void *data,
            size_t size);
    };
} // namespace rmRenderer
