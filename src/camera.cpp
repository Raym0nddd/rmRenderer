#include "camera.hpp"
#include <algorithm>
#include <cmath>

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
        orbitTarget = position + front;
        orbitDistance = glm::length(orbitTarget - position);
        updateViewProjectionMatrix();
    }

    Camera &Camera::setView(const CameraView &view)
    {
        position = view.eye;
        orbitTarget = view.target;
        orbitDistance = glm::length(orbitTarget - position);
        front = glm::normalize(orbitTarget - position);
        right = glm::normalize(glm::cross(front, view.up));
        up = glm::normalize(glm::cross(right, front));
        fov = view.verticalFov;
        nearPlane = view.nearPlane;
        farPlane = view.farPlane;
        // Preserve the supplied roll until the user rotates the camera.
        syncAnglesFromFront();
        updateViewProjectionMatrix();
        return *this;
    }

    Camera &Camera::setPosition(const glm::vec3 &pos)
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

    Camera &Camera::setTarget(const glm::vec3 &target)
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

    Camera &Camera::setUp(const glm::vec3 &up)
    {
        this->up = up;
        right = glm::normalize(glm::cross(front, this->up));
        this->up = glm::normalize(glm::cross(right, front));
        updateViewProjectionMatrix();

        return *this;
    }

    Camera &Camera::setMode(Mode mode)
    {
        this->mode = mode;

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

    void Camera::applyFreeControl(
        const CameraControlInput &input,
        float deltaTime)
    {
        if (input.rotateView)
        {
            yaw += input.pointerDelta.x * MOUSE_LOOK_SENSITIVITY;
            pitch += input.pointerDelta.y * MOUSE_LOOK_SENSITIVITY;
            pitch = std::clamp(pitch, -89.0f, 89.0f);
            updateDirectionFromAngles();
        }

        glm::vec3 inputDirection =
            right * input.movement.x +
            WORLD_UP * input.movement.y +
            front * input.movement.z;
        if (glm::length(inputDirection) > 0.0f)
        {
            inputDirection = glm::normalize(inputDirection);
        }

        const float moveSpeed =
            input.fastMove ? FAST_MOVE_SPEED : NORMAL_MOVE_SPEED;
        position += inputDirection * moveSpeed * deltaTime;
        orbitTarget = position + front * orbitDistance;
    }

    void Camera::applyOrbitControl(const CameraControlInput &input)
    {
        if (input.rotateView)
        {
            yaw += input.pointerDelta.x * MOUSE_LOOK_SENSITIVITY;
            pitch += input.pointerDelta.y * MOUSE_LOOK_SENSITIVITY;
            pitch = std::clamp(pitch, -89.0f, 89.0f);
            updateDirectionFromAngles();
        }
        else if (input.panView)
        {
            const float panScale =
                orbitDistance * ORBIT_PAN_SENSITIVITY;
            orbitTarget -= right * input.pointerDelta.x * panScale;
            orbitTarget -= up * input.pointerDelta.y * panScale;
        }

        if (std::abs(input.zoomDelta) > 0.0f)
        {
            const float zoomScale = std::pow(
                1.0f - ORBIT_ZOOM_SENSITIVITY,
                input.zoomDelta);
            orbitDistance = std::clamp(
                orbitDistance * zoomScale,
                MIN_ORBIT_DISTANCE,
                MAX_ORBIT_DISTANCE);
        }

        updateOrbitPositionFromAngles();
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

    void Camera::update(
        const CameraControlInput &input,
        float deltaTime)
    {
        if (mode == Mode::Orbit)
        {
            applyOrbitControl(input);
        }
        else
        {
            applyFreeControl(input, deltaTime);
        }
        updateViewProjectionMatrix();
    }
} // namespace rmRenderer
