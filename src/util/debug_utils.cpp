#include "util/debug_utils.hpp"

namespace rmRenderer
{
    void DebugUtils::init(vk::Device device, bool enabled)
    {
        this->device = device;
        this->enabled = enabled && static_cast<bool>(device);
    }

    void DebugUtils::cleanup()
    {
        enabled = false;
        device = nullptr;
    }

    void DebugUtils::beginCommandLabel(
        vk::CommandBuffer commandBuffer,
        std::string_view name,
        const std::array<float, 4> &color) const
    {
        if (!enabled || !commandBuffer || name.empty())
        {
            return;
        }

        const std::string labelName(name);
        vk::DebugUtilsLabelEXT label{};
        label.setPLabelName(labelName.c_str())
            .setColor(color);
        commandBuffer.beginDebugUtilsLabelEXT(label);
    }

    void DebugUtils::endCommandLabel(vk::CommandBuffer commandBuffer) const
    {
        if (enabled && commandBuffer)
        {
            commandBuffer.endDebugUtilsLabelEXT();
        }
    }

    ScopedDebugLabel::ScopedDebugLabel(
        const DebugUtils &debugUtils,
        vk::CommandBuffer commandBuffer,
        std::string_view name,
        const std::array<float, 4> &color)
        : debugUtils(debugUtils.isEnabled() && commandBuffer && !name.empty() ? &debugUtils : nullptr),
          commandBuffer(commandBuffer)
    {
        if (this->debugUtils)
        {
            this->debugUtils->beginCommandLabel(commandBuffer, name, color);
        }
    }

    ScopedDebugLabel::~ScopedDebugLabel()
    {
        if (debugUtils)
        {
            debugUtils->endCommandLabel(commandBuffer);
        }
    }
} // namespace rmRenderer
