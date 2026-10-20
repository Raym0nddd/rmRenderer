#ifndef RM_PPLL_RESOURCES_GLSL
#define RM_PPLL_RESOURCES_GLSL

const uint PPLL_END = 0xffffffffu;
const uint PPLL_POOL_OVERFLOW = 1u;
const uint PPLL_SORT_OVERFLOW = 2u;
const uint PPLL_TRAVERSAL_OVERFLOW = 4u;
const uint PPLL_INVALID_LINK = 8u;
const uint PPLL_INVALID_VALUE = 16u;

// Match PpllNode in C++: vec4 at 0, depth/next/key/mask at 16/20/24/28, stride 32.
struct PpllNode
{
    vec4 premultipliedColor;
    float depth;
    uint next;
    uint stableDrawKey;
    uint coverageMask;
};

// Integer storage images have no sampler; all shader accesses require GENERAL layout.
layout(set = PPLL_DESCRIPTOR_SET, binding = 0, r32ui) uniform uimage2D ppllHead;
layout(std430, set = PPLL_DESCRIPTOR_SET, binding = 1) buffer PpllNodeBuffer
{
    PpllNode nodes[];
} ppllPool;
layout(std430, set = PPLL_DESCRIPTOR_SET, binding = 2) buffer PpllCounterBuffer
{
    uint allocatedNodes; // Allocation attempts, including rejected tickets; no longer saturates.
    uint poolOverflowFragments;
    uint poolOverflowPixels;
    uint sortOverflowPixels;
    uint traversalOverflowPixels;
    uint invalidLinkPixels;
    uint invalidValuePixels;
    uint maxChainLength;
} ppllCounters;
layout(set = PPLL_DESCRIPTOR_SET, binding = 3, r32ui) uniform uimage2D ppllPixelStatus;

void FlagPpllPixel(ivec2 pixel, uint flag)
{
    // MSAA resolve invocations share this image. Count each error once per pixel.
    uint previous = imageAtomicOr(ppllPixelStatus, pixel, flag);
    if ((previous & flag) != 0u)
    {
        return;
    }
    // Only the invocation first setting this error bit increments its pixel counter.
    if (flag == PPLL_POOL_OVERFLOW)
    {
        atomicAdd(ppllCounters.poolOverflowPixels, 1u);
    }
    if (flag == PPLL_SORT_OVERFLOW)
    {
        atomicAdd(ppllCounters.sortOverflowPixels, 1u);
    }
    if (flag == PPLL_TRAVERSAL_OVERFLOW)
    {
        atomicAdd(ppllCounters.traversalOverflowPixels, 1u);
    }
    if (flag == PPLL_INVALID_LINK)
    {
        atomicAdd(ppllCounters.invalidLinkPixels, 1u);
    }
    if (flag == PPLL_INVALID_VALUE)
    {
        atomicAdd(ppllCounters.invalidValuePixels, 1u);
    }
}
#endif
