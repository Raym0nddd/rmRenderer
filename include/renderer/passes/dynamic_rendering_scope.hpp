#pragma once

#include "renderer/passes/pass_resource_binding.hpp"

#include <span>
#include <vector>

namespace rmRenderer
{
    struct DynamicRenderingScopeInfo
    {
        vk::Rect2D renderArea{};
        uint32_t layerCount = 1;
        uint32_t viewMask = 0;
        std::span<const PassColorAttachmentBinding> colorAttachments{};
        const PassDepthAttachmentBinding *depthAttachment = nullptr;
        const PassDepthAttachmentBinding *stencilAttachment = nullptr;
    };

    class DynamicRenderingScope
    {
    public:
        DynamicRenderingScope(
            vk::CommandBuffer commandBuffer,
            const DynamicRenderingScopeInfo &scopeInfo);
        ~DynamicRenderingScope();

        DynamicRenderingScope(const DynamicRenderingScope &) = delete;
        DynamicRenderingScope &operator=(
            const DynamicRenderingScope &) = delete;
        DynamicRenderingScope(DynamicRenderingScope &&) = delete;
        DynamicRenderingScope &operator=(
            DynamicRenderingScope &&) = delete;

    private:
        vk::CommandBuffer commandBuffer = nullptr;
        std::vector<vk::RenderingAttachmentInfo> colorAttachments;
        vk::RenderingAttachmentInfo depthAttachment{};
        vk::RenderingAttachmentInfo stencilAttachment{};
    };
} // namespace rmRenderer
