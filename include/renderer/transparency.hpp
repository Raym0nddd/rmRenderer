#pragma once

#include <cstdint>

namespace rmRenderer
{
    enum class TransparencyMode : uint32_t
    {
        SortedBlend,
        WeightedBlendedOit,
    };

    enum class WboitWeightMode : uint32_t
    {
        Uniform,
        DepthWeighted,
    };

    enum class WboitDebugView : uint32_t
    {
        None,
        AccumulationColor,
        AccumulationAlpha,
        Revealage,
        Coverage,
        AverageColor,
        Weight,
        Count,
    };

    enum class TransparentSubmissionOrder : uint32_t
    {
        Scene,
        ReverseScene,
    };

    struct WboitSettings
    {
        WboitWeightMode weightMode = WboitWeightMode::DepthWeighted;
        float depthScale = 20.0f;
        float alphaScale = 10.0f;
        float weightScale = 1.0f;
        float minWeight = 0.01f;
        float maxWeight = 32.0f;
        bool useBaseColorForValidation = false;

        bool operator==(const WboitSettings &) const = default;
    };

    struct TransparencySettings
    {
        bool enabled = true;
        TransparencyMode mode = TransparencyMode::SortedBlend;
        WboitSettings wboit{};
        WboitDebugView debugView = WboitDebugView::None;
        TransparentSubmissionOrder submissionOrder = TransparentSubmissionOrder::Scene;

        bool operator==(const TransparencySettings &) const = default;
    };
} // namespace rmRenderer
