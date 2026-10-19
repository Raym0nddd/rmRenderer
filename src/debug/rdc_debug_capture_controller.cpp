#include "debug/rdc_debug_capture_controller.hpp"

#if RMRENDERER_ENABLE_RDC_DEBUG

#include "macro.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <Windows.h>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <vector>

namespace rmRenderer
{
    namespace
    {
        std::string toUtf8(const std::filesystem::path &path)
        {
            const std::u8string encoded = path.u8string();
            return std::string(encoded.begin(), encoded.end());
        }

        std::string escapeJson(const std::string &value)
        {
            std::ostringstream stream;
            for (const unsigned char character : value)
            {
                switch (character)
                {
                case '"':
                    stream << "\\\"";
                    break;
                case '\\':
                    stream << "\\\\";
                    break;
                case '\b':
                    stream << "\\b";
                    break;
                case '\f':
                    stream << "\\f";
                    break;
                case '\n':
                    stream << "\\n";
                    break;
                case '\r':
                    stream << "\\r";
                    break;
                case '\t':
                    stream << "\\t";
                    break;
                default:
                    if (character < 0x20)
                    {
                        stream << "\\u"
                               << std::hex << std::setw(4) << std::setfill('0')
                               << static_cast<int>(character)
                               << std::dec << std::setfill(' ');
                    }
                    else
                    {
                        stream << character;
                    }
                    break;
                }
            }
            return stream.str();
        }

        void writeString(std::ostream &stream, const std::string &value)
        {
            stream << '"' << escapeJson(value) << '"';
        }

        std::string pointerString(const void *pointer)
        {
            std::ostringstream stream;
            stream << pointer;
            return stream.str();
        }

        void writeVec3(std::ostream &stream, const glm::vec3 &value)
        {
            stream << '[' << value.x << ',' << value.y << ',' << value.z << ']';
        }

        void writeMat4(std::ostream &stream, const glm::mat4 &value)
        {
            stream << '[';
            for (glm::length_t column = 0; column < 4; ++column)
            {
                if (column != 0)
                {
                    stream << ',';
                }
                stream << '[';
                for (glm::length_t row = 0; row < 4; ++row)
                {
                    if (row != 0)
                    {
                        stream << ',';
                    }
                    stream << value[column][row];
                }
                stream << ']';
            }
            stream << ']';
        }

        bool replaceFile(const std::filesystem::path &path, const std::string &contents)
        {
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            if (error)
            {
                return false;
            }

            const std::filesystem::path temporaryPath = path.wstring() + L".tmp";
            {
                std::ofstream output(temporaryPath, std::ios::binary | std::ios::trunc);
                if (!output)
                {
                    return false;
                }
                output << contents;
            }

            if (MoveFileExW(
                    temporaryPath.c_str(),
                    path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE)
            {
                std::filesystem::remove(temporaryPath, error);
                return false;
            }
            return true;
        }

        const char *stateName(RdcDebugCaptureController::State state)
        {
            switch (state)
            {
            case RdcDebugCaptureController::State::Disabled:
                return "disabled";
            case RdcDebugCaptureController::State::Idle:
                return "idle";
            case RdcDebugCaptureController::State::Armed:
                return "armed";
            case RdcDebugCaptureController::State::Capturing:
                return "capturing";
            case RdcDebugCaptureController::State::Finalizing:
                return "finalizing";
            case RdcDebugCaptureController::State::Error:
                return "error";
            }
            return "unknown";
        }
    } // namespace

    RdcDebugCaptureController::~RdcDebugCaptureController()
    {
        shutdown();
    }

    bool RdcDebugCaptureController::init(
        const InitInfo &initInfo,
        vk::Instance instance,
        GLFWwindow *window)
    {
        sessionDirectory = std::filesystem::absolute(initInfo.sessionDirectory);
        caseId = initInfo.caseId;
        maxCaptures = std::max(1u, initInfo.maxCaptures);
        pendingCaptureCount = std::min(initInfo.capturesOnStart, maxCaptures);

        std::error_code error;
        std::filesystem::create_directories(sessionDirectory / "captures", error);
        std::filesystem::create_directories(sessionDirectory / "frames", error);
        if (error)
        {
            state = State::Error;
            writeRuntimeManifest("failed", "failed to create capture session directories");
            return false;
        }

        HMODULE renderDocModule = GetModuleHandleW(L"renderdoc.dll");
        if (renderDocModule == nullptr)
        {
            state = State::Disabled;
            writeRuntimeManifest(
                "unavailable",
                "renderdoc.dll is not loaded; start the app through rdc_tool capture-run");
            LOG_WARN("RDC debug unavailable: renderdoc.dll is not loaded");
            return false;
        }

        std::vector<wchar_t> modulePathBuffer(32768, L'\0');
        const DWORD modulePathLength = GetModuleFileNameW(
            renderDocModule,
            modulePathBuffer.data(),
            static_cast<DWORD>(modulePathBuffer.size()));
        if (modulePathLength > 0 && modulePathLength < modulePathBuffer.size())
        {
            renderDocModulePath = std::wstring(
                modulePathBuffer.data(),
                modulePathLength);
        }

        const auto getApi = reinterpret_cast<pRENDERDOC_GetAPI>(
            GetProcAddress(renderDocModule, "RENDERDOC_GetAPI"));
        if (getApi == nullptr ||
            getApi(eRENDERDOC_API_Version_1_6_0, reinterpret_cast<void **>(&api)) != 1 ||
            api == nullptr)
        {
            state = State::Disabled;
            writeRuntimeManifest("unavailable", "RenderDoc App API 1.6.0 is unavailable");
            LOG_WARN("RDC debug unavailable: RenderDoc App API 1.6.0 is unavailable");
            return false;
        }

        const VkInstance rawInstance = static_cast<VkInstance>(instance);
        devicePointer = RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE(rawInstance);
        windowHandle = reinterpret_cast<RENDERDOC_WindowHandle>(glfwGetWin32Window(window));
        api->GetAPIVersion(&apiMajor, &apiMinor, &apiPatch);
        api->SetCaptureKeys(nullptr, 0);
        api->SetActiveWindow(devicePointer, windowHandle);
        const char *initialCapturePathTemplate = api->GetCaptureFilePathTemplate();
        capturePathTemplate = initialCapturePathTemplate == nullptr
            ? ""
            : initialCapturePathTemplate;

        state = pendingCaptureCount > 0 ? State::Armed : State::Idle;
        writeRuntimeManifest("ready", "F11 queues one capture at the next frame boundary");
        LOG_INFO(
            "RDC debug ready for case '{}' (RenderDoc {}.{}.{}, module: '{}', max captures: {})",
            caseId,
            apiMajor,
            apiMinor,
            apiPatch,
            toUtf8(renderDocModulePath),
            maxCaptures);
        return true;
    }

    void RdcDebugCaptureController::requestCapture()
    {
        if (api == nullptr || state == State::Error || state == State::Disabled)
        {
            LOG_WARN(
                "RDC capture request ignored because capture control is unavailable "
                "(state: {}, api: {})",
                stateName(state),
                api == nullptr ? "null" : "available");
            return;
        }
        if (captureAttemptCount + pendingCaptureCount >= maxCaptures)
        {
            LOG_WARN("RDC capture request ignored: session limit {} reached", maxCaptures);
            return;
        }

        ++pendingCaptureCount;
        if (state == State::Idle)
        {
            state = State::Armed;
        }
        writeRuntimeManifest("ready", "capture request queued");
        LOG_INFO("RDC capture armed for the next rendered frame");
    }

    bool RdcDebugCaptureController::beginFrame(const RdcDebugFrameSnapshot &snapshot)
    {
        if (api == nullptr || state != State::Armed || pendingCaptureCount == 0)
        {
            return false;
        }

        const uint32_t captureIndex = captureAttemptCount;
        const std::filesystem::path captureTemplate =
            sessionDirectory / "captures" /
            ("capture-" + std::to_string(captureIndex));
        const std::string captureTemplateUtf8 = toUtf8(captureTemplate);
        api->SetCaptureFilePathTemplate(captureTemplateUtf8.c_str());
        const char *activeCapturePathTemplate = api->GetCaptureFilePathTemplate();
        capturePathTemplate = activeCapturePathTemplate == nullptr
            ? ""
            : activeCapturePathTemplate;
        if (capturePathTemplate != captureTemplateUtf8)
        {
            LOG_WARN(
                "RenderDoc capture template mismatch (requested: '{}', active: '{}')",
                captureTemplateUtf8,
                capturePathTemplate);
        }
        renderDocCaptureCountBeforeFrame = api->GetNumCaptures();
        --pendingCaptureCount;
        ++captureAttemptCount;
        api->StartFrameCapture(nullptr, nullptr);
        if (api->IsFrameCapturing() == 0)
        {
            state = State::Error;
            const std::string failureMessage =
                "RenderDoc did not enter frame capture state; verify the process-local "
                "Vulkan layer and injected module are identical";
            writeFrameManifest(
                snapshot,
                "failed",
                {},
                0,
                failureMessage);
            writeRuntimeManifest("failed", failureMessage);
            LOG_ERROR(
                "RDC capture start failed (module: '{}', template: '{}', device: {}, window: {})",
                toUtf8(renderDocModulePath),
                capturePathTemplate,
                pointerString(devicePointer),
                pointerString(windowHandle));
            return false;
        }

        const std::string title =
            caseId + " / capture-" + std::to_string(captureIndex);
        api->SetCaptureTitle(title.c_str());
        state = State::Capturing;
        writeRuntimeManifest("capturing", "frame capture is active");
        return true;
    }

    void RdcDebugCaptureController::endFrame(const RdcDebugFrameSnapshot &snapshot)
    {
        if (api == nullptr || state != State::Capturing)
        {
            return;
        }

        state = State::Finalizing;
        const bool succeeded = api->EndFrameCapture(nullptr, nullptr) == 1;
        uint64_t timestamp = 0;
        const std::filesystem::path capturePath =
            succeeded ? findLatestCapture(timestamp) : std::filesystem::path{};
        if (!succeeded || capturePath.empty())
        {
            state = State::Error;
            writeFrameManifest(
                snapshot,
                "failed",
                capturePath,
                timestamp,
                succeeded
                    ? "capture ended but RenderDoc did not report a new capture file"
                    : "EndFrameCapture returned failure");
            writeRuntimeManifest("failed", "failed to finalize frame capture");
            LOG_ERROR("RDC capture failed while finalizing capture-{}", captureAttemptCount - 1);
            return;
        }

        ++completedCaptureCount;
        writeFrameManifest(snapshot, "captured", capturePath, timestamp, "");
        state = pendingCaptureCount > 0 ? State::Armed : State::Idle;
        writeRuntimeManifest("ready", "capture finalized");
        LOG_INFO("RDC capture written to {}", toUtf8(capturePath));
    }

    void RdcDebugCaptureController::discardActiveCapture(
        const RdcDebugFrameSnapshot &snapshot,
        const std::string &reason,
        bool rearm)
    {
        if (api == nullptr || state != State::Capturing)
        {
            return;
        }
        api->DiscardFrameCapture(nullptr, nullptr);
        writeFrameManifest(snapshot, "discarded", {}, 0, reason);
        if (rearm)
        {
            --captureAttemptCount;
            ++pendingCaptureCount;
            state = State::Armed;
            writeRuntimeManifest("ready", reason);
            LOG_WARN("RDC capture discarded and re-armed: {}", reason);
        }
        else
        {
            state = State::Error;
            writeRuntimeManifest("failed", reason);
            LOG_ERROR("RDC capture discarded: {}", reason);
        }
    }

    void RdcDebugCaptureController::shutdown()
    {
        const bool hadApi = api != nullptr;
        if (hadApi && state == State::Capturing)
        {
            api->DiscardFrameCapture(nullptr, nullptr);
            state = State::Error;
            writeRuntimeManifest(
                "failed",
                "application stopped while a RenderDoc capture was active");
        }
        if (hadApi && !sessionDirectory.empty() && state != State::Error)
        {
            state = State::Idle;
            writeRuntimeManifest("stopped", "application capture controller stopped");
        }
        api = nullptr;
        devicePointer = nullptr;
        windowHandle = nullptr;
        renderDocModulePath.clear();
        capturePathTemplate.clear();
        sessionDirectory.clear();
    }

    std::filesystem::path RdcDebugCaptureController::findLatestCapture(uint64_t &timestamp) const
    {
        const uint32_t captureCount = api->GetNumCaptures();
        if (captureCount <= renderDocCaptureCountBeforeFrame)
        {
            return {};
        }

        uint32_t pathLength = 0;
        if (api->GetCapture(captureCount - 1, nullptr, &pathLength, &timestamp) != 1 ||
            pathLength == 0)
        {
            return {};
        }
        std::vector<char> pathBuffer(pathLength + 1, '\0');
        if (api->GetCapture(
                captureCount - 1,
                pathBuffer.data(),
                &pathLength,
                &timestamp) != 1)
        {
            return {};
        }
        return std::filesystem::u8path(pathBuffer.data());
    }

    void RdcDebugCaptureController::writeRuntimeManifest(
        const std::string &status,
        const std::string &message) const
    {
        if (sessionDirectory.empty())
        {
            return;
        }

        std::ostringstream json;
        json << std::setprecision(9)
             << "{\n  \"schemaVersion\": 1,\n"
             << "  \"kind\": \"rmrenderer-rdc-runtime\",\n"
             << "  \"caseId\": ";
        writeString(json, caseId);
        json << ",\n  \"status\": ";
        writeString(json, status);
        json << ",\n  \"state\": ";
        writeString(json, stateName(state));
        json << ",\n  \"message\": ";
        writeString(json, message);
        json << ",\n  \"renderDoc\": {\"modulePath\": ";
        writeString(json, renderDocModulePath.empty() ? "" : toUtf8(renderDocModulePath));
        json << ", \"capturePathTemplate\": ";
        writeString(json, capturePathTemplate);
        json << ", \"captureMatch\": \"wildcard-single-window\", \"devicePointer\": ";
        writeString(json, pointerString(devicePointer));
        json << ", \"windowHandle\": ";
        writeString(json, pointerString(windowHandle));
        json << "},\n  \"renderDocApiVersion\": {\"major\": " << apiMajor
             << ", \"minor\": " << apiMinor
             << ", \"patch\": " << apiPatch << "},\n"
             << "  \"captureCounts\": {\"max\": " << maxCaptures
             << ", \"attempted\": " << captureAttemptCount
             << ", \"completed\": " << completedCaptureCount
             << ", \"pending\": " << pendingCaptureCount << "}\n}\n";
        if (!replaceFile(sessionDirectory / "runtime.json", json.str()))
        {
            LOG_ERROR("Failed to update RDC runtime manifest");
        }
    }

    void RdcDebugCaptureController::writeFrameManifest(
        const RdcDebugFrameSnapshot &snapshot,
        const std::string &status,
        const std::filesystem::path &capturePath,
        uint64_t captureTimestamp,
        const std::string &message) const
    {
        const uint32_t captureIndex = captureAttemptCount == 0
            ? 0
            : captureAttemptCount - 1;
        std::ostringstream json;
        json << std::setprecision(9)
             << "{\n  \"schemaVersion\": 1,\n"
             << "  \"kind\": \"rmrenderer-rdc-frame\",\n"
             << "  \"caseId\": ";
        writeString(json, caseId);
        json << ",\n  \"captureIndex\": " << captureIndex
             << ",\n  \"status\": ";
        writeString(json, status);
        json << ",\n  \"message\": ";
        writeString(json, message);
        json << ",\n  \"capture\": {\"path\": ";
        writeString(json, capturePath.empty() ? "" : toUtf8(capturePath));
        json << ", \"timestampUnix\": " << captureTimestamp << "},\n"
             << "  \"frame\": {\"applicationIndex\": " << snapshot.applicationFrameIndex
             << ", \"inFlightIndex\": " << snapshot.frameInFlightIndex
             << ", \"swapchainImageIndex\": " << snapshot.swapchainImageIndex << "},\n"
             << "  \"swapchain\": {\"extent\": [" << snapshot.width << ',' << snapshot.height
             << "], \"format\": ";
        writeString(json, snapshot.swapchainFormat);
        json << ", \"colorSpace\": ";
        writeString(json, snapshot.swapchainColorSpace);
        json << "},\n  \"camera\": {\"mode\": ";
        writeString(json, snapshot.cameraMode);
        json << ", \"position\": ";
        writeVec3(json, snapshot.cameraPosition);
        json << ", \"front\": ";
        writeVec3(json, snapshot.cameraFront);
        json << ", \"up\": ";
        writeVec3(json, snapshot.cameraUp);
        json << ", \"orbitTarget\": ";
        writeVec3(json, snapshot.orbitTarget);
        json << ", \"verticalFovDegrees\": " << snapshot.verticalFovDegrees
             << ", \"aspectRatio\": " << snapshot.aspectRatio
             << ", \"nearPlane\": " << snapshot.nearPlane
             << ", \"farPlane\": " << snapshot.farPlane
             << ", \"view\": ";
        writeMat4(json, snapshot.view);
        json << ", \"projection\": ";
        writeMat4(json, snapshot.projection);
        json << ", \"jitteredProjection\": ";
        writeMat4(json, snapshot.jitteredProjection);
        json << ", \"viewProjection\": ";
        writeMat4(json, snapshot.viewProjection);
        json << ", \"previousViewProjection\": ";
        writeMat4(json, snapshot.previousViewProjection);
        json << "},\n  \"renderSettings\": {\"antiAliasing\": ";
        writeString(json, snapshot.antiAliasingMode);
        json << ", \"msaaSamples\": " << snapshot.msaaSamples
             << ", \"ambientOcclusion\": ";
        writeString(json, snapshot.ambientOcclusionMode);
        json << ", \"requestedAntiAliasing\": ";
        writeString(json, snapshot.requestedAntiAliasingMode);
        json << ", \"requestedMsaaSamples\": " << snapshot.requestedMsaaSamples
             << ", \"transparency\": {\"requested\": ";
        writeString(json, snapshot.requestedTransparencyMode);
        json << ", \"active\": ";
        writeString(json, snapshot.activeTransparencyMode);
        json << ", \"fallback\": ";
        writeString(json, snapshot.transparencyFallbackReason);
        json << ", \"accumulationFormat\": ";
        writeString(json, snapshot.oitAccumulationFormat);
        json << ", \"revealageFormat\": ";
        writeString(json, snapshot.oitRevealageFormat);
        const TransparencySettings &t = snapshot.transparency;
        json << ", \"enabled\": " << (t.enabled ? "true" : "false")
             << ", \"debugView\": " << static_cast<uint32_t>(t.debugView)
             << ", \"submissionOrder\": " << static_cast<uint32_t>(t.submissionOrder)
             << ", \"weightMode\": " << static_cast<uint32_t>(t.wboit.weightMode)
             << ", \"depthScale\": " << t.wboit.depthScale
             << ", \"alphaScale\": " << t.wboit.alphaScale
             << ", \"weightScale\": " << t.wboit.weightScale
             << ", \"minWeight\": " << t.wboit.minWeight
             << ", \"maxWeight\": " << t.wboit.maxWeight
             << ", \"useBaseColorForValidation\": " << (t.useBaseColorForValidation ? "true" : "false")
             << ", \"ppll\": {\"nodeCapacity\": " << snapshot.ppllNodeCapacity
             << ", \"frameSerial\": " << snapshot.ppllFrameSerial
             << ", \"averageNodesPerPixel\": " << t.ppll.averageNodesPerPixel
             << ", \"poolBudgetMiB\": " << t.ppll.poolBudgetMiB
             << ", \"maxSortedFragments\": " << t.ppll.maxSortedFragments
             << ", \"maxTraversalNodes\": " << t.ppll.maxTraversalNodes
             << ", \"debugView\": " << static_cast<uint32_t>(t.ppll.debugView)
             << ", \"inspectedLayer\": " << t.ppll.inspectedLayer << '}';
        const PpllStatistics &stats = snapshot.lastCompletedPpllStatistics;
        json << ", \"lastCompletedPpllStatistics\": {\"available\": " << (stats.available ? "true" : "false")
             << ", \"referenceOutput\": " << (stats.referenceOutput ? "true" : "false")
             << ", \"frameSerial\": " << stats.frameSerial
             << ", \"referenceValidWithinSamplingModel\": " << (stats.isReferenceValid() ? "true" : "false")
             << ", \"allocatedNodes\": " << stats.counters.allocatedNodes
             << ", \"nodeCapacity\": " << stats.nodeCapacity
             << ", \"poolOverflowFragments\": " << stats.counters.poolOverflowFragments
             << ", \"poolOverflowPixels\": " << stats.counters.poolOverflowPixels
             << ", \"sortOverflowPixels\": " << stats.counters.sortOverflowPixels
             << ", \"traversalOverflowPixels\": " << stats.counters.traversalOverflowPixels
             << ", \"invalidLinkPixels\": " << stats.counters.invalidLinkPixels
             << ", \"invalidValuePixels\": " << stats.counters.invalidValuePixels
             << ", \"maxChainLength\": " << stats.counters.maxChainLength << '}';
        json << '}';
        json << "},\n  \"temporal\": {\"relevant\": "
             << (snapshot.temporalMetadataRelevant ? "true" : "false")
             << ", \"frameIndex\": " << snapshot.temporalFrameIndex
             << ", \"previousDepthFrameIndex\": " << snapshot.previousTemporalDepthFrameIndex
             << ", \"historyValid\": "
             << (snapshot.temporalHistoryValid ? "true" : "false")
             << "}\n}\n";

        const std::filesystem::path framePath =
            sessionDirectory / "frames" /
            ("capture-" + std::to_string(captureIndex) + ".json");
        if (!replaceFile(framePath, json.str()))
        {
            LOG_ERROR("Failed to update RDC frame manifest {}", toUtf8(framePath));
        }
    }
} // namespace rmRenderer

#endif
