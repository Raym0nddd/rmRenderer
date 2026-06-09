#pragma once
#include "my_glm.hpp"

struct GLFWwindow;

namespace rmRenderer
{
    // TODO: this class is basically written by AI, need reviewed and refactored.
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
        ~Camera();

        Camera& setPosition(const glm::vec3 &pos);
        Camera& setTarget(const glm::vec3 &target);
        Camera& setUp(const glm::vec3 &up);
        Camera& setMode(Mode mode);
        Camera& setOrbitTarget(const glm::vec3 &target);

        void update(float deltaTime);
        const glm::vec3& getPosition() const { return position; }
        const glm::vec3& getOrbitTarget() const { return orbitTarget; }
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

        Mode mode = Mode::Free;
        glm::vec3 orbitTarget{0.0f, 0.0f, 0.0f};
        float orbitDistance = 1.0f;
        float pendingScrollYOffset = 0.0f;

        float yaw;
        float pitch;
        bool isFirstMouseSample = true;
        bool isCapturingMouse = false;
        float lastCursorX = 0.0f;
        float lastCursorY = 0.0f;

        static constexpr float NORMAL_MOVE_SPEED = 5.0f;
        static constexpr float FAST_MOVE_SPEED = 12.0f;
        static constexpr float MOUSE_LOOK_SENSITIVITY = 0.1f;
        static constexpr float ORBIT_ZOOM_SENSITIVITY = 0.15f;
        static constexpr float ORBIT_PAN_SENSITIVITY = 0.0015f;
        static constexpr float MIN_ORBIT_DISTANCE = 0.05f;
        static constexpr float MAX_ORBIT_DISTANCE = 1000.0f;

        using ScrollCallback = void (*)(GLFWwindow *window, double xoffset, double yoffset);
        
        static Camera *activeScrollCamera;
        static GLFWwindow *scrollCallbackWindow;
        static ScrollCallback previousScrollCallback;

        void collectInput(float deltaTime);
        void collectFreeInput(GLFWwindow *window, float deltaTime);
        void collectOrbitInput(GLFWwindow *window);
        void registerScrollCallback();
        void unregisterScrollCallback();
        void addScrollOffset(float yoffset);
        void syncAnglesFromFront();
        void updateDirectionFromAngles();
        void updateOrbitPositionFromAngles();
        void updateViewProjectionMatrix();

        // GLFW static callback
        static void cameraScrollCallback(GLFWwindow *window, double xoffset, double yoffset);
    };
} // namespace rmRenderer
