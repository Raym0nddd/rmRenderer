#pragma once
#include "my_glm.hpp"

namespace rmRenderer
{
    class Camera
    {
    public:
        Camera() = default;
        Camera(float fov, float aspectRatio, float nearPlane, float farPlane);
        ~Camera() = default;

        Camera& setPosition(const glm::vec3 &pos);
        Camera& setTarget(const glm::vec3 &target);
        Camera& setUp(const glm::vec3 &up);

        void update(float deltaTime);
        const glm::vec3& getPosition() const { return position; }
        const glm::mat4 &getViewProjectionMatrix() const { return viewProjectionMatrix; }
        const glm::mat4 &getViewMatrix() const { return viewMatrix; }
        const glm::mat4 &getProjectionMatrix() const { return projectionMatrix; }

        float fov;
        float aspectRatio;
        float nearPlane;
        float farPlane;

    private:
        glm::mat4 viewMatrix;
        glm::mat4 projectionMatrix;
        glm::mat4 viewProjectionMatrix; // using right hand coordinate system, with depth range [0, 1]

        static constexpr glm::vec3 WORLD_UP{0.0f, 1.0f, 0.0f};
        glm::vec3 position;
        glm::vec3 front;
        glm::vec3 up;
        glm::vec3 right;

        float yaw;
        float pitch;
        bool isFirstMouseSample = true;
        bool isCapturingMouse = false;
        float lastCursorX = 0.0f;
        float lastCursorY = 0.0f;

        static constexpr float NORMAL_MOVE_SPEED = 5.0f;
        static constexpr float FAST_MOVE_SPEED = 12.0f;

        void collectInput(float deltaTime);
        void updateViewProjectionMatrix();
    };
} // namespace rmRenderer
