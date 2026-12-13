#include "app.hpp"
#include "macro.hpp"
#include "vulkan_manager.hpp"
#include "upload_manager.hpp"
#include "mipmap/mipmap_generator.hpp"
#include "light/lighting_resources.hpp"
#include "light/shadow_resources.hpp"

#include "renderer/anti_aliasing.hpp"
#include "renderer/renderer.hpp"
#include "debug/render_debug_panel.hpp"
#if RMRENDERER_ENABLE_RDC_DEBUG
#include "debug/rdc_debug_capture_controller.hpp"
#endif

#include <algorithm>
#include <charconv>
#include <cctype>
#include <string_view>
#include <stdexcept>
#include <utility>

namespace rmRenderer
{
    App::App() = default;
    App::~App() = default;

    App::AppInitInfo App::parseCommandLine(int argc, char **argv)
    {
        AppInitInfo info;
        info.title = "rmRenderer Vulkan Demo";
        HeadlessOptions options;
        bool headlessRequested = false;
        bool sizeSpecified = false;
        bool framesSpecified = false;
        std::optional<std::filesystem::path> settingsPath;
        bool rdcRequested = false;
        auto parseNumber = [](std::string_view text, auto &number, bool allowZero = false)
        {
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
            if (error != std::errc{} || end != text.data() + text.size() ||
                number < 0 || (!allowZero && number == 0))
            {
                throw std::invalid_argument("Invalid numeric argument: " + std::string(text));
            }
        };

        for (int i = 1; i < argc; ++i)
        {
            const std::string_view argument(argv[i]);
            if (argument == "--headless")
            {
                headlessRequested = true;
                continue;
            }
            if (++i == argc)
            {
                throw std::invalid_argument("Missing value for " + std::string(argument));
            }
            const std::string_view value(argv[i]);
#if RMRENDERER_ENABLE_RDC_DEBUG
            if (argument.starts_with("--rdc-debug-"))
            {
                rdcRequested = true;
                if (argument == "--rdc-debug-session")
                {
                    info.rdcDebugSessionDirectory = value;
                }
                else if (argument == "--rdc-debug-case")
                {
                    info.rdcDebugCaseId = value;
                }
                else if (argument == "--rdc-debug-max-captures")
                {
                    parseNumber(value, info.rdcDebugMaxCaptures);
                }
                else if (argument == "--rdc-debug-captures-on-start")
                {
                    parseNumber(value, info.rdcDebugCapturesOnStart, true);
                }
                else
                {
                    throw std::invalid_argument("Unknown RDC option: " + std::string(argument));
                }
                continue;
            }
#endif
            if (argument == "--scene")
            {
                info.scenePath = std::filesystem::path(value);
            }
            else if (argument == "--settings")
            {
                settingsPath = std::filesystem::path(value);
            }
            else if (argument == "--export-settings")
            {
                options.exportSettingsPath = std::filesystem::path(value);
            }
            else if (argument == "--size")
            {
                sizeSpecified = true;
                const auto separator = value.find('x');
                if (separator == std::string_view::npos)
                {
                    throw std::invalid_argument("--size expects WIDTHxHEIGHT.");
                }
                parseNumber(value.substr(0, separator), info.width);
                parseNumber(value.substr(separator + 1), info.height);
            }
            else if (argument == "--frames")
            {
                framesSpecified = true;
                parseNumber(value, options.frameCount);
            }
            else if (argument == "--output")
            {
                options.outputPath = value;
            }
            else
            {
                throw std::invalid_argument("Unknown option: " + std::string(argument));
            }
        }
        if (info.scenePath)
        {
            auto extension = info.scenePath->extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if ((extension != ".glb" && extension != ".gltf") || !std::filesystem::is_regular_file(*info.scenePath))
            {
                throw std::invalid_argument("Expected an existing .glb or .gltf scene: " + info.scenePath->string());
            }
        }
        if (settingsPath)
        {
            auto file = loadRenderSettings(*settingsPath);
            if ((sizeSpecified && file.dimensions) || (framesSpecified && file.frameCount))
            {
                throw std::invalid_argument("Specify dimensions and frames only once, via CLI or settings.");
            }
            if (file.dimensions)
            {
                info.width = file.dimensions->x;
                info.height = file.dimensions->y;
            }
            info.renderSettings = std::move(file.settings);
            options.frameCount = file.frameCount.value_or(options.frameCount);
            options.fixedTimestepSeconds = file.fixedTimestepSeconds.value_or(options.fixedTimestepSeconds);
        }
        if (headlessRequested)
        {
            if (rdcRequested || options.outputPath.extension() != ".png")
            {
                throw std::invalid_argument("--headless requires --output PATH.png and excludes RDC options.");
            }
            const auto conflictsWithInput = [&](const std::filesystem::path &output)
            {
                if (!std::filesystem::exists(output))
                {
                    return false;
                }
                const auto &environment = info.renderSettings.environment;
                return (info.scenePath && std::filesystem::equivalent(output, *info.scenePath)) ||
                    (settingsPath && std::filesystem::equivalent(output, *settingsPath)) ||
                    (environment && environment->iblPath && std::filesystem::equivalent(output, *environment->iblPath));
            };
            if (conflictsWithInput(options.outputPath))
            {
                throw std::invalid_argument("--output would overwrite an input file.");
            }
            if (options.exportSettingsPath &&
                (options.exportSettingsPath->empty() || conflictsWithInput(*options.exportSettingsPath) ||
                    std::filesystem::absolute(*options.exportSettingsPath).lexically_normal() ==
                        std::filesystem::absolute(options.outputPath).lexically_normal()))
            {
                throw std::invalid_argument("Provide a separate file for --export-settings.");
            }
            info.headless = options;
        }
        else if (framesSpecified || !options.outputPath.empty() || options.exportSettingsPath)
        {
            throw std::invalid_argument("--frames, --output and --export-settings require --headless.");
        }
#if RMRENDERER_ENABLE_RDC_DEBUG
        if (!info.rdcDebugSessionDirectory.empty() && info.rdcDebugCaseId.empty())
        {
            info.rdcDebugCaseId = info.rdcDebugSessionDirectory.filename().string();
        }
#endif
        return info;
    }

    void App::init(const AppInitInfo &initInfo)
    {
        initLogger();
        headless = initInfo.headless;
        if (headless)
        {
            VulkanManager::getInstance().initHeadless();
        }
        else
        {
            if (!initWindow(initInfo.width, initInfo.height, initInfo.title) || !initInput())
            {
                throw std::runtime_error("Failed to initialize the window input system.");
            }
            VulkanManager::getInstance().init(window);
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
        }

        UploadManager::getInstance().init();
        if (!initLighting())
        {
            throw std::runtime_error("Failed to initialize lighting.");
        }
        const bool loaded = initInfo.scenePath
            ? setupGltfScene(*initInfo.scenePath, static_cast<float>(initInfo.width) / initInfo.height)
            : setupTestSceneReflections();
        if (!loaded)
        {
            throw std::runtime_error("Failed to initialize scene.");
        }
        initRenderer(initInfo);
        if (!headless)
        {
            renderDebugPanel = std::make_unique<RenderDebugPanel>();
            renderDebugPanel->setup();
        }
    }

    void App::runHeadless()
    {
        const auto &scene = renderer->getForwardRenderer();
        LOG_INFO("Headless frame count: {}, SSSR active: {}", headless->frameCount,
            scene.getActiveReflectionSettings().mode == ReflectionMode::StochasticSsr);
        for (uint32_t i = 0; i < headless->frameCount; ++i)
        {
            renderer->drawOffscreenFrame(i + 1 == headless->frameCount);
        }
        renderer->saveOffscreenPng(headless->outputPath);
        if (headless->exportSettingsPath)
        {
            exportRenderSettings(*headless->exportSettingsPath, scene);
        }
        LOG_INFO("Saved frame {} to {}", headless->frameCount, headless->outputPath.string());
    }

    void App::run()
    {
        if (headless)
        {
            runHeadless();
            return;
        }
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
                renderDebugPanel->beginFrame();
                renderDebugPanel->drawSettings(renderer->getForwardRenderer());
                processInput(inputState, deltaTime);
                renderDebugPanel->endFrame();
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
                        renderer->drawFrame(*renderDebugPanel);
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
                    renderer->drawFrame(*renderDebugPanel);
                }
#else
                renderer->drawFrame(*renderDebugPanel);
#endif
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("Application run failed: {}", e.what());
            throw; // rethrow to allow cleanup in main
        }
    }

    void App::initRenderer(const AppInitInfo &info)
    {
        renderer = std::make_unique<Renderer>(
            renderScene.getRenderInput(),
            lightResources,
            shadowResources);
        auto &forwardRenderer = renderer->getForwardRenderer();
        const auto &settings = info.renderSettings;
        forwardRenderer.setEnvironmentSettings(settings.environment.value_or(initialEnvironment));
        forwardRenderer.setAntiAliasingSettings(settings.antiAliasing.value_or(initialAntiAliasingSettings));
        forwardRenderer.setAmbientOcclusionSettings(settings.ambientOcclusion.value_or(initialAmbientOcclusionSettings));
        forwardRenderer.setReflectionSettings(settings.reflections.value_or(initialReflectionSettings));
        if (headless)
        {
            renderer->setupOffscreen({static_cast<uint32_t>(info.width), static_cast<uint32_t>(info.height)});
        }
        else
        {
            renderer->setup();
            LOG_INFO("Render Debug: C changes camera mode; F11 captures RenderDoc in RDC builds.");
        }
        forwardRenderer.setCameraView(settings.camera.value_or(initialCamera));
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

        const bool captureKeyboard = renderDebugPanel && renderDebugPanel->wantsKeyboard();
        const bool captureMouse = renderDebugPanel && renderDebugPanel->wantsMouse();
        if (!captureKeyboard && inputState.isKeyPressed(GLFW_KEY_C))
        {
            const Camera::Mode nextMode =
                renderer->getForwardRenderer().getCameraMode() == Camera::Mode::Free
                    ? Camera::Mode::Orbit
                    : Camera::Mode::Free;
            renderer->getForwardRenderer().setCameraMode(nextMode);
        }

#if RMRENDERER_ENABLE_RDC_DEBUG
        if (inputState.isKeyPressed(GLFW_KEY_F11) && rdcDebugCaptureController)
        {
            rdcDebugCaptureController->requestCapture();
        }
#endif

        const Camera::Mode cameraMode = renderer->getForwardRenderer().getCameraMode();
        const bool primaryMouseDown =
            inputState.isMouseButtonDown(GLFW_MOUSE_BUTTON_LEFT);
        const bool secondaryMouseDown =
            inputState.isMouseButtonDown(GLFW_MOUSE_BUTTON_RIGHT);
        const bool shouldCaptureCursor = !captureMouse &&
            (cameraMode == Camera::Mode::Free ? secondaryMouseDown : primaryMouseDown || secondaryMouseDown);
        const bool captureChanged =
            inputSystem.setCursorCaptured(shouldCaptureCursor);

        CameraControlInput cameraInput{};
        if (!captureKeyboard)
        {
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
        }
        cameraInput.pointerDelta = captureChanged || captureMouse
                                       ? glm::vec2(0.0f)
                                       : glm::vec2(
                                             static_cast<float>(inputState.cursorDelta.x),
                                             -static_cast<float>(inputState.cursorDelta.y));
        cameraInput.zoomDelta =
            captureMouse ? 0.0f : static_cast<float>(inputState.scrollDelta.y);
        cameraInput.rotateView = !captureMouse &&
            (cameraMode == Camera::Mode::Free ? secondaryMouseDown : primaryMouseDown);
        cameraInput.panView =
            !captureMouse && cameraMode == Camera::Mode::Orbit && secondaryMouseDown;

        renderer->getForwardRenderer().updateCamera(cameraInput, deltaTime);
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

    bool App::cleanup()
    {
        if (renderDebugPanel)
        {
            renderDebugPanel->cleanup();
            renderDebugPanel.reset();
        }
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

        if (VulkanManager::getInstance().getDevice())
        {
            MipmapGenerator::getInstance().cleanup();
        }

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

        LOG_INFO("Application cleanup complete.");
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
