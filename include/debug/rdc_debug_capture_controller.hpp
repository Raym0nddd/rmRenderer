#pragma once

#include "macro.hpp"

#if RMRENDERER_ENABLE_RDC_DEBUG

#include "debug/rdc_debug_frame_snapshot.hpp"
#include "my_vulkan.hpp"

#include <renderdoc_app.h>

#include <cstdint>
#include <filesystem>
#include <string>

struct GLFWwindow;

namespace rmRenderer
{
    class RdcDebugCaptureController
    {
    public:
        enum class State
        {
            Disabled,
            Idle,
            Armed,
            Capturing,
            Finalizing,
            Error,
        };

        struct InitInfo
        {
            std::filesystem::path sessionDirectory;
            std::string caseId;
            uint32_t maxCaptures = 1;
            uint32_t capturesOnStart = 0;
        };

        RdcDebugCaptureController() = default;
        ~RdcDebugCaptureController();

        bool init(
            const InitInfo &initInfo,
            vk::Instance instance,
            GLFWwindow *window);
        void requestCapture();
        bool beginFrame(const RdcDebugFrameSnapshot &snapshot);
        void endFrame(const RdcDebugFrameSnapshot &snapshot);
        void discardActiveCapture(
            const RdcDebugFrameSnapshot &snapshot,
            const std::string &reason,
            bool rearm);
        void shutdown();

        bool isAvailable() const { return api != nullptr; }
        State getState() const { return state; }
        uint32_t getCompletedCaptureCount() const { return completedCaptureCount; }

    private:
        void writeRuntimeManifest(const std::string &status, const std::string &message) const;
        void writeFrameManifest(
            const RdcDebugFrameSnapshot &snapshot,
            const std::string &status,
            const std::filesystem::path &capturePath,
            uint64_t captureTimestamp,
            const std::string &message) const;
        std::filesystem::path findLatestCapture(uint64_t &timestamp) const;

        RENDERDOC_API_1_6_0 *api = nullptr;
        RENDERDOC_DevicePointer devicePointer = nullptr;
        RENDERDOC_WindowHandle windowHandle = nullptr;
        std::filesystem::path renderDocModulePath;
        std::filesystem::path sessionDirectory;
        std::string capturePathTemplate;
        std::string caseId;
        State state = State::Disabled;
        uint32_t maxCaptures = 0;
        uint32_t pendingCaptureCount = 0;
        uint32_t captureAttemptCount = 0;
        uint32_t completedCaptureCount = 0;
        uint32_t renderDocCaptureCountBeforeFrame = 0;
        int apiMajor = 0;
        int apiMinor = 0;
        int apiPatch = 0;
    };
} // namespace rmRenderer

#endif
