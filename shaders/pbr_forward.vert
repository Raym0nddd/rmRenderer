#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec3 inTangent;
layout(location = 4) in vec3 inBitangent;

layout(location = 0) out vec3 outPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outTexCoord;
layout(location = 3) out vec3 outTangent;
layout(location = 4) out vec3 outBitangent;

layout(set = 0, binding = 0) uniform UniformBufferObject {
    mat4 view;
    mat4 proj;
    vec3 cameraPos;
} ubo;

void main() {
    outPos = inPos, 1.0;
    outNormal = inNormal;
    outTexCoord = inTexCoord;

    outTangent = inTangent;
    outBitangent = cross(outNormal, outTangent);
    
    gl_Position = ubo.proj * ubo.view * vec4(inPos, 1.0);
}