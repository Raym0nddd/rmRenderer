#pragma once
#include <vector>

#include "maths.hpp"
#include "framebuffer.hpp"

void draw_line(int x1, int y1, int x2, int y2, vec4f color, FrameBuffer* buffer);

void draw_triangle_normal(std::vector<vec2f> points, FrameBuffer* buffer, vec4f color);