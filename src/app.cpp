#include "app.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "mipmap/mipmap_generator.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"

#include "renderer/anti_aliasing.hpp"
#include "renderer/base_renderer.hpp"
#include "renderer/forward_renderer.hpp"

#include <stdexcept>
#include <utility>

namespace rmRenderer
{
    App::App() = default;
    App::~App() = default;

    void App::init(AppInitInfo initInfo)
    {
        initLogger();
        try
        {
            isWindowInitialized = initWindow(initInfo.width, initInfo.height, initInfo.title);
            initVulkan();
            UploadManager::getInstance().init();

            // Initialize application-owned render resources before creating the renderer.
            if (!initLighting() ||
                !setupTestSceneAntiAliasing() ||
                !initRenderer())
            {
                throw std::runtime_error("Failed to initialize test scene or renderer resources.");
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("Application initialization failed: {}", e.what());
            abort();
        }
    }

    void App::run()
    {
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
    }

    bool App::initRenderer()
    {
        auto forwardRenderer = std::make_unique<ForwardRenderer>(
            renderScene.getRenderInput(),
            lightResources,
            shadowResources);
        forwardRenderer->setAntiAliasingSettings({
            .mode = AntiAliasingMode::Msaa,
            .msaaSamples = vk::SampleCountFlagBits::e4,
        });
        forwardRenderer->setup();
        renderer = std::move(forwardRenderer);
        return true;
    }

    bool App::initLighting()
    {
        lightResources.init();
        shadowResources.init(Renderer::getMaxFramesInFlight());
        isLightingInitialized = true;
        return true;
    }

    bool App::initLogger()
    {
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
#if !defined(NDEBUG) ||                 \
    RMRENDERER_ENABLE_MESH_TRACE ||     \
    RMRENDERER_ENABLE_IMAGE_TRACE ||    \
    RMRENDERER_ENABLE_MATERIAL_TRACE || \
    RMRENDERER_ENABLE_IBL_TRACE ||      \
    RMRENDERER_ENABLE_QUERY_TRACE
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
        if (renderer)
        {
            renderer->cleanup();
            renderer.reset();
        }

        if (isLightingInitialized)
        {
            shadowResources.cleanup();
            lightResources.cleanup();
            isLightingInitialized = false;
        }

        MipmapGenerator::getInstance().cleanup();

        if (isRenderSceneInitialized)
        {
            renderScene.cleanup();
            isRenderSceneInitialized = false;
        }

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
