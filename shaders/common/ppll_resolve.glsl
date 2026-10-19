#define PPLL_DESCRIPTOR_SET 0
#include "ppll_resources.glsl"

layout(constant_id = 0) const uint MAX_SORTED_FRAGMENTS = 64u;
layout(push_constant) uniform PpllResolveConstants
{
    uint nodeCapacity;
    uint debugView;
    uint maxTraversalNodes;
    uint inspectedLayer;
};
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

bool PpllNodeBefore(PpllNode a, PpllNode b)
{
    if (a.depth != b.depth)
    {
        return a.depth < b.depth;
    }
    if (a.stableDrawKey != b.stableDrawKey)
    {
        return a.stableDrawKey < b.stableDrawKey;
    }
    // Define coincident-layer order without depending on atomic insertion order.
    for (uint channel = 0u; channel < 4u; ++channel)
    {
        if (a.premultipliedColor[channel] != b.premultipliedColor[channel])
        {
            return a.premultipliedColor[channel] < b.premultipliedColor[channel];
        }
    }
    return a.coverageMask < b.coverageMask;
}

void main()
{
    // Helper atomics have undefined return values, so never traverse storage as a helper.
    if (gl_HelperInvocation)
    {
        outColor = vec4(0.0);
        outReactive = vec4(0.0);
        return;
    }
    // Select this sample without multiplying Gather shading or shared node storage.
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    uint sampleBit = 1u;
#ifdef RM_PPLL_RESOLVE_MSAA
    sampleBit = 1u << uint(gl_SampleID);
#endif
    PpllNode sorted[MAX_SORTED_FRAGMENTS];
    uint count = 0u;
    uint chainLength = 0u;
    uint flags = imageAtomicOr(ppllPixelStatus, pixel, 0u);
    uint index = imageLoad(ppllHead, pixel).r;
    uint allocatedNodes = min(ppllCounters.allocatedNodes, nodeCapacity);
    // Traverse with a hard bound, validate nodes, and sort only those covering this sample.
    while (index != PPLL_END && chainLength < maxTraversalNodes)
    {
        if (index >= allocatedNodes)
        {
            flags |= PPLL_INVALID_LINK;
            break;
        }
        PpllNode node = ppllPool.nodes[index];
        index = node.next;
        ++chainLength;
        if (any(isnan(node.premultipliedColor)) || any(isinf(node.premultipliedColor)) ||
            isnan(node.depth) || isinf(node.depth))
        {
            flags |= PPLL_INVALID_VALUE;
            continue;
        }
        if ((node.coverageMask & sampleBit) == 0u)
        {
            continue;
        }
        if (count == MAX_SORTED_FRAGMENTS)
        {
            flags |= PPLL_SORT_OVERFLOW;
            continue;
        }
        // Insertion sort preserves near-to-far order without depending on atomic insertion order.
        uint position = count;
        while (position > 0u)
        {
            if (!PpllNodeBefore(node, sorted[position - 1u]))
            {
                break;
            }
            sorted[position] = sorted[position - 1u];
            --position;
        }
        sorted[position] = node;
        ++count;
    }
    // A bounded or corrupt list is diagnostic output, never a silently truncated reference.
    if (index != PPLL_END && (flags & PPLL_INVALID_LINK) == 0u)
    {
        flags |= PPLL_TRAVERSAL_OVERFLOW;
    }
    atomicMax(ppllCounters.maxChainLength, chainLength);
    for (uint flag = PPLL_SORT_OVERFLOW; flag <= PPLL_INVALID_VALUE; flag <<= 1u)
    {
        if ((flags & flag) != 0u)
        {
            FlagPpllPixel(pixel, flag);
        }
    }

    // Front-to-back premultiplied composition: P += T * Pi, T *= (1 - alpha_i).
    vec3 color = vec3(0.0);
    float transmittance = 1.0;
    for (uint i = 0u; i < count; ++i)
    {
        color += transmittance * sorted[i].premultipliedColor.rgb;
        transmittance *= 1.0 - sorted[i].premultipliedColor.a;
    }
    if (any(isnan(color)) || any(isinf(color)) || isnan(transmittance) || isinf(transmittance))
    {
        flags |= PPLL_INVALID_VALUE;
        FlagPpllPixel(pixel, PPLL_INVALID_VALUE);
    }
    // Fixed-function ONE/ONE_MINUS_SRC_ALPHA blending combines this result with each opaque sample.
    float coverage = 1.0 - transmittance;
    outColor = vec4(color, coverage);
    // CLEAR=0 and the same ONE/ONE_MINUS_SRC_ALPHA blend as HDR gives coverage.
    outReactive = vec4(coverage);

    // Debug views and error flags override the normal output.
    if (flags != 0u)
    {
        outColor = vec4(1.0, 0.0, 1.0, 1.0);
        outReactive = vec4(1.0);
    }
    if (debugView == 1u)
    {
        float value = float(chainLength) / float(MAX_SORTED_FRAGMENTS);
        outColor = vec4(value, min(value, 1.0), 0.0, 1.0);
    }
    else if (debugView == 2u)
    {
        outColor = vec4(vec3(coverage), 1.0);
    }
    else if (debugView == 3u)
    {
        outColor = vec4((flags & PPLL_POOL_OVERFLOW) != 0u ? 1.0 : 0.0,
            (flags & (PPLL_SORT_OVERFLOW | PPLL_TRAVERSAL_OVERFLOW)) != 0u ? 1.0 : 0.0,
            (flags & (PPLL_INVALID_LINK | PPLL_INVALID_VALUE)) != 0u ? 1.0 : 0.0, 1.0);
    }
    else if (debugView == 4u || debugView == 5u)
    {
        if (inspectedLayer < count)
        {
            float value = debugView == 4u ? sorted[inspectedLayer].depth :
                float(sorted[inspectedLayer].coverageMask) / 15.0;
            outColor = vec4(vec3(value), 1.0);
        }
        else
        {
            outColor = vec4(0.0, 0.0, 0.0, 1.0);
        }
    }
}
