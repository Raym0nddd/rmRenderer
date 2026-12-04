#ifndef COMMON_MATERIAL_ALPHA_GLSL
#define COMMON_MATERIAL_ALPHA_GLSL

float ComputeMaterialCoverage(
    globalMaterialTableEntry material,
    float baseColorTextureAlpha)
{
    return clamp(
        material.baseColorFactor.a * baseColorTextureAlpha,
        0.0,
        1.0);
}

float SampleMaterialCoverage(
    globalMaterialTableEntry material,
    vec2 uv)
{
    float textureAlpha = 1.0;
    if (HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_BASE_COLOR))
    {
        uint textureIndex = nonuniformEXT(material.textureIndices0.x);
        uint samplerIndex = nonuniformEXT(material.textureIndices0.y);
        textureAlpha = texture(
            sampler2D(Textures[textureIndex], Samplers[samplerIndex]),
            MaterialTextureUv(material, 0u, uv)).a;
    }

    return ComputeMaterialCoverage(material, textureAlpha);
}

bool IsMaterialCoverageDiscarded(
    globalMaterialTableEntry material,
    float coverage)
{
    return coverage < GetMaterialAlphaCutoff(material);
}

bool IsMaterialMaskedFragmentDiscarded(
    globalMaterialTableEntry material,
    vec2 uv)
{
    return IsMaterialCoverageDiscarded(
        material,
        SampleMaterialCoverage(material, uv));
}

#endif // COMMON_MATERIAL_ALPHA_GLSL
