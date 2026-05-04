#version 460
#pragma shader_stage(fragment)

// PBR forward rendering fragment shader (using bindless textures)
#extension GL_EXT_nonuniform_qualifier : require

layout(constant_id = 0) const uint MAX_LIGHTS = 16;
const float PI = 3.14159265359; // maybe put this in a shared header?

// Input vertex attributes
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec3 inTangent;
layout(location = 4) in vec3 inBitangent;

layout(location = 0) out vec4 outColor;

// Camera
layout(set = 0, binding = 0) uniform UniformBufferObject {
    mat4 model;
    mat4 view;
    mat4 proj;
    vec3 cameraPos;
} cameraUBO;

// Material Texture
layout(set = 1, binding = 0) uniform int albedoMap; // need to be in Linear!
layout(set = 1, binding = 1) uniform uint metallicRoughnessMap;
layout(set = 1, binding = 2) uniform uint normalMap;
layout(set = 1, binding = 3) uniform uint emissiveMap;

layout(set = 2,binding = 0) uniform MaterialUBO
{
    vec4 baseColorFactor;
    float metallic;
    float roughness;
    float emissiveFactor;
} material;
layout(set = 3, binding = 0) uniform Sampler2D Textures[];

// Lights
struct PointLight
{
    vec3 position;
    float intensity;
    vec3 color;
    float radius;
}
layout(set = 4, binding = 0) uniform LightUBO
{
    uint numLights;
    PointLight lights[MAX_LIGHTS];
    // TODO: Add directional and spot lights
}

// PBR Helper functions
vec3 GetNormalFromMap()
{
    vec3 tangentNormal = texture(Textures[normalMap], inUV).xyz * 2.0 - 1.0;
    vec3 N = normalize(inNormal);
    vec3 T = normalize(inTangent);
    vec3 B = normalize(inBitangent);
    mat3 TBN = mat3(T, B, N);
    return normalize(TBN * tangentNormal);
}
float DistributionGGX(vec3 N, vec3 H, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;
    float denominator = NdotH2 * (a2 - 1.0) + 1.0;
    return a2 / (PI * denominator * denominator);
}
float GeometrySchlickGGX(float NdotV, float roughness)
{
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    float denominator = NdotV * (1.0 - k) + k;
    return NdotV / max(denominator, 0.001); // avoid division by zero
}
float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
{
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    float ggxV = GeometrySchlickGGX(NdotV, roughness);
    float ggxL = GeometrySchlickGGX(NdotL, roughness);
    return ggxV * ggxL;
}
vec3 FresnelSchlick(float cosTheta, vec3 F0)
{
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

void main()
{
    vec4 albedo = texture(Textures[albedoMap], inUV) * material.baseColorFactor;

    vec4 metallicRoughness = texture(Textures[metallicRoughnessMap], inUV);
    float metallic = metallicRoughness.r * material.metallic;
    float roughness = metallicRoughness.g * material.roughness;
    
    vec3 emissive = texture(Textures[emissiveMap], inUV).rgb * material.emissiveFactor;

    // maybe AO and Alpha Cutoff here?

    vec3 N = GetNormalFromMap();
    vec3 V = normalize(cameraUBO.cameraPos - inPos);

    // calculate reflectance at normal incidence; if diaelectric (like plastic) use F0 of 0.04, if metal use albedo color
    vec3 F0 = mix(vec3(0.04), albedo.rgb, metallic);

    // Direct lighting
    vec3 Lo = vec3(0.0);
    for (uint i = 0; i < numLights; ++i)
    {
        Light light = lights[i];

        vec3 L = light.position - inPos;
        float distance = length(L);
        L = normalize(L);

        vec3 H = normalize(V + L);

        // simple attenuation (inverse square law)
        float attenuation = light.intensity / (distance * distance);
        vec3 radiance = light.color * attenuation;

        // Cook-Torrance BRDF
        float NdotL = max(dot(N, L), 0.0);
        float NdotV = max(dot(N, V), 0.0);

        if (NdotL > 0.0 && NdotV > 0.0)
        {
            float D = DistributionGGX(N, H, roughness);
            float G = GeometrySmith(N, V, L, roughness);
            vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

            vec3 numerator = D * G * F;
            float denominator = 4.0 * NdotV * NdotL + 0.001; // avoid division by zero
            vec3 specular = numerator / denominator;

            // kS is the specular reflection component, kD is the diffuse component (energy conservation)
            vec3 kS = F;
            vec3 kD = vec3(1.0) - kS;
            kD *= 1.0 - metallic; // metals have no diffuse component
            vec3 diffuse = kD * albedo.rgb / PI;

            Lo += (diffuse + specular) * radiance * NdotL;
        }

        // simple Ambient term (could be replaced with IBL & ao & )
        vec3 ambient = vec3(0.03) * albedo.rgb; // using alpha as occlusion for now

        vec3 color = ambient + Lo + emissive;

        // HDR tonemapping (ACES Filmic)
        // TODO: maybe move this to a post-process shader?
        color = color / (color + vec3(1.0));

        // if use swapchain format with sRGB support, we can skip gamma correction here
        // color = pow(color, vec3(1.0/2.2)); // gamma correction

        outColor = vec4(color, 1.0);
    }
}