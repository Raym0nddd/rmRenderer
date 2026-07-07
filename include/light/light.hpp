#pragma once

#include "light/light_constants.hpp"
#include "light/shadow.hpp"
#include "my_glm.hpp"

#include <array>
#include <cstdint>

namespace rmRenderer
{
    enum class LightType : uint32_t
    {
        Directional,
        Point,
        Spot,
    };

    // Host-side light data.
    struct DirectionalLight
    {
        glm::vec3 direction{0.0f, -1.0f, 0.0f};
        float intensity = 1.0f;

        glm::vec3 color{1.0f};
        float _padding = 0.0f;

        ShadowSettings shadow
        {
            .enabled = false,
            .type = ShadowType::CSM,
        };
        uint32_t shadowIndex = InvalidShadowIndex;
    };

    struct PointLight
    {
        glm::vec3 position{0.0f};
        float intensity = 1.0f;

        glm::vec3 color{1.0f};
        float range = 10.0f;

        ShadowSettings shadow
        {
            .enabled = false,
            .type = ShadowType::ShadowCubemap,
        };
        uint32_t shadowIndex = InvalidShadowIndex;
    };

    struct SpotLight
    {
        glm::vec3 position{0.0f};
        float intensity = 1.0f;

        glm::vec3 direction{0.0f, -1.0f, 0.0f};
        float innerConeAngle = glm::radians(15.0f);

        glm::vec3 color{1.0f};
        float outerConeAngle = glm::radians(30.0f);

        float range = 20.0f;

        ShadowSettings shadow
        {
            .enabled = false,
            .type = ShadowType::ShadowMap2D,
        };
        uint32_t shadowIndex = InvalidShadowIndex;
    };

    // GPU-side light data. Keep these layouts mirrored with shaders later.
    struct alignas(16) GPUDirectionalLight
    {
        glm::vec4 directionIntensity; // xyz direction, w intensity
        glm::vec4 colorShadow;        // rgb color, w hasShadow
        glm::uvec4 shadowInfo;        // x shadowIndex, y cascadeCount
    };

    struct alignas(16) GPUPointLight
    {
        glm::vec4 positionIntensity; // xyz position, w intensity
        glm::vec4 colorRange;        // rgb color, w range
        glm::uvec4 shadowInfo;       // x shadowIndex, y hasShadow
    };

    struct alignas(16) GPUSpotLight
    {
        glm::vec4 positionIntensity;  // xyz position, w intensity
        glm::vec4 directionInnerCone; // xyz direction, w inner cone angle in radians
        glm::vec4 colorOuterCone;     // rgb color, w outer cone angle in radians
        glm::vec4 rangeShadow;        // x range, y hasShadow
        glm::uvec4 shadowInfo;        // x shadowIndex
    };

    struct alignas(16) GPULightData
    {
        glm::uvec4 lightCounts; // x directionalCount, y pointCount, z spotCount

        std::array<GPUDirectionalLight, MaxDirectionalLights> directionalLights{};
        std::array<GPUPointLight, MaxPointLights> pointLights{};
        std::array<GPUSpotLight, MaxSpotLights> spotLights{};
    };
} // namespace rmRenderer