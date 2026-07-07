#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPosition;

layout(push_constant) uniform ShadowPassPushConstants
{
    mat4 model;
    mat4 lightViewProj;
};

void main()
{
    gl_Position = lightViewProj * model * vec4(inPosition, 1.0);
}