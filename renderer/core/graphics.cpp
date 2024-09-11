#include "graphics.hpp"
#include <cassert>

// 将NDC的坐标转换到屏幕坐标
vec3f viewport(vec3f ndc_coord, int width, int height) {
	vec3f screen_coord;
	screen_coord.x = (ndc_coord.x + 1.f) * width / 2;	// [-1, 1] -> [0, width]
	screen_coord.y = (ndc_coord.y + 1.f) * height / 2;	// [-1, 1] -> [0, height] 
	screen_coord.z = (ndc_coord.z + 1.f) / 2;			// [-1, 1] -> [0, 1]
	return screen_coord;
}

mat4f lookAt(vec3f pos, vec3f target, vec3f up) {
	vec3f camera_toward = (pos - target).normalize();
	vec3f camera_right = cross(up, camera_toward).normalize();
	vec3f camera_up = cross(camera_toward, camera_right).normalize();

	mat4f lookat = mat4f::identity();
	lookat[0] = vec4f(camera_right, 0.f);
	lookat[1] = vec4f(camera_up, 0.f);
	lookat[2] = vec4f(camera_toward, 0.f);

	lookat[0][3] = -dot(pos, camera_right);
	lookat[1][3] = -dot(pos, camera_up);
	lookat[2][3] = -dot(pos, camera_toward);

	return lookat;
}

// 此处的fovY为弧度即可
// 参考songho网站：https://www.songho.ca/opengl/gl_projectionmatrix.html
mat4f perspective(float fovY, float aspect_ratio, float near, float far) {
	assert(fovY > 0 && aspect_ratio > 0);
	float tangent = std::tan(fovY / 2);
	float z_range = far - near;

	mat4f ret;
	ret[1][1] = 1 / tangent;						// near/top
	ret[0][0] = ret[1][1] / aspect_ratio;			// near/right
	ret[2][2] = -(far + near) / z_range;			// -(f + n) / (f - n)
	ret[2][3] = -(2 * far * near) / z_range;		// -2fn / (f - n)
	ret[3][2] = -1;
	return ret;
}
// 参考songho网站：https://www.songho.ca/opengl/gl_projectionmatrix.html
mat4f ortho(float right, float top, float near, float far) {
	float z_range = far - near;
	assert(right > 0 && top > 0 && z_range > 0);

	mat4f ret = mat4f::identity();
	ret[0][0] = 1 / right;
	ret[1][1] = 1 / top;
	ret[2][2] = -2 / z_range;
	ret[2][3] = -(far + near) / z_range;
	return ret;
}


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

// 上下两部分逐行扫描
void draw_triangle_normal(std::vector<vec3f> points, FrameBuffer* buffer, vec4f color) {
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

// 计算重心坐标
vec3f barycentric(vec3f P, std::vector<vec3f> triangle_points) {
	vec3f tmp[2];
	for (int i = 0; i < 2; i++) {
		tmp[i].x = triangle_points[0][i] - P[i];						// PA
		tmp[i].y = triangle_points[1][i] - triangle_points[0][i];		// AB
		tmp[i].z = triangle_points[2][i] - triangle_points[0][i];		// AC
	}

	// P = (1 - u - v)*A + u*B + v*C
	// U = [1, u, v];
	vec3f U = cross(tmp[0], tmp[1]);
	U = U / U.x;

	// 三角形非法
	if (std::abs(U[0]) < 1e-2) {
		return vec3f(-1, 1, 1);
	}
	return vec3f(1.f - U.y - U.z, U.y, U.z);
}

// 使用bbox遍历三角形（同games101）
// 此处的points应在 屏幕空间坐标系 下
// TODO: 这里是vertex输出与fragment之间的桥梁，得到的某像素的插值数据应该传入FS中得到color
// 得到color后再测试，但这里可以提前
void draw_triangle_bbox(std::vector<vec3f> points, FrameBuffer* buffer, vec4f color) {
	float max_x, min_x, max_y, min_y;
	max_x = std::max(points[0].x, std::max(points[1].x, points[2].x));
	min_x = std::min(points[0].x, std::min(points[1].x, points[2].x));
	max_y = std::max(points[0].y, std::max(points[1].y, points[2].y));
	min_y = std::min(points[0].y, std::min(points[1].y, points[2].y));
	min_x = std::max(0.f, min_x);
	max_x = std::min(max_x, buffer->width - 1.f);
	min_y = std::max(0.f, min_y);
	max_y = std::min(max_y, buffer->height - 1.f);
	vec2i bbox_lb, bbox_rt;
	bbox_lb = vec2i(std::floor(min_x), std::floor(min_y));
	bbox_rt = vec2i(std::floor(max_x), std::floor(max_y));

	float inter_z;
	vec3f baricentric_coords;
	for (int i = bbox_lb.y; i <= bbox_rt.y; i++) {
		for (int j = bbox_lb.x; j <= bbox_rt.x; j++) {
			baricentric_coords = barycentric(vec3f(j + 0.5f, i + 0.5f, 1.f), points);
			if (baricentric_coords.x < 0 || baricentric_coords.y < 0 || baricentric_coords.z < 0) {
				continue;
			}

			inter_z = baricentric_coords[0] * points[0].z + baricentric_coords[1] * points[1].z + baricentric_coords[1] * points[1].z;
			if (inter_z < buffer->get_depth(j, i)) {
				buffer->set_depth(j, i, inter_z);
				buffer->set_color(j, i, color);
			}
		}
	}
}
