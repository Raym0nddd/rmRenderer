#pragma once

#include "my_vulkan.hpp"

#include <array>
#include <string>
#include <string_view>

namespace rmRenderer
{
    namespace DebugLabelColor
    {
        inline constexpr std::array<float, 4> Frame = {0.45f, 0.45f, 0.45f, 1.0f};
        inline constexpr std::array<float, 4> Shadow = {0.55f, 0.25f, 0.75f, 1.0f};
        inline constexpr std::array<float, 4> Forward = {0.20f, 0.70f, 0.35f, 1.0f};
        inline constexpr std::array<float, 4> Skybox = {0.20f, 0.45f, 0.85f, 1.0f};
        inline constexpr std::array<float, 4> PostProcess = {0.85f, 0.30f, 0.55f, 1.0f};
        inline constexpr std::array<float, 4> IBL = {0.90f, 0.50f, 0.15f, 1.0f};
        inline constexpr std::array<float, 4> Mipmap = {0.10f, 0.70f, 0.75f, 1.0f};
    } // namespace DebugLabelColor

    /// @brief A utility class for managing Vulkan debug labels and object names.
    class DebugUtils
    {
    public:
        void init(vk::Device device, bool enabled);
        void cleanup();

        bool isEnabled() const { return enabled; }

        template <typename HandleType>
        void setObjectName(HandleType handle, std::string_view name) const
        {
            if (!enabled || !device || !handle || name.empty())
            {
                return;
            }

            (void)device.setDebugUtilsObjectNameEXT(handle, std::string(name));
        }

        void beginCommandLabel(
            vk::CommandBuffer commandBuffer,
            std::string_view name,
            const std::array<float, 4> &color) const;
        void endCommandLabel(vk::CommandBuffer commandBuffer) const;

    private:
        vk::Device device;
        bool enabled = false;
    };

    /// @brief A RAII class for labeling when return early in a function
    class ScopedDebugLabel
    {
    public:
        ScopedDebugLabel(
            const DebugUtils &debugUtils,
            vk::CommandBuffer commandBuffer,
            std::string_view name,
            const std::array<float, 4> &color);
        ~ScopedDebugLabel();

        ScopedDebugLabel(const ScopedDebugLabel &) = delete;
        ScopedDebugLabel &operator=(const ScopedDebugLabel &) = delete;
        ScopedDebugLabel(ScopedDebugLabel &&) = delete;
        ScopedDebugLabel &operator=(ScopedDebugLabel &&) = delete;

    private:
        const DebugUtils *debugUtils = nullptr;
        vk::CommandBuffer commandBuffer;
    };
} // namespace rmRenderer
