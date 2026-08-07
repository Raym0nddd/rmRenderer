#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "rmRenderer.hpp"
#include "input/input_system.hpp"
#include "render_scene.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"

#include <memory>

namespace rmRenderer
{
    class ForwardRenderer;

    class App
    {
    public:
        struct AppInitInfo
        {
            int width = 800;
            int height = 600;
            const char *title = "rmRenderer-Vulkan";
        };

        App();
        ~App();

        void init(AppInitInfo initInfo);
        void run();
        bool cleanup();

    private:
        bool initLogger();
        bool initWindow(int width = 800, int height = 600, const char *title = "rmRenderer-Vulkan");
        bool initInput();
        bool initVulkan();
        bool initLighting();
        bool initRenderer();
        void processInput(const InputState &inputState, float deltaTime);
        void cleanupInput();

        static void keyCallback(
            GLFWwindow *window,
            int key,
            int scancode,
            int action,
            int mods);
        static void mouseButtonCallback(
            GLFWwindow *window,
            int button,
            int action,
            int mods);
        static void cursorPositionCallback(
            GLFWwindow *window,
            double x,
            double y);
        static void scrollCallback(
            GLFWwindow *window,
            double xOffset,
            double yOffset);
        static void focusCallback(GLFWwindow *window, int focused);

        // Test scenes
        bool setupTestSceneAntiAliasing();
        bool setupTestSceneSponzaAtrium();
        bool setupTestSceneSimpleHelmet();

        bool isWindowInitialized = false;
        bool isInputInitialized = false;
        bool isRenderSceneInitialized = false;
        bool isLightingInitialized = false;
        GLFWwindow *window = nullptr;

        GLFWkeyfun previousKeyCallback = nullptr;
        GLFWmousebuttonfun previousMouseButtonCallback = nullptr;
        GLFWcursorposfun previousCursorPositionCallback = nullptr;
        GLFWscrollfun previousScrollCallback = nullptr;
        GLFWwindowfocusfun previousFocusCallback = nullptr;

        InputSystem inputSystem;
        RenderScene renderScene;
        LightingResources lightResources;
        ShadowResources shadowResources;
        std::unique_ptr<ForwardRenderer> renderer;
    };
} // namespace rmRenderer
