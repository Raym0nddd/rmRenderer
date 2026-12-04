#ifndef AO_COMMON_GLSL
#define AO_COMMON_GLSL

layout(std140, set = 0, binding = 0) uniform AmbientOcclusionData
{
    mat4 projection;
    mat4 inverseProjection;
    mat4 view;
    vec4 viewport;      // xy: extent, zw: inverse extent
    vec4 params;        // x: radius, y: falloff start, z: bias / thickness, w: intensity
    uvec4 sampleParams; // x/y: algorithm samples, z: noise index, w: depth mip count
} ao;

float reconstructPositiveLinearDepth(
    vec2 uv,
    float deviceDepth,
    mat4 inverseProjection)
{
    vec4 viewPosition = inverseProjection * vec4(uv * 2.0 - 1.0, deviceDepth, 1.0);
    return max(-viewPosition.z / viewPosition.w, 0.0);
}

vec3 reconstructViewPositionFromLinearDepth(
    vec2 uv,
    float positiveLinearDepth,
    mat4 inverseProjection)
{
    vec4 viewRay = inverseProjection * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
    viewRay.xyz /= viewRay.w;
    return viewRay.xyz * (positiveLinearDepth / max(-viewRay.z, 1e-5));
}

#endif // AO_COMMON_GLSL
