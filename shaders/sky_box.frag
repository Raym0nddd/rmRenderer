#version 460
#pragma shader_stage(fragment)


layout (push_constant) uniform PushConstants {
    mat4 invView;
    mat4 invProjection;
};

layout (set = 0, binding = 0) uniform samplerCube skyboxTexture;

layout (location = 0) in vec2 inNdc;
layout (location = 0) out vec4 outColor;

void main()
{
    vec4 viewPos = invProjection * vec4(inNdc, 1.0, 1.0);
    vec3 worldDir = (invView * vec4(viewPos.xyz, 0.0)).xyz;
    worldDir = normalize(worldDir);
    
    outColor = texture(skyboxTexture, worldDir);
}
