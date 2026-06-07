#ifndef COMMON_MATERIAL_GLSL
#define COMMON_MATERIAL_GLSL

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

#endif // COMMON_MATERIAL_GLSL