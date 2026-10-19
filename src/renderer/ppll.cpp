#include "renderer/ppll.hpp"

#include "macro.hpp"
#include "vulkan_manager.hpp"

#include <array>

namespace rmRenderer
{
    vk::DescriptorSetLayout createPpllDescriptorSetLayout(
        vk::Device device, const char *debugName)
    {
        // Gather set 6 and Resolve set 0 use the same four storage bindings.
        std::array<vk::DescriptorSetLayoutBinding, 4> bindings{};
        for (uint32_t index = 0; index < bindings.size(); ++index)
        {
            bindings[index].setBinding(index).setDescriptorCount(1)
                .setDescriptorType(index == 0 || index == 3
                    ? vk::DescriptorType::eStorageImage : vk::DescriptorType::eStorageBuffer)
                .setStageFlags(vk::ShaderStageFlagBits::eFragment);
        }
        auto [result, layout] = device.createDescriptorSetLayout(
            vk::DescriptorSetLayoutCreateInfo().setBindings(bindings));
        VK_CHECK(result);
        VulkanManager::getInstance().getDebugUtils().setObjectName(layout, debugName);
        return layout;
    }

    void writePpllFrameDescriptors(vk::Device device, vk::DescriptorSet set,
        const PpllFrameBinding &binding)
    {
        RM_ASSERT(binding && binding.head.layout == vk::ImageLayout::eGeneral &&
                binding.pixelStatus.layout == vk::ImageLayout::eGeneral,
            "PPLL bindings require complete frame resources and GENERAL storage images.");
        // Resource creation/rebuild writes these references; per-frame contents do not change them.
        const vk::DescriptorImageInfo headInfo({}, binding.head.imageView, vk::ImageLayout::eGeneral);
        const vk::DescriptorImageInfo statusInfo({}, binding.pixelStatus.imageView, vk::ImageLayout::eGeneral);
        const vk::DescriptorBufferInfo nodeInfo(binding.nodes, 0, binding.nodeBytes);
        const vk::DescriptorBufferInfo counterInfo(binding.counters, 0, sizeof(PpllCounters));
        std::array<vk::WriteDescriptorSet, 4> writes{};
        for (uint32_t index = 0; index < writes.size(); ++index)
        {
            writes[index].setDstSet(set).setDstBinding(index);
        }
        writes[0].setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(headInfo);
        writes[1].setDescriptorType(vk::DescriptorType::eStorageBuffer).setBufferInfo(nodeInfo);
        writes[2].setDescriptorType(vk::DescriptorType::eStorageBuffer).setBufferInfo(counterInfo);
        writes[3].setDescriptorType(vk::DescriptorType::eStorageImage).setImageInfo(statusInfo);
        device.updateDescriptorSets(writes, {});
    }
}
