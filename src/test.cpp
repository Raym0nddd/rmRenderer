// #include "rmRenderer.hpp"
// #include "vulkan_manager.hpp"
// #include "camera.hpp"

// struct Vertex
// {
//     float pos[2];
//     float color[3];
// };
// std::array<Vertex, 4> vertices = {
//     Vertex{{-0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}},
//     Vertex{{0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
//     Vertex{{0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
//     Vertex{{-0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}},
// };
// std::array<uint16_t, 6> indices = {
//     0,
//     1,
//     2,
//     2,
//     3,
//     0,
// };

// Class TestRenderer : public VulkanManager
// {
//     override void setup() override;
//     override void recordCmd(vk::CommandBuffer commandBuffer, uint32_t imageIndex) override;

// private:
//     Camera camera;
//     vk::Buffer vertexBuffer, indexBuffer;
//     VmaAllocation vbAlloc, ibAlloc;

//     vk::Buffer uniformBuffer;
//     VmaAllocation ubAlloc;

//     vk::DescriptorSetLayout descriptorSetLayout;
//     vk::DescriptorPool descriptorPool;
//     vk::UBODescriptorSet uboDescriptorSet;

//     vk::Pipeline pipeline_rect;
//     vk::PipelineLayout pipelineLayout_rect;

//     vk::Image depthImage;
//     vk::ImageView depthImageView;
//     VmaAllocation depthImageAlloc;
// }

// void InitGPUBuffer(
//     VmaAllocator allocator,
//     size_t size,
//     vk::BufferUsageFlags usage,
//     VmaMemoryUsage memoryUsage,
//     vk::Buffer &buffer,
//     VmaAllocation &allocation)
// {
//     vk::BufferCreateInfo bufferInfo{};
//     bufferInfo.setSize(size)
//         .setUsage(usage)
//         .setSharingMode(vk::SharingMode::eExclusive);

//     VmaAllocationCreateInfo allocInfo{};
//     allocInfo.usage = memoryUsage;
//     allocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
//                       VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
//                       VMA_ALLOCATION_CREATE_MAPPED_BIT;

//     auto res = vmaCreateBuffer(
//         allocator,
//         reinterpret_cast<const VkBufferCreateInfo *>(&bufferInfo),
//         &allocInfo,
//         reinterpret_cast<VkBuffer *>(&buffer),
//         &allocation,
//         nullptr);
//     VK_CHECK(res);
// }

// void TestRenderer::TEST_setUp()
// {
//     camera.setPosition({0.0f, 0.0f, 2.0f});
//     camera.setTarget({0.0f, 0.0f, 0.0f});
//     camera.setUp({0.0f, 1.0f, 0.0f});

//     // 1. Vertex Buffer
//     // 2. Index Buffer
//     // 3. Uniform Buffer
//     // 4. DescriptorSetPool, Descriptor Set, Descriptor Set Layout, Pipeline Layout
//     // 5. Pipeline
// }

// void TestRenderer::TEST_cmdDrawRect(vk::CommandBuffer commandBuffer, uint32_t imageIndex)
// {
//     // TODO: test drawing a rectangle with camera
// }