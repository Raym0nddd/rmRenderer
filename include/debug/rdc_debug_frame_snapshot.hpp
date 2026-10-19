#pragma once

#include "macro.hpp"

#if RMRENDERER_ENABLE_RDC_DEBUG

#include "my_glm.hpp"
#include "renderer/transparency.hpp"
#include "renderer/ppll.hpp"

#include <cstdint>
#include <string>

namespace rmRenderer
{
    struct RdcDebugFrameSnapshot
    {
        uint64_t applicationFrameIndex = 0;
        uint32_t frameInFlightIndex = 0;
        uint32_t swapchainImageIndex = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        std::string swapchainFormat;
        std::string swapchainColorSpace;

        std::string cameraMode;
        glm::vec3 cameraPosition{0.0f};
        glm::vec3 cameraFront{0.0f};
        glm::vec3 cameraUp{0.0f};
        glm::vec3 orbitTarget{0.0f};
        float verticalFovDegrees = 0.0f;
        float aspectRatio = 0.0f;
        float nearPlane = 0.0f;
        float farPlane = 0.0f;
        glm::mat4 view{1.0f};
        glm::mat4 projection{1.0f};
        glm::mat4 jitteredProjection{1.0f};
        glm::mat4 viewProjection{1.0f};
        glm::mat4 previousViewProjection{1.0f};

        std::string antiAliasingMode;
        uint32_t msaaSamples = 1;
        std::string ambientOcclusionMode;
        std::string requestedAntiAliasingMode;
        uint32_t requestedMsaaSamples = 1;
        std::string requestedTransparencyMode;
        std::string activeTransparencyMode;
        std::string transparencyFallbackReason;
        std::string oitAccumulationFormat;
        std::string oitRevealageFormat;
        TransparencySettings transparency{};
        uint32_t ppllNodeCapacity = 0;
        uint64_t ppllFrameSerial = 0;
        PpllStatistics lastCompletedPpllStatistics{};

        bool temporalMetadataRelevant = false;
        uint64_t temporalFrameIndex = 0;
        uint32_t previousTemporalDepthFrameIndex = 0;
        bool temporalHistoryValid = false;
    };
} // namespace rmRenderer

#endif
