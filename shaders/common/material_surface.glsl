#ifndef RM_MATERIAL_SURFACE_GLSL
#define RM_MATERIAL_SURFACE_GLSL

vec2 SampleMaterialMetallicRoughness(globalMaterialTableEntry material, vec2 uv)
{
    vec2 values = material.materialFactors.xy;
    if (HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_METALLIC_ROUGHNESS))
    {
        uint imageIndex = nonuniformEXT(material.textureIndices0.z);
        uint samplerIndex = nonuniformEXT(material.textureIndices0.w);
        vec4 texel = texture(sampler2D(Textures[imageIndex], Samplers[samplerIndex]), MaterialTextureUv(material, 1u, uv));
        values *= texel.bg;
    }
    return vec2(clamp(values.x, 0.0, 1.0), clamp(values.y, 0.04, 1.0));
}

vec3 SampleMaterialNormal(globalMaterialTableEntry material, vec2 uv,
    vec3 worldPosition, vec3 interpolatedNormal, vec3 tangent, vec3 bitangent, bool frontFacing)
{
    vec3 normal = normalize(interpolatedNormal);
    if (HasMaterialTexture(material, MATERIAL_TEXTURE_FLAG_NORMAL))
    {
        uint imageIndex = nonuniformEXT(material.textureIndices1.x);
        uint samplerIndex = nonuniformEXT(material.textureIndices1.y);
        vec2 normalUv = MaterialTextureUv(material, 2u, uv);
        vec3 mapped = texture(sampler2D(Textures[imageIndex], Samplers[samplerIndex]), normalUv).xyz * 2.0 - 1.0;
        // Assets without TANGENT (including Chess) need a basis derived from the normal map's UVs.
        bool transformedBasis = any(notEqual(material.textureTransform[4].xy, vec2(1.0, 0.0))) ||
            any(notEqual(material.textureTransform[5].xy, vec2(0.0, 1.0)));
        vec3 dpdx = dFdx(worldPosition);
        vec3 dpdy = dFdy(worldPosition);
        vec2 duvdx = dFdx(normalUv);
        vec2 duvdy = dFdy(normalUv);
        // normal uv been transformed
        if (transformedBasis || dot(tangent, tangent) < 0.0001 || dot(bitangent, bitangent) < 0.0001)
        {
            vec3 perpendicularY = cross(dpdy, normal);
            vec3 perpendicularX = cross(normal, dpdx);
            tangent = perpendicularY * duvdx.x + perpendicularX * duvdy.x;
            bitangent = perpendicularY * duvdx.y + perpendicularX * duvdy.y;
        }
        float lengthSquared = max(dot(tangent, tangent), dot(bitangent, bitangent));
        if (lengthSquared > 1e-12)
        {
            normal = normalize(mat3(tangent * inversesqrt(lengthSquared),
                bitangent * inversesqrt(lengthSquared), normal) * mapped);
        }
    }
    if (IsMaterialDoubleSided(material) && !frontFacing)
    {
        normal = -normal;
    }
    return normal;
}

#endif
