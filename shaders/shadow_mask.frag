#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require

const uint MAX_MATERIALS = 64u;
const uint MAX_TEXTURES = 128u;
const uint MAX_SAMPLERS = 32u;

#include "common/material.glsl"

layout(location = 0) in vec2 inTexCoord;

layout(push_constant) uniform ShadowPassPushConstants
{
    mat4 lightViewProjectionModel;
    uint materialIndex;
} pushConstants;

layout(set = 0, binding = 0) readonly buffer GlobalMaterialTable
{
    globalMaterialTableEntry materials[MAX_MATERIALS];
};
layout(set = 0, binding = 1) uniform texture2D Textures[MAX_TEXTURES];
layout(set = 0, binding = 2) uniform sampler Samplers[MAX_SAMPLERS];

#include "common/material_alpha.glsl"

void main()
{
    globalMaterialTableEntry material = materials[pushConstants.materialIndex];
    if (IsMaterialMaskedFragmentDiscarded(material, inTexCoord))
    {
        discard;
    }
}
