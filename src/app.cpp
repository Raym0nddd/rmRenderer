#include "app.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"

namespace rmRenderer
{
    void App::init(AppInitInfo initInfo)
    {
        if (!initLogger())
            abort();

        isWindowInitialized = initWindow(initInfo.width, initInfo.height, initInfo.title);
        if (!isWindowInitialized)
            abort();

        if (!initVulkan())
            abort();
    }

    void App::run()
    {
        while (glfwWindowShouldClose(window) == GLFW_FALSE)
        {
            glfwPollEvents();
            VulkanManager::getManager().drawFrame();
        }
    }

    bool App::initLogger()
    {
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
        return true;
    }

    bool App::initWindow(int width, int height, const char *title)
    {
        if (glfwInit() != GLFW_TRUE)
        {
            LOG_ERROR("Failed to initialize GLFW");
            return false;
        }

        isWindowInitialized = true;

        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

        window = glfwCreateWindow(width, height, title, nullptr, nullptr);
        if (window == nullptr)
        {
            LOG_ERROR("Failed to create GLFW window");
            return false;
        }

        glfwSetWindowUserPointer(window, this);

        return true;
    }

    bool App::initVulkan()
    {
        if (!isWindowInitialized)
        {
            LOG_ERROR("Cannot initialize Vulkan without a valid window");
            return false;
        }

        VulkanManager::getManager().init(window);
        return true;
    }

    bool App::cleanup()
    {
        // clean Vulkan resources first, as they may depend on the window
        VulkanManager::getManager().cleanup();

        if (window)
        {
            glfwDestroyWindow(window);
            window = nullptr;
        }

        if (isWindowInitialized)
        {
            glfwTerminate();
            isWindowInitialized = false;
        }

        LOG_INFO("Window and GLFW resources cleaned up successfully");
        return true;
    }
} // namespace rmRenderer
