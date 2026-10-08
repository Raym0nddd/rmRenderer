#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require

layout(set = 0, binding = 0) uniform sampler2D oitAccumulation;
layout(set = 0, binding = 1) uniform sampler2D oitRevealage;
#include "common/oit_composite_common.glsl"

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    CompositeOit(texelFetch(oitAccumulation, pixel, 0),
        texelFetch(oitRevealage, pixel, 0).r);
}
