#include "app.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "mipmap/mipmap_generator.hpp"

#include "renderer/base_renderer.hpp"
#include "renderer/forward_renderer.hpp"

namespace rmRenderer
{
    void App::init(AppInitInfo initInfo)
    {
        initLogger();
        try
        {
            isWindowInitialized = initWindow(initInfo.width, initInfo.height, initInfo.title);
            initVulkan();
            UploadManager::getInstance().init();
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("Application initialization failed: {}", e.what());
            abort();
        }
    }

    void App::run()
    {
        auto renderer = std::make_unique<ForwardRenderer>();
        renderer->setup();

        try
        {
            while (glfwWindowShouldClose(window) == GLFW_FALSE)
            {
                glfwPollEvents();
                renderer->drawFrame();
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("Application run failed: {}", e.what());
            throw; // rethrow to allow cleanup in main
        }

        renderer->cleanup();
    }

    bool App::initLogger()
    {
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
#ifndef NDEBUG
        spdlog::set_level(spdlog::level::trace);
#endif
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

        VulkanManager::getInstance().init(window);
        return true;
    }

    bool App::cleanup()
    {
        MipmapGenerator::getInstance().cleanup();

        UploadManager::getInstance().cleanup();

        // clean Vulkan resources first, as they may depend on the window
        VulkanManager::getInstance().cleanup();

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
