#include "debug/render_debug_panel.hpp"

#include "macro.hpp"
#include "renderer/forward_renderer.hpp"
#include "vulkan_manager.hpp"

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>

#include "renderer/passes/dynamic_rendering_scope.hpp"
#include <utility>
#include <algorithm>

namespace rmRenderer
{
    namespace
    {
        template <typename Enum, size_t Count>
        bool enumCombo(const char *label, Enum &value, const char *const (&names)[Count])
        {
            int selected = static_cast<int>(value);
            if (!ImGui::Combo(label, &selected, names, static_cast<int>(Count)))
            {
                return false;
            }
            value = static_cast<Enum>(selected);
            return true;
        }

        bool countSlider(const char *label, uint32_t &value, int minimum, int maximum)
        {
            int count = static_cast<int>(value);
            if (!ImGui::SliderInt(label, &count, minimum, maximum))
            {
                return false;
            }
            value = static_cast<uint32_t>(count);
            return true;
        }

        void checkUiVulkanResult(VkResult result)
        {
            VK_CHECK(static_cast<vk::Result>(result));
        }
    }

    RenderDebugPanel::~RenderDebugPanel()
    {
        cleanup();
    }

    void RenderDebugPanel::setup()
    {
        RM_ASSERT(!context, "RenderDebugPanel is already initialized.");
        auto &manager = VulkanManager::getInstance();
        device = manager.getDevice();

        IMGUI_CHECKVERSION();
        context = ImGui::CreateContext();
        ImGui::SetCurrentContext(context);
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::StyleColorsDark();

        glfwBackendInitialized = ImGui_ImplGlfw_InitForVulkan(manager.getWindow(), true);
        RM_ASSERT(glfwBackendInitialized, "Failed to initialize ImGui GLFW backend.");

        const vk::DescriptorPoolSize poolSize(vk::DescriptorType::eCombinedImageSampler, 64);
        auto [result, pool] = device.createDescriptorPool(vk::DescriptorPoolCreateInfo{}
            .setFlags(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet)
            .setMaxSets(64).setPoolSizes(poolSize));
        VK_CHECK(result);
        descriptorPool = pool;
        manager.getDebugUtils().setObjectName(descriptorPool, "UI.RenderDebug.DescriptorPool");
        
        refreshSwapchainBackend();
        destroySwapchainCallbackId = manager.registerDestroySwapchainCallback([this]()
        {
            swapchainAvailable = false;
        });
        createSwapchainCallbackId = manager.registerCreateSwapchainCallback([this]()
        {
            refreshSwapchainBackend();
        });
    }

    void RenderDebugPanel::initializeVulkanBackend()
    {
        auto &manager = VulkanManager::getInstance();
        const bool loaded = ImGui_ImplVulkan_LoadFunctions(manager.getApiVersion(),
            [](const char *name, void *userData) -> PFN_vkVoidFunction
            {
                const auto *vulkanManager = static_cast<VulkanManager *>(userData);
                return VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr(
                    static_cast<VkInstance>(vulkanManager->getVkInstance()), name);
            }, &manager);
        RM_ASSERT(loaded, "Failed to load ImGui Vulkan functions.");

        backendColorFormat = manager.getSwapchainImageFormat();
        backendVkColorFormat = static_cast<VkFormat>(backendColorFormat);
        backendImageCount = static_cast<uint32_t>(manager.getSwapchainImages().size());
        RM_ASSERT(backendImageCount >= MaxFramesInFlight,
            "ImGui requires at least two image buffers for the renderer's in-flight frames.");
            
        ImGui_ImplVulkan_InitInfo info{};
        info.ApiVersion = manager.getApiVersion();
        info.Instance = static_cast<VkInstance>(manager.getVkInstance());
        info.PhysicalDevice = static_cast<VkPhysicalDevice>(manager.getPhysicalDevice());
        info.Device = static_cast<VkDevice>(device);
        info.QueueFamily = manager.getGraphicsQueueFamilyIndex();
        info.Queue = static_cast<VkQueue>(manager.getGraphicsQueue());
        info.DescriptorPool = static_cast<VkDescriptorPool>(descriptorPool);
        info.MinImageCount = MaxFramesInFlight;
        info.ImageCount = backendImageCount;
        info.UseDynamicRendering = true;
        info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

        auto &rendering = info.PipelineInfoMain.PipelineRenderingCreateInfo;
        rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &backendVkColorFormat;
        
        info.CheckVkResultFn = checkUiVulkanResult;
        info.MinAllocationSize = 1024 * 1024;
        vulkanBackendInitialized = ImGui_ImplVulkan_Init(&info);
        RM_ASSERT(vulkanBackendInitialized, "Failed to initialize ImGui Vulkan backend.");
    }

    void RenderDebugPanel::refreshSwapchainBackend()
    {
        ImGui::SetCurrentContext(context);
        auto &manager = VulkanManager::getInstance();
        const auto extent = manager.getSwapchainExtent();
        const uint32_t imageCount = static_cast<uint32_t>(manager.getSwapchainImages().size());
        swapchainAvailable = imageCount > 0 && extent.width > 0 && extent.height > 0;
        if (!swapchainAvailable || (vulkanBackendInitialized && imageCount == backendImageCount &&
            manager.getSwapchainImageFormat() == backendColorFormat))
        {
            return;
        }
        if (vulkanBackendInitialized)
        {
            // Only UI-owned objects change; other swapchain callbacks may run in any order.
            manager.waitIdle();
            ImGui_ImplVulkan_Shutdown();
            vulkanBackendInitialized = false;
        }
        initializeVulkanBackend();
    }

    void RenderDebugPanel::beginFrame()
    {
        drawData = nullptr;
        RM_ASSERT(context && !frameStarted, "Invalid ImGui frame lifecycle.");
        if (!swapchainAvailable || !vulkanBackendInitialized)
        {
            return;
        }
        ImGui::SetCurrentContext(context);
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        frameStarted = true;
    }

    void RenderDebugPanel::endFrame()
    {
        if (!frameStarted)
        {
            return;
        }
        ImGui::SetCurrentContext(context);
        ImGui::Render();
        frameStarted = false;
        drawData = ImGui::GetDrawData();
        drawDataGeneration = VulkanManager::getInstance().getSwapchainGeneration();
    }

    PassImageBinding RenderDebugPanel::recordOverlay(
        vk::CommandBuffer commandBuffer, const PassImageBinding &color)
    {
        auto &manager = VulkanManager::getInstance();
        ImDrawData *frameDebugDrawData = std::exchange(drawData, nullptr);
        if (!frameDebugDrawData || drawDataGeneration != manager.getSwapchainGeneration() ||
            frameDebugDrawData->TotalVtxCount == 0)
        {
            return color;
        }

        const auto &debugUtils = manager.getDebugUtils();
        const auto uiBarrier = vk::ImageMemoryBarrier2{}
            .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setSrcAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
            .setDstStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setDstAccessMask(vk::AccessFlagBits2::eColorAttachmentRead |
                vk::AccessFlagBits2::eColorAttachmentWrite)
            .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
            .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
            .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setImage(color.image).setSubresourceRange(color.subresource);
        commandBuffer.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(uiBarrier));

        // using new dynamic rendering scope for UI
        ScopedDebugLabel uiLabel(debugUtils, commandBuffer, "UI.RenderDebug", DebugLabelColor::PostProcess);
        PassImageBinding uiOutput = color;
        uiOutput.access |= vk::AccessFlagBits2::eColorAttachmentRead;
        const std::array uiAttachments = {
            PassColorAttachmentBinding{
                .image = uiOutput,
                .loadOp = vk::AttachmentLoadOp::eLoad,
                .storeOp = vk::AttachmentStoreOp::eStore,
            },
        };
        DynamicRenderingScope uiScope(commandBuffer,
            {.renderArea = vk::Rect2D{{0, 0}, color.extent}, .colorAttachments = uiAttachments});
        ImGui_ImplVulkan_RenderDrawData(frameDebugDrawData, static_cast<VkCommandBuffer>(commandBuffer));
        return uiOutput;
    }

    bool RenderDebugPanel::wantsMouse() const
    {
        if (!context || !frameStarted)
        {
            return false;
        }
        ImGui::SetCurrentContext(context);
        return ImGui::GetIO().WantCaptureMouse;
    }

    bool RenderDebugPanel::wantsKeyboard() const
    {
        if (!context || !frameStarted)
        {
            return false;
        }
        ImGui::SetCurrentContext(context);
        return ImGui::GetIO().WantCaptureKeyboard;
    }

    void RenderDebugPanel::cleanup()
    {
        if (!context)
        {
            return;
        }
        auto &manager = VulkanManager::getInstance();
        manager.unregisterCreateSwapchainCallback(createSwapchainCallbackId);
        manager.unregisterDestroySwapchainCallback(destroySwapchainCallbackId);
        createSwapchainCallbackId = IdAllocator::InvalidId;
        destroySwapchainCallbackId = IdAllocator::InvalidId;
        manager.waitIdle();
        ImGui::SetCurrentContext(context);
        if (vulkanBackendInitialized)
        {
            ImGui_ImplVulkan_Shutdown();
            vulkanBackendInitialized = false;
        }
        if (descriptorPool)
        {
            device.destroyDescriptorPool(descriptorPool);
            descriptorPool = nullptr;
        }
        if (glfwBackendInitialized)
        {
            ImGui_ImplGlfw_Shutdown();
            glfwBackendInitialized = false;
        }
        ImGui::DestroyContext(context);
        context = nullptr;
        device = nullptr;
        frameStarted = false;
        swapchainAvailable = false;
        aaDraftInitialized = false;
    }

    void RenderDebugPanel::drawSettings(ForwardRenderer &renderer)
    {
        if (!frameStarted)
        {
            return;
        }
        ImGui::SetCurrentContext(context);
        ImGui::SetNextWindowSize(ImVec2(370.0f, 520.0f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Render Debug"))
        {
            ImGui::End();
            return;
        }
        ImGui::Text("%.1f FPS", ImGui::GetIO().Framerate);
        if (!aaDraftInitialized)
        {
            aaDraft = renderer.getAntiAliasingSettings();
            aaDraftInitialized = true;
        }
        if (ImGui::CollapsingHeader("Anti-aliasing", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::PushID("AA");
            static const char *const modes[] = {"None", "MSAA", "FXAA", "TAA"};
            bool modeChanged = enumCombo("Mode", aaDraft.mode, modes);
            if (aaDraft.mode == AntiAliasingMode::Msaa)
            {
                static const char *const samples[] = {"2x", "4x"};
                int selection = aaDraft.msaaSamples == vk::SampleCountFlagBits::e2 ? 0 : 1;
                if (ImGui::Combo("Samples", &selection, samples, 2))
                {
                    aaDraft.msaaSamples = selection == 0 ? vk::SampleCountFlagBits::e2 : vk::SampleCountFlagBits::e4;
                    modeChanged = true;
                }
            }
            else if (aaDraft.mode == AntiAliasingMode::Fxaa)
            {
                ImGui::SliderFloat("Edge threshold", &aaDraft.fxaa.edgeThreshold, 0.01f, 1.0f);
                ImGui::SliderFloat("Minimum threshold", &aaDraft.fxaa.edgeThresholdMin, 0.001f, 1.0f);
                ImGui::SliderFloat("Subpixel quality", &aaDraft.fxaa.subpixelQuality, 0.0f, 1.0f);
            }
            else if (aaDraft.mode == AntiAliasingMode::Taa)
            {
                ImGui::SliderFloat("History weight", &aaDraft.taa.historyWeight, 0.0f, 0.98f);
                ImGui::SliderFloat("Reactive strength", &aaDraft.taa.reactiveStrength, 0.0f, 1.0f);
            }
            // The existing AA setter rebuilds targets for parameter changes too; retain edits until Apply.
            const bool pendingParameters = aaDraft != renderer.getAntiAliasingSettings();
            ImGui::BeginDisabled(!pendingParameters);
            const bool applyParameters = ImGui::Button("Apply AA parameters");
            ImGui::EndDisabled();
            if (modeChanged || applyParameters)
            {
                renderer.setAntiAliasingSettings(aaDraft);
            }
            const auto &active = renderer.getActiveAntiAliasingSettings();
            ImGui::Text("Active: %s (%ux)", modes[static_cast<int>(active.mode)],
                static_cast<uint32_t>(active.msaaSamples));
            ImGui::PopID();
        }

        if (ImGui::CollapsingHeader("Ambient occlusion"))
        {
            ImGui::PushID("AO");
            auto settings = renderer.getAmbientOcclusionSettings();
            static const char *const modes[] = {"None", "SSAO", "GTAO"};
            bool changed = enumCombo("Mode", settings.mode, modes);
            if (settings.mode == AmbientOcclusionMode::Ssao)
            {
                auto &ssao = settings.ssao;
                changed |= ImGui::SliderFloat("Radius", &ssao.radius, 0.05f, 10.0f);
                changed |= ImGui::SliderFloat("Falloff start", &ssao.falloffStart, 0.0f, 0.99f);
                changed |= ImGui::SliderFloat("Bias", &ssao.bias, 0.0f, 1.0f);
                changed |= ImGui::SliderFloat("Intensity", &ssao.intensity, 0.0f, 4.0f);
                changed |= countSlider("Samples", ssao.sampleCount, 1, 32);
            }
            else if (settings.mode == AmbientOcclusionMode::Gtao)
            {
                auto &gtao = settings.gtao;
                changed |= ImGui::SliderFloat("Radius", &gtao.radius, 0.05f, 10.0f);
                changed |= ImGui::SliderFloat("Falloff start", &gtao.falloffStart, 0.0f, 0.99f);
                changed |= ImGui::SliderFloat("Thickness", &gtao.thickness, 0.0f, 2.0f);
                changed |= ImGui::SliderFloat("Intensity", &gtao.intensity, 0.0f, 4.0f);
                changed |= countSlider("Slices", gtao.sliceCount, 1, 8);
                changed |= countSlider("Steps per slice", gtao.stepsPerSlice, 1, 8);
            }
            if (changed)
            {
                renderer.setAmbientOcclusionSettings(settings);
            }
            ImGui::Text("Active: %s", modes[static_cast<int>(renderer.getActiveAmbientOcclusionSettings().mode)]);
            ImGui::PopID();
        }

        if (ImGui::CollapsingHeader("Transparency"))
        {
            ImGui::PushID("Transparency");
            auto settings = renderer.getTransparencySettings();
            static const char *const modes[] = {"Sorted blend", "WBOIT", "PPLL"};
            static const char *const orders[] = {"Scene", "Reverse scene"};
            bool changed = ImGui::Checkbox("Enabled", &settings.enabled);
            changed |= enumCombo("Mode", settings.mode, modes);
            changed |= enumCombo("Submission order", settings.submissionOrder, orders);
            changed |= ImGui::Checkbox("Base-color validation", &settings.useBaseColorForValidation);
            // Mode-specific controls use the requested mode so fallback capacity remains editable.
            if (settings.mode == TransparencyMode::WeightedBlendedOit)
            {
                static const char *const weights[] = {"Uniform", "Depth weighted"};
                static const char *const views[] = {"Composite", "Accumulation color", "Accumulation alpha",
                    "Revealage", "Coverage", "Average color", "Weight"};
                changed |= enumCombo("Weight", settings.wboit.weightMode, weights);
                changed |= enumCombo("Debug view", settings.debugView, views);
                changed |= ImGui::SliderFloat("Depth scale", &settings.wboit.depthScale, 0.01f, 100.0f);
                changed |= ImGui::SliderFloat("Alpha scale", &settings.wboit.alphaScale, 0.01f, 100.0f);
                changed |= ImGui::SliderFloat("Weight scale", &settings.wboit.weightScale, 0.01f, 10.0f);
                changed |= ImGui::SliderFloat("Minimum weight", &settings.wboit.minWeight,
                    0.001f, settings.wboit.maxWeight, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                changed |= ImGui::SliderFloat("Maximum weight", &settings.wboit.maxWeight,
                    settings.wboit.minWeight, 32.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
            }
            else if (settings.mode == TransparencyMode::PerPixelLinkedList)
            {
                static const char *const views[] = {"Composite", "Chain length", "Coverage",
                    "Pixel status", "Sorted depth", "Sample mask"};
                static const char *const budgets[] = {"1 MiB", "256 MiB"};
                static const char *const limits[] = {"16", "64"};
                changed |= enumCombo("Debug view", settings.ppll.debugView, views);
                int budget = settings.ppll.poolBudgetMiB == 1 ? 0 : 1;
                if (ImGui::Combo("Pool budget", &budget, budgets, 2))
                {
                    settings.ppll.poolBudgetMiB = budget == 0 ? 1 : 256;
                    changed = true;
                }
                int sortLimit = settings.ppll.maxSortedFragments == 16 ? 0 : 1;
                if (ImGui::Combo("Sort limit", &sortLimit, limits, 2))
                {
                    settings.ppll.maxSortedFragments = sortLimit == 0 ? 16 : 64;
                    settings.ppll.maxTraversalNodes = std::max(settings.ppll.maxTraversalNodes,
                        settings.ppll.maxSortedFragments);
                    settings.ppll.inspectedLayer = std::min(settings.ppll.inspectedLayer,
                        settings.ppll.maxSortedFragments - 1);
                    changed = true;
                }
                changed |= countSlider("Inspected layer", settings.ppll.inspectedLayer,
                    0, static_cast<int>(settings.ppll.maxSortedFragments - 1));
            }
            if (changed)
            {
                renderer.setTransparencySettings(settings);
            }
            ImGui::Text("Active: %s", getTransparencyModeName(renderer.getActiveTransparencySettings().mode));
            if (!renderer.getTransparencyFallbackReason().empty())
            {
                ImGui::TextWrapped("Fallback: %s", renderer.getTransparencyFallbackReason().c_str());
            }
            if (settings.mode == TransparencyMode::PerPixelLinkedList)
            {
                // This is the last completed readback; the panel does not wait for a GPU frame.
                const auto &stats = renderer.getPpllStatistics();
                const auto &c = stats.counters;
                if (stats.available)
                {
                    ImGui::Text("Completed frame: %llu", static_cast<unsigned long long>(stats.frameSerial));
                    ImGui::Text("Stored nodes: %u / %u", std::min(c.allocatedNodes, stats.nodeCapacity), stats.nodeCapacity);
                    ImGui::Text("Attempts: %u, max chain: %u", c.allocatedNodes, c.maxChainLength);
                    ImGui::Text("Pool overflow: %u fragments, %u pixels", c.poolOverflowFragments, c.poolOverflowPixels);
                    ImGui::Text("Sort / traversal overflow: %u / %u", c.sortOverflowPixels, c.traversalOverflowPixels);
                    ImGui::Text("Invalid links / values: %u / %u", c.invalidLinkPixels, c.invalidValuePixels);
                    ImGui::Text("Reference: %s", !stats.referenceOutput ? "Diagnostic output" :
                        (stats.isReferenceValid() ? "Valid within sampling model" : "Invalid"));
                }
                else
                {
                    ImGui::TextUnformatted("Completed statistics: pending");
                }
            }
            ImGui::PopID();
        }

        if (ImGui::CollapsingHeader("Reflections"))
        {
            ImGui::PushID("SSR");
            auto settings = renderer.getReflectionSettings();
            static const char *const modes[] = {"None", "Linear SSR", "Hi-Z SSR", "SSSR"};
            static const char *const views[] = {"Composite", "Radiance", "Confidence", "Ray length", "Normal", "Roughness"};
            bool changed = enumCombo("Mode", settings.mode, modes);
            changed |= enumCombo("Debug view", settings.debugView, views);
            changed |= ImGui::SliderFloat("Maximum distance", &settings.maxDistance, 0.1f, 1000.0f,
                "%.2f", ImGuiSliderFlags_Logarithmic);
            changed |= ImGui::SliderFloat("Thickness", &settings.thickness, 0.001f, 10.0f,
                "%.4f", ImGuiSliderFlags_Logarithmic);
            changed |= ImGui::SliderFloat("Normal bias", &settings.normalBias, 0.0f, 1.0f, "%.4f");
            changed |= ImGui::SliderFloat("Roughness threshold", &settings.roughnessThreshold, 0.05f, 1.0f);
            changed |= countSlider("Maximum steps", settings.maxSteps, 8, 1024);
            changed |= ImGui::Checkbox("Temporal denoising", &settings.temporalDenoising);
            changed |= ImGui::SliderFloat("History weight", &settings.historyWeight, 0.0f, 0.98f);
            if (changed)
            {
                renderer.setReflectionSettings(settings);
            }
            ImGui::Text("Active: %s", modes[static_cast<int>(renderer.getActiveReflectionSettings().mode)]);
            if (!renderer.getReflectionFallbackReason().empty())
            {
                ImGui::TextWrapped("Fallback: %s", renderer.getReflectionFallbackReason().c_str());
            }
            ImGui::PopID();
        }
        ImGui::End();
    }
}
