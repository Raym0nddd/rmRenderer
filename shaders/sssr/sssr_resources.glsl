#ifndef RM_SSSR_RESOURCES_GLSL
#define RM_SSSR_RESOURCES_GLSL
#include "sssr_common.glsl"

layout(set = 0, binding = 1) uniform sampler2D depthTexture;
layout(set = 0, binding = 2) uniform sampler2D surfaceTexture;
layout(set = 0, binding = 3) uniform sampler2D depthPyramid;
layout(set = 0, binding = 4) uniform sampler2D opaqueRadiance;
layout(set = 0, binding = 5) uniform sampler2D rawReflection;
layout(set = 0, binding = 6) uniform sampler2D rayLengthTexture;
layout(set = 0, binding = 7) uniform sampler2D previousReflection;
layout(set = 0, binding = 8) uniform sampler2D previousDepth;
layout(set = 0, binding = 9) uniform sampler2D previousSurface;
layout(set = 0, binding = 10) uniform sampler2D previousMoments;
layout(set = 0, binding = 11) uniform sampler2D reprojectedReflection;
layout(set = 0, binding = 12) uniform sampler2D filteredReflection;
layout(rgba16f, set = 0, binding = 13) uniform writeonly image2D radianceOutput;
layout(rgba16f, set = 0, binding = 14) uniform writeonly image2D momentsOutput;
layout(r32f, set = 0, binding = 15) uniform writeonly image2D rayLengthOutput;

bool ReflectionPixelValid(ivec2 pixel)
{
    return all(lessThan(pixel, ivec2(reflectionData.viewport.xy)));
}

// First implementation supports static geometry. Actual raster matrices include camera jitter.
bool ReflectionHistoryCandidate(vec2 uv, vec3 worldPosition, vec3 normal, float roughness, bool virtualPosition,
    out vec4 history, out vec4 moments)
{
    history = vec4(0.0);
    moments = vec4(0.0);
    if (!ReflectionInside(uv))
    {
        return false;
    }
    vec4 oldSurface = textureLod(previousSurface, uv, 0.0);
    float oldDepth = textureLod(previousDepth, uv, 0.0).r;
    if (oldSurface.a < 0.5 || oldDepth >= 1.0 ||
        dot(OctDecode(oldSurface.rg), normal) < 0.9 || abs(oldSurface.b - roughness) > 0.08)    // reprojected normal and roughness must match the current surface
    {
        return false;
    }
    vec4 oldWorld = reflectionData.previousInverseRasterViewProjection * vec4(uv * 2.0 - 1.0, oldDepth, 1.0);
    if (abs(oldWorld.w) < 1e-6) // prevent division by zero and NaN in the next step
    {
        return false;
    }
    oldWorld.xyz /= oldWorld.w;
    // Plane distance also permits the virtual-position reprojection on a smooth mirror plane.
    float planeError = abs(dot(oldWorld.xyz - worldPosition, normal));
    float threshold = max(0.001, reflectionData.traceParams.y * 0.25);
    if (planeError > threshold)
    {
        return false;
    }
    float worldPixelSize = length((reflectionData.previousView * vec4(worldPosition, 1.0)).xyz) *
        reflectionData.viewport.w / max(abs(reflectionData.projection[1][1]), 1e-4);
    if (!virtualPosition && length(oldWorld.xyz - worldPosition) > threshold + worldPixelSize * 3.0)
    {
        return false;
    }
    history = textureLod(previousReflection, uv, 0.0);
    moments = textureLod(previousMoments, uv, 0.0);
    return !any(isnan(history)) && !any(isinf(history)) &&
        !any(isnan(moments)) && !any(isinf(moments));
}

bool ReprojectReflection(ivec2 pixel, out vec4 history, out vec4 moments)
{
    history = texelFetch(rawReflection, pixel, 0);
    moments = vec4(0.0);
    if (reflectionData.denoiseParams.y < 0.5 || reflectionData.denoiseParams.z < 0.5)   // history invalid or temporal disabled
    {
        return false;
    }
    vec2 uv = (vec2(pixel) + 0.5) * reflectionData.viewport.zw;
    float depth = texelFetch(depthTexture, pixel, 0).r;
    vec4 surface = texelFetch(surfaceTexture, pixel, 0);
    if (depth >= 1.0 || surface.a < 0.5)    // no surface
    {
        return false;
    }
    vec3 worldPosition = ReflectionWorldPosition(uv, depth);
    vec3 normal = OctDecode(surface.rg);
    vec4 clip = reflectionData.previousRasterViewProjection * vec4(worldPosition, 1.0);
    vec4 surfaceHistory = vec4(0.0);
    vec4 surfaceMoments = vec4(0.0);
    bool surfaceValid = clip.w > 0.0 && ReflectionHistoryCandidate(
        clip.xy / clip.w * 0.5 + 0.5, worldPosition, normal, surface.b, false, surfaceHistory, surfaceMoments);

    // Mirror parallax is not surface motion. Reproject a virtual point beyond the mirror,
    // following FidelityFX DNSR's reflected-distance construction, then select by local radiance.
    float rayLength = texelFetch(rayLengthTexture, pixel, 0).r;
    vec3 viewPosition = ReflectionViewPosition(uv, depth);
    vec3 virtualView = normalize(viewPosition) * (length(viewPosition) + rayLength);
    vec3 virtualWorld = (reflectionData.inverseView * vec4(virtualView, 1.0)).xyz;
    vec4 virtualClip = reflectionData.previousRasterViewProjection * vec4(virtualWorld, 1.0);
    vec4 virtualHistory = vec4(0.0);
    vec4 virtualMoments = vec4(0.0);
    bool virtualValid = rayLength > 0.0 && surface.b < 0.3 && virtualClip.w > 0.0 &&
        ReflectionHistoryCandidate(virtualClip.xy / virtualClip.w * 0.5 + 0.5,
            worldPosition, normal, surface.b, true, virtualHistory, virtualMoments);
    vec4 current = texelFetch(rawReflection, pixel, 0);
    if (virtualValid && (!surfaceValid || length(virtualHistory.rgb - current.rgb) < length(surfaceHistory.rgb - current.rgb)))
    {
        history = virtualHistory;
        moments = virtualMoments;
        return true;
    }
    if (surfaceValid)
    {
        history = surfaceHistory;
        moments = surfaceMoments;
    }
    return surfaceValid;
}
#endif
