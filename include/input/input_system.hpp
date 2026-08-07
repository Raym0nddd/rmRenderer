#pragma once

#include "my_glm.hpp"

#include <GLFW/glfw3.h>

#include <array>
#include <cstddef>

namespace rmRenderer
{
    struct ButtonState
    {
        // pressed/released record whether an edge occurred at any time in the
        // frame. A press followed by a release in the same frame intentionally
        // produces pressed == true, released == true, and down == false.
        bool down = false;
        bool pressed = false;
        bool released = false;
    };

    struct InputState
    {
        bool isKeyDown(int key) const;
        bool isKeyPressed(int key) const;
        bool isKeyReleased(int key) const;

        bool isMouseButtonDown(int button) const;
        bool isMouseButtonPressed(int button) const;
        bool isMouseButtonReleased(int button) const;

        glm::dvec2 cursorPosition{0.0};
        glm::dvec2 cursorDelta{0.0};
        glm::dvec2 scrollDelta{0.0};
        bool focused = true;

    private:
        std::array<ButtonState, GLFW_KEY_LAST + 1> keys{};
        std::array<ButtonState, GLFW_MOUSE_BUTTON_LAST + 1> mouseButtons{};

        friend class InputSystem;
    };

    class InputSystem
    {
    public:
        bool init(GLFWwindow *window);
        void beginFrame();
        const InputState &publishFrame();
        bool setCursorCaptured(bool captured);
        void cleanup();

    private:
        void handleKey(int key, int action);
        void handleMouseButton(int button, int action);
        void handleCursorPosition(double x, double y);
        void handleScroll(double xOffset, double yOffset);
        void handleFocus(bool focused);

        static void clearTransientState(InputState &state);
        void releaseAllButtons();
        void invalidateCursorSample();

        GLFWwindow *window = nullptr;
        InputState pendingState{};
        InputState frameState{};
        glm::dvec2 lastCursorPosition{0.0};
        int initialCursorMode = GLFW_CURSOR_NORMAL;
        bool cursorSampleValid = false;
        bool cursorCaptured = false;
        bool initialized = false;

        friend class App;
    };
} // namespace rmRenderer
