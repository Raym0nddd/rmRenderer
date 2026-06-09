#version 460
#pragma shader_stage(vertex)

const vec2 vertices[3] = vec2[](
    vec2(-1.0, -1.0),
    vec2(3.0, -1.0),
    vec2(-1.0, 3.0)
);

layout(location = 0) out vec2 outNdc;

void main() 
{
    outNdc = vertices[gl_VertexIndex];
    gl_Position = vec4(outNdc, 1.0, 1.0);   // the most far plane, so that the depth is 1.0
}
