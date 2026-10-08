#version 460
#pragma shader_stage(fragment)
#extension GL_GOOGLE_include_directive : require

// PBR forward rendering fragment shader (using bindless textures)
#extension GL_EXT_nonuniform_qualifier : require

layout(constant_id = 0) const uint MAX_DIRECTIONAL_LIGHTS = 4;
layout(constant_id = 1) const uint MAX_POINT_LIGHTS = 16;
layout(constant_id = 2) const uint MAX_SPOT_LIGHTS = 16;
layout(constant_id = 3) const uint MAX_MATERIALS = 64;
layout(constant_id = 4) const uint MAX_TEXTURES = 128;
layout(constant_id = 5) const uint MAX_SAMPLERS = 32;
layout(constant_id = 6) const uint RENDER_DOMAIN = 0;

const uint RENDER_DOMAIN_OPAQUE = 0u;
const uint RENDER_DOMAIN_MASK = 1u;
const uint RENDER_DOMAIN_BLEND = 2u;
const uint RENDER_DOMAIN_WEIGHTED_BLEND = 3u;

const uint INVALID_SHADOW_INDEX = 0xffffffffu;

#include "common/math.glsl"
#include "common/material.glsl"
#include "common/light.glsl"
#include "common/pbr.glsl"
#include "common/oit_weight.glsl"

// Vert Input
layout(location = 0) centroid in vec3 inPos;
layout(location = 1) centroid in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) centroid in vec3 inTangent;
layout(location = 4) centroid in vec3 inBitangent;
layout(location = 5) in vec4 inCurrentClip;
layout(location = 6) in vec4 inPreviousClip;

// Frag output
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outAuxiliary;

// Push Constants
layout(push_constant) uniform PushConstants
{
    mat4 model;
    uint matIndex;
    layout(offset = 68) uint weightMode;
    layout(offset = 72) uint debugFlags;
    layout(offset = 76) float depthScale;
    layout(offset = 80) float alphaScale;
    layout(offset = 84) float weightScale;
    layout(offset = 88) float minWeight;
    layout(offset = 92) float maxWeight;
};

// Camera
layout(std140, set = 0, binding = 0) uniform UniformBufferObject
{
    vec3 cameraPos;
    mat4 view;
    mat4 proj;
    mat4 currentViewProjection;
    mat4 previousViewProjection;
    uint iblPrefilterMipLevels;
};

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

// Global Resource
layout(set = 1, binding = 0) readonly buffer GlobalMaterialTable
{
    globalMaterialTableEntry materials[MAX_MATERIALS];
};
layout(set = 1, binding = 1) uniform texture2D Textures[MAX_TEXTURES];
layout(set = 1, binding = 2) uniform sampler Samplers[MAX_SAMPLERS];

#include "common/material_alpha.glsl"

// IBL
layout(set = 2, binding = 0) uniform samplerCube irradianceMap;
layout(set = 2, binding = 1) uniform samplerCube prefilterMap;
layout(set = 2, binding = 2) uniform sampler2D BRDFLUT;

// Light data
layout(std430, set = 3, binding = 0) readonly buffer LightDataBuffer
{
    uvec4 lightCounts;
    DirectionalLight directionalLights[MAX_DIRECTIONAL_LIGHTS];
    PointLight pointLights[MAX_POINT_LIGHTS];
    SpotLight spotLights[MAX_SPOT_LIGHTS];
};

// Shadow data and shadow maps
layout(std430, set = 4, binding = 0) readonly buffer ShadowDataBuffer
{
    uvec4 shadowCounts;
    CSMShadowData directionalShadows[MAX_DIRECTIONAL_LIGHTS];
    PointShadowData pointShadows[MAX_POINT_LIGHTS];
    SpotShadowData spotShadows[MAX_SPOT_LIGHTS];
};
layout(set = 4, binding = 1) uniform sampler2DArray directionalShadowMaps[MAX_DIRECTIONAL_LIGHTS];
layout(set = 4, binding = 2) uniform samplerCube pointShadowMaps[MAX_POINT_LIGHTS];
layout(set = 4, binding = 3) uniform sampler2D spotShadowMaps[MAX_SPOT_LIGHTS];
layout(set = 5, binding = 0) uniform sampler2D screenAmbientOcclusion;

vec3 GetNormalFromMap(globalMaterialTableEntry material)
{
    vec3 N = normalize(inNormal);

    // check if the material does not have a normal map
    if (!HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_NORMAL))
    {
        return N;
    }

    uint normalMap = nonuniformEXT(material.textureIndices1.x);
    uint normalMapSampler = nonuniformEXT(material.textureIndices1.y);
    vec3 tangentNormal = texture(sampler2D(Textures[normalMap], Samplers[normalMapSampler]), inUV).rgb;
    tangentNormal = tangentNormal * 2.0 - 1.0;

    vec3 T = normalize(inTangent);
    vec3 B = normalize(inBitangent);
    if (dot(T, T) < 0.0001 || dot(B, B) < 0.0001)
    {
        return N;
    }

    mat3 TBN = mat3(T, B, N);
    return normalize(TBN * tangentNormal);
}

vec3 EvaluateDirectBRDF(
    vec3 N,
    vec3 V,
    vec3 L,
    vec3 radiance,
    vec3 albedo,
    float metallic,
    float roughness,
    vec3 F0)
{
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 0.0);

    if (NdotL <= 0.0 || NdotV <= 0.0)
    {
        return vec3(0.0);
    }

    float D = DistributionGGX(N, H, roughness);
    float G = GeometrySmith(N, V, L, roughness);
    vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 numerator = D * G * F;
    float denominator = 4.0 * NdotV * NdotL + 0.001;
    vec3 specular = numerator / denominator;

    vec3 kS = F;
    vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);
    vec3 diffuse = kD * albedo / PI;

    return (diffuse + specular) * radiance * NdotL;
}

// Check if the projected coordinates are outside the shadow map texture
bool IsOutsideShadowClip(vec3 projectedCoords)
{
    return projectedCoords.x < 0.0 || projectedCoords.x > 1.0 ||
           projectedCoords.y < 0.0 || projectedCoords.y > 1.0 ||
           projectedCoords.z < 0.0 || projectedCoords.z > 1.0;
}

float SampleDirectionalShadow(uint shadowIndex, uint cascadeIndex, vec3 N, vec3 L)
{
    CSMShadowData shadowData = directionalShadows[shadowIndex];
    vec4 lightClip = shadowData.lightViewProj[cascadeIndex] * vec4(inPos, 1.0);
    vec3 projectedCoords = lightClip.xyz / lightClip.w;
    projectedCoords.xy = projectedCoords.xy * 0.5 + 0.5;

    if (IsOutsideShadowClip(projectedCoords))
    {
        return 1.0;
    }

    int shadowMapIndex = int(nonuniformEXT(shadowIndex));
    ivec3 shadowMapSize = textureSize(directionalShadowMaps[nonuniformEXT(shadowMapIndex)], 0);
    vec2 texelSize = 1.0 / vec2(shadowMapSize.xy);
    float normalBias = shadowData.bias.y * (1.0 - max(dot(N, L), 0.0));
    float bias = max(shadowData.bias.x, normalBias);

    // simple 3x3 PCF
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            vec2 uv = projectedCoords.xy + vec2(x, y) * texelSize;
            float closestDepth = texture(directionalShadowMaps[nonuniformEXT(shadowMapIndex)], vec3(uv, float(cascadeIndex))).r;
            visibility += projectedCoords.z - bias <= closestDepth ? 1.0 : 0.0;
        }
    }

    return visibility / 9.0;
}

float CalculateDirectionalShadow(DirectionalLight light, vec3 N, vec3 L)
{
    // check if the light has no shadow or the shadow index is invalid
    if (light.colorShadow.w < 0.5 || light.shadowInfo.x == INVALID_SHADOW_INDEX)
    {
        return 1.0;
    }

    uint shadowIndex = light.shadowInfo.x;
    uint cascadeCount = clamp(light.shadowInfo.y, 1u, 4u);
    float viewDepth = -(view * vec4(inPos, 1.0)).z;
    uint cascadeIndex = cascadeCount - 1u;
    CSMShadowData shadowData = directionalShadows[shadowIndex];

    // find the appropriate cascade index based on the view depth
    for (uint i = 0u; i < cascadeCount; ++i)
    {
        if (viewDepth <= shadowData.cascadeSplits[i])
        {
            cascadeIndex = i;
            break;
        }
    }

    // simple 3x3 PCF for directional light shadows
    return SampleDirectionalShadow(shadowIndex, cascadeIndex, N, L);
}

// using Major Axis method to determine which face
uint GetPointShadowFaceIndex(vec3 direction)
{
    vec3 absDirection = abs(direction);
    if (absDirection.x >= absDirection.y && absDirection.x >= absDirection.z)
    {
        return direction.x >= 0.0 ? 0u : 1u;
    }

    if (absDirection.y >= absDirection.x && absDirection.y >= absDirection.z)
    {
        return direction.y >= 0.0 ? 2u : 3u;
    }

    return direction.z >= 0.0 ? 4u : 5u;
}

float CalculatePointShadow(PointLight light)
{
    if (light.shadowInfo.y == 0u || light.shadowInfo.x == INVALID_SHADOW_INDEX)
    {
        return 1.0;
    }

    uint shadowIndex = light.shadowInfo.x;
    PointShadowData shadowData = pointShadows[shadowIndex];
    vec3 lightToFragment = inPos - shadowData.positionFar.xyz;
    uint faceIndex = GetPointShadowFaceIndex(lightToFragment);

    vec4 lightClip = shadowData.lightViewProj[faceIndex] * vec4(inPos, 1.0);
    float currentDepth = lightClip.z / lightClip.w;

    // Check if the current depth is outside the valid range [0, 1]
    if (currentDepth < 0.0 || currentDepth > 1.0)
    {
        return 1.0;
    }

    // Sample the shadow map for the point light using the appropriate face index
    // TODO: Add PCF if point-light shadow quality requires it.
    int shadowMapIndex = int(nonuniformEXT(shadowIndex));
    float closestDepth = texture(pointShadowMaps[nonuniformEXT(shadowMapIndex)], lightToFragment).r;
    return currentDepth - shadowData.bias.x <= closestDepth ? 1.0 : 0.0;
}

float CalculateSpotShadow(SpotLight light, vec3 N, vec3 L)
{
    if (light.rangeShadow.y < 0.5 || light.shadowInfo.x == INVALID_SHADOW_INDEX)
    {
        return 1.0;
    }

    uint shadowIndex = light.shadowInfo.x;
    SpotShadowData shadowData = spotShadows[shadowIndex];
    vec4 lightClip = shadowData.lightViewProj * vec4(inPos, 1.0);
    vec3 projectedCoords = lightClip.xyz / lightClip.w;
    projectedCoords.xy = projectedCoords.xy * 0.5 + 0.5;    // Transform from NDC to [0, 1] range

    if (IsOutsideShadowClip(projectedCoords))
    {
        return 1.0;
    }

    int shadowMapIndex = int(nonuniformEXT(shadowIndex));
    ivec2 shadowMapSize = textureSize(spotShadowMaps[nonuniformEXT(shadowMapIndex)], 0);
    vec2 texelSize = 1.0 / vec2(shadowMapSize);
    float normalBias = shadowData.bias.y * (1.0 - max(dot(N, L), 0.0));
    float bias = max(shadowData.bias.x, normalBias);

    // simple 3x3 PCF for spot light shadows
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            vec2 uv = projectedCoords.xy + vec2(x, y) * texelSize;
            float closestDepth = texture(spotShadowMaps[nonuniformEXT(shadowMapIndex)], uv).r;
            visibility += projectedCoords.z - bias <= closestDepth ? 1.0 : 0.0;
        }
    }

    return visibility / 9.0;
}

float RangeAttenuation(float distance, float range)
{
    float safeDistance = max(distance, 0.001);
    float rangeFactor = clamp(1.0 - safeDistance / max(range, 0.001), 0.0, 1.0);
    return rangeFactor * rangeFactor / (safeDistance * safeDistance);
}

void main()
{
    globalMaterialTableEntry material = materials[matIndex];

    // base color
    vec4 baseColorTexel = vec4(1.0);
    if (HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_BASE_COLOR))
    {
        uint albedoTextureIndex = nonuniformEXT(material.textureIndices0.x);
        uint albedoSamplerIndex = nonuniformEXT(material.textureIndices0.y);
        baseColorTexel = texture(sampler2D(Textures[albedoTextureIndex], Samplers[albedoSamplerIndex]), inUV);
    }

    // DEBUG: raw baseColor texture after Vulkan sRGB decode. If the material has no baseColor texture,
    // show baseColorFactor so missing-texture materials are still identifiable.
    // outColor = vec4(HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_BASE_COLOR) ? baseColorTexel.rgb : material.baseColorFactor.rgb, 1.0);
    // return;

    vec4 albedo = baseColorTexel * material.baseColorFactor;
    float coverage = ComputeMaterialCoverage(
        material,
        baseColorTexel.a);
    if (RENDER_DOMAIN == RENDER_DOMAIN_MASK &&
        IsMaterialCoverageDiscarded(material, coverage))
    {
        discard;
    }
    if (RENDER_DOMAIN == RENDER_DOMAIN_WEIGHTED_BLEND && (debugFlags & 2u) != 0u)
    {
        WriteWeightedOutput(albedo.rgb, coverage);
        return;
    }
    float roughness = max(material.materialFactors.y, 0.04);
    float metallic = material.materialFactors.x;
    float ao = 1.0;

    // metallic-roughness
    if (HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_METALLIC_ROUGHNESS))
    {
        uint metallicRoughnessTextureIndex = nonuniformEXT(material.textureIndices0.z);
        uint metallicRoughnessSamplerIndex = nonuniformEXT(material.textureIndices0.w);
        vec4 metallicRoughness = texture(sampler2D(Textures[metallicRoughnessTextureIndex], Samplers[metallicRoughnessSamplerIndex]), inUV);
        roughness = max(metallicRoughness.g * material.materialFactors.y, 0.04);
        metallic = metallicRoughness.b * material.materialFactors.x;
    }

    if (HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_OCCLUSION))
    {
        uint occlusionTextureIndex = nonuniformEXT(material.textureIndices2.x);
        uint occlusionSamplerIndex = nonuniformEXT(material.textureIndices2.y);
        float materialOcclusion = texture(
            sampler2D(Textures[occlusionTextureIndex], Samplers[occlusionSamplerIndex]),
            inUV).r;
        ao = mix(1.0, materialOcclusion, clamp(material.materialFactors.z, 0.0, 1.0));
    }

    vec3 N = GetNormalFromMap(material);
    if (IsMaterialDoubleSided(material) && !gl_FrontFacing)
    {
        N = -N;
    }
    vec3 V = normalize(cameraPos - inPos);

    // emissive
    vec3 emissive = vec3(0.0);
    if (HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_EMISSIVE))
    {
        uint emissiveTextureIndex = nonuniformEXT(material.textureIndices1.z);
        uint emissiveSamplerIndex = nonuniformEXT(material.textureIndices1.w);
        emissive = texture(sampler2D(Textures[emissiveTextureIndex], Samplers[emissiveSamplerIndex]), inUV).rgb;
    }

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

    vec2 screenUv = gl_FragCoord.xy / vec2(textureSize(screenAmbientOcclusion, 0));
    float screenAo = texture(screenAmbientOcclusion, screenUv).r;
    vec3 ambient = kD * diffuseIBL * ao * screenAo + specularIBL;

    // Direct lighting
    vec3 Lo = vec3(0.0);
    uint directionalCount = min(lightCounts.x, MAX_DIRECTIONAL_LIGHTS);
    for (uint i = 0u; i < directionalCount; ++i)
    {
        DirectionalLight light = directionalLights[i];
        vec3 L = normalize(-light.directionIntensity.xyz);
        vec3 radiance = light.colorShadow.rgb * light.directionIntensity.w;
        float shadowVisibility = CalculateDirectionalShadow(light, N, L);
        Lo += EvaluateDirectBRDF(N, V, L, radiance * shadowVisibility, albedo.rgb, metallic, roughness, F0);
    }

    uint pointCount = min(lightCounts.y, MAX_POINT_LIGHTS);
    for (uint i = 0u; i < pointCount; ++i)
    {
        PointLight light = pointLights[i];
        vec3 lightVector = light.positionIntensity.xyz - inPos;
        float distance = length(lightVector);
        vec3 L = lightVector / max(distance, 0.001);
        float attenuation = light.positionIntensity.w * RangeAttenuation(distance, light.colorRange.w);
        vec3 radiance = light.colorRange.rgb * attenuation;
        float shadowVisibility = CalculatePointShadow(light);
        Lo += EvaluateDirectBRDF(N, V, L, radiance * shadowVisibility, albedo.rgb, metallic, roughness, F0);
    }

    uint spotCount = min(lightCounts.z, MAX_SPOT_LIGHTS);
    for (uint i = 0u; i < spotCount; ++i)
    {
        SpotLight light = spotLights[i];
        vec3 lightVector = light.positionIntensity.xyz - inPos;
        float distance = length(lightVector);
        vec3 L = lightVector / max(distance, 0.001);
        vec3 lightToFragment = normalize(inPos - light.positionIntensity.xyz);
        vec3 spotDirection = normalize(light.directionInnerCone.xyz);
        float cosTheta = dot(lightToFragment, spotDirection);
        float cosInner = cos(light.directionInnerCone.w);
        float cosOuter = cos(light.colorOuterCone.w);
        float spotFactor = clamp((cosTheta - cosOuter) / max(cosInner - cosOuter, 0.001), 0.0, 1.0);
        float attenuation = light.positionIntensity.w * spotFactor * RangeAttenuation(distance, light.rangeShadow.x);
        vec3 radiance = light.colorOuterCone.rgb * attenuation;
        float shadowVisibility = CalculateSpotShadow(light, N, L);
        Lo += EvaluateDirectBRDF(N, V, L, radiance * shadowVisibility, albedo.rgb, metallic, roughness, F0);
    }

    vec3 color = ambient + Lo + emissive;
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
