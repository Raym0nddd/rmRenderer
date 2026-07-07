#pragma once

#include "light/light_constants.hpp"
#include "my_glm.hpp"
#include "render_resource.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace rmRenderer
{
    enum class ShadowType : uint32_t
    {
        None,
        ShadowMap2D,
        ShadowCubemap,
        CSM,
    };

    struct ShadowSettings
    {
        bool enabled = false;
        ShadowType type = ShadowType::None;

        uint32_t resolution = 2048;
        uint32_t cascadeCount = MaxShadowCascades; // only for CSM

        float nearPlane = 0.1f;
        float farPlane = 100.0f;

        float depthBias = 0.005f;
        float normalBias = 0.02f;
    };

    // Directional light cascaded shadow maps GPU data.
    // Each matrix transforms world-space position into one cascade's light clip space.
    struct alignas(16) GPUCSMShadowData
    {
        glm::mat4 lightViewProj[MaxShadowCascades];
        glm::vec4 cascadeSplits; // camera/view-space split depth for each cascade, max 4 cascades
        glm::vec4 bias;          // x depthBias, y normalBias
        glm::uvec4 metadata;     // x cascadeCount
    };

    // Spot light 2D shadow map GPU data.
    struct alignas(16) GPUSpotShadowData
    {
        glm::mat4 lightViewProj;
        glm::vec4 params; // x nearPlane, y farPlane
        glm::vec4 bias;   // x depthBias, y normalBias
    };

    // Point light shadow cubemap GPU data.
    struct alignas(16) GPUPointShadowData
    {
        glm::mat4 lightViewProj[ShadowCubemapFaceCount];
        glm::vec4 positionFar; // xyz light position, w farPlane
        glm::vec4 bias;        // x depthBias, y normalBias
    };

    // GPU-side shadow data. Keep this layout mirrored with shaders later.
    struct alignas(16) GPUShadowData
    {
        glm::uvec4 shadowCounts; // x directional, y point, z spot

        std::array<GPUCSMShadowData, MaxDirectionalLights> directionalShadows{};
        std::array<GPUPointShadowData, MaxPointLights> pointShadows{};
        std::array<GPUSpotShadowData, MaxSpotLights> spotShadows{};
    };

    // Vulkan-side shadow image resource.
    // sampledView is bound in the lighting pass; attachmentViews are used by shadow passes.
    struct GPUShadowMapResource
    {
        GPUImage image{};
        vk::ImageView sampledView = nullptr;
        std::vector<vk::ImageView> attachmentViews;
        std::vector<vk::ImageLayout> layerLayouts;
        vk::Sampler sampler = nullptr;

        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t layerCount = 0;
        vk::Format format = vk::Format::eD32Sfloat;
    };

    struct ShadowMapSlot
    {
        ShadowSettings settings{};
        GPUShadowMapResource resource{};
        bool occupied = false;
        uint32_t generation = 0;
    };
} // namespace rmRenderer
