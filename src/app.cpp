#include "app.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "mipmap/mipmap_generator.hpp"
#include "loader/gltf_loader.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"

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
            if (!initLighting() || !setupTestSceneSponzaAtrium() || !initRenderer())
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
        renderer = std::make_unique<ForwardRenderer>(
            renderScene.getRenderInput(),
            lightResources,
            shadowResources);
        renderer->setup();
        return true;
    }

    bool App::initLighting()
    {
        lightResources.init();
        shadowResources.init(Renderer::getMaxFramesInFlight());
        isLightingInitialized = true;
        return true;
    }

    bool App::setupTestSceneSponzaAtrium()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        RenderAssetData assetData{};
        if (!GLTFLoader::LoadGLTFModel(
                "assets/sponza-atrium-3/source/Sponza.gltf",
                assetData))
        {
            return false;
        }

        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        lightResources.clearAllLights();

        DirectionalLight sunLight{};
        sunLight.direction = glm::vec3(-0.35f, -1.0f, -0.25f);
        sunLight.intensity = 4.0f;
        sunLight.color = glm::vec3(1.0f, 0.96f, 0.88f);
        sunLight.shadow.enabled = true;
        sunLight.shadow.type = ShadowType::CSM;
        sunLight.shadow.resolution = 2048;
        sunLight.shadow.cascadeCount = MaxShadowCascades;
        sunLight.shadow.depthBias = 0.0015f;
        sunLight.shadow.normalBias = 0.01f;
        lightResources.addDirectionalLight(sunLight);

        PointLight pointLight{};
        pointLight.position = glm::vec3(0.0f, 4.5f, 0.0f);
        pointLight.intensity = 450.0f;
        pointLight.color = glm::vec3(1.0f, 0.82f, 0.62f);
        pointLight.range = 16.0f;
        pointLight.shadow.enabled = true;
        pointLight.shadow.type = ShadowType::ShadowCubemap;
        pointLight.shadow.resolution = 1024;
        pointLight.shadow.nearPlane = 0.1f;
        pointLight.shadow.farPlane = pointLight.range;
        pointLight.shadow.depthBias = 0.003f;
        pointLight.shadow.normalBias = 0.02f;
        lightResources.addPointLight(pointLight);

        SpotLight spotLight{};
        spotLight.position = glm::vec3(-4.5f, 8.5f, 3.0f);
        spotLight.direction = glm::normalize(glm::vec3(0.45f, -1.0f, -0.25f));
        spotLight.intensity = 650.0f;
        spotLight.color = glm::vec3(0.78f, 0.88f, 1.0f);
        spotLight.innerConeAngle = glm::radians(18.0f);
        spotLight.outerConeAngle = glm::radians(30.0f);
        spotLight.range = 24.0f;
        spotLight.shadow.enabled = true;
        spotLight.shadow.type = ShadowType::ShadowMap2D;
        spotLight.shadow.resolution = 1024;
        spotLight.shadow.nearPlane = 0.1f;
        spotLight.shadow.farPlane = spotLight.range;
        spotLight.shadow.depthBias = 0.002f;
        spotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(spotLight);

        shadowResources.rebuildShadowData(
            lightResources.getMutableDirectionalLights(),
            lightResources.getMutablePointLights(),
            lightResources.getMutableSpotLights());
        lightResources.rebuildGPUData();
        lightResources.uploadGPUData();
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
