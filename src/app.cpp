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
            if (!initLighting() || !setupTestSceneSimpleHelmet() || !initRenderer())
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

    bool App::setupTestSceneSimpleHelmet()
    {
        VulkanManager &vulkanManager = VulkanManager::getInstance();
        renderScene.init(
            vulkanManager.getDevice(),
            vulkanManager.getAllocator(),
            UploadManager::getInstance());
        isRenderSceneInitialized = true;

        constexpr int32_t groundMaterialIndex = 0;
        constexpr int32_t roughSphereMaterialIndex = 1;
        constexpr int32_t mirrorCubeMaterialIndex = 2;
        constexpr int32_t metalSphereMaterialIndex = 3;

        RenderAssetData assetData{};

        // materials
        PBRMaterial groundMaterial{};
        groundMaterial.baseColorFactor = glm::vec4(0.18f, 0.20f, 0.22f, 1.0f);
        groundMaterial.metallicFactor = 0.0f;
        groundMaterial.roughnessFactor = 0.92f;
        assetData.materials.push_back(groundMaterial);

        PBRMaterial roughSphereMaterial{};
        roughSphereMaterial.baseColorFactor = glm::vec4(0.65f, 0.10f, 0.06f, 1.0f);
        roughSphereMaterial.metallicFactor = 0.0f;
        roughSphereMaterial.roughnessFactor = 0.72f;
        assetData.materials.push_back(roughSphereMaterial);

        PBRMaterial mirrorCubeMaterial{};
        mirrorCubeMaterial.baseColorFactor = glm::vec4(0.92f, 0.92f, 0.95f, 1.0f);
        mirrorCubeMaterial.metallicFactor = 1.0f;
        mirrorCubeMaterial.roughnessFactor = 0.08f;
        assetData.materials.push_back(mirrorCubeMaterial);

        PBRMaterial metalSphereMaterial{};
        metalSphereMaterial.baseColorFactor = glm::vec4(0.83f, 0.36f, 0.08f, 1.0f);
        metalSphereMaterial.metallicFactor = 0.9f;
        metalSphereMaterial.roughnessFactor = 0.28f;
        assetData.materials.push_back(metalSphereMaterial);

        // meshes
        assetData.meshes.push_back(GeometryFactory::createPlane(
            glm::vec2(24.0f, 16.0f),
            GeometryFactory::PlaneOrientation::XZ,
            groundMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createUVSphere(
            1.25f,
            48,
            24,
            roughSphereMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createCube(
            2.5f,
            mirrorCubeMaterialIndex));
        assetData.meshes.push_back(GeometryFactory::createUVSphere(
            1.25f,
            48,
            24,
            metalSphereMaterialIndex));

        // renderables
        RenderableData groundRenderable{};
        groundRenderable.meshIndex = 0;
        groundRenderable.castsShadow = true;
        assetData.renderables.push_back(groundRenderable);

        RenderableData leftSphereRenderable{};
        leftSphereRenderable.meshIndex = 1;
        leftSphereRenderable.worldTransform = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(-3.5f, 2.4f, 0.0f));
        leftSphereRenderable.castsShadow = true;
        assetData.renderables.push_back(leftSphereRenderable);

        RenderableData centerCubeRenderable{};
        centerCubeRenderable.meshIndex = 2;
        centerCubeRenderable.worldTransform = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(0.0f, 2.4f, 0.0f));
        centerCubeRenderable.castsShadow = true;
        assetData.renderables.push_back(centerCubeRenderable);

        RenderableData rightSphereRenderable{};
        rightSphereRenderable.meshIndex = 3;
        rightSphereRenderable.worldTransform = glm::translate(
            glm::mat4(1.0f),
            glm::vec3(3.5f, 2.4f, 0.0f));
        rightSphereRenderable.castsShadow = true;
        assetData.renderables.push_back(rightSphereRenderable);

        RenderAssetData helmetAssetData{};
        if (!GLTFLoader::LoadGLTFModel(
                "assets/damaged_helmet_source_glb/scene.gltf",
                helmetAssetData))
        {
            return false;
        }

        const glm::mat4 helmetSceneTransform =
            glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.3f, 4.5f)) *
            glm::scale(glm::mat4(1.0f), glm::vec3(1.4f));
        for (RenderableData &helmetRenderable : helmetAssetData.renderables)
        {
            helmetRenderable.worldTransform =
                helmetSceneTransform * helmetRenderable.worldTransform;
            helmetRenderable.castsShadow = true;
        }

        if (!renderScene.addRenderAsset(std::move(assetData)) ||
            !renderScene.addRenderAsset(std::move(helmetAssetData)) ||
            !renderScene.uploadPendingResources())
        {
            return false;
        }

        // lighting
        lightResources.clearAllLights();

        DirectionalLight sunLight{};
        sunLight.direction = glm::normalize(glm::vec3(-0.45f, -1.0f, -0.35f));
        sunLight.intensity = 3.5f;
        sunLight.color = glm::vec3(1.0f);
        sunLight.shadow.enabled = true;
        sunLight.shadow.type = ShadowType::CSM;
        sunLight.shadow.resolution = 2048;
        sunLight.shadow.cascadeCount = MaxShadowCascades;
        sunLight.shadow.depthBias = 0.0015f;
        sunLight.shadow.normalBias = 0.01f;
        lightResources.addDirectionalLight(sunLight);

        PointLight leftPointLight{};
        leftPointLight.position = glm::vec3(-4.5f, 5.0f, 3.0f);
        leftPointLight.intensity = 140.0f;
        leftPointLight.color = glm::vec3(1.0f, 0.12f, 0.05f);
        leftPointLight.range = 9.0f;
        leftPointLight.shadow.enabled = true;
        leftPointLight.shadow.type = ShadowType::ShadowCubemap;
        leftPointLight.shadow.resolution = 512;
        leftPointLight.shadow.nearPlane = 0.1f;
        leftPointLight.shadow.farPlane = leftPointLight.range;
        leftPointLight.shadow.depthBias = 0.003f;
        leftPointLight.shadow.normalBias = 0.02f;
        lightResources.addPointLight(leftPointLight);

        PointLight rightPointLight{};
        rightPointLight.position = glm::vec3(4.5f, 4.5f, 2.5f);
        rightPointLight.intensity = 140.0f;
        rightPointLight.color = glm::vec3(0.08f, 0.22f, 1.0f);
        rightPointLight.range = 9.0f;
        rightPointLight.shadow.enabled = true;
        rightPointLight.shadow.type = ShadowType::ShadowCubemap;
        rightPointLight.shadow.resolution = 512;
        rightPointLight.shadow.nearPlane = 0.1f;
        rightPointLight.shadow.farPlane = rightPointLight.range;
        rightPointLight.shadow.depthBias = 0.003f;
        rightPointLight.shadow.normalBias = 0.02f;
        lightResources.addPointLight(rightPointLight);

        const glm::vec3 leftSpherePosition(-3.5f, 2.4f, 0.0f);
        const glm::vec3 centerCubePosition(0.0f, 2.4f, 0.0f);
        const glm::vec3 rightSpherePosition(3.5f, 2.4f, 0.0f);

        SpotLight leftSpotLight{};
        leftSpotLight.position = glm::vec3(-5.5f, 7.5f, 4.5f);
        leftSpotLight.direction = glm::normalize(leftSpherePosition - leftSpotLight.position);
        leftSpotLight.intensity = 260.0f;
        leftSpotLight.color = glm::vec3(1.0f, 0.55f, 0.12f);
        leftSpotLight.innerConeAngle = glm::radians(14.0f);
        leftSpotLight.outerConeAngle = glm::radians(25.0f);
        leftSpotLight.range = 12.0f;
        leftSpotLight.shadow.enabled = true;
        leftSpotLight.shadow.type = ShadowType::ShadowMap2D;
        leftSpotLight.shadow.resolution = 1024;
        leftSpotLight.shadow.nearPlane = 0.1f;
        leftSpotLight.shadow.farPlane = leftSpotLight.range;
        leftSpotLight.shadow.depthBias = 0.002f;
        leftSpotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(leftSpotLight);

        SpotLight centerSpotLight{};
        centerSpotLight.position = glm::vec3(0.0f, 8.0f, 4.5f);
        centerSpotLight.direction = glm::normalize(centerCubePosition - centerSpotLight.position);
        centerSpotLight.intensity = 260.0f;
        centerSpotLight.color = glm::vec3(0.18f, 1.0f, 0.32f);
        centerSpotLight.innerConeAngle = glm::radians(14.0f);
        centerSpotLight.outerConeAngle = glm::radians(25.0f);
        centerSpotLight.range = 12.0f;
        centerSpotLight.shadow.enabled = true;
        centerSpotLight.shadow.type = ShadowType::ShadowMap2D;
        centerSpotLight.shadow.resolution = 1024;
        centerSpotLight.shadow.nearPlane = 0.1f;
        centerSpotLight.shadow.farPlane = centerSpotLight.range;
        centerSpotLight.shadow.depthBias = 0.002f;
        centerSpotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(centerSpotLight);

        SpotLight rightSpotLight{};
        rightSpotLight.position = glm::vec3(5.5f, 7.5f, 4.5f);
        rightSpotLight.direction = glm::normalize(rightSpherePosition - rightSpotLight.position);
        rightSpotLight.intensity = 260.0f;
        rightSpotLight.color = glm::vec3(0.45f, 0.16f, 1.0f);
        rightSpotLight.innerConeAngle = glm::radians(14.0f);
        rightSpotLight.outerConeAngle = glm::radians(25.0f);
        rightSpotLight.range = 12.0f;
        rightSpotLight.shadow.enabled = true;
        rightSpotLight.shadow.type = ShadowType::ShadowMap2D;
        rightSpotLight.shadow.resolution = 1024;
        rightSpotLight.shadow.nearPlane = 0.1f;
        rightSpotLight.shadow.farPlane = rightSpotLight.range;
        rightSpotLight.shadow.depthBias = 0.002f;
        rightSpotLight.shadow.normalBias = 0.015f;
        lightResources.addSpotLight(rightSpotLight);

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
