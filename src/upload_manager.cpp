#include "upload_manager.hpp"
#include "macro.hpp"

namespace rmRenderer
{
    void UploadManager::createBuffer(
        VmaAllocator allocator,
        size_t size,
        vk::BufferUsageFlags usage,
        VmaAllocationCreateFlags flags,
        VmaMemoryUsage memoryUsage,
        vk::Buffer &buffer,
        VmaAllocation &allocation)
    {
        vk::BufferCreateInfo bufferInfo{};
        bufferInfo.setSize(size)
            .setUsage(usage)
            .setSharingMode(vk::SharingMode::eExclusive);
        VmaAllocationCreateInfo allocInfo{};
        allocInfo.usage = memoryUsage;
        allocInfo.flags = flags;
        auto res = vmaCreateBuffer(
            allocator,
            reinterpret_cast<const VkBufferCreateInfo *>(&bufferInfo),
            &allocInfo,
            reinterpret_cast<VkBuffer *>(&buffer),
            &allocation,
            nullptr);
        VK_CHECK(res);
    }

    void UploadManager::tryMapAndTransferData(
        VmaAllocator allocator,
        VmaAllocation allocation,
        const void *data,
        size_t size)
    {
        void *bufferPtr = nullptr;
        auto res = vmaMapMemory(allocator, allocation, &bufferPtr);
        VK_CHECK(res);

        if (!bufferPtr)
            LOG_ERROR("Failed to map memory for data transfer!");

        memcpy(bufferPtr, data, size);
        vmaFlushAllocation(allocator, allocation, 0, size);
        vmaUnmapMemory(allocator, allocation);
    }
} // namespace rmRenderer
