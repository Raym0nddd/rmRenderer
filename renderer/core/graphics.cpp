#include "graphics.hpp"

// 使用Bresenham画线法
void draw_line(int x1, int y1, int x2, int y2, vec4f color, FrameBuffer* buffer) {
	bool steep = false;
	if (std::abs(x2 - x1) < std::abs(y2 - y1)) {
		std::swap(x1, y1);
		std::swap(x2, y2);
		steep = true;
	}
	if (x1 >= x2) {
		std::swap(x1, x2);
		std::swap(y1, y2);
	}

	int dx = x2 - x1, dx2 = 2 * dx, dy = y2 - y1, dy2 = std::abs(2 * dy);
	int error = dx, step_y = 1, curr_y = y1;
	if (dy < 0) {
		step_y = -1;
	}

	for (int i = x1; i <= x2; i++) {
		if (steep) {
			buffer->set_color(curr_y, i, color);
		}
		else {
			buffer->set_color(i, curr_y, color);
		}
		error -= dy2;
		if (error < 0) {
			error += dx2;
			curr_y += step_y;
		}
	}
}

void draw_triangle_normal(std::vector<vec2f> points, FrameBuffer* buffer, vec4f color) {
	if (points[0].y == points[1].y && points[1].y == points[2].y) {
		return;
	}

	if (points[0].y > points[1].y) {
		std::swap(points[0], points[1]);
	}
	if (points[0].y > points[2].y) {
		std::swap(points[0], points[2]);
	}
	if (points[1].y > points[2].y) {
		std::swap(points[1], points[2]);
	}

	int left, right, current_height = points[0].y;
	int dx_02 = points[2].x - points[0].x, dy_02 = points[2].y - points[0].y,
		dx_01 = points[1].x - points[0].x, dy_01 = points[1].y - points[0].y,
		dx_12 = points[2].x - points[1].x, dy_12 = points[2].y - points[1].y;
	bool isHalfed = false;
	for (int i = 0; i <= dy_02; i++, current_height++) {
		isHalfed = (i >= dy_01);
		left = (double)i * dx_02 / dy_02 + points[0].x;
		right = isHalfed ? dy_12 ? (double(i - dy_01) * dx_12 / dy_12 + points[1].x) : points[1].x : ((double)i * dx_01 / dy_01 + points[0].x);
		
		if (left > right) {
			std::swap(left, right);
		}
		for (int j = left; j <= right; j++) {
			buffer->set_color(j, current_height, color);
		}
	}
}
// 使用bbox遍历三角形（同games101）
void draw_triangle_bbox(std::vector<vec3f> points, FrameBuffer* buffer, vec4f color) {

}
