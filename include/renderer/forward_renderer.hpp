#pragma once

#include "IBL/ibl.hpp"
#include "camera.hpp"
#include "render_scene.hpp"
#include "render_resource.hpp"
#include "renderer/anti_aliasing.hpp"
#include "renderer/ambient_occlusion.hpp"
#include "renderer/base_renderer.hpp"
#include "renderer/passes/fxaa_pass.hpp"
#include "renderer/passes/oit_composite_pass.hpp"
#include "renderer/passes/ppll_resolve_pass.hpp"
#include "renderer/passes/ambient_occlusion_pass.hpp"
#include "renderer/passes/depth_normal_prepass.hpp"
#include "renderer/passes/taa_pass.hpp"
#include "renderer/pipeline/pipeline_config.hpp"
#include "renderer/passes/forward_lighting_pass.hpp"
#include "renderer/passes/shadow_pass.hpp"
#include "renderer/passes/skybox_pass.hpp"
#include "renderer/passes/tone_mapping_pass.hpp"
#include "renderer/scene_draw_list.hpp"
#include "renderer/transparency.hpp"
#if RMRENDERER_ENABLE_RDC_DEBUG
#include "debug/rdc_debug_frame_snapshot.hpp"
#endif

#include <array>
#include <cstdint>
#include <vector>
#include <string>

namespace rmRenderer
{
    class LightingResources;
    class ShadowResources;

    class ForwardRenderer : public Renderer
    {
    public:
        ForwardRenderer(
            RenderSceneInput renderSceneInput,
            LightingResources &lightResources,
            ShadowResources &shadowResources)
            : renderSceneInput(renderSceneInput),
              lightResources(lightResources),
              shadowResources(shadowResources)
        {
        }
        ~ForwardRenderer() override = default;

        void setup() override;
        void recordCmd(vk::CommandBuffer commandBuffer, uint32_t imageIndex) override;
        void cleanup() override;

        void updateCamera(
            const CameraControlInput &input,
            float deltaTime);
        void setCameraView(
            const glm::vec3 &position,
            const glm::vec3 &target);
        void setCameraMode(Camera::Mode mode);
        Camera::Mode getCameraMode() const { return camera.getMode(); }

        void setAntiAliasingSettings(
            const AntiAliasingSettings &settings);
        void setAmbientOcclusionSettings(
            const AmbientOcclusionSettings &settings);
        void setTransparencySettings(
            const TransparencySettings &settings);
        const AmbientOcclusionSettings &getActiveAmbientOcclusionSettings() const
        {
            return activeAmbientOcclusionSettings;
        }
        const AntiAliasingSettings &getActiveAntiAliasingSettings() const
        {
            return activeAntiAliasingSettings;
        }
        const TransparencySettings &getTransparencySettings() const
        {
            return transparencySettings;
        }
        const TransparencySettings &getActiveTransparencySettings() const
        {
            return activeTransparencySettings;
        }
        const std::string &getTransparencyFallbackReason() const
        {
            return transparencyFallbackReason;
        }
        const PpllStatistics &getPpllStatistics() const { return ppllStatistics; }
        uint32_t getPpllNodeCapacity() const { return ppllNodeCapacity; }
        void invalidateTemporalHistory();
#if RMRENDERER_ENABLE_RDC_DEBUG
        RdcDebugFrameSnapshot getRdcDebugFrameSnapshot(
            uint64_t applicationFrameIndex) const;
#endif

    private:
        struct SceneFrameTargets
        {
            GPUImage nativeHdr;
            GPUImage depth;
            GPUImage motion;
            GPUImage reactiveMask;
            GPUImage multisampleHdr;
            GPUImage oitAccumulation;
            GPUImage oitRevealage;
            // PPLL resources and their readback metadata belong to this in-flight slot.
            GPUImage ppllHead;
            GPUImage ppllPixelStatus;
            GPUBuffer ppllNodes;
            GPUBuffer ppllCounters;
            GPUBuffer ppllReadback;
            void *ppllMappedReadback = nullptr;
            vk::ImageLayout ppllStorageLayout = vk::ImageLayout::eUndefined;
            uint32_t ppllNodeCapacity = 0;
            uint64_t ppllFrameSerial = 0;
            bool ppllStatisticsPending = false;
            bool ppllReferenceOutput = false;
            vk::ImageLayout multisampleHdrLayout = vk::ImageLayout::eUndefined;
            vk::ImageLayout oitAccumulationLayout = vk::ImageLayout::eUndefined;
            vk::ImageLayout oitRevealageLayout = vk::ImageLayout::eUndefined;
            GPUImage linearLdr;
            GPUImage aoDepth;
            GPUImage aoNormal;
            GPUImage linearDepth;
            GPUImage rawAo;
            GPUImage filteredAo;
            std::array<vk::ImageView, AmbientOcclusionPass::MaxDepthMipCount>
                linearDepthMipViews{};
            uint32_t linearDepthMipCount = 0;
            vk::ImageLayout nativeHdrLayout =
                vk::ImageLayout::eUndefined;
            vk::ImageLayout depthLayout =
                vk::ImageLayout::eUndefined;
            vk::ImageLayout motionLayout =
                vk::ImageLayout::eUndefined;
            vk::ImageLayout reactiveMaskLayout =
                vk::ImageLayout::eUndefined;
            vk::ImageLayout linearLdrLayout =
                vk::ImageLayout::eUndefined;
            vk::ImageLayout aoDepthLayout = vk::ImageLayout::eUndefined;
            vk::ImageLayout aoNormalLayout = vk::ImageLayout::eUndefined;
            vk::ImageLayout linearDepthLayout = vk::ImageLayout::eUndefined;
            vk::ImageLayout rawAoLayout = vk::ImageLayout::eUndefined;
            vk::ImageLayout filteredAoLayout = vk::ImageLayout::eUndefined;
        };

        struct TemporalHistoryTarget
        {
            GPUImage image;
            vk::ImageLayout layout = vk::ImageLayout::eUndefined;
        };

        static constexpr vk::Format ForwardColorFormat =
            vk::Format::eR16G16B16A16Sfloat;
        static constexpr vk::Format ForwardDepthFormat = vk::Format::eD32Sfloat;
        static constexpr vk::Format MotionFormat =
            vk::Format::eR16G16Sfloat;
        static constexpr vk::Format PreferredReactiveMaskFormat =
            vk::Format::eR8Unorm;
        static constexpr vk::Format FallbackReactiveMaskFormat =
            vk::Format::eR16Sfloat;
        static constexpr vk::Format LinearLdrFormat =
            vk::Format::eR8G8B8A8Unorm;
        static constexpr vk::Format AoLinearDepthFormat =
            vk::Format::eR16Sfloat;
        static constexpr vk::Format AoVisibilityFormat =
            vk::Format::eR16Sfloat;
        static_assert(MaxFramesInFlight >= 2);

        void resolveRenderSettings();
        void applyRenderSettings();
        void recordWboit(
            vk::CommandBuffer commandBuffer,
            uint32_t frameIndex,
            const PassImageBinding &ambientOcclusion);
        PipelineRenderingConfig getWeightedPipelineRenderingConfig() const;
        PipelineRenderingConfig getOitCompositePipelineRenderingConfig() const;
        bool usesWboit() const;
        bool usesPpll() const;
        bool usesOit() const;
        PipelineRenderingConfig getPpllGatherPipelineRenderingConfig() const;
        PipelineRenderingConfig getPpllResolvePipelineRenderingConfig() const;
        uint32_t calculatePpllNodeCapacity() const;
        bool createPpllFrameResources(uint32_t frameIndex);
        void destroyPpllFrameResources(SceneFrameTargets &targets);
        PpllFrameBinding getPpllFrameBinding(uint32_t frameIndex) const;
        void refreshPpllFrameResourceDescriptors();
        void consumePpllStatistics(uint32_t frameIndex);
        void recordPpll(vk::CommandBuffer commandBuffer, uint32_t frameIndex,
            const PassImageBinding &ambientOcclusion);
        AntiAliasingSettings resolveAntiAliasingSettings(
            const AntiAliasingSettings &settings) const;
        void applyAntiAliasingSettings(
            const AntiAliasingSettings &settings);
        AmbientOcclusionSettings resolveAmbientOcclusionSettings(
            const AmbientOcclusionSettings &settings) const;
        void applyAmbientOcclusionSettings(
            const AmbientOcclusionSettings &settings);
        PipelineRenderingConfig getScenePipelineRenderingConfig() const;
        PipelineRenderingConfig getTransparentPipelineRenderingConfig() const;
        PipelineRenderingConfig getToneMappingPipelineRenderingConfig() const;
        PipelineRenderingConfig getFxaaPipelineRenderingConfig() const;
        PipelineRenderingConfig getTaaPipelineRenderingConfig() const;
        bool shouldEncodeFinalOutputSrgbInShader() const;
        glm::mat4 getJitteredProjection(vk::Extent2D extent) const;
        vk::Format selectReactiveMaskFormat() const;

        void createSceneFrameTargets();
        void destroySceneFrameTargets();
        void createMaterialDescriptor();
        void destroyMaterialDescriptor();
        void rebuildDependentPipelines();
        bool usesMultisampleResolve() const;
        bool usesFxaa() const;
        bool usesTaa() const;
        bool usesAmbientOcclusion() const;
        vk::PipelineStageFlags getImageAvailableWaitStage() const override;

        Camera camera;
        RenderSceneInput renderSceneInput;
        LightingResources &lightResources;
        ShadowResources &shadowResources;

        AntiAliasingSettings requestedAntiAliasingSettings{};
        AntiAliasingSettings activeAntiAliasingSettings{
            .mode = AntiAliasingMode::None,
            .msaaSamples = vk::SampleCountFlagBits::e1,
        };
        AmbientOcclusionSettings requestedAmbientOcclusionSettings{
            .mode = AmbientOcclusionMode::Gtao,
        };
        AmbientOcclusionSettings activeAmbientOcclusionSettings{};
        TransparencySettings transparencySettings{};
        TransparencySettings activeTransparencySettings{};
        std::string transparencyFallbackReason;
        uint32_t ppllNodeCapacity = 0;
        uint64_t ppllFrameSerial = 0;
        PpllStatistics ppllStatistics{};
        vk::Format oitRevealageFormat = vk::Format::eUndefined;
        vk::Format aoNormalFormat = vk::Format::eUndefined;
        vk::Format reactiveMaskFormat = vk::Format::eUndefined;

        IBL ibl;
        IBLResource iblResource{};
        std::array<SceneFrameTargets, MaxFramesInFlight> sceneFrameTargets{};
        std::array<TemporalHistoryTarget, 2> temporalHistoryTargets{};
        SceneDrawLists sceneDrawLists;
        vk::DescriptorSetLayout materialDescriptorSetLayout = nullptr;
        vk::DescriptorPool materialDescriptorPool = nullptr;
        vk::DescriptorSet materialDescriptorSet = nullptr;
        uint64_t temporalFrameIndex = 0;
        uint32_t previousTemporalDepthFrameIndex = 0;
        bool temporalHistoryValid = false;
        glm::mat4 previousViewProjection{1.0f};
        glm::mat4 previousSkyboxViewProjection{1.0f};

        ShadowPass shadowPass;
        ForwardLightingPass lightingPass;
        SkyboxPass skyboxPass;
        ToneMappingPass toneMappingPass;
        FXAAPass fxaaPass;
        TaaPass taaPass;
        OitCompositePass oitCompositePass;
        PpllResolvePass ppllResolvePass;
        DepthNormalPrepass depthNormalPrepass;
        AmbientOcclusionPass ambientOcclusionPass;
        GPUImage whiteAmbientOcclusion;
        vk::ImageLayout whiteAmbientOcclusionLayout = vk::ImageLayout::eUndefined;
        bool passesInitialized = false;

        IdAllocator::Id createForwardResourceCallbackId =
            IdAllocator::InvalidId;
        IdAllocator::Id destroyForwardResourceCallbackId =
            IdAllocator::InvalidId;
    };
} // namespace rmRenderer
