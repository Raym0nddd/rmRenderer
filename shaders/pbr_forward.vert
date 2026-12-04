#version 460
#pragma shader_stage(vertex)
#extension GL_GOOGLE_include_directive : require

#include "common/surface_vertex.glsl"
invariant gl_Position;

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec4 inTangent;

layout(location = 0) centroid out vec3 outPos;
layout(location = 1) centroid out vec3 outNormal;
layout(location = 2) out vec2 outTexCoord;
layout(location = 3) centroid out vec3 outTangent;
layout(location = 4) centroid out vec3 outBitangent;
layout(location = 5) out vec4 outCurrentClip;
layout(location = 6) out vec4 outPreviousClip;

layout(set = 0, binding = 0) uniform UniformBufferObject
{
    vec3 cameraPos;
    mat4 view;
    mat4 proj;
    mat4 currentViewProjection;
    mat4 previousViewProjection;
    uint iblPrefilterMipLevels;
} ubo;

layout(push_constant) uniform RenderablePushConstants {
    mat4 model;
    uint materialIndex;
} pushConstants;

void main()
{
    vec4 worldPosition = pushConstants.model * vec4(inPos, 1.0);
    outPos = worldPosition.xyz;
    outTexCoord = inTexCoord;
    SurfaceWorldBasis(pushConstants.model, inNormal, inTangent,
        outNormal, outTangent, outBitangent);

    gl_Position = SurfaceClipPosition(ubo.proj, ubo.view, worldPosition);
    outCurrentClip = ubo.currentViewProjection * worldPosition;
    outPreviousClip = ubo.previousViewProjection * worldPosition;
}
