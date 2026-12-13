#pragma once
#include "my_glm.hpp"
#include "macro.hpp"

namespace rmRenderer
{
    struct CameraView
    {
        glm::vec3 eye{0.0f, 5.0f, 18.0f};
        glm::vec3 target{0.0f, 4.0f, 0.0f};
        glm::vec3 up{0.0f, 1.0f, 0.0f};
        float verticalFov = glm::radians(60.0f);
        float nearPlane = 0.1f;
        float farPlane = 1000.0f;
    };

    struct CameraControlInput
    {
        glm::vec3 movement{0.0f};
        glm::vec2 pointerDelta{0.0f};
        float zoomDelta = 0.0f;
        bool rotateView = false;
        bool panView = false;
        bool fastMove = false;
    };

    class Camera
    {
    public:
        enum class Mode
        {
            Free,
            Orbit,
        };

        Camera() = default;
        Camera(float fov, float aspectRatio, float nearPlane, float farPlane);
        ~Camera() = default;

        Camera &setView(const CameraView &view);
        Camera &setPosition(const glm::vec3 &pos);
        Camera &setTarget(const glm::vec3 &target);
        Camera &setUp(const glm::vec3 &up);
        Camera &setMode(Mode mode);

        void setAspectRatio(float aspect)
        {
            aspectRatio = aspect;
            updateViewProjectionMatrix();
        }

        void update(const CameraControlInput &input, float deltaTime);
        Mode getMode() const { return mode; }
        const glm::vec3 &getPosition() const { return position; }
        const glm::vec3 &getOrbitTarget() const { return orbitTarget; }
        const glm::mat4 &getViewProjectionMatrix() const { return viewProjectionMatrix; }
        const glm::mat4 &getViewMatrix() const { return viewMatrix; }
        const glm::mat4 &getProjectionMatrix() const { return projectionMatrix; }
#if RMRENDERER_ENABLE_RDC_DEBUG
        const glm::vec3 &getFront() const { return front; }
        const glm::vec3 &getUp() const { return up; }
#endif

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

        Mode mode = Mode::Free;
        glm::vec3 orbitTarget{0.0f, 0.0f, 0.0f};
        float orbitDistance = 1.0f;

        float yaw;
        float pitch;

        static constexpr float NORMAL_MOVE_SPEED = 0.8f;
        static constexpr float FAST_MOVE_SPEED = 3.0f;
        static constexpr float MOUSE_LOOK_SENSITIVITY = 0.1f;
        static constexpr float ORBIT_ZOOM_SENSITIVITY = 0.15f;
        static constexpr float ORBIT_PAN_SENSITIVITY = 0.0015f;
        static constexpr float MIN_ORBIT_DISTANCE = 0.05f;
        static constexpr float MAX_ORBIT_DISTANCE = 1000.0f;

        void applyFreeControl(
            const CameraControlInput &input,
            float deltaTime);
        void applyOrbitControl(const CameraControlInput &input);
        void syncAnglesFromFront();
        void updateDirectionFromAngles();
        void updateOrbitPositionFromAngles();
        void updateViewProjectionMatrix();
    };
} // namespace rmRenderer
