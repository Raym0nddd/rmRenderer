#include "camera.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include <GLFW/glfw3.h>

namespace rmRenderer
{
    Camera::Camera(float fov, float aspectRatio, float nearPlane, float farPlane)
        : fov(fov),
          aspectRatio(aspectRatio),
          nearPlane(nearPlane),
          farPlane(farPlane),
          position(0.0f, 0.0f, 0.0f),
          front(0.0f, 0.0f, -1.0f),
          up(0.0f, 1.0f, 0.0f),
          right(1.0f, 0.0f, 0.0f),
          yaw(-90.0f),
          pitch(0.0f)
    {
        updateViewProjectionMatrix();
    }

    Camera& Camera::setPosition(const glm::vec3 &pos)
    {
        position = pos;
        updateViewProjectionMatrix();

        return *this;
    }

    Camera& Camera::setTarget(const glm::vec3 &target)
    {
        front = glm::normalize(target - position);
        right = glm::normalize(glm::cross(front, WORLD_UP));
        up = glm::normalize(glm::cross(right, front));
        updateViewProjectionMatrix();

        return *this;
    }

    Camera& Camera::setUp(const glm::vec3 &up)
    {
        this->up = up;
        right = glm::normalize(glm::cross(front, this->up));
        this->up = glm::normalize(glm::cross(right, front));
        updateViewProjectionMatrix();

        return *this;
    }

    void Camera::collectInput(float deltaTime)
    {
        GLFWwindow *window = VulkanManager::getInstance().getWindow();
        if (window == nullptr)
        {
            LOG_ERROR("Camera input update skipped: GLFW window is not initialized");
            return;
        }

        // 1. handle mouse input to rotate view direction while RMB is held in a focused window
        const bool shouldCaptureMouse =
            glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE &&
            glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;

        if (shouldCaptureMouse && !isCapturingMouse)
        {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

            double xpos, ypos;
            glfwGetCursorPos(window, &xpos, &ypos);
            lastCursorX = static_cast<float>(xpos);
            lastCursorY = static_cast<float>(ypos);
            isFirstMouseSample = false;
            isCapturingMouse = true;
        }

        if (!shouldCaptureMouse && isCapturingMouse)
        {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            isFirstMouseSample = true;
            isCapturingMouse = false;
        }

        if (shouldCaptureMouse)
        {
            double xpos, ypos;
            glfwGetCursorPos(window, &xpos, &ypos);
            if (isFirstMouseSample)
            {
                lastCursorX = static_cast<float>(xpos);
                lastCursorY = static_cast<float>(ypos);
                isFirstMouseSample = false;
            }

            float xoffset = static_cast<float>(xpos) - lastCursorX;
            float yoffset = lastCursorY - static_cast<float>(ypos); // reversed since y-coordinates go from bottom to top
            lastCursorX = static_cast<float>(xpos);
            lastCursorY = static_cast<float>(ypos);

            const float sensitivity = 0.1f;
            xoffset *= sensitivity;
            yoffset *= sensitivity;

            yaw += xoffset;
            pitch += yoffset;
            if (pitch > 89.0f)
                pitch = 89.0f;
            if (pitch < -89.0f)
                pitch = -89.0f;

            glm::vec3 direction;
            direction.x = cos(glm::radians(yaw)) * cos(glm::radians(pitch));
            direction.y = sin(glm::radians(pitch));
            direction.z = sin(glm::radians(yaw)) * cos(glm::radians(pitch));
            front = glm::normalize(direction);
            right = glm::normalize(glm::cross(front, WORLD_UP));
            up = glm::normalize(glm::cross(right, front));
        }

        // 2. handle keyboard input to move the camera
        glm::vec3 inputDirection(0.0f);
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
            inputDirection += front;

        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
            inputDirection -= front;

        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
            inputDirection -= right;

        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
            inputDirection += right;

        if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS)
            inputDirection += WORLD_UP;

        if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
            inputDirection -= WORLD_UP;

        if (glm::length(inputDirection) > 0.0f)
            inputDirection = glm::normalize(inputDirection);

        // 3. move at either normal speed or fast speed when shift is held
        const bool isFastMoving =
            glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
            glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
        const float moveSpeed = isFastMoving ? FAST_MOVE_SPEED : NORMAL_MOVE_SPEED;
        position += inputDirection * moveSpeed * deltaTime;
    }

    void Camera::updateViewProjectionMatrix()
    {
        projectionMatrix = glm::perspective(fov, aspectRatio, nearPlane, farPlane);
        // Y axis is flipped in Vulkan, so we need to flip the sign of the [1][1] element of the projection matrix
        projectionMatrix[1][1] *= -1;

        viewMatrix = glm::lookAt(position, position + front, up);

        viewProjectionMatrix = projectionMatrix * viewMatrix;
    }

    void Camera::update(float deltaTime)
    {
        collectInput(deltaTime);
        updateViewProjectionMatrix();
    }
} // namespace rmRenderer
