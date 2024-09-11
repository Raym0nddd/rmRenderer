#pragma once

#include "../core/api.hpp"

// 测试Bresenham画线算法
inline void test(FrameBuffer* buffer) {
	int x1, x2, y1, y2, target_index;
	x1 = 0, y1 = 0;
	x2 = 500, y2 = 600;

	draw_line(x1, y1, x2, y2, Color::White, buffer);
}
// 测试线框模型绘制
inline void test_model_line(const Model& model, FrameBuffer* buffer) {
	int f_size = model.nfaces(), v_size = model.nverts();
	int x1, y1, x2, y2;
	vec3f p1, p2;
	std::vector<int> indeies;

	for (int i = 0; i < f_size; i++) {
		//std::cout << "max f_size = " << f_size << " current i = " << i << std::endl;
		indeies = model.face(i);
		int j_size = indeies.size();
		//std::cout << "current j_size = " << j_size << std::endl;
		for (int j = 0; j < j_size; j++) {
			p1 = model.vert(indeies[j]);
			p2 = model.vert(indeies[(j + 1) % j_size]);
			x1 = (p1.x + 1.f) * (buffer->width - 1) / 2.f;
			y1 = (p1.y + 1.f) * (buffer->height - 1) / 2.f;
			x2 = (p2.x + 1.f) * (buffer->width - 1) / 2.f;
			y2 = (p2.y + 1.f) * (buffer->height - 1) / 2.f;

			//std::cerr << "(x1,y1):" << x1 << " " << y1 << " (x2,y2):" << x2 << " " << y2 << std::endl;

			draw_line(x1, y1, x2, y2, Color::White, buffer);
		}
	}
}
inline void test_model_triangle(const Model& model, FrameBuffer* buffer) {
	int f_size = model.nfaces();
	vec3f p;
	int x, y;
	std::vector<int> indeies;
	std::vector<vec3f> screen_coords(3);
	std::vector<vec3f> world_coord(3);

	// 临时平行光
	vec3f light_dir(0, 0, -1), trian_normal;

	for (int i = 0; i < f_size; i++) {
		//std::cout << "max f_size = " << f_size << " current i = " << i << std::endl;
		indeies = model.face(i);
		int j_size = indeies.size();
		screen_coords.clear();
		world_coord.clear();

		//std::cout << "current j_size = " << j_size << std::endl;
		for (int j = 0; j < j_size; j++) {
			p = model.vert(indeies[j]);
			// 简单的正交变换 + ViewPort：[-1, 1] -> [0, width * height]
			screen_coords.push_back(viewport(p, buffer->width, buffer->height));
			world_coord.push_back(p);

			//std::cerr << "x,y: " << x << ", " << y << std::endl;
		}
		//std::cerr << "face over--------" << std::endl;
		trian_normal = cross(world_coord[2] - world_coord[0], world_coord[1] - world_coord[0]);
		trian_normal = trian_normal.normalize();

		float intensity = dot(light_dir, trian_normal);

		// 类似背面剔除，负数则与视线（这里与光线同向）方向相同剔除
		if (intensity > 0) {
			draw_triangle_bbox(screen_coords, buffer, vec4f(intensity, intensity, intensity, 1.0));
		}
	}
}

inline void test_model_triangle_with_camera(const Model& model, const Camera& camera, FrameBuffer* buffer) {
	int f_size = model.nfaces();
	vec4f p;
	int x, y;
	std::vector<int> indeies;
	std::vector<vec3f> screen_coords(3);
	std::vector<vec3f> world_coord(3);

	// 临时平行光
	vec3f light_dir(0, 0, -1), trian_normal;
	// 透视矩阵
	mat4f project = camera.get_perspective_matrix();

	for (int i = 0; i < f_size; i++) {
		//std::cout << "max f_size = " << f_size << " current i = " << i << std::endl;
		indeies = model.face(i);
		int j_size = indeies.size();
		screen_coords.clear();
		world_coord.clear();

		//std::cout << "current j_size = " << j_size << std::endl;
		for (int j = 0; j < j_size; j++) {
			p = vec4f(model.vert(indeies[j]), 1.f);
			mat4f view = camera.get_view_matrix();
			mat4f mvp = project * view;
			vec4f clip_coord = mvp * p;	// MVP变换：局部空间 -> 世界空间 -> 观察空间 -> 裁剪空间
			//std::cout << "world_coord: " << p.x << ", " << p.y << ", " << p.z << ", " << p.w << std::endl;
			//std::cout << "clip_coord: " << clip_coord.x << ", " << clip_coord.y << ", " << clip_coord.z << ", " << clip_coord.w << std::endl;
			
			vec4f ndc_coord = clip_coord / clip_coord.w;	// 齐次裁剪：裁剪空间 -> NDC
			//std::cout << "ndc_coord: " << p.x << ", " << p.y << ", " << p.z << ", " << p.w << std::endl;
			world_coord.push_back(proj<3>(p));

			// 简单的正交变换 + ViewPort：[-1, 1] -> [0, width * height]
			screen_coords.push_back(viewport(proj<3>(ndc_coord), buffer->width, buffer->height));

			//std::cerr << "x,y: " << x << ", " << y << std::endl;
		}
		//std::cerr << "face over--------" << std::endl;
		trian_normal = cross(world_coord[2] - world_coord[0], world_coord[1] - world_coord[0]);
		trian_normal = trian_normal.normalize();

		float intensity = dot(light_dir, trian_normal);

		// 类似背面剔除，负数则与视线（这里与光线同向）方向相同剔除
		if (intensity > 0) {
			draw_triangle_bbox(screen_coords, buffer, vec4f(intensity, intensity, intensity, 1.0));
		} else {
			draw_triangle_bbox(screen_coords, buffer, vec4f(0.f, 1.f, 0.f, 1.0));
		}
	}
}