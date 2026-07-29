#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec4 inTangent;

layout(location = 0) centroid out vec3 outPos;
layout(location = 1) centroid out vec3 outNormal;
layout(location = 2) out vec2 outTexCoord;
layout(location = 3) centroid out vec3 outTangent;
layout(location = 4) centroid out vec3 outBitangent;

layout(set = 0, binding = 0) uniform UniformBufferObject
{
    vec3 cameraPos;
    mat4 view;
    mat4 proj;
    uint iblPrefilterMipLevels;
} ubo;

layout(push_constant) uniform RenderablePushConstants {
    mat4 model;
    uint materialIndex;
} pushConstants;

void main() {
    mat3 normalMatrix = transpose(inverse(mat3(pushConstants.model)));
    outNormal = normalize(normalMatrix * inNormal);

    outPos = (pushConstants.model * vec4(inPos, 1.0)).xyz;
    outTexCoord = inTexCoord;
    outTangent = normalize(normalMatrix * inTangent.xyz);
    outTangent = normalize(outTangent - dot(outTangent, outNormal) * outNormal); // orthogonalize tangent
    outBitangent = cross(outNormal, outTangent) * inTangent.w; // calculate bitangent using handedness from tangent.w

    gl_Position = ubo.proj * ubo.view * pushConstants.model * vec4(inPos, 1.0);
}
