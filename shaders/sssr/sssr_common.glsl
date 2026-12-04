#ifndef RM_SSSR_COMMON_GLSL
#define RM_SSSR_COMMON_GLSL

#include "../common/octahedral.glsl"

layout(std140, set = 0, binding = 0) uniform ReflectionData
{
    mat4 projection;
    mat4 inverseProjection;
    mat4 view;
    mat4 inverseView;
    mat4 previousRasterViewProjection;
    mat4 previousView;
    mat4 previousInverseRasterViewProjection;
    vec4 viewport;
    vec4 traceParams;       // distance, thickness, normal bias, roughness threshold
    vec4 denoiseParams;     // history weight, history valid, temporal enabled, reserved
    uvec4 frameParams;      // rendered reflection serial, mode, max steps, debug view
    vec4 environmentParams; // prefiltered mip count, reserved
} reflectionData;

vec3 ReflectionViewPosition(vec2 uv, float depth)
{
    vec4 p = reflectionData.inverseProjection * vec4(uv * 2.0 - 1.0, depth, 1.0);
    return p.xyz / p.w;
}

vec3 ReflectionWorldPosition(vec2 uv, float depth)
{
    return (reflectionData.inverseView * vec4(ReflectionViewPosition(uv, depth), 1.0)).xyz;
}

vec3 ReflectionScreenPosition(vec3 p)
{
    vec4 clip = reflectionData.projection * vec4(p, 1.0);
    return vec3(clip.xy / clip.w * 0.5 + 0.5, clip.z / clip.w);
}

bool ReflectionInside(vec2 uv)
{
    return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)));
}

float ReflectionLogLuminance(vec3 value)
{
    // Bounded log moments avoid squaring large HDR values into FP16 overflow.
    return log2(1.0 + min(dot(max(value, vec3(0.0)), vec3(0.2126, 0.7152, 0.0722)), 65504.0));
}

#endif
