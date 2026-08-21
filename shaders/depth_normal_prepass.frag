#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require

#include "common/octahedral.glsl"

layout(location = 0) in vec3 inViewNormal;
layout(location = 1) in vec3 inViewPosition;
layout(location = 0) out vec2 outEncodedNormal;

void main()
{
    vec3 normal = normalize(inViewNormal);
    vec3 viewDirection = normalize(-inViewPosition);
    if (dot(normal, viewDirection) < 0.0)
    {
        normal = -normal;
    }
    outEncodedNormal = OctEncode(normal);
}
