#include "core/graphics.hpp"
#include "iostream"
#include "win32/win32.hpp"
#include "core/model.hpp"

static const char* const WINDOW_TITLE = "raymond's Renderer";
static const int WINDOW_WIDTH = 800;
static const int WINDOW_HEIGHT = 800;
static const int WINDOW_TEXT_WIDTH = 250;
static const int WINDOW_TEXT_HEIGHT = 310;
static const char* const ASSETS_PATH = "C:/Users/90457/Favorites/Learning/CG/TinyRenderer/rmRenderer/assets";

// 使用智能指针
auto frame_buffer = std::make_unique<FrameBuffer>(WINDOW_WIDTH, WINDOW_HEIGHT);

// 键盘监听的回调函数
void key_callback(window_t* window, keycode_t key, int pressed) {

}

// 测试Bresenham画线算法
inline void test(FrameBuffer* buffer) {
	int x1, x2, y1, y2, target_index;
	x1 =0, y1 = 0;
	x2 = WINDOW_WIDTH - 1, y2 = WINDOW_HEIGHT - 1;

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
			x1 = (p1.x + 1.f) * (WINDOW_WIDTH - 1) / 2.f;
			y1 = (p1.y + 1.f) * (WINDOW_HEIGHT - 1) / 2.f;
			x2 = (p2.x + 1.f) * (WINDOW_WIDTH - 1) / 2.f;
			y2 = (p2.y + 1.f) * (WINDOW_HEIGHT - 1) / 2.f;

			//std::cerr << "(x1,y1):" << x1 << " " << y1 << " (x2,y2):" << x2 << " " << y2 << std::endl;

			draw_line(x1, y1, x2, y2, Color::White, buffer);
		}
	}
}
inline void test_model_triangle(const Model& model, FrameBuffer* buffer) {
	int f_size = model.nfaces(), v_size = model.nverts();
	vec3f p;
	int x, y;
	std::vector<int> indeies;
	std::vector<vec2f> screen_coords(3);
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
			x = (p.x + 1.f) * (WINDOW_WIDTH - 1) / 2.f;
			y = (p.y + 1.f) * (WINDOW_HEIGHT - 1) / 2.f;
			screen_coords.push_back(vec2f(x, y));
			world_coord.push_back(p);

			//std::cerr << "x,y: " << x << ", " << y << std::endl;
		}
		//std::cerr << "face over--------" << std::endl;
		trian_normal = cross(world_coord[2] - world_coord[0], world_coord[1] - world_coord[0]);
		trian_normal = trian_normal.normalize();

		float intensity = dot(light_dir, trian_normal);

		if (intensity > 0) {
			draw_triangle_normal(screen_coords, buffer, vec4f(intensity, intensity, intensity, 1.0));
		}
	}
}

int main()
{
	platform_initialize();
	window_t* window;
	callbacks_t callbacks = callbacks_t();
	float prev_time = platform_get_time();

	float print_time = prev_time;
	int num_frames = 0;
	int show_num_frames = 0;
	int show_avg_millis = 0;

	window = window_create(WINDOW_TITLE, WINDOW_WIDTH, WINDOW_HEIGHT, WINDOW_TEXT_WIDTH, WINDOW_TEXT_HEIGHT);

	callbacks.key_callback = key_callback;

	input_set_callbacks(window, callbacks);

	// 测试模型
	auto model = std::make_unique<Model>((std::string(ASSETS_PATH) + std::string("/obj/african_head.obj")).c_str());

	while (!window_should_close(window)) {
		float curr_time = platform_get_time();
		float delta_time = curr_time - prev_time;

		// 测试屏幕
		test_model_triangle(*model, frame_buffer.get());

		// 计算帧率和耗时
		num_frames += 1;
		if (curr_time - print_time >= 1) {
			int sum_millis = (int)((curr_time - print_time) * 1000);
			int avg_millis = sum_millis / num_frames;

			show_num_frames = num_frames;
			show_avg_millis = avg_millis;
			num_frames = 0;
			print_time = curr_time;
		}
		prev_time = curr_time;

		// 把帧缓存绘制到UI窗口
		window_draw_buffer(window, frame_buffer.get());

		// 清除颜色缓存和深度缓存
		frame_buffer->framebuffer_clear_color(Color::Black);
		frame_buffer->framebuffer_clear_depth(std::numeric_limits<float>::max());

		input_poll_events();
	}

	window_destroy(window);
}