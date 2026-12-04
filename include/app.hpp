#pragma once

#include "macro.hpp"

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "rmRenderer.hpp"
#include "input/input_system.hpp"
#include "render_scene.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"
#include "renderer/reflections.hpp"

#include <memory>
#if RMRENDERER_ENABLE_RDC_DEBUG
#include <cstdint>
#include <filesystem>
#include <string>
#endif

namespace rmRenderer
{
    class ForwardRenderer;
    class RenderDebugPanel;
#if RMRENDERER_ENABLE_RDC_DEBUG
    class RdcDebugCaptureController;
#endif

    class App
    {
    public:
        struct AppInitInfo
        {
            int width = 800;
            int height = 600;
            const char *title = "rmRenderer-Vulkan";
#if RMRENDERER_ENABLE_RDC_DEBUG
            std::filesystem::path rdcDebugSessionDirectory;
            std::string rdcDebugCaseId;
            uint32_t rdcDebugMaxCaptures = 1;
            uint32_t rdcDebugCapturesOnStart = 0;
#endif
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
        bool setupTestSceneAlphaBlendMode();
        bool setupTestSceneSponzaAtrium();
        bool setupTestSceneSponzaHighDetail();
        bool setupTestSceneSimpleHelmet();
        bool setupTestSceneTransparencyShowcase();
        bool setupTestSceneChess();
        bool setupTestSceneReflections();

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
        glm::vec3 initialCameraPosition{0.0f, 5.0f, 18.0f};
        glm::vec3 initialCameraTarget{0.0f, 4.0f, 0.0f};
        float initialCameraVerticalFov = glm::radians(60.0f);
        ReflectionSettings initialReflectionSettings{
            .maxDistance = 4.0f,
            .thickness = 0.015f,
            .normalBias = 0.0015f,
        };
        std::unique_ptr<ForwardRenderer> renderer;
        std::unique_ptr<RenderDebugPanel> renderDebugPanel;
#if RMRENDERER_ENABLE_RDC_DEBUG
        std::unique_ptr<RdcDebugCaptureController> rdcDebugCaptureController;
        uint64_t rdcDebugApplicationFrameIndex = 0;
#endif
    };
} // namespace rmRenderer
