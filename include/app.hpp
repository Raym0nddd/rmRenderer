#pragma once

#include "macro.hpp"

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "rmRenderer.hpp"
#include "input/input_system.hpp"
#include "render_scene.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"
#include "renderer/render_settings.hpp"
#include "loader/gltf_loader.hpp"

#include <memory>
#include <optional>
#include <cstdint>
#include <filesystem>
#include <string>

namespace rmRenderer
{
    class Renderer;
    class RenderDebugPanel;
#if RMRENDERER_ENABLE_RDC_DEBUG
    class RdcDebugCaptureController;
#endif

    class App
    {
    public:
        struct HeadlessOptions
        {
            uint32_t frameCount = 4;
            double fixedTimestepSeconds = 1.0 / 60.0;
            std::filesystem::path outputPath;
            std::optional<std::filesystem::path> exportSettingsPath;
        };

        struct AppInitInfo
        {
            int width = 1920;
            int height = 1080;
            std::optional<std::filesystem::path> scenePath;
            RenderSettings renderSettings;
            std::optional<HeadlessOptions> headless;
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

        static AppInitInfo parseCommandLine(int argc, char **argv);
        void init(const AppInitInfo &initInfo);
        void run();
        bool cleanup();

    private:
        bool initLogger();
        bool initWindow(int width = 800, int height = 600, const char *title = "rmRenderer-Vulkan");
        bool initInput();
        void runHeadless();
        bool initLighting();
        bool setupGltfScene(const std::filesystem::path &path, float aspectRatio);
        bool setupSceneLights(const std::vector<GltfLoader::PunctualLight> &lights);
        static CameraView calculatePreviewCamera(const RenderSceneInput &scene, float aspectRatio);
        void initRenderer(const AppInitInfo &info);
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
        CameraView initialCamera;
        EnvironmentSettings initialEnvironment{
            .iblPath = std::filesystem::path("assets/studio_small_09_4k.exr"),
            .showSkybox = true,
        };
        AntiAliasingSettings initialAntiAliasingSettings;
        AmbientOcclusionSettings initialAmbientOcclusionSettings{
            .mode = AmbientOcclusionMode::Gtao,
            .gtao = {.radius = 0.1f},
        };
        ReflectionSettings initialReflectionSettings{
            .maxDistance = 4.0f,
            .thickness = 0.015f,
            .normalBias = 0.0015f,
        };
        std::optional<HeadlessOptions> headless;
        std::unique_ptr<Renderer> renderer;
        std::unique_ptr<RenderDebugPanel> renderDebugPanel;
#if RMRENDERER_ENABLE_RDC_DEBUG
        std::unique_ptr<RdcDebugCaptureController> rdcDebugCaptureController;
        uint64_t rdcDebugApplicationFrameIndex = 0;
#endif
    };
} // namespace rmRenderer
