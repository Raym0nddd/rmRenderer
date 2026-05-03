#version 460
#pragma shader_stage(fragment)

layout(location = 0) out vec4 outColor;

void main()
{
    // test color purple
    outColor = vec4(0.5, 0.0, 0.5, 1.0);
}