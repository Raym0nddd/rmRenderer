#pragma once

#include "my_vulkan.hpp"

namespace rmRenderer
{
    class GraphicsPipeline
    {
    public:
        GraphicsPipeline() = default;
        ~GraphicsPipeline();

        GraphicsPipeline(const GraphicsPipeline &) = delete;
        GraphicsPipeline &operator=(const GraphicsPipeline &) = delete;

        GraphicsPipeline(GraphicsPipeline &&other) noexcept;
        GraphicsPipeline &operator=(GraphicsPipeline &&other) noexcept;

        void adopt(vk::Device device, vk::Pipeline pipeline, vk::PipelineLayout layout);
        void cleanup();

        vk::Pipeline getPipeline() const { return pipeline; }
        vk::PipelineLayout getLayout() const { return layout; }
        explicit operator bool() const { return pipeline && layout; }

    private:
        vk::Device device = nullptr;
        vk::Pipeline pipeline = nullptr;
        vk::PipelineLayout layout = nullptr;
    };
} // namespace rmRenderer
