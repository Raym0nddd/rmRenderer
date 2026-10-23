#include "app.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "mipmap/mipmap_generator.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"

#include "renderer/anti_aliasing.hpp"
#include "renderer/forward_renderer.hpp"
#if RMRENDERER_ENABLE_RDC_DEBUG
#include "debug/rdc_debug_capture_controller.hpp"
#endif

#include <algorithm>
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
            if (!isWindowInitialized || !initInput())
            {
                throw std::runtime_error("Failed to initialize the window input system.");
            }
            initVulkan();
#if RMRENDERER_ENABLE_RDC_DEBUG
            if (!initInfo.rdcDebugSessionDirectory.empty())
            {
                rdcDebugCaptureController =
                    std::make_unique<RdcDebugCaptureController>();
                rdcDebugCaptureController->init(
                    {
                        .sessionDirectory = initInfo.rdcDebugSessionDirectory,
                        .caseId = initInfo.rdcDebugCaseId,
                        .maxCaptures = initInfo.rdcDebugMaxCaptures,
                        .capturesOnStart = initInfo.rdcDebugCapturesOnStart,
                    },
                    VulkanManager::getInstance().getVkInstance(),
                    window);
            }
#endif
            UploadManager::getInstance().init();

            // Initialize application-owned render resources before creating the renderer.
            if (!initLighting() ||
                !setupTestSceneSponzaHighDetail() ||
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
            double previousTime = glfwGetTime();
            while (glfwWindowShouldClose(window) == GLFW_FALSE)
            {
                const double currentTime = glfwGetTime();
                const float deltaTime = std::clamp(
                    static_cast<float>(currentTime - previousTime),
                    0.0f,
                    0.1f);
                previousTime = currentTime;

                inputSystem.beginFrame();
                glfwPollEvents();
                const InputState &inputState = inputSystem.publishFrame();
                processInput(inputState, deltaTime);
#if RMRENDERER_ENABLE_RDC_DEBUG
                if (rdcDebugCaptureController)
                {
                    int framebufferWidth = 0;
                    int framebufferHeight = 0;
                    glfwGetFramebufferSize(
                        window,
                        &framebufferWidth,
                        &framebufferHeight);
                    RdcDebugFrameSnapshot snapshot =
                        renderer->getRdcDebugFrameSnapshot(
                            rdcDebugApplicationFrameIndex);
                    const uint64_t swapchainGenerationBeforeFrame =
                        VulkanManager::getInstance().getSwapchainGeneration();
                    const bool captureStarted =
                        framebufferWidth > 0 && framebufferHeight > 0 &&
                        rdcDebugCaptureController->beginFrame(snapshot);
                    try
                    {
                        renderer->drawFrame();
                    }
                    catch (...)
                    {
                        if (captureStarted)
                        {
                            rdcDebugCaptureController->discardActiveCapture(
                                snapshot,
                                "renderer threw while the capture was active",
                                false);
                        }
                        throw;
                    }
                    if (captureStarted)
                    {
                        snapshot.swapchainImageIndex =
                            renderer->getCurrentSwapchainImageIndex();
                        const bool swapchainChanged =
                            VulkanManager::getInstance().getSwapchainGeneration() !=
                            swapchainGenerationBeforeFrame;
                        if (swapchainChanged)
                        {
                            rdcDebugCaptureController->discardActiveCapture(
                                snapshot,
                                "swapchain changed during capture; request re-armed",
                                true);
                        }
                        else
                        {
                            rdcDebugCaptureController->endFrame(snapshot);
                        }
                    }
                    ++rdcDebugApplicationFrameIndex;
                }
                else
                {
                    renderer->drawFrame();
                }
#else
                renderer->drawFrame();
#endif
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
            .mode = AntiAliasingMode::None,
        });
        forwardRenderer->setAmbientOcclusionSettings({
            .mode = AmbientOcclusionMode::Gtao,
        });
        forwardRenderer->setup();
        forwardRenderer->setCameraView(initialCameraPosition, initialCameraTarget);
        LOG_INFO("Transparency: T Sorted/WBOIT/PPLL, P reverse order, O enabled, B base-color validation, V OIT debug. WBOIT: U weight. PPLL: K sort 64/16, J pool 256/1 MiB, L inspected layer, R completed statistics. MSAA: 2=4x, Shift+2=2x.");
        renderer = std::move(forwardRenderer);
        return true;
    }

    void App::processInput(
        const InputState &inputState,
        float deltaTime)
    {
        if (!renderer)
        {
            return;
        }

        if (!inputState.focused)
        {
            inputSystem.setCursorCaptured(false);
            return;
        }

        if (inputState.isKeyPressed(GLFW_KEY_C))
        {
            const Camera::Mode nextMode =
                renderer->getCameraMode() == Camera::Mode::Free
                    ? Camera::Mode::Orbit
                    : Camera::Mode::Free;
            renderer->setCameraMode(nextMode);
        }

        const AntiAliasingMode activeAntiAliasingMode =
            renderer->getActiveAntiAliasingSettings().mode;
        AntiAliasingMode requestedAntiAliasingMode =
            activeAntiAliasingMode;
        if (inputState.isKeyPressed(GLFW_KEY_1))
        {
            requestedAntiAliasingMode = AntiAliasingMode::None;
        }
        else if (inputState.isKeyPressed(GLFW_KEY_2))
        {
            requestedAntiAliasingMode = AntiAliasingMode::Msaa;
        }
        else if (inputState.isKeyPressed(GLFW_KEY_3))
        {
            requestedAntiAliasingMode = AntiAliasingMode::Fxaa;
        }
        else if (inputState.isKeyPressed(GLFW_KEY_4))
        {
            requestedAntiAliasingMode = AntiAliasingMode::Taa;
        }

        const vk::SampleCountFlagBits requestedMsaaSamples =
            inputState.isKeyDown(GLFW_KEY_LEFT_SHIFT) || inputState.isKeyDown(GLFW_KEY_RIGHT_SHIFT)
                ? vk::SampleCountFlagBits::e2 : vk::SampleCountFlagBits::e4;
        const bool msaaSampleChange = inputState.isKeyPressed(GLFW_KEY_2) &&
            renderer->getActiveAntiAliasingSettings().msaaSamples != requestedMsaaSamples;
        // Ignore repeated selection so it does not rebuild AA resources or log.
        if (requestedAntiAliasingMode != activeAntiAliasingMode || msaaSampleChange)
        {
            renderer->setAntiAliasingSettings({
                .mode = requestedAntiAliasingMode,
                .msaaSamples = requestedMsaaSamples,
            });
        }

        TransparencySettings transparency = renderer->getTransparencySettings();
        if (inputState.isKeyPressed(GLFW_KEY_T))
        {
            transparency.mode = static_cast<TransparencyMode>(
                (static_cast<uint32_t>(transparency.mode) + 1u) % 3u);
        }
        const bool wboitDebugActive =
            transparency.mode == TransparencyMode::WeightedBlendedOit &&
            renderer->getActiveTransparencySettings().mode == TransparencyMode::WeightedBlendedOit;
        if (wboitDebugActive)
        {
            if (inputState.isKeyPressed(GLFW_KEY_V))
            {
                transparency.debugView = static_cast<WboitDebugView>(
                    (static_cast<uint32_t>(transparency.debugView) + 1u) %
                    static_cast<uint32_t>(WboitDebugView::Count));
            }
            if (inputState.isKeyPressed(GLFW_KEY_U))
            {
                transparency.wboit.weightMode = transparency.wboit.weightMode == WboitWeightMode::Uniform
                    ? WboitWeightMode::DepthWeighted : WboitWeightMode::Uniform;
            }
        }
        if (inputState.isKeyPressed(GLFW_KEY_B))
        {
            transparency.useBaseColorForValidation = !transparency.useBaseColorForValidation;
        }
        const bool ppllDebugActive = transparency.mode == TransparencyMode::PerPixelLinkedList &&
            renderer->getActiveTransparencySettings().mode == TransparencyMode::PerPixelLinkedList;
        // Capacity controls remain usable when requested PPLL fell back after allocation failure.
        if (transparency.mode == TransparencyMode::PerPixelLinkedList)
        {
            if (ppllDebugActive && inputState.isKeyPressed(GLFW_KEY_V))
            {
                transparency.ppll.debugView = static_cast<PpllDebugView>(
                    (static_cast<uint32_t>(transparency.ppll.debugView) + 1u) % static_cast<uint32_t>(PpllDebugView::Count));
            }
            if (inputState.isKeyPressed(GLFW_KEY_K))
            {
                transparency.ppll.maxSortedFragments = transparency.ppll.maxSortedFragments == 64 ? 16 : 64;
            }
            if (inputState.isKeyPressed(GLFW_KEY_J))
            {
                transparency.ppll.poolBudgetMiB = transparency.ppll.poolBudgetMiB == 256 ? 1 : 256;
            }
            if (ppllDebugActive && inputState.isKeyPressed(GLFW_KEY_L))
            {
                transparency.ppll.inspectedLayer = (transparency.ppll.inspectedLayer + 1u) % transparency.ppll.maxSortedFragments;
            }
            if (ppllDebugActive && inputState.isKeyPressed(GLFW_KEY_R))
            {
                const PpllStatistics &stats = renderer->getPpllStatistics();
                const PpllCounters &c = stats.counters;
                LOG_INFO("PPLL completed serial {}: {}; nodes={}/{}, attempts={}, maxChain={}, poolFragments={}, poolPixels={}, sortPixels={}, traversalPixels={}, badLinks={}, badValues={}.",
                    stats.frameSerial, !stats.available ? "Pending" : (!stats.referenceOutput ? "DiagnosticOrDisabledOutput" :
                        (stats.isReferenceValid() ? "ValidWithinSamplingModel" : "Invalid")),
                    std::min(c.allocatedNodes, stats.nodeCapacity), stats.nodeCapacity,
                    c.allocatedNodes, c.maxChainLength, c.poolOverflowFragments,
                    c.poolOverflowPixels, c.sortOverflowPixels, c.traversalOverflowPixels, c.invalidLinkPixels, c.invalidValuePixels);
            }
        }
        if (inputState.isKeyPressed(GLFW_KEY_P))
        {
            transparency.submissionOrder = transparency.submissionOrder == TransparentSubmissionOrder::Scene
                ? TransparentSubmissionOrder::ReverseScene : TransparentSubmissionOrder::Scene;
        }
        if (inputState.isKeyPressed(GLFW_KEY_O))
        {
            transparency.enabled = !transparency.enabled;
        }
        if (transparency != renderer->getTransparencySettings())
        {
            renderer->setTransparencySettings(transparency);
            if (renderer->getActiveTransparencySettings().mode == TransparencyMode::WeightedBlendedOit)
            {
                LOG_INFO("Transparency requested=WBOIT, active=WBOIT, enabled={}, view={}, order={}, weight={}, baseColor={}; fallback={}",
                    transparency.enabled, static_cast<uint32_t>(transparency.debugView),
                    static_cast<uint32_t>(transparency.submissionOrder),
                    static_cast<uint32_t>(transparency.wboit.weightMode),
                    transparency.useBaseColorForValidation, renderer->getTransparencyFallbackReason());
            }
            else
            {
                LOG_INFO("Transparency requested={}, active={}, enabled={}, order={}, baseColor={}, PPLL capacity={}, sort={}, poolBudgetMiB={}, view={}; fallback={}",
                    getTransparencyModeName(transparency.mode),
                    getTransparencyModeName(renderer->getActiveTransparencySettings().mode),
                    transparency.enabled, static_cast<uint32_t>(transparency.submissionOrder),
                    transparency.useBaseColorForValidation, renderer->getPpllNodeCapacity(),
                    transparency.ppll.maxSortedFragments, transparency.ppll.poolBudgetMiB,
                    static_cast<uint32_t>(transparency.ppll.debugView), renderer->getTransparencyFallbackReason());
            }
        }

        if (inputState.isKeyPressed(GLFW_KEY_G))
        {
            AmbientOcclusionSettings settings =
                renderer->getActiveAmbientOcclusionSettings();
            switch (settings.mode)
            {
            case AmbientOcclusionMode::None:
                settings.mode = AmbientOcclusionMode::Ssao;
                break;
            case AmbientOcclusionMode::Ssao:
                settings.mode = AmbientOcclusionMode::Gtao;
                break;
            case AmbientOcclusionMode::Gtao:
                settings.mode = AmbientOcclusionMode::None;
                break;
            }
            renderer->setAmbientOcclusionSettings(settings);
        }

#if RMRENDERER_ENABLE_RDC_DEBUG
        if (inputState.isKeyPressed(GLFW_KEY_F11) && rdcDebugCaptureController)
        {
            rdcDebugCaptureController->requestCapture();
        }
#endif

        const Camera::Mode cameraMode = renderer->getCameraMode();
        const bool primaryMouseDown =
            inputState.isMouseButtonDown(GLFW_MOUSE_BUTTON_LEFT);
        const bool secondaryMouseDown =
            inputState.isMouseButtonDown(GLFW_MOUSE_BUTTON_RIGHT);
        const bool shouldCaptureCursor =
            cameraMode == Camera::Mode::Free
                ? secondaryMouseDown
                : primaryMouseDown || secondaryMouseDown;
        const bool captureChanged =
            inputSystem.setCursorCaptured(shouldCaptureCursor);

        CameraControlInput cameraInput{};
        cameraInput.movement.x =
            static_cast<float>(inputState.isKeyDown(GLFW_KEY_D)) -
            static_cast<float>(inputState.isKeyDown(GLFW_KEY_A));
        cameraInput.movement.y =
            static_cast<float>(inputState.isKeyDown(GLFW_KEY_Q)) -
            static_cast<float>(inputState.isKeyDown(GLFW_KEY_E));
        cameraInput.movement.z =
            static_cast<float>(inputState.isKeyDown(GLFW_KEY_W)) -
            static_cast<float>(inputState.isKeyDown(GLFW_KEY_S));
        cameraInput.fastMove =
            inputState.isKeyDown(GLFW_KEY_LEFT_SHIFT) ||
            inputState.isKeyDown(GLFW_KEY_RIGHT_SHIFT);
        cameraInput.pointerDelta = captureChanged
            ? glm::vec2(0.0f)
            : glm::vec2(
                  static_cast<float>(inputState.cursorDelta.x),
                  -static_cast<float>(inputState.cursorDelta.y));
        cameraInput.zoomDelta =
            static_cast<float>(inputState.scrollDelta.y);
        cameraInput.rotateView =
            cameraMode == Camera::Mode::Free
                ? secondaryMouseDown
                : primaryMouseDown;
        cameraInput.panView =
            cameraMode == Camera::Mode::Orbit && secondaryMouseDown;

        renderer->updateCamera(cameraInput, deltaTime);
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
    RMRENDERER_ENABLE_QUERY_TRACE ||    \
    RMRENDERER_ENABLE_GPU_SELECTION_TRACE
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

    bool App::initInput()
    {
        if (!inputSystem.init(window))
        {
            return false;
        }

        previousKeyCallback = glfwSetKeyCallback(window, keyCallback);
        previousMouseButtonCallback =
            glfwSetMouseButtonCallback(window, mouseButtonCallback);
        previousCursorPositionCallback =
            glfwSetCursorPosCallback(window, cursorPositionCallback);
        previousScrollCallback =
            glfwSetScrollCallback(window, scrollCallback);
        previousFocusCallback =
            glfwSetWindowFocusCallback(window, focusCallback);
        isInputInitialized = true;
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

#if RMRENDERER_ENABLE_RDC_DEBUG
        if (rdcDebugCaptureController)
        {
            rdcDebugCaptureController->shutdown();
            rdcDebugCaptureController.reset();
        }
#endif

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

        cleanupInput();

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

    void App::cleanupInput()
    {
        if (!isInputInitialized || window == nullptr)
        {
            return;
        }

        inputSystem.cleanup();
        glfwSetKeyCallback(window, previousKeyCallback);
        glfwSetMouseButtonCallback(window, previousMouseButtonCallback);
        glfwSetCursorPosCallback(window, previousCursorPositionCallback);
        glfwSetScrollCallback(window, previousScrollCallback);
        glfwSetWindowFocusCallback(window, previousFocusCallback);

        previousKeyCallback = nullptr;
        previousMouseButtonCallback = nullptr;
        previousCursorPositionCallback = nullptr;
        previousScrollCallback = nullptr;
        previousFocusCallback = nullptr;
        isInputInitialized = false;
    }

    void App::keyCallback(
        GLFWwindow *window,
        int key,
        int scancode,
        int action,
        int mods)
    {
        App *app = static_cast<App *>(glfwGetWindowUserPointer(window));
        if (app == nullptr)
        {
            return;
        }

        if (app->previousKeyCallback != nullptr)
        {
            app->previousKeyCallback(window, key, scancode, action, mods);
        }
        app->inputSystem.handleKey(key, action);
    }

    void App::mouseButtonCallback(
        GLFWwindow *window,
        int button,
        int action,
        int mods)
    {
        App *app = static_cast<App *>(glfwGetWindowUserPointer(window));
        if (app == nullptr)
        {
            return;
        }

        if (app->previousMouseButtonCallback != nullptr)
        {
            app->previousMouseButtonCallback(window, button, action, mods);
        }
        app->inputSystem.handleMouseButton(button, action);
    }

    void App::cursorPositionCallback(
        GLFWwindow *window,
        double x,
        double y)
    {
        App *app = static_cast<App *>(glfwGetWindowUserPointer(window));
        if (app == nullptr)
        {
            return;
        }

        if (app->previousCursorPositionCallback != nullptr)
        {
            app->previousCursorPositionCallback(window, x, y);
        }
        app->inputSystem.handleCursorPosition(x, y);
    }

    void App::scrollCallback(
        GLFWwindow *window,
        double xOffset,
        double yOffset)
    {
        App *app = static_cast<App *>(glfwGetWindowUserPointer(window));
        if (app == nullptr)
        {
            return;
        }

        if (app->previousScrollCallback != nullptr)
        {
            app->previousScrollCallback(window, xOffset, yOffset);
        }
        app->inputSystem.handleScroll(xOffset, yOffset);
    }

    void App::focusCallback(GLFWwindow *window, int focused)
    {
        App *app = static_cast<App *>(glfwGetWindowUserPointer(window));
        if (app == nullptr)
        {
            return;
        }

        if (app->previousFocusCallback != nullptr)
        {
            app->previousFocusCallback(window, focused);
        }
        app->inputSystem.handleFocus(focused == GLFW_TRUE);
    }
} // namespace rmRenderer
