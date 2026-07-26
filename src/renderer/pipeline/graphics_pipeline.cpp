#include "renderer/pipeline/graphics_pipeline.hpp"

#include <utility>

namespace rmRenderer
{
    GraphicsPipeline::~GraphicsPipeline()
    {
        cleanup();
    }

    GraphicsPipeline::GraphicsPipeline(GraphicsPipeline &&other) noexcept
        : device(std::exchange(other.device, nullptr)),
          pipeline(std::exchange(other.pipeline, nullptr)),
          layout(std::exchange(other.layout, nullptr))
    {
    }

    GraphicsPipeline &GraphicsPipeline::operator=(GraphicsPipeline &&other) noexcept
    {
        if (this == &other)
        {
            return *this;
        }

        cleanup();
        device = std::exchange(other.device, nullptr);
        pipeline = std::exchange(other.pipeline, nullptr);
        layout = std::exchange(other.layout, nullptr);
        return *this;
    }

    void GraphicsPipeline::adopt(vk::Device ownerDevice, vk::Pipeline ownedPipeline, vk::PipelineLayout ownedLayout)
    {
        cleanup();
        device = ownerDevice;
        pipeline = ownedPipeline;
        layout = ownedLayout;
    }

    void GraphicsPipeline::cleanup()
    {
        if (device && pipeline)
        {
            device.destroyPipeline(pipeline);
        }
        if (device && layout)
        {
            device.destroyPipelineLayout(layout);
        }

        pipeline = nullptr;
        layout = nullptr;
        device = nullptr;
    }
} // namespace rmRenderer
