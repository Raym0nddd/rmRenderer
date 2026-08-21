#version 460
#pragma shader_stage(vertex)

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;

layout(location = 0) out vec3 outViewNormal;
layout(location = 1) out vec3 outViewPosition;

layout(std140, set = 0, binding = 0) uniform PrepassData
{
    mat4 view;
    mat4 projection;
} prepass;

layout(push_constant) uniform RenderablePushConstants
{
    mat4 model;
} pushConstants;

void main()
{
    vec4 worldPosition = pushConstants.model * vec4(inPosition, 1.0);
    vec4 viewPosition = prepass.view * worldPosition;
    mat3 worldNormalMatrix = transpose(inverse(mat3(pushConstants.model)));
    outViewNormal = mat3(prepass.view) * worldNormalMatrix * inNormal;
    outViewPosition = viewPosition.xyz;
    gl_Position = prepass.projection * viewPosition;
}
