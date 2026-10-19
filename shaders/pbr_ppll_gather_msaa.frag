#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require

#extension GL_ARB_post_depth_coverage : require
#define RM_PPLL_COVERAGE 1

// Save only samples surviving opaque depth; SampleMaskIn alone is pre-depth coverage.
layout(early_fragment_tests) in;
layout(post_depth_coverage) in;

#include "common/forward_surface.glsl"
#include "common/ppll_gather.glsl"

void main()
{
    // Gather shares material and lighting evaluation, but owns storage output rather than an MRT.
    globalMaterialTableEntry material = materials[matIndex];
    vec4 baseColorTexel = SampleForwardBaseColor(material);
    vec4 albedo = baseColorTexel * material.baseColorFactor;
    float coverage = ComputeMaterialCoverage(material, baseColorTexel.a);
    vec3 color;
    if (RENDER_DOMAIN == RENDER_DOMAIN_PPLL_GATHER && (debugFlags & 2u) != 0u)
    {
        color = albedo.rgb;
    }
    else
    {
        color = EvaluateForwardLighting(material, albedo);
    }

    // Finish derivative-dependent sampling before StorePpllFragment excludes helper invocations.
    StorePpllFragment(color, coverage);
}
