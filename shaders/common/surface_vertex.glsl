#ifndef RM_SURFACE_VERTEX_GLSL
#define RM_SURFACE_VERTEX_GLSL

// Both geometry passes must execute the same position arithmetic for EQUAL replay.
vec4 SurfaceClipPosition(mat4 projection, mat4 view, vec4 worldPosition)
{
    return projection * view * worldPosition;
}

void SurfaceWorldBasis(mat4 model, vec3 normal, vec4 tangent,
    out vec3 worldNormal, out vec3 worldTangent, out vec3 worldBitangent)
{
    mat3 normalMatrix = transpose(inverse(mat3(model)));
    worldNormal = normalize(normalMatrix * normal);
    vec3 transformedTangent = mat3(model) * tangent.xyz;
    transformedTangent -= dot(transformedTangent, worldNormal) * worldNormal;
    worldTangent = dot(transformedTangent, transformedTangent) > 1e-8
        ? normalize(transformedTangent) : vec3(0.0);
    worldBitangent = cross(worldNormal, worldTangent) * tangent.w;
}

#endif
