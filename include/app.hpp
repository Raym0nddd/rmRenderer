#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "rmRenderer.hpp"
#include "render_scene.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"

#include <memory>

namespace rmRenderer
{
    class Renderer;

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
        bool initVulkan();
        bool initLighting();
        bool initRenderer();

        // Test scenes
        bool setupTestSceneAntiAliasing();
        bool setupTestSceneSponzaAtrium();
        bool setupTestSceneSimpleHelmet();

        bool isWindowInitialized = false;
        bool isRenderSceneInitialized = false;
        bool isLightingInitialized = false;
        GLFWwindow *window = nullptr;

        RenderScene renderScene;
        LightingResources lightResources;
        ShadowResources shadowResources;
        std::unique_ptr<Renderer> renderer;
    };
} // namespace rmRenderer
