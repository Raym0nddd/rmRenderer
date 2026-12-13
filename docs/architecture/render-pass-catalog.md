# Render Pass 目录

本项目使用 Vulkan dynamic rendering 和 compute dispatch；这里的“pass”表示具有明确输入、输出和同步边界的一段 GPU 工作。

## 当前运行时 Pass

| Pass | Queue | 输入 | 输出 | 主要 layout | 录制所有者 |
|---|---|---|---|---|---|
| Directional shadow | graphics | opaque/masked draw buckets、scene vertex/index、material Alpha、CSM matrices | directional depth array layers | depth attachment -> shader read | `ShadowPass` |
| Point shadow | graphics | opaque/masked draw buckets、scene vertex/index、material Alpha、6 face matrices | point depth cubemap faces | depth attachment -> shader read | `ShadowPass` |
| Spot shadow | graphics | opaque/masked draw buckets、scene vertex/index、material Alpha、spot matrix | spot depth image | depth attachment -> shader read | `ShadowPass` |
| Depth/normalRoughness prepass | graphics | opaque/mask buckets、material maps/UV transforms、current raster view/projection | shared single-sample D32 depth，RGBA16F world shading normal/roughness/validity | CLEAR/STORE，LEQUAL + write；depth attachment -> read-only，cache color -> shader-read | `DepthNormalPrepass` |
| AO prepare/integrate/filter | graphics queue compute | sampled depth、world shading normal cache（旋转为 view space）、projection/inverse、SSAO 或 GTAO settings、GTAO noise index | positive linear depth（SSAO 1 mip / GTAO 最多 5 mip）、raw AO、filtered AO | general storage/sample -> shader read | `AmbientOcclusionPass` |
| Forward opaque | graphics | scene/material/IBL/light/shadow/AO，optional cache；current/previous unjittered motion VP | HDR 或 B+W MRT，TAA/reflections motion | 有 shared Prepass：depth LOAD/EQUAL/no write；其余 CLEAR/LESS/write | `ForwardLightingPass` |
| Skybox（仅 showSkybox） | graphics | environment cubemap、inverse current jittered rotation-only VP、current-to-previous unjittered rotation-only clip transform | 同一 scene HDR color；MSAA 模式结束时一起 resolve；TAA 时写 rotation-only motion | color attachment | `SkyboxPass` |
| Sorted transparent | graphics | back-to-front BLEND draw list、scene/material/lighting/IBL/shadow、opaque HDR/depth | premultiplied scene-linear HDR；TAA 时同时写 transparent reactive mask | HDR color load/read/write；depth attachment read-only；TAA reactive color clear/write | `ForwardLightingPass` / `ForwardRenderer` scope |
| TAA resolve | graphics | sampled scene-linear HDR、motion、current depth、previous history、previous temporal depth、reactive mask | 当前 temporal frame 的 HDR history | sampled read -> color attachment -> sampled read | `TaaPass` |
| WBOIT gather | graphics | unsorted BLEND list、既有 PBR sets 0～5、stored opaque depth | N-sample RGBA16F accum / R16F 或 R8 reveal | CLEAR 0/1、STORE；depth LOAD/read-only；LESS/no write；ONE/ONE 与 ZERO/ONE_MINUS_SRC_COLOR | `ForwardLightingPass` / Renderer scope |
| WBOIT composite | graphics | sampled accum/reveal；opaque HDR 由 attachment blend 读取 | HDR LOAD/blend；TAA reactive CLEAR/coverage；MSAA 最终 native HDR resolve | gather color write -> fragment read；HDR color write -> read/write；MSAA per-sample blend 后 Average resolve | `OitCompositePass` |
| PPLL Clear | graphics transfer | frame slot head/status/counters | head=END、status/counters=0 | prior fragment/copy use → transfer write → GENERAL storage access | `ForwardRenderer` |
| PPLL Gather | graphics | unsorted BLEND、PBR sets 0～5、set 6 storage pool、stored opaque depth | FP32 nodes + per-pixel head/status/counters；MSAA post-depth mask | depth LOAD/STORE/read-only，LESS/no write；0 color attachments；storage GENERAL | `ForwardLightingPass` / Renderer scope |
| PPLL Resolve | graphics | set 0 storage head/nodes/status/counters | HDR LOAD/premultiplied Blend，TAA CLEAR/reactive；MSAA final Average resolve | storage write → fragment storage read/write；per-sample mask/sort/Blend；no HDR sampled feedback | `PpllResolvePass` |
| PPLL statistics | graphics transfer | completed Gather/Resolve counters | host-visible per-slot copy，带 serial | fragment storage write → copy read；copy write → host read；slot fence 后 invalidate/read | `ForwardRenderer` |
| Tone mapping | graphics | sampled scene-linear HDR color、exposure EV | None/MSAA/TAA：外部颜色目标；FXAA：per-frame linear LDR | shader read -> color attachment | `ToneMappingPass` |
| FXAA | graphics | sampled `R8G8B8A8_UNORM` linear LDR、inverse resolution、thresholds | 外部颜色目标 | shader read -> color attachment | `FXAAPass` |
| Render Debug overlay | graphics | 同 swapchain generation 的当帧 `ImDrawData*`、backend 字体/纹理与 buffers | 最终单采样 swapchain，UI 不进入 scene HDR/SSR/TAA/FXAA | color-write -> color-read/write，同 `ColorAttachmentOptimal`，LOAD/STORE，无 depth，然后 Present | `RenderDebugPanel` scope + 官方 ImGui Vulkan backend；生命周期归 App Panel |
| Present transition | graphics | rendered swapchain image | presentable image | color attachment -> present | `Renderer` |
| Offscreen.Readback | graphics queue copy | 最后一帧 RGBA8 sRGB | mapped buffer | color write → transfer read，transfer write → host read | `Renderer` |

`ForwardRenderer` 持有共享 material descriptor，并按固定顺序调用 shadow、可选 depth/normal prepass、Hi-Z 与 SSAO/GTAO compute chain、forward opaque/mask、可选 skybox、可选 reflection compute chain、Sorted 或 WBOIT/PPLL gather/composite、可选 TAA、tone mapping、可选 FXAA。`Renderer` 随后调用面板叠加 UI 并呈现，或在静默末帧回读。三个场景绘制 pass 仅接收该 descriptor 的非拥有句柄；depth/normal 的 opaque/masked pipeline 共用 fragment shader 源码并用 specialization constant 区分 Alpha cutoff。`ShadowPass` 消费非拥有的 scene/draw buckets；`ShadowResources` 只拥有 shadow image/data/descriptor。Sorted 路径中 未开启 reflections 的 None/FXAA/MSAA 透明绘制与 opaque/skybox 共享 scene scope；Sorted + TAA 使用独立透明 scope以更换 motion MRT 为 reactive-mask MRT。WBOIT 使用独立 gather/composite scope，opaque STORE depth，MSAA 同时 STORE HDR 并将 resolve 移至 composite。空透明仍执行 clear/composite/final resolve。AO 使用 graphics queue compute dispatch，TAA、Tone Mapping 与 FXAA 各自使用独立 fullscreen scope。

PPLL 的 1x/2x/4x Gather 共用单采样 storage head/status，只有 depth attachment 与 rasterizationSamples 随 MSAA 改变；Resolve 的 color attachments 则匹配 MSAA samples。PPLL 没有 opaque HDR sampler。所有 barrier 在 scope 外；empty/disabled transparency 仍 clear + resolve。详细契约见 `docs/features/transparency-ppll.md`。

当前类名中的 `Pass` 表示逻辑录制阶段，不保证与 dynamic rendering scope 或 graphics pipeline 一一对应。Forward opaque 与 Skybox 是两个逻辑阶段、各自持有 pipeline，但共享一个 scope；fullscreen post-process 各自拥有一个 scope。`PassImageBinding` 描述逐帧实际 image/view 与期望 usage，`DynamicRenderingScope` 负责 attachment、render area、load/store/resolve，pipeline 只保存与 scope 兼容的 format/sample count/view mask 等状态。固定 frame orchestration 仍显式记录 Synchronization2 barrier。

PPLL descriptor 更新属于资源生命周期：Renderer 在初始 setup 或 idle 资源重建后刷新 Gather/Resolve 全部 frame slots。Gather set 6 与 Forward UBO/IBL/AO 共用 LightingPass pool，Resolve set 0 使用自身 pool；两者 record 只绑定。GPU pass 间 clear/storage/attachment/copy barriers 继续由 Renderer 录制。

## Reflection phases（全部位于 graphics queue）

| Debug label | producer / input | output | 边界 |
|---|---|---|---|
| Prepass.HiZ | read-only D32 depth -> previous mip | R32F min mip chain | rendering scope 外；per-mip GENERAL storage write -> compute sampled read；独立 mip sets |
| SSSR.PrepareOpaqueRadiance | shader-read opaqueBase、depth/cache、W、prefiltered IBL | nativeHdr = B + W*E | GENERAL storage -> compute sample |
| SSSR.Trace | nativeHdr、depth/cache、Hi-Z、settings/noise | RGBA16F Q/C、R32F ray length | 8x8 全屏 dispatch；write -> sampled read |
| SSSR.Reproject | raw、previous depth/cache/radiance/moments、raster matrices | clamped reprojected RGBA16F | 独立 per-frame set；GENERAL |
| SSSR.Prefilter | raw Q/C、depth/cache | bilateral filtered RGBA16F | deterministic/mirror bypass；GENERAL |
| SSSR.TemporalResolve | filtered/reprojected、history/moments | global ping-pong radiance/moments | GENERAL storage -> composite/next-frame sampled；独立于 TAA |
| SSSR.Composite | opaqueBase、W、reflection history、IBL | nativeHdr = B + W*(Q+(1-C)*E) | trace source reads 已结束才覆写 nativeHdr；转 color attachment 后透明 LOAD，最终 fragment sampled |

AO/reflections 关闭则省略 Prepass；MSAA + AO 保留单独单采样 Prepass depth，MSAA 不运行 SSR。反射开启时 Sorted 透明也进入独立 scope。算法与近似见 [SSSR](../features/screen-space-reflections.md)。

Prepass、Hi-Z 和 AO 由 `forward_renderer_prepass_ao.cpp` 编排，Hi-Z 的 pass 实现在 `depth_normal_prepass_depth_pyramid.cpp`。反射追踪和降噪在 `sssr_pass.cpp`，HDR 准备与合成在 `reflection_composite_pass.cpp`。WBOIT 的 gather/composite 录制位于 `forward_renderer_wboit.cpp`。

## 初始化阶段 Compute Pass

| Pass | 输入 | 输出 | Format/采样假设 | 所有者 |
|---|---|---|---|---|
| Equirectangular to cubemap | HDR 2D sampled image | environment cubemap storage image | HDR `R16G16B16A16_SFLOAT` | `IBL` |
| Irradiance convolution | environment cubemap | low-resolution irradiance cubemap | 线性 HDR | `IBL` |
| Specular prefilter | environment cubemap、roughness | mipmapped prefiltered cubemap | 每个 mip 表示不同 roughness | `IBL` |
| BRDF integration | sample count | 2D BRDF LUT | `R16G16_SFLOAT` | `IBL` |
| Cubemap mipmap | previous mip sampled view | next mip storage view | cubemap sampled+storage | `MipmapGenerator` |

Image2D mipmap 当前走 transfer blit，不是 compute pass；要求 image 同时支持 transfer source/destination，并由实现验证 format blit 能力。

## 新增 Pass 的登记要求

新增或拆分 pass 时更新本表，并记录：

- pass 名称和 debug label。
- queue 与 command buffer 类型。
- 每个输入/输出的资源所有者、subresource 和 format。
- 进入/离开 pass 的 layout、stage 和 access。
- load/store/clear 策略。
- descriptor set、push constant 与 Shader。
- swapchain 重建和销毁影响。
- 与前后 pass 的依赖，以及是否允许 async compute 或资源别名。

`UI.RenderDebug` 位于最终显示输出之后；它与 scene/post-process 共用 graphics command buffer，没有额外 queue 或 HDR sampled feedback。Panel setup/backend resize 不由 pass 负责；Renderer 仅消费当帧 draw data 与 swapchain generation，resize 后旧数据跳过一次 overlay。详见 [Render Debug](../features/render-debug-panel.md)。本轮 UI 编译、运行与 Validation 验收 Pending。
