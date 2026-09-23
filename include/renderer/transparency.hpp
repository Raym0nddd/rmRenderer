#pragma once

namespace rmRenderer
{
    struct TransparencySettings
    {
        bool enabled = true;

        bool operator==(const TransparencySettings &) const = default;
    };
} // namespace rmRenderer
