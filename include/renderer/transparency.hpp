#pragma once

#include <cstdint>

namespace rmRenderer
{
    enum class TransparencyMode : uint32_t
    {
        SortedBlend,
        WeightedBlendedOit,
        PerPixelLinkedList,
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

    enum class PpllDebugView : uint32_t
    {
        None,
        ChainLength,
        Coverage,
        PixelStatus,
        SortedDepth,
        SampleMask,
        Count,
    };

    struct PpllSettings
    {
        uint32_t averageNodesPerPixel = 8;
        uint32_t poolBudgetMiB = 256;
        uint32_t maxSortedFragments = 64;
        uint32_t maxTraversalNodes = 1024;
        uint32_t inspectedLayer = 0;
        PpllDebugView debugView = PpllDebugView::None;

        bool operator==(const PpllSettings &) const = default;
    };

    inline const char *getTransparencyModeName(TransparencyMode mode)
    {
        switch (mode)
        {
        case TransparencyMode::SortedBlend:
            return "SortedBlend";
        case TransparencyMode::WeightedBlendedOit:
            return "WBOIT";
        case TransparencyMode::PerPixelLinkedList:
            return "PPLL";
        }
        return "Unknown";
    }

    struct WboitSettings
    {
        WboitWeightMode weightMode = WboitWeightMode::DepthWeighted;
        float depthScale = 20.0f;
        float alphaScale = 10.0f;
        float weightScale = 1.0f;
        float minWeight = 0.01f;
        float maxWeight = 32.0f;

        bool operator==(const WboitSettings &) const = default;
    };

    struct TransparencySettings
    {
        bool enabled = true;
        TransparencyMode mode = TransparencyMode::SortedBlend;
        WboitSettings wboit{};
        PpllSettings ppll{};
        bool useBaseColorForValidation = false;
        WboitDebugView debugView = WboitDebugView::None;
        TransparentSubmissionOrder submissionOrder = TransparentSubmissionOrder::Scene;

        bool operator==(const TransparencySettings &) const = default;
    };
} // namespace rmRenderer
