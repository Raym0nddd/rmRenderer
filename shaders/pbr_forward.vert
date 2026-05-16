#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec3 inTangent;

layout(location = 0) out vec3 outPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outTexCoord;
layout(location = 3) out vec3 outTangent;
layout(location = 4) out vec3 outBitangent;

layout(set = 0, binding = 0) uniform UniformBufferObject {
    vec3 cameraPos;
    mat4 model;
    mat4 view;
    mat4 proj;
} ubo;

void main() {
    mat3 normalMatrix = transpose(inverse(mat3(ubo.model)));
    outNormal = normalize(normalMatrix * inNormal);

    outPos = (ubo.model * vec4(inPos, 1.0)).xyz;
    outTexCoord = inTexCoord;
    outTangent = normalize(ubo.model * vec4(inTangent, 0.0)).xyz;
    outTangent = normalize(outTangent - dot(outTangent, outNormal) * outNormal); // orthogonalize tangent
    outBitangent = cross(outNormal, outTangent); // compute bitangent

    gl_Position = ubo.proj * ubo.view * ubo.model * vec4(inPos, 1.0);
}