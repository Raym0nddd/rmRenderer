#include "app.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "mipmap/mipmap_generator.hpp"
#include "loader/gltf_loader.hpp"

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

            // Initialize the render scene and renderer
            if (!initRenderScene() || !initRenderer())
            {
                throw std::runtime_error("Failed to initialize render scene or renderer.");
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

    bool App::initRenderScene()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        // load test scene here
        RenderAssetData assetData{};
        if (!GLTFLoader::LoadGLTFModel(
                "assets/sponza-atrium-3/source/Sponza.gltf",
                assetData))
        {
            return false;
        }

        if (!renderScene.addRenderAsset(std::move(assetData)))
        {
            return false;
        }

        // upload all pending resources to the GPU
        return renderScene.uploadPendingResources();
    }

    bool App::initRenderer()
    {
        renderer = std::make_unique<ForwardRenderer>(renderScene.getRenderInput());
        renderer->setup();
        return true;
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
        if (renderer)
        {
            renderer->cleanup();
            renderer.reset();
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
