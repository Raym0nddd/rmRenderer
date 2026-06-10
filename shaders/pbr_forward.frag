#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require

#include "common/math.glsl"
#include "common/material.glsl"
#include "common/light.glsl"
#include "common/pbr.glsl"

// PBR forward rendering fragment shader (using bindless textures)
#extension GL_EXT_nonuniform_qualifier : require

layout(constant_id = 0) const uint MAX_LIGHTS = 16;
layout(constant_id = 1) const uint MAX_MATERIALS = 32;
layout(constant_id = 2) const uint MAX_TEXTURES = 32;
layout(constant_id = 3) const uint MAX_SAMPLERS = 32;

// Vert Input
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec3 inTangent;
layout(location = 4) in vec3 inBitangent;

// Frag output
layout(location = 0) out vec4 outColor;

// Push Constants
layout(push_constant) uniform PushConstants
{
    mat4 model;
    int matIndex;
};

// Camera & Light
layout(std140, set = 0, binding = 0) uniform UniformBufferObject 
{
    vec3 cameraPos;
    mat4 view;
    mat4 proj;
    uint numLights;
    PointLight lights[MAX_LIGHTS];
    uint iblPrefilterMipLevels;
};


// Global Resource
layout(set = 1, binding = 0) readonly buffer GlobalMaterialTable 
{
    globalMaterialTableEntry materials[MAX_MATERIALS];
};
layout(set = 1, binding = 1) uniform texture2D Textures[MAX_TEXTURES];
layout(set = 1, binding = 2) uniform sampler Samplers[MAX_SAMPLERS];

// IBL
layout(set = 2, binding = 0) uniform samplerCube irradianceMap;
layout(set = 2, binding = 1) uniform samplerCube prefilterMap;
layout(set = 2, binding = 2) uniform sampler2D BRDFLUT;

vec3 GetNormalFromMap()
{
    int normalMap = nonuniformEXT(materials[matIndex].normalTextureIndex);
    int normalMapSampler = nonuniformEXT(materials[matIndex].normalTextureSamplerIndex);
    vec3 tangentNormal = texture(sampler2D(Textures[normalMap], Samplers[normalMapSampler]), inUV).rgb;
    
    tangentNormal = tangentNormal * 2.0 - 1.0; // transform from [0, 1] to [-1, 1]
    vec3 N = normalize(inNormal);
    vec3 T = normalize(inTangent);
    vec3 B = normalize(inBitangent);
    mat3 TBN = mat3(T, B, N);
    return normalize(TBN * tangentNormal);
}

void main()
{
    globalMaterialTableEntry material = materials[matIndex];
    int albedoTextureIndex = nonuniformEXT(material.baseColorTextureIndex);
    int albedoSamplerIndex = nonuniformEXT(material.baseColorTextureSamplerIndex);
    int metallicRoughnessTextureIndex = nonuniformEXT(material.metallicRoughnessTextureIndex);
    int metallicRoughnessSamplerIndex = nonuniformEXT(material.metallicRoughnessTextureSamplerIndex);

    vec4 albedo = texture(sampler2D(Textures[albedoTextureIndex], Samplers[albedoSamplerIndex]), inUV) * material.baseColorFactor;
    vec4 metallicRoughness = texture(sampler2D(Textures[metallicRoughnessTextureIndex], Samplers[metallicRoughnessSamplerIndex]), inUV);
    float ao = metallicRoughness.r;
    float roughness = max(metallicRoughness.g * material.roughnessFactor, 0.04);
    float metallic = metallicRoughness.b * material.metallicFactor;

    // maybe AO and Alpha Cutoff here?

    // vec3 N = inNormal;
    vec3 N = GetNormalFromMap();
    vec3 V = normalize(cameraPos - inPos);
    
    int emissiveTextureIndex = nonuniformEXT(material.emissiveTextureIndex);
    int emissiveSamplerIndex = nonuniformEXT(material.emissiveTextureSamplerIndex);
    vec3 emissive = texture(sampler2D(Textures[emissiveTextureIndex], Samplers[emissiveSamplerIndex]), inUV).rgb;
    
    // calculate reflectance at normal incidence; if diaelectric (like plastic) use F0 of 0.04, if metal use albedo color
    vec3 F0 = mix(vec3(0.04), albedo.rgb, metallic);

    // IBL Ambient lighting
    vec3 R = reflect(-V, N);
    float NdotV = max(dot(N, V), 0.0);
    vec3 F_IBL = FresnelSchlickRoughness(NdotV, F0, roughness);

    vec3 kS = F_IBL;
    vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);

    vec3 irradiance = texture(irradianceMap, N).rgb;
    vec3 diffuseIBL = irradiance * albedo.rgb;

    float maxPrefilterMip = float(max(iblPrefilterMipLevels, 1u) - 1u);
    vec3 prefilteredColor = textureLod(prefilterMap, R, roughness * maxPrefilterMip).rgb;
    vec2 brdfLUTValue = texture(BRDFLUT, vec2(NdotV, roughness)).rg;
    vec3 specularIBL = prefilteredColor * (F_IBL * brdfLUTValue.x + brdfLUTValue.y);

    vec3 ambient = kD * diffuseIBL * ao + specularIBL;
    

    // // DEBUG COLOR
    // vec3 blenderLikeN = vec3(N.x, -N.z, N.y);
    // outColor = vec4(blenderLikeN * 0.5 + 0.5, 1.0);
    // return;


    // Direct lighting
    vec3 Lo = vec3(0.0);
    for (uint i = 0; i < numLights; ++i)
    {
        PointLight light = lights[i];

        vec3 L = light.positionIntensity.xyz - inPos;
        float distance = length(L);
        L = normalize(L);

        vec3 H = normalize(V + L);

        // simple attenuation (inverse square law)
        float attenuation = light.positionIntensity.w / (distance * distance);
        vec3 radiance = light.color.rgb * attenuation;

        // Cook-Torrance BRDF
        float NdotL = max(dot(N, L), 0.0);
        float directNdotV = max(dot(N, V), 0.0);

        if (NdotL > 0.0 && directNdotV > 0.0)
        {
            float D = DistributionGGX(N, H, roughness);
            float G = GeometrySmith(N, V, L, roughness);
            vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

            vec3 numerator = D * G * F;
            float denominator = 4.0 * directNdotV * NdotL + 0.001; // avoid division by zero
            vec3 specular = numerator / denominator;

            // kS is the specular reflection component, kD is the diffuse component (energy conservation)
            vec3 kS = F;
            vec3 kD = vec3(1.0) - kS;
            kD *= 1.0 - metallic; // metals have no diffuse component
            vec3 diffuse = kD * albedo.rgb / PI;

            Lo += (diffuse + specular) * radiance * NdotL;            
        }
    }

    vec3 color = ambient + Lo + emissive;

    // HDR tonemapping (ACES Filmic)
    // TODO: maybe move this to a post-process shader?
    color = color / (color + vec3(1.0));

    // if use swapchain format with sRGB support, we can skip gamma correction here
    // color = pow(color, vec3(1.0/2.2)); // gamma correction

    outColor = vec4(color, 1.0);
}
