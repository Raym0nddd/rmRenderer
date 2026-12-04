#pragma once

#include <cstdint>

namespace rmRenderer
{
    enum class ReflectionMode : uint32_t
    {
        None,
        LinearSsr,
        HierarchicalSsr,
        StochasticSsr,
    };

    enum class ReflectionDebugView : uint32_t
    {
        Composite,
        Radiance,
        Confidence,
        RayLength,
        Normal,
        Roughness,
    };

    struct ReflectionSettings
    {
        ReflectionMode mode = ReflectionMode::None;
        ReflectionDebugView debugView = ReflectionDebugView::Composite;
        float maxDistance = 40.0f;
        float thickness = 0.15f;
        float normalBias = 0.015f;
        float roughnessThreshold = 0.7f;
        float historyWeight = 0.9f;
        uint32_t maxSteps = 128;
        bool temporalDenoising = true;

        bool operator==(const ReflectionSettings &) const = default;
    };
}
