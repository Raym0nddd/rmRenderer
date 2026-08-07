#include "input/input_system.hpp"

namespace rmRenderer
{
    namespace
    {
        bool isValidKey(int key)
        {
            return key >= 0 && key <= GLFW_KEY_LAST;
        }

        bool isValidMouseButton(int button)
        {
            return button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST;
        }
    } // namespace

    bool InputState::isKeyDown(int key) const
    {
        return isValidKey(key) && keys[static_cast<std::size_t>(key)].down;
    }

    bool InputState::isKeyPressed(int key) const
    {
        return isValidKey(key) && keys[static_cast<std::size_t>(key)].pressed;
    }

    bool InputState::isKeyReleased(int key) const
    {
        return isValidKey(key) && keys[static_cast<std::size_t>(key)].released;
    }

    bool InputState::isMouseButtonDown(int button) const
    {
        return isValidMouseButton(button) &&
               mouseButtons[static_cast<std::size_t>(button)].down;
    }

    bool InputState::isMouseButtonPressed(int button) const
    {
        return isValidMouseButton(button) &&
               mouseButtons[static_cast<std::size_t>(button)].pressed;
    }

    bool InputState::isMouseButtonReleased(int button) const
    {
        return isValidMouseButton(button) &&
               mouseButtons[static_cast<std::size_t>(button)].released;
    }

    bool InputSystem::init(GLFWwindow *window)
    {
        if (window == nullptr)
        {
            return false;
        }

        this->window = window;
        initialCursorMode = glfwGetInputMode(window, GLFW_CURSOR);
        cursorCaptured = initialCursorMode == GLFW_CURSOR_DISABLED;
        pendingState.focused =
            glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;

        glfwGetCursorPos(
            window,
            &pendingState.cursorPosition.x,
            &pendingState.cursorPosition.y);
        lastCursorPosition = pendingState.cursorPosition;
        cursorSampleValid = pendingState.focused;
        frameState = pendingState;
        initialized = true;
        return true;
    }

    void InputSystem::beginFrame()
    {
        clearTransientState(frameState);
    }

    const InputState &InputSystem::publishFrame()
    {
        frameState = pendingState;
        clearTransientState(pendingState);
        return frameState;
    }

    bool InputSystem::setCursorCaptured(bool captured)
    {
        if (!initialized || window == nullptr || cursorCaptured == captured)
        {
            return false;
        }

        glfwSetInputMode(
            window,
            GLFW_CURSOR,
            captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        cursorCaptured = captured;
        glfwGetCursorPos(
            window,
            &pendingState.cursorPosition.x,
            &pendingState.cursorPosition.y);
        lastCursorPosition = pendingState.cursorPosition;
        cursorSampleValid = pendingState.focused;
        pendingState.cursorDelta = glm::dvec2(0.0);
        return true;
    }

    void InputSystem::cleanup()
    {
        if (!initialized)
        {
            return;
        }

        if (window != nullptr)
        {
            glfwSetInputMode(window, GLFW_CURSOR, initialCursorMode);
        }

        window = nullptr;
        pendingState = {};
        frameState = {};
        cursorSampleValid = false;
        cursorCaptured = false;
        initialized = false;
    }

    void InputSystem::handleKey(int key, int action)
    {
        if (!isValidKey(key))
        {
            return;
        }

        ButtonState &state =
            pendingState.keys[static_cast<std::size_t>(key)];
        if (action == GLFW_PRESS)
        {
            if (!state.down)
            {
                state.pressed = true;
            }
            state.down = true;
        }
        else if (action == GLFW_RELEASE)
        {
            if (state.down)
            {
                state.released = true;
            }
            state.down = false;
        }
        // GLFW_REPEAT keeps the key down but is not a new press edge.
    }

    void InputSystem::handleMouseButton(int button, int action)
    {
        if (!isValidMouseButton(button))
        {
            return;
        }

        ButtonState &state =
            pendingState.mouseButtons[static_cast<std::size_t>(button)];
        if (action == GLFW_PRESS)
        {
            if (!state.down)
            {
                state.pressed = true;
            }
            state.down = true;
        }
        else if (action == GLFW_RELEASE)
        {
            if (state.down)
            {
                state.released = true;
            }
            state.down = false;
        }
    }

    void InputSystem::handleCursorPosition(double x, double y)
    {
        const glm::dvec2 currentPosition{x, y};
        pendingState.cursorPosition = currentPosition;

        if (pendingState.focused && cursorSampleValid)
        {
            pendingState.cursorDelta += currentPosition - lastCursorPosition;
        }

        lastCursorPosition = currentPosition;
        cursorSampleValid = pendingState.focused;
    }

    void InputSystem::handleScroll(double xOffset, double yOffset)
    {
        if (pendingState.focused)
        {
            pendingState.scrollDelta += glm::dvec2(xOffset, yOffset);
        }
    }

    void InputSystem::handleFocus(bool focused)
    {
        pendingState.focused = focused;
        invalidateCursorSample();
        pendingState.cursorDelta = glm::dvec2(0.0);

        if (!focused)
        {
            pendingState.scrollDelta = glm::dvec2(0.0);
            releaseAllButtons();
        }
    }

    void InputSystem::clearTransientState(InputState &state)
    {
        for (ButtonState &key : state.keys)
        {
            key.pressed = false;
            key.released = false;
        }
        for (ButtonState &button : state.mouseButtons)
        {
            button.pressed = false;
            button.released = false;
        }
        state.cursorDelta = glm::dvec2(0.0);
        state.scrollDelta = glm::dvec2(0.0);
    }

    void InputSystem::releaseAllButtons()
    {
        for (ButtonState &key : pendingState.keys)
        {
            if (key.down)
            {
                key.released = true;
                key.down = false;
            }
        }
        for (ButtonState &button : pendingState.mouseButtons)
        {
            if (button.down)
            {
                button.released = true;
                button.down = false;
            }
        }
    }

    void InputSystem::invalidateCursorSample()
    {
        cursorSampleValid = false;
    }
} // namespace rmRenderer
