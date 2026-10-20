#pragma once

#include "my_glm.hpp"
#include "renderer/passes/pass_resource_binding.hpp"

#include <cstddef>
#include <cstdint>

namespace rmRenderer
{
    struct alignas(16) PpllNode
    {
        glm::vec4 premultipliedColor{};
        float depth = 0.0f;
        uint32_t next = 0xffffffffu;
        uint32_t stableDrawKey = 0;
        uint32_t coverageMask = 1;
    };

    static_assert(offsetof(PpllNode, premultipliedColor) == 0);
    static_assert(offsetof(PpllNode, depth) == 16);
    static_assert(offsetof(PpllNode, next) == 20);
    static_assert(offsetof(PpllNode, stableDrawKey) == 24);
    static_assert(offsetof(PpllNode, coverageMask) == 28);
    static_assert(alignof(PpllNode) == 16 && sizeof(PpllNode) == 32);

    struct PpllCounters
    {
        // Fetch-add allocation attempts, including overflow; stored nodes = min(attempts, capacity).
        uint32_t allocatedNodes = 0;
        uint32_t poolOverflowFragments = 0;
        uint32_t poolOverflowPixels = 0;
        uint32_t sortOverflowPixels = 0;
        uint32_t traversalOverflowPixels = 0;
        uint32_t invalidLinkPixels = 0;
        uint32_t invalidValuePixels = 0;
        uint32_t maxChainLength = 0;
    };

    static_assert(offsetof(PpllCounters, allocatedNodes) == 0);
    static_assert(offsetof(PpllCounters, poolOverflowFragments) == 4);
    static_assert(offsetof(PpllCounters, poolOverflowPixels) == 8);
    static_assert(offsetof(PpllCounters, sortOverflowPixels) == 12);
    static_assert(offsetof(PpllCounters, traversalOverflowPixels) == 16);
    static_assert(offsetof(PpllCounters, invalidLinkPixels) == 20);
    static_assert(offsetof(PpllCounters, invalidValuePixels) == 24);
    static_assert(offsetof(PpllCounters, maxChainLength) == 28);
    static_assert(alignof(PpllCounters) == 4 && sizeof(PpllCounters) == 32);

    struct PpllStatistics
    {
        PpllCounters counters{};
        uint64_t frameSerial = 0;
        uint32_t nodeCapacity = 0;
        bool available = false;
        bool referenceOutput = false;

        bool isReferenceValid() const
        {
            return available && referenceOutput && counters.poolOverflowPixels == 0 &&
                counters.sortOverflowPixels == 0 && counters.traversalOverflowPixels == 0 &&
                counters.invalidLinkPixels == 0 && counters.invalidValuePixels == 0;
        }
    };

    // Non-owning bindings. ForwardRenderer owns all referenced frame resources.
    struct PpllFrameBinding
    {
        PassImageBinding head;
        PassImageBinding pixelStatus;
        vk::Buffer nodes = nullptr;
        vk::Buffer counters = nullptr;
        vk::DeviceSize nodeBytes = 0;
        uint32_t nodeCapacity = 0;

        explicit operator bool() const
        {
            return head && pixelStatus && nodes && counters && nodeCapacity > 0 &&
                nodeBytes == vk::DeviceSize(nodeCapacity) * sizeof(PpllNode);
        }
    };
    vk::DescriptorSetLayout createPpllDescriptorSetLayout(
        vk::Device device, const char *debugName);
    void writePpllFrameDescriptors(vk::Device device, vk::DescriptorSet set,
        const PpllFrameBinding &binding);
}
