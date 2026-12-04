#ifndef COMMON_MATERIAL_GLSL
#define COMMON_MATERIAL_GLSL

const uint MATERIAL_TEXTURE_FLAG_BASE_COLOR = 1u << 0;
const uint MATERIAL_TEXTURE_FLAG_METALLIC_ROUGHNESS = 1u << 1;
const uint MATERIAL_TEXTURE_FLAG_NORMAL = 1u << 2;
const uint MATERIAL_TEXTURE_FLAG_EMISSIVE = 1u << 3;
const uint MATERIAL_TEXTURE_FLAG_OCCLUSION = 1u << 4;

const uint MATERIAL_ALPHA_MODE_OPAQUE = 0u;
const uint MATERIAL_ALPHA_MODE_MASK = 1u;
const uint MATERIAL_ALPHA_MODE_BLEND = 2u;

const uint MATERIAL_RENDER_FLAG_DOUBLE_SIDED = 1u << 0;

// Must match GlobalMaterialTableItem in render_scene.cpp.
// std430 array stride is 256 bytes: six fields + ten UV transform rows.
struct globalMaterialTableEntry
{
    vec4 baseColorFactor; // RGBA
    vec4 materialFactors; // x: metallic, y: roughness, z: occlusion strength, w: alpha cutoff
    uvec4 textureIndices0; // x: base color texture, y: base color sampler, z: metallic roughness texture, w: metallic roughness sampler
    uvec4 textureIndices1; // x: normal texture, y: normal sampler, z: emissive texture, w: emissive sampler
    uvec4 textureIndices2; // x: occlusion texture, y: occlusion sampler
    uvec4 textureFlags; // x: texture flags, y: alpha mode, z: render flags
    vec4 textureTransform[10]; // two affine rows per baseColor/MR/normal/emissive/occlusion slot
};

vec2 MaterialTextureUv(globalMaterialTableEntry material, uint slot, vec2 uv)
{
    vec3 coordinate = vec3(uv, 1.0);
    return vec2(dot(material.textureTransform[slot * 2u].xyz, coordinate),
        dot(material.textureTransform[slot * 2u + 1u].xyz, coordinate));
}

bool HasMaterialTexture(globalMaterialTableEntry material, uint flag)
{
    return (material.textureFlags.x & flag) != 0u;
}

uint GetMaterialAlphaMode(globalMaterialTableEntry material)
{
    return material.textureFlags.y;
}

float GetMaterialAlphaCutoff(globalMaterialTableEntry material)
{
    return material.materialFactors.w;
}

bool IsMaterialDoubleSided(globalMaterialTableEntry material)
{
    return (material.textureFlags.z & MATERIAL_RENDER_FLAG_DOUBLE_SIDED) != 0u;
}

#endif // COMMON_MATERIAL_GLSL
