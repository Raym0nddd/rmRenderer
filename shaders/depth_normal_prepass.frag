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

layout(location = 0) centroid in vec3 inNormal;
layout(location = 1) centroid in vec3 inTangent;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) centroid in vec3 inBitangent;
layout(location = 4) centroid in vec3 inWorldPosition;
layout(location = 0) out vec4 outNormalRoughness;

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
#include "common/material_surface.glsl"

void main()
{
    globalMaterialTableEntry material = materials[pushConstants.materialIndex];
    if (MASKED_PASS != 0u)
    {
        if (IsMaterialMaskedFragmentDiscarded(material, inTexCoord))
        {
            discard;
        }
    }

    vec3 normal = SampleMaterialNormal(material, inTexCoord, inWorldPosition, inNormal,
        inTangent, inBitangent, gl_FrontFacing);
    float roughness = SampleMaterialMetallicRoughness(material, inTexCoord).y;
    outNormalRoughness = vec4(OctEncode(normal), roughness, 1.0);
}
