#include "camera.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>

namespace rmRenderer
{
    Camera *Camera::activeScrollCamera = nullptr;
    GLFWwindow *Camera::scrollCallbackWindow = nullptr;
    Camera::ScrollCallback Camera::previousScrollCallback = nullptr;

    void Camera::cameraScrollCallback(GLFWwindow *window, double xoffset, double yoffset)
    {
        if (previousScrollCallback != nullptr)
        {
            previousScrollCallback(window, xoffset, yoffset);
        }

        if (activeScrollCamera != nullptr)
        {
            activeScrollCamera->addScrollOffset(static_cast<float>(yoffset));
        }
    }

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
        orbitTarget = position + front;
        orbitDistance = glm::length(orbitTarget - position);
        updateViewProjectionMatrix();
    }

    Camera::~Camera()
    {
        unregisterScrollCallback();
    }

    Camera& Camera::setPosition(const glm::vec3 &pos)
    {
        position = pos;
        const float distance = glm::length(orbitTarget - position);
        if (distance > MIN_ORBIT_DISTANCE)
        {
            orbitDistance = distance;
            front = glm::normalize(orbitTarget - position);
            syncAnglesFromFront();
            updateDirectionFromAngles();
        }
        updateViewProjectionMatrix();

        return *this;
    }

    Camera& Camera::setTarget(const glm::vec3 &target)
    {
        orbitTarget = target;
        orbitDistance = std::clamp(glm::length(orbitTarget - position), MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
        if (glm::length(target - position) > MIN_ORBIT_DISTANCE)
        {
            front = glm::normalize(target - position);
            syncAnglesFromFront();
            updateDirectionFromAngles();
        }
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

    Camera& Camera::setMode(Mode mode)
    {
        const Mode previousMode = this->mode;
        this->mode = mode;
        isFirstMouseSample = true;
        pendingScrollYOffset = 0.0f;

        if (previousMode == Mode::Orbit && mode != Mode::Orbit)
        {
            GLFWwindow *window = VulkanManager::getInstance().getWindow();
            if (window != nullptr && isCapturingMouse)
            {
                glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            }
            unregisterScrollCallback();
        }
        isCapturingMouse = false;

        if (mode == Mode::Orbit)
        {
            const float distance = glm::length(orbitTarget - position);
            orbitDistance = std::clamp(distance, MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
            if (distance > MIN_ORBIT_DISTANCE)
            {
                front = glm::normalize(orbitTarget - position);
                syncAnglesFromFront();
            }
            updateDirectionFromAngles();
            updateOrbitPositionFromAngles();
        }

        updateViewProjectionMatrix();
        return *this;
    }

    Camera& Camera::setOrbitTarget(const glm::vec3 &target)
    {
        orbitTarget = target;
        const float distance = glm::length(orbitTarget - position);
        orbitDistance = std::clamp(distance, MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
        if (distance > MIN_ORBIT_DISTANCE)
        {
            front = glm::normalize(orbitTarget - position);
            syncAnglesFromFront();
            updateDirectionFromAngles();
        }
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

        if (mode == Mode::Orbit)
        {
            registerScrollCallback();
            collectOrbitInput(window);
            return;
        }

        collectFreeInput(window, deltaTime);
    }

    void Camera::collectFreeInput(GLFWwindow *window, float deltaTime)
    {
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

            yaw += xoffset * MOUSE_LOOK_SENSITIVITY;
            pitch += yoffset * MOUSE_LOOK_SENSITIVITY;
            pitch = std::clamp(pitch, -89.0f, 89.0f);
            updateDirectionFromAngles();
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
        orbitTarget = position + front * orbitDistance;
    }

    void Camera::collectOrbitInput(GLFWwindow *window)
    {
        const bool windowFocused = glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
        const bool isRotating = windowFocused && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        const bool isPanning = windowFocused && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        const bool shouldCaptureMouse = isRotating || isPanning;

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

            const float xoffset = static_cast<float>(xpos) - lastCursorX;
            const float yoffset = lastCursorY - static_cast<float>(ypos);
            lastCursorX = static_cast<float>(xpos);
            lastCursorY = static_cast<float>(ypos);

            if (isRotating)
            {
                yaw += xoffset * MOUSE_LOOK_SENSITIVITY;
                pitch += yoffset * MOUSE_LOOK_SENSITIVITY;
                pitch = std::clamp(pitch, -89.0f, 89.0f);
                updateDirectionFromAngles();
            }
            else if (isPanning)
            {
                const float panScale = orbitDistance * ORBIT_PAN_SENSITIVITY;
                orbitTarget -= right * xoffset * panScale;
                orbitTarget -= up * yoffset * panScale;
            }
        }

        if (std::abs(pendingScrollYOffset) > 0.0f)
        {
            const float zoomScale = std::pow(1.0f - ORBIT_ZOOM_SENSITIVITY, pendingScrollYOffset);
            orbitDistance = std::clamp(orbitDistance * zoomScale, MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
            pendingScrollYOffset = 0.0f;
        }

        updateOrbitPositionFromAngles();
    }

    void Camera::registerScrollCallback()
    {
        GLFWwindow *window = VulkanManager::getInstance().getWindow();
        if (window == nullptr)
        {
            return;
        }

        activeScrollCamera = this;
        if (scrollCallbackWindow == window)
        {
            return;
        }

        previousScrollCallback = glfwSetScrollCallback(window, cameraScrollCallback);
        scrollCallbackWindow = window;
    }

    void Camera::unregisterScrollCallback()
    {
        if (activeScrollCamera != this || scrollCallbackWindow == nullptr)
        {
            return;
        }

        glfwSetScrollCallback(scrollCallbackWindow, previousScrollCallback);
        activeScrollCamera = nullptr;
        scrollCallbackWindow = nullptr;
        previousScrollCallback = nullptr;
    }

    void Camera::addScrollOffset(float yoffset)
    {
        if (mode == Mode::Orbit)
        {
            pendingScrollYOffset += yoffset;
        }
    }

    void Camera::syncAnglesFromFront()
    {
        yaw = glm::degrees(std::atan2(front.z, front.x));
        pitch = glm::degrees(std::asin(std::clamp(front.y, -1.0f, 1.0f)));
        pitch = std::clamp(pitch, -89.0f, 89.0f);
    }

    void Camera::updateDirectionFromAngles()
    {
        glm::vec3 direction;
        direction.x = std::cos(glm::radians(yaw)) * std::cos(glm::radians(pitch));
        direction.y = std::sin(glm::radians(pitch));
        direction.z = std::sin(glm::radians(yaw)) * std::cos(glm::radians(pitch));

        front = glm::normalize(direction);
        right = glm::normalize(glm::cross(front, WORLD_UP));
        up = glm::normalize(glm::cross(right, front));
    }

    void Camera::updateOrbitPositionFromAngles()
    {
        position = orbitTarget - front * orbitDistance;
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
