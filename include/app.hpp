#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "rmRenderer.hpp"
#include "render_scene.hpp"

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
        bool initRenderScene();
        bool initRenderer();

        bool isWindowInitialized = false;
        bool isRenderSceneInitialized = false;
        GLFWwindow *window = nullptr;

        RenderScene renderScene;
        std::unique_ptr<Renderer> renderer;
    };
} // namespace rmRenderer
