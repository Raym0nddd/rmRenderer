#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec3 inTangent;
layout(location = 4) in vec3 inBitangent;

// struct PointLight
// {
//     glm::vec3 position;
//     glm::vec3 color;
//     float intensity;
// };
struct PointLight
{
    vec3 position;
    vec3 color;
    float intensity;
};

// struct UBOData
// {
//     glm::vec3 cameraPos;
//     glm::mat4 view;
//     glm::mat4 proj;
//     PointLight lights[MAX_LIGHTS];
//     uint32_t numLights;
// };

layout(binding = 0) uniform UniformBufferObject {
    mat4 view;
    mat4 proj;
    vec3 cameraPos;
    PointLight lights[16]; // TODO: using pipeline specific shader constants to define max lights
    uint numLights;
} ubo;

void main()
{
    gl_Position = ubo.proj * ubo.view * vec4(inPos, 1.0);
}