#version 460
#pragma shader_stage(fragment)

// PBR forward rendering fragment shader (using bindless textures)
#extension GL_EXT_nonuniform_qualifier : require

layout(constant_id = 0) const uint MAX_LIGHTS = 16;
layout(constant_id = 1) const uint MAX_MATERIALS = 32;
layout(constant_id = 2) const uint MAX_TEXTURES = 32;
layout(constant_id = 3) const uint MAX_SAMPLERS = 32;

const float PI = 3.14159265359; // maybe put this in a shared header?

// some struct definitions
// struct PointLight(cpp defined)
// {
//     alignas(16) glm::vec3 position;
//     alignas(16) glm::vec3 color;
//     float intensity;
// };
struct PointLight
{
    vec4 positionIntensity; // w component is intensity
    vec4 color;
};

// struct GlobalMaterialTableItem(cpp defined)
// {
//     glm::vec4 baseColorFactor; // RGBA
//     float metallicFactor;
//     float roughnessFactor;
//     uint32_t baseColorTextureIndex; // index into the global texture table, -1 if not used
//     uint32_t baseColorTextureSamplerIndex;
//     uint32_t metallicRoughnessTextureIndex;
//     uint32_t metallicRoughnessTextureSamplerIndex; 
//     uint32_t normalTextureIndex; 
//     uint32_t normalTextureSamplerIndex;
//     uint32_t emissiveTextureIndex;
//     uint32_t emissiveTextureSamplerIndex;
// };
struct globalMaterialTableEntry
{
    vec4 baseColorFactor; // RGBA
    float metallicFactor;
    float roughnessFactor;

    int baseColorTextureIndex;
    int baseColorTextureSamplerIndex;
    int metallicRoughnessTextureIndex;
    int metallicRoughnessTextureSamplerIndex;
    int normalTextureIndex;
    int normalTextureSamplerIndex;
    int emissiveTextureIndex;
    int emissiveTextureSamplerIndex;
};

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
    // TODO: need more light types
};


// Global Resource
layout(set = 1, binding = 0) readonly buffer GlobalMaterialTable 
{
    globalMaterialTableEntry materials[MAX_MATERIALS];
};
layout(set = 1, binding = 1) uniform texture2D Textures[MAX_TEXTURES];
layout(set = 1, binding = 2) uniform sampler Samplers[MAX_SAMPLERS];


// PBR Helper functions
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
float DistributionGGX(vec3 N, vec3 H, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;
    float denominator = NdotH2 * (a2 - 1.0) + 1.0;
    denominator = max(denominator, 0.001);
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
    vec3 ambient = vec3(0.3) * albedo.rgb;
    
    int emissiveTextureIndex = nonuniformEXT(material.emissiveTextureIndex);
    int emissiveSamplerIndex = nonuniformEXT(material.emissiveTextureSamplerIndex);
    vec3 emissive = texture(sampler2D(Textures[emissiveTextureIndex], Samplers[emissiveSamplerIndex]), inUV).rgb;
    
    // calculate reflectance at normal incidence; if diaelectric (like plastic) use F0 of 0.04, if metal use albedo color
    vec3 F0 = mix(vec3(0.04), albedo.rgb, metallic);

    // // DEBUG COLOR
    // outColor = N == vec3(0.0) ? vec4(1.0, 0.0, 1.0, 1.0) : vec4(N * 0.5 + 0.5, 1.0);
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
    }

    vec3 color = ambient * ao + Lo + emissive;

    // HDR tonemapping (ACES Filmic)
    // TODO: maybe move this to a post-process shader?
    color = color / (color + vec3(1.0));

    // if use swapchain format with sRGB support, we can skip gamma correction here
    // color = pow(color, vec3(1.0/2.2)); // gamma correction

    outColor = vec4(color, 1.0);
}