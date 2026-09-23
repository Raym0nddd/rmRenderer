#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require

const uint MAX_MATERIALS = 64u;
const uint MAX_TEXTURES = 128u;
const uint MAX_SAMPLERS = 32u;

#include "common/material.glsl"
#include "common/octahedral.glsl"

layout(constant_id = 0) const uint MASKED_PASS = 0u;

layout(location = 0) in vec3 inViewNormal;
layout(location = 1) in vec3 inViewPosition;
layout(location = 2) in vec2 inTexCoord;
layout(location = 0) out vec2 outEncodedNormal;

layout(push_constant) uniform RenderablePushConstants
{
    mat4 model;
    uint materialIndex;
} pushConstants;

layout(set = 1, binding = 0) readonly buffer GlobalMaterialTable
{
    globalMaterialTableEntry materials[MAX_MATERIALS];
};
layout(set = 1, binding = 1) uniform texture2D Textures[MAX_TEXTURES];
layout(set = 1, binding = 2) uniform sampler Samplers[MAX_SAMPLERS];

#include "common/material_alpha.glsl"

void main()
{
    if (MASKED_PASS != 0u)
    {
        globalMaterialTableEntry material = materials[pushConstants.materialIndex];
        if (IsMaterialMaskedFragmentDiscarded(material, inTexCoord))
        {
            discard;
        }
    }

    vec3 normal = normalize(inViewNormal);
    vec3 viewDirection = normalize(-inViewPosition);
    if (dot(normal, viewDirection) < 0.0)
    {
        normal = -normal;
    }
    outEncodedNormal = OctEncode(normal);
}
