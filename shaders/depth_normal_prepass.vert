#version 460
#pragma shader_stage(vertex)
#extension GL_GOOGLE_include_directive : require

#include "common/surface_vertex.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec4 inTangent;

layout(location = 0) centroid out vec3 outNormal;
layout(location = 1) centroid out vec3 outTangent;
layout(location = 2) out vec2 outTexCoord;
layout(location = 3) centroid out vec3 outBitangent;
layout(location = 4) centroid out vec3 outWorldPosition;
invariant gl_Position;

layout(std140, set = 0, binding = 0) uniform PrepassData
{
    mat4 view;
    mat4 projection;
} prepass;

layout(push_constant) uniform RenderablePushConstants
{
    mat4 model;
    uint materialIndex;
} pushConstants;

void main()
{
    vec4 worldPosition = pushConstants.model * vec4(inPosition, 1.0);
    outWorldPosition = worldPosition.xyz;
    SurfaceWorldBasis(pushConstants.model, inNormal, inTangent,
        outNormal, outTangent, outBitangent);
    outTexCoord = inTexCoord;
    gl_Position = SurfaceClipPosition(prepass.projection, prepass.view, worldPosition);
}
