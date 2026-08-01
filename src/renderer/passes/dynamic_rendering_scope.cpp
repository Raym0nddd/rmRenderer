#include "renderer/passes/dynamic_rendering_scope.hpp"

#include "macro.hpp"

namespace rmRenderer
{
    namespace
    {
        vk::RenderingAttachmentInfo makeColorAttachmentInfo(
            const PassColorAttachmentBinding &binding)
        {
            RM_ASSERT(
                binding.image,
                "Dynamic rendering requires a valid color attachment.");

            vk::RenderingAttachmentInfo attachment{};
            attachment
                .setImageView(binding.image.imageView)
                .setImageLayout(binding.image.layout)
                .setLoadOp(binding.loadOp)
                .setStoreOp(binding.storeOp)
                .setClearValue(binding.clearValue);

            if (binding.resolveMode !=
                vk::ResolveModeFlagBits::eNone)
            {
                RM_ASSERT(
                    binding.resolveImage,
                    "Dynamic rendering resolve requires a valid image.");
                attachment
                    .setResolveMode(binding.resolveMode)
                    .setResolveImageView(
                        binding.resolveImage.imageView)
                    .setResolveImageLayout(
                        binding.resolveImage.layout);
            }

            return attachment;
        }

        vk::RenderingAttachmentInfo makeDepthAttachmentInfo(
            const PassDepthAttachmentBinding &binding)
        {
            RM_ASSERT(
                binding.image,
                "Dynamic rendering requires a valid depth attachment.");

            vk::RenderingAttachmentInfo attachment{};
            attachment
                .setImageView(binding.image.imageView)
                .setImageLayout(binding.image.layout)
                .setLoadOp(binding.loadOp)
                .setStoreOp(binding.storeOp)
                .setClearValue(binding.clearValue);
            return attachment;
        }
    } // namespace

    DynamicRenderingScope::DynamicRenderingScope(
        vk::CommandBuffer commandBuffer,
        const DynamicRenderingScopeInfo &scopeInfo)
        : commandBuffer(commandBuffer)
    {
        RM_ASSERT(
            commandBuffer,
            "Dynamic rendering requires a valid command buffer.");
        RM_ASSERT(
            scopeInfo.renderArea.extent.width > 0 &&
                scopeInfo.renderArea.extent.height > 0,
            "Dynamic rendering requires a non-empty render area.");
        RM_ASSERT(
            !scopeInfo.colorAttachments.empty() ||
                scopeInfo.depthAttachment ||
                scopeInfo.stencilAttachment,
            "Dynamic rendering requires at least one attachment.");

        colorAttachments.reserve(
            scopeInfo.colorAttachments.size());
        for (const PassColorAttachmentBinding &binding :
             scopeInfo.colorAttachments)
        {
            colorAttachments.push_back(
                makeColorAttachmentInfo(binding));
        }

        vk::RenderingInfo renderingInfo{};
        renderingInfo
            .setRenderArea(scopeInfo.renderArea)
            .setLayerCount(scopeInfo.layerCount)
            .setViewMask(scopeInfo.viewMask)
            .setColorAttachments(colorAttachments);

        if (scopeInfo.depthAttachment)
        {
            depthAttachment =
                makeDepthAttachmentInfo(
                    *scopeInfo.depthAttachment);
            renderingInfo.setPDepthAttachment(&depthAttachment);
        }
        if (scopeInfo.stencilAttachment)
        {
            stencilAttachment =
                makeDepthAttachmentInfo(
                    *scopeInfo.stencilAttachment);
            renderingInfo.setPStencilAttachment(
                &stencilAttachment);
        }

        this->commandBuffer.beginRendering(renderingInfo);
    }

    DynamicRenderingScope::~DynamicRenderingScope()
    {
        if (commandBuffer)
        {
            commandBuffer.endRendering();
        }
    }
} // namespace rmRenderer
