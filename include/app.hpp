#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "rmRenderer.hpp"

namespace rmRenderer
{
    class App
    {
    public:
        struct AppInitInfo
        {
            int width = 800;
            int height = 600;
            const char *title = "rmRenderer-Vulkan";
        };

        App() = default;
        ~App() = default;

        void init(AppInitInfo initInfo);
        void run();
        bool cleanup();

    private:
        bool initLogger();
        bool initWindow(int width = 800, int height = 600, const char *title = "rmRenderer-Vulkan");
        bool initVulkan();

        bool isWindowInitialized = false;
        GLFWwindow *window = nullptr;
    };
} // namespace rmRenderer
