#version 460
#pragma shader_stage(fragment)

layout(set = 0, binding = 0) uniform sampler2D hdrColor;

layout(push_constant) uniform PushConstants
{
    float exposureEV;
    uint encodeOutputSrgb;
};

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

vec3 LinearToSrgb(vec3 linearColor)
{
    bvec3 useLinearSegment =
        lessThanEqual(linearColor, vec3(0.0031308));
    vec3 linearSegment = linearColor * 12.92;
    vec3 nonlinearSegment =
        1.055 * pow(linearColor, vec3(1.0 / 2.4)) - 0.055;
    return mix(nonlinearSegment, linearSegment, useLinearSegment);
}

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
