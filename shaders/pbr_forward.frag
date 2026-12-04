#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require

#include "common/forward_surface.glsl"
#include "common/oit_weight.glsl"

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outAuxiliary;
layout(location = 2) out vec4 outSpecularResponse;

void WriteWeightedOutput(vec3 color, float alpha)
{
    float linearDepth = max(-(view * vec4(inPos, 1.0)).z, 0.0);
    float weight = ComputeOitWeight(alpha, linearDepth, weightMode,
        depthScale, alphaScale, weightScale, minWeight, maxWeight);
    if ((debugFlags & 1u) != 0u)
    {
        color = vec3(weight / maxWeight);
    }
    outColor = vec4(color * alpha, alpha) * weight;
    outAuxiliary = vec4(alpha);
}

void main()
{
    // Sample coverage first so Alpha Mask can discard before the remaining lighting work.
    globalMaterialTableEntry material = materials[matIndex];
    vec4 baseColorTexel = SampleForwardBaseColor(material);
    vec4 albedo = baseColorTexel * material.baseColorFactor;
    float coverage = ComputeMaterialCoverage(material, baseColorTexel.a);
    if (RENDER_DOMAIN == RENDER_DOMAIN_MASK && IsMaterialCoverageDiscarded(material, coverage))
    {
        discard;
    }

    // Base-color validation bypasses lighting only for transparent rendering domains.
    bool useBaseColor = RENDER_DOMAIN >= RENDER_DOMAIN_BLEND && (debugFlags & 2u) != 0u;
    vec3 color;
    vec3 specularResponse = vec3(0.0);
    if (useBaseColor)
    {
        color = albedo.rgb;
    }
    else
    {
        color = EvaluateForwardLighting(material, albedo, specularResponse);
    }

    // Transparent paths write premultiplied radiance or weighted accumulation plus coverage.
    if (RENDER_DOMAIN == RENDER_DOMAIN_WEIGHTED_BLEND)
    {
        WriteWeightedOutput(color, coverage);
        return;
    }
    if (RENDER_DOMAIN == RENDER_DOMAIN_BLEND)
    {
        outColor = vec4(color * coverage, coverage);
        outAuxiliary = vec4(coverage);
        return;
    }

    // Opaque and Mask output HDR plus screen-space motion for temporal reconstruction.
    outSpecularResponse = vec4(specularResponse, 1.0);
    outColor = vec4(color, 1.0);
    outAuxiliary = vec4(0.0);
    if (inCurrentClip.w > 0.0 && inPreviousClip.w > 0.0)
    {
        vec2 currentNdc = inCurrentClip.xy / inCurrentClip.w;
        vec2 previousNdc = inPreviousClip.xy / inPreviousClip.w;
        vec2 currentUv = currentNdc * 0.5 + 0.5;
        vec2 previousUv = previousNdc * 0.5 + 0.5;
        outAuxiliary.xy = previousUv - currentUv;
    }
}
