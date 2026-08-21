#ifndef COMMON_MATERIAL_GLSL
#define COMMON_MATERIAL_GLSL

const uint MATERIAL_TEXTURE_FLAG_BASE_COLOR = 1u << 0;
const uint MATERIAL_TEXTURE_FLAG_METALLIC_ROUGHNESS = 1u << 1;
const uint MATERIAL_TEXTURE_FLAG_NORMAL = 1u << 2;
const uint MATERIAL_TEXTURE_FLAG_EMISSIVE = 1u << 3;
const uint MATERIAL_TEXTURE_FLAG_OCCLUSION = 1u << 4;

// Must match GlobalMaterialTableItem in render_scene.cpp.
// std430 array stride is 96 bytes: 6 * 16-byte fields.
struct globalMaterialTableEntry
{
    vec4 baseColorFactor; // RGBA
    vec4 materialFactors; // x: metallic, y: roughness, z: occlusion strength
    uvec4 textureIndices0; // x: base color texture, y: base color sampler, z: metallic roughness texture, w: metallic roughness sampler
    uvec4 textureIndices1; // x: normal texture, y: normal sampler, z: emissive texture, w: emissive sampler
    uvec4 textureIndices2; // x: occlusion texture, y: occlusion sampler
    uvec4 textureFlags; // x: material texture flags
};

bool HasMaterialTexture(globalMaterialTableEntry material, uint flag)
{
    return (material.textureFlags.x & flag) != 0u;
}

#endif // COMMON_MATERIAL_GLSL
