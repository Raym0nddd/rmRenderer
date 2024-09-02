#include "core/graphics.hpp"
#include "iostream"
#include "win32/win32.hpp"

static const char* const WINDOW_TITLE = "raymond's Renderer";
static const int WINDOW_WIDTH = 1000;
static const int WINDOW_HEIGHT = 600;
static const int WINDOW_TEXT_WIDTH = 250;
static const int WINDOW_TEXT_HEIGHT = 310;

// 使用智能指针
auto frame_buffer = std::make_unique<FrameBuffer>(WINDOW_WIDTH, WINDOW_HEIGHT);

// 键盘监听的回调函数
void key_callback(window_t* window, keycode_t key, int pressed) {

}

inline void test(FrameBuffer* buffer) {
	int x1, x2, y1, y2, target_index;
	x1 = 10, x2 = 50;
	y1 = 10, y2 = 50;
	
	for (int i = x1; i <= x2; i++) {
		for (int j = y1; j <= y2; j++) {
			buffer->set_color(i, j, Color::Blue);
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

	while (!window_should_close(window)) {
		float curr_time = platform_get_time();
		float delta_time = curr_time - prev_time;

		// 测试屏幕
		test(frame_buffer.get());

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