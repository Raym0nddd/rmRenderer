#ifndef RM_OIT_COMPOSITE_GLSL
#define RM_OIT_COMPOSITE_GLSL

layout(push_constant) uniform OitCompositePushConstants
{
    uint debugView;
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

void CompositeOit(vec4 accumulation, float revealage)
{
    if (any(isnan(accumulation)) || any(isinf(accumulation)) ||
        isnan(revealage) || isinf(revealage))
    {
        outColor = vec4(1.0, 0.0, 1.0, 1.0);
        outReactive = vec4(1.0);
        return;
    }
    float coverage = 1.0 - clamp(revealage, 0.0, 1.0);
    vec3 averageColor = accumulation.rgb / max(accumulation.a, 1e-5);
    outColor = vec4(averageColor * coverage, coverage);
    outReactive = vec4(coverage);
    if (debugView == 1u)
    {
        outColor = vec4(accumulation.rgb / (vec3(1.0) + max(accumulation.rgb, vec3(0.0))), 1.0);
    }
    else if (debugView == 2u)
    {
        outColor = vec4(vec3(accumulation.a / (1.0 + accumulation.a)), 1.0);
    }
    else if (debugView == 3u)
    {
        outColor = vec4(vec3(revealage), 1.0);
    }
    else if (debugView == 4u)
    {
        outColor = vec4(vec3(coverage), 1.0);
    }
    else if (debugView == 5u)
    {
        outColor = vec4(averageColor, 1.0);
    }
}

#endif
