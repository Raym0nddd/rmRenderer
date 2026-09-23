#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inTexCoord;

layout(location = 0) out vec2 outTexCoord;

layout(push_constant) uniform ShadowPassPushConstants
{
    mat4 lightViewProjectionModel;
    uint materialIndex;
} pushConstants;

void main()
{
    outTexCoord = inTexCoord;
    gl_Position = pushConstants.lightViewProjectionModel *
        vec4(inPosition, 1.0);
}
