#version 460
#pragma shader_stage(fragment)

#include "common/color_space.glsl"

layout(set = 0, binding = 0) uniform sampler2D hdrColor;

layout(push_constant) uniform PushConstants
{
    float exposureEV;
    uint encodeOutputSrgb;
};

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

void main()
{
    vec2 uv = inNdc * 0.5 + 0.5;
    vec3 hdr = max(texture(hdrColor, uv).rgb, vec3(0.0));
    vec3 exposed = hdr * exp2(exposureEV);
    vec3 mapped = exposed / (vec3(1.0) + exposed);

    if (encodeOutputSrgb != 0u)
    {
        mapped = LinearToSrgb(mapped);
    }

    outColor = vec4(mapped, 1.0);
}
