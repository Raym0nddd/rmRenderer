#include "core/graphics.hpp"
#include "iostream"
#include "win32/win32.hpp"
#include "core/model.hpp"
#include "test/test.hpp"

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


int main()
{
	platform_initialize();
	window_t* window;
	Record record;
	Camera camera(vec3f(0.6f, 0.5f, 1.3f), vec3f(0.f, 0.f, 0.f), vec3f(0.f, 1.f, 0.f), 0.1, 2000.f);
	callbacks_t callbacks = callbacks_t();
	float prev_time = platform_get_time();

	float print_time = prev_time;
	int num_frames = 0;
	int show_num_frames = 0;
	int show_avg_millis = 0;

	window = window_create(WINDOW_TITLE, WINDOW_WIDTH, WINDOW_HEIGHT, WINDOW_TEXT_WIDTH, WINDOW_TEXT_HEIGHT);

	callbacks.key_callback = key_callback;
	callbacks.scroll_callback = Camera::scroll_callback;
	callbacks.button_callback = Camera::button_callback;

	record.window_height = WINDOW_HEIGHT;
	record.window_width = WINDOW_WIDTH;
	window_set_userdata(window, &record);
	input_set_callbacks(window, callbacks);

	// 测试模型
	auto model = std::make_unique<Model>((std::string(ASSETS_PATH) + std::string("/obj/african_head.obj")).c_str());
	// 测试着色器
	Material* material = new Material();
	ShaderData* shader_data = new ShaderData();
	shader_data->light_color = vec4f(1.f, 1.f, 1.f, 1.f);
	shader_data->light_dir = camera.get_toward();
	shader_data->model_matrix = mat4f::identity();
	shader_data->model_matrix_invers = mat4f::identity();
	shader_data->projective_matrix = camera.get_perspective_matrix();
	shader_data->view_matrix = camera.get_view_matrix();
	shader_data->camera_vp_matrix = camera.get_perspective_matrix() * camera.get_view_matrix();
	GouraudShader shader;
	shader.shader_data = shader_data;

	while (!window_should_close(window)) {
		float curr_time = platform_get_time();
		float delta_time = curr_time - prev_time;

		// 更新相机
		Camera::update_camera(window, &camera, &record);

		// 测试函数
		// test_model_triangle(*model, frame_buffer.get());
		// test_barycentic_with_triangle(frame_buffer.get());
		// test_model_triangle_with_camera(*model, camera, frame_buffer.get());
		test_myShadingPipeLine(*model, camera, shader, frame_buffer.get());

		std::cout << "One frame is Done!" << std::endl;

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

		// 重置摄像机输入参数
		record.orbit_delta = vec2f(0, 0);
		record.pan_delta = vec2f(0, 0);
		record.dolly_delta = 0;
		record.single_click = 0;
		record.double_click = 0;

		// 清除颜色缓存和深度缓存
		frame_buffer->framebuffer_clear_color(Color::Black);
		frame_buffer->framebuffer_clear_depth(1);

		input_poll_events();
	}

	window_destroy(window);
}
