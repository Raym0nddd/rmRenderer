#pragma once

#include <cstdint>
#include <limits>

namespace rmRenderer
{
    constexpr uint32_t MaxDirectionalLights = 4;
    constexpr uint32_t MaxPointLights = 16;
    constexpr uint32_t MaxSpotLights = 16;

    constexpr uint32_t MaxShadowCascades = 4;
    constexpr uint32_t ShadowCubemapFaceCount = 6;

    constexpr uint32_t InvalidShadowIndex = std::numeric_limits<uint32_t>::max();
} // namespace rmRenderer