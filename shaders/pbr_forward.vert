#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec3 inTangent;

layout(location = 0) out vec3 outPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUV;
layout(location = 3) out vec3 outTangent;
layout(location = 4) out vec3 outBitangent;

layout(set = 0, binding = 0) uniform UniformBufferObject {
    mat4 model;
    mat4 view;
    mat4 proj;
    vec3 cameraPos;
} ubo;

void main() {
    outPos = vec3(ubo.model * vec4(inPos, 1.0));
    outNormal = mat3(transpose(inverse(ubo.model))) * inNormal;
    outUV = inUV;

    outTangent = mat3(transpose(inverse(ubo.model))) * inTangent;
    outBitangent = cross(outNormal, outTangent);
    
    gl_Position = ubo.proj * ubo.view * ubo.model * vec4(inPos, 1.0);
}