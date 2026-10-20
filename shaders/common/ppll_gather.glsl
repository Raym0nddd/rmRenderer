#define PPLL_DESCRIPTOR_SET 6
#include "ppll_resources.glsl"

void StorePpllFragment(vec3 color, float alpha)
{
    // Finish texture sampling before excluding helper invocations from storage accesses.
    if (gl_HelperInvocation)
    {
        return;
    }
    // The first 32 mask bits cover the supported 2x/4x modes; single-sample uses bit zero.
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    uint coverageMask = 1u;
#ifdef RM_PPLL_COVERAGE
    coverageMask = uint(gl_SampleMaskIn[0]);
#endif
    if (coverageMask == 0u || alpha <= 0.0)
    {
        return;
    }
    // Store scene-linear premultiplied radiance; invalid input must not enter the sorted list.
    vec4 premultiplied = vec4(color * alpha, alpha);
    if (any(isnan(premultiplied)) || any(isinf(premultiplied)) ||
        isnan(gl_FragCoord.z) || isinf(gl_FragCoord.z))
    {
        FlagPpllPixel(pixel, PPLL_INVALID_VALUE);
        return;
    }

    // One fetch-add per fragment isolates the globally contended CAS retry loop.
    // This diagnostic allocator requires fewer than 2^32 allocation attempts per frame.
    uint index = atomicAdd(ppllCounters.allocatedNodes, 1u);
    if (index >= nodeCapacity)
    {
        // A rejected ticket must never be published as a head or used to address the pool.
        atomicAdd(ppllCounters.poolOverflowFragments, 1u);
        FlagPpllPixel(pixel, PPLL_POOL_OVERFLOW);
        if (index == PPLL_END)
        {
            // Counter wrap can reuse live indices; explicitly invalidate this reference frame.
            FlagPpllPixel(pixel, PPLL_INVALID_LINK);
        }
        return;
    }
    // Gather never reads node payloads; the later pass barrier publishes all writes to Resolve.
    uint oldHead = imageAtomicExchange(ppllHead, pixel, index);
    ppllPool.nodes[index] = PpllNode(premultiplied, gl_FragCoord.z,
        oldHead, stableDrawKey, coverageMask);
}
