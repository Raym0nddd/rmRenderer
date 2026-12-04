#version 460
#pragma shader_stage(fragment)


layout (push_constant) uniform PushConstants {
    mat4 clipToWorldDirection;
    mat4 currentToPreviousClip;
};

layout (set = 0, binding = 0) uniform samplerCube skyboxTexture;

layout (location = 0) in vec2 inNdc;
layout (location = 0) out vec4 outColor;
layout (location = 1) out vec2 outMotion;
layout (location = 2) out vec4 outSpecularResponse;

void main()
{
    vec4 currentClip = vec4(inNdc, 1.0, 1.0);
    vec3 worldDir = normalize(
        (clipToWorldDirection * currentClip).xyz);

    outColor = texture(skyboxTexture, worldDir);
    outSpecularResponse = vec4(0.0);
    outMotion = vec2(0.0);

    vec4 previousClip = currentToPreviousClip * currentClip;
    if (previousClip.w > 0.0)
    {
        vec2 currentUv = inNdc * 0.5 + 0.5;
        vec2 previousUv =
            previousClip.xy / previousClip.w * 0.5 + 0.5;
        outMotion = previousUv - currentUv;
    }
}
