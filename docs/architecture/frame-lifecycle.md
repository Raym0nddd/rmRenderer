# Frame 生命周期

本文描述当前 `Renderer` 与 `ForwardRenderer` 的单帧数据流和同步职责。

应用初始化先由所选测试场景加载并上传 `RenderScene`，设置灯光与初始相机位置/目标，再创建 `ForwardRenderer`。`App::initRenderer()` 在 renderer setup 后调用 `setCameraView()` 应用场景视角；该接口同时同步 previous view-projection 并使 temporal history 失效。当前默认场景为 Intel Sponza 2022 高精版，具体资产与验证范围见 [高精度 Sponza 场景](../validation/sponza-high-detail-scene.md)。

## CPU 主循环

```text
App::run()
    -> calculate clamped delta time
    -> InputSystem::beginFrame()
    -> glfwPollEvents()
        -> App GLFW callbacks
        -> InputSystem pending state
    -> InputSystem::publishFrame()
    -> App::processInput()
        -> update Camera for this frame
        -> optional Camera mode / AA mode / AO mode change
    -> [RMRENDERER_ENABLE_RDC_DEBUG only]
        -> freeze camera/render settings metadata
        -> optional RdcDebugCaptureController::beginFrame()
    -> Renderer::drawFrame()
        -> skip minimized window
        -> wait current-frame fence
        -> reset current-frame fence
        -> acquire swapchain image
        -> ForwardRenderer::recordCmd()
            -> build per-frame SceneDrawLists
            -> ShadowPass
            -> optional DepthNormalPrepass
            -> optional AmbientOcclusionPass
            -> ForwardLightingPass opaque/mask
            -> SkyboxPass
            -> Sorted Blend OR WBOIT/PPLL gather + composite (MSAA: final resolve here)
            -> optional TaaPass
            -> ToneMappingPass
            -> optional FXAAPass
        -> graphics queue submit
        -> present queue present
        -> advance currentFrame modulo 2
    -> [active RDC capture only]
        -> attach actual swapchain image index
        -> RdcDebugCaptureController::endFrame()
```

Camera 在 command recording 前消费当帧发布的输入，因此 shadow、forward、skybox 与 motion vector 使用同一份当前 Camera 状态。`ForwardRenderer` 在帧末保存 current view-projection，供下一帧 TAA motion 使用。

RDC debug hook 只存在于 `RMRENDERER_ENABLE_RDC_DEBUG=1` 构建。capture 从 command recording 前开始，在该帧 submit/present 返回后结束，因此覆盖完整 GPU frame；controller 不拥有 Vulkan resource，也不改变 barrier、queue submit、descriptor 或 swapchain 生命周期。窗口最小化时不启动 capture。正常构建的主循环不包含这些分支。

## Command buffer 录制顺序

`ForwardRenderer::recordCmd` 当前按以下顺序录制到当前 frame 的 primary command buffer：

1. 重置并开始 command buffer，开启 frame debug label。
2. 按 LOD 0/submesh 展平 `SceneDrawItem`：opaque/masked 按 one-sided/double-sided 分桶，Sorted transparent 按 view-space AABB 最远深度全局 back-to-front 排序；WBOIT/PPLL 跳过 depth key/排序，保留场景遍历顺序。P 对三种模式都在列表生成完成后反转透明提交顺序，Sorted 的反转发生在排序之后。
3. 根据 light 和 camera 更新当前 frame 的 `GPUShadowData`；`ShadowPass` 只绘制 opaque/masked caster，其中 MASK 采样 base-color Alpha 并执行 cutoff。
4. `ForwardLightingPass` 写入当前 frame 的 camera/IBL UBO；TAA 模式使用 jittered projection 光栅化，并写入 current/previous unjittered VP 生成不含 jitter 的 motion。
5. SSAO/GTAO 模式更新 `DepthNormalPrepass` UBO，将单采样 depth/normal 转为 attachment layout，并录制 scene depth 与 view-facing oct normal。
6. SSAO/GTAO 模式把 prepass 输出转为 compute sampled input；`AmbientOcclusionPass` 先生成 positive linear-depth mip 0。SSAO 直接进行 hemisphere integration；GTAO 继续生成 weighted depth mips 后执行 horizon integration。两者共享 bilateral filter，再把 filtered AO 转为 fragment sampled input。关闭 AO 时 Forward 使用 1x1 white fallback。
7. 将当前 `currentFrame` 的原生 HDR 和独立 Forward depth 转到 attachment layout；MSAA 模式还转换多采样 HDR，TAA 模式还转换 motion。Forward depth 不复用 AO prepass depth。
8. 开始 Forward dynamic rendering，清理实际 scene color 与需要写入的 depth；MSAA + Sorted 把原生 HDR 声明为 `eAverage` resolve 目标；WBOIT/PPLL 保存 scene color/depth 并延迟 resolve；TAA 模式挂载 `R16G16_SFLOAT` motion MRT 并保留 depth。
9. `ForwardLightingPass` 分别绑定 opaque/mask pipeline、scene vertex/index buffer 与 set 0～5，其中 material set 1 由 `ForwardRenderer` 传入；直接消费对应 draw buckets，Vulkan 1.3 dynamic cull 在 one-sided/double-sided 边界切换。
10. 每个 `SceneDrawItem` 推送 model/material index 并 `drawIndexed`；MASK 在 Forward、AO prepass 和 Shadow 使用同一 Alpha/cutoff 语义。
11. `SkyboxPass` 绑定 skybox pipeline，以 fullscreen triangle 绘制线性 HDR 环境背景；颜色使用 jittered rotation-only VP，motion 使用 current/previous unjittered rotation-only VP。
12. Sorted 模式下，None/FXAA/MSAA 在同一 scene scope 末尾按全局顺序绘制 BLEND，使用 premultiplied Alpha、读取 opaque depth 且不写 depth；MSAA resolve 在 scope 结束时完成。
13. Sorted + TAA 模式结束 opaque scene scope 后，将 depth 转为 attachment read-only，并开启透明 scope：load native HDR、clear per-frame reactive mask、绘制 Sorted Blend；mask 沿用 premultiplied blend并累积为 `1 - Π(1 - alpha)`，无需 `independentBlend`。
14. WBOIT 模式结束 opaque scope 后，读取 stored opaque depth，CLEAR accum=0/reveal=1，再 gather；两个 targets 转为 sampled read，composite LOAD scene HDR 并混合。MSAA 时所有 scene/gather attachments 为同一 2x/4x，composite 用 gl_SampleID 逐 sample 归一化/混合，并在此 scope 结束时 Average resolve 到 native HDR；TAA 时 composite 写 coverage reactive。然后将 HDR、motion、depth 与 reactive mask 转为 sampled layout，把按 temporal frame index 选出的 history-write 转为 color attachment；`TaaPass` 读取 current HDR、motion、current depth、previous history、上一有效 temporal frame slot 的 previous depth 和 reactive mask，写入另一张 history；reactive coverage 降低局部 history weight。
15. TAA 输出从 color-write 转为 sampled-read，既作为 Tone Mapping input，也作为后续 temporal frame 的 previous history；首次/失效帧绑定 current HDR 作为安全的 history descriptor 并只输出 current color。
16. None/MSAA/TAA：将 swapchain image 转到 color attachment，Tone Mapping 输出 swapchain。FXAA：Tone Mapping 先输出当前 frame 的 linear LDR，再由 `FXAAPass` 输出 swapchain。
17. fullscreen pass 使用逐帧 `PassImageBinding`，由 `DynamicRenderingScope` 绑定实际 output view；sampled descriptor 按受 fence 保护的 `currentFrame` set 更新。
18. 将 swapchain image 转到 `ePresentSrcKHR`，结束 command buffer。

## PPLL frame 分支（代码接入，运行验收 Pending）

`recordCmd` 进入时消费当前 slot 上次完成的 PPLL statistics；base drawFrame 已等待该 slot fence。只有 Sorted 生成深度排序键；WBOIT/PPLL 保持 scene order，P 随后反转。

PPLL 在 opaque+skybox scope 后调用 `recordPpll`：transfer clear head/status/counters → depth read-only + storage GENERAL → depth-only Gather → storage barriers → fullscreen Resolve。MSAA 使用 post-depth mask，共享单采样节点池；Resolve 逐 gl_SampleID 排序并固定功能 Blend，scope 结束才 resolve native HDR。None/FXAA/TAA 为单采样；TAA reactive 在 Resolve clear/write 后转 sampled input。

Resolve 后 copy counters 到本 slot readback；next slot reuse fence 完成后 invalidate/read，携带原 frameSerial。Debug/透明关闭输出不标记 referenceOutput；所有 overflow/index/value error 排除参考。模式/容量/sort specialization/resize 在 waitIdle 后重建。详细见 `docs/features/transparency-ppll.md`。

## 帧同步对象

| 对象 | 数量 | 索引方式 | 责任 |
|---|---:|---|---|
| primary command buffer | `MaxFramesInFlight = 2` | `currentFrame` | 保存当前 in-flight frame 的录制命令 |
| image-available semaphore | 2 | `currentFrame` | acquire 完成后允许 graphics submit 开始 |
| in-flight fence | 2 | `currentFrame` | 防止 CPU 重用仍在执行的 frame 资源 |
| render-finished semaphore | swapchain image 数量 | `currentImageIndex` | graphics 完成后允许 present 使用该 swapchain image |
| forward UBO | 2 | `currentFrame` | 避免覆盖 GPU 仍在读取的 camera 数据 |
| shadow SSBO/descriptor set | 2 | `currentFrame` | 保存本帧 shadow matrices、split 和 bias |

## Swapchain 与场景输出资源

`VulkanManager` 在重建 swapchain 时执行 destroy/create callbacks。当前 Renderer 通过回调维护：

- 每个 swapchain image 对应的 render-finished semaphore。
- `ForwardRenderer` 为每个 in-flight frame 创建同尺寸 depth image/view；其 sample count 跟随当前 scene branch。
- `ForwardRenderer` 为每个 in-flight frame 创建同尺寸、单采样的 `R16G16B16A16_SFLOAT` 原生 HDR image/view；MSAA 模式额外创建多采样 HDR image/view。
- SSAO/GTAO 模式为每个 in-flight frame 创建独立单采样 AO depth、normal、linear-depth、raw AO 与 filtered AO；SSAO linear depth 仅 1 mip，GTAO 最多 5 mip；AO depth 不因 AA mode 改变而复用 Forward depth。
- AO 关闭时使用 Renderer 持有的 1x1 `R16_SFLOAT` white fallback，保证 Forward set 5 始终有效。
- FXAA 模式为每个 in-flight frame 额外创建 `R8G8B8A8_UNORM` linear LDR image/view。
- TAA 模式为每个 in-flight frame 创建 `R16G16_SFLOAT` motion 与 reactive mask，并让 `D32_SFLOAT` depth 支持 sampled usage；reactive mask 优先 `R8_UNORM`、回退 `R16_SFLOAT`，要求 color attachment、blend 与 sampled 支持；上一帧 depth 直接复用上一有效 temporal frame slot 的资源；另创建不隶属于 frame slot 的两张全局 HDR history。
- WBOIT 模式每个 in-flight frame 创建 accumulation/revealage（RGBA16F、R16F 优先/R8 fallback），sample count 跟随 active scene；Renderer 拥有 image/layout，OitCompositePass 只拥有 pipeline/sampler/逐帧 descriptors。
- `DepthNormalPrepass`、`AmbientOcclusionPass`、`ToneMappingPass`、`FXAAPass`、`OitCompositePass` 与 `TaaPass` 各维护所需的 per-frame buffer/descriptor；在 frame fence 完成后按本帧显式 binding 更新，所以 resize 后不需要按 view 重建 descriptor pool。
- 共享 material descriptor 由 `ForwardRenderer` 在 setup 时从静态 `RenderSceneInput` 创建并写入，lighting、depth/normal 与 shadow 只绑定非拥有句柄；它不随 swapchain resize 重建。场景资源运行时替换仍需要另行设计安全的 descriptor 更新和旧资源退役。

销毁顺序固定为：等待相关 queue 空闲，执行 swapchain-destroy callbacks，销毁 swapchain image views，清除非拥有的 image handles，最后销毁 swapchain。增加 swapchain 相关资源时，应明确注册者、回调句柄所有者、destroy/create 顺序和 cleanup 时取消注册的位置。

最终 device cleanup 先完成上述 swapchain 清理，再执行 device-destroy callbacks；callback 返回后才销毁 command pools、VMA allocator、debug utils 和 logical device，因此 callback 可以释放依赖这些对象的 device-level 资源。

PPLL 每个 frame slot 拥有 head/status images、nodes/counters/readback buffers；head/status layout 与内容独立于 MSAA samples。Gather 和 Resolve 的 descriptor layouts/sets 由各 consumer 持有；Gather 使用 Forward 现有 pool，Resolve 自有 pool。初始 pass setup 完成后或 idle 资源重建后，Renderer 刷新所有 slots 的 PPLL descriptors；每次 frame 只绑定，cleanup consumer 在 image/buffer 销毁前。

## 当前同步假设

- 图形渲染使用 graphics queue；present 由 present queue 完成。
- forward submit 在 `eColorAttachmentOutput` 等待 image-available semaphore；位于 swapchain 首次使用之前的 shadow commands 可以先执行。
- upload 使用 transfer queue，并由 `UploadManager` 的单次提交路径等待完成。
- shadow image layer 的 layout 状态保存在 `ShadowResources` 的 image resource 中，具体 transition barrier 由 `ShadowPass` 录制并更新。
- 原生 HDR 的 layout 状态保存在 `SceneFrameTargets::nativeHdrLayout` 中；`GPUImage` 只封装 image、allocation、view 与创建描述，不混入随录制变化的 layout 状态。Forward 写入或 MSAA resolve 结束后，通过 `ColorAttachmentOutput/ColorAttachmentWrite -> FragmentShader/ShaderSampledRead` barrier 转为 `eShaderReadOnlyOptimal`。
- FXAA linear LDR 的 layout 状态保存在 `SceneFrameTargets::linearLdrLayout` 中；每次 slot reuse 执行 `FragmentShader/ShaderSampledRead -> ColorAttachmentOutput/ColorAttachmentWrite`，Tone Mapping 后再转回 sampled-read。
- TAA motion/depth 的 layout 按 frame slot 跟踪，并单独记录上一有效 temporal depth 的 frame slot；双 history 的 layout 独立按 history version 跟踪。全局 history 与 previous depth 依赖同一 graphics queue 的 submission 顺序和显式 barrier，不增加 CPU wait。
- TAA reactive mask 的 layout 按 frame slot跟踪：上一次 fragment sampled read 转为本帧 color attachment clear/write，再转回 fragment sampled read；透明 depth 在 opaque write 后转为 read-only attachment，随后以同一 read-only layout建立到 TAA sampled read 的依赖。
- swapchain color、不保留内容的非 TAA depth 和 MSAA HDR 每帧以 `eUndefined` 作为旧 layout；原生 HDR 与 TAA 资源跟踪最后一次 sampled/attachment layout，供下一次复用。
- WBOIT accum/reveal 按 slot 跟踪 layout：上帧 fragment sampled read -> 本帧 color read/write -> composite fragment sampled read。opaque depth write -> gather depth read；opaque HDR write -> composite color read/write。MSAA HDR 在两个 scope 之间保留 ColorAttachmentOptimal 与内容，最终 resolve write -> native HDR sampled read；空透明仍执行该 resolve。
- AA/透明模式共同经 resolveRenderSettings 选择实际 mode、格式和 sample count；资源变化等待 waitIdle、失效 descriptor cache 后重建。仅 weight/debug/order/enabled 变化不重建 images，但使 TAA history 失效。
- 当前没有跨 queue 的 render pass 调度、async compute 或 render graph 自动 barrier。

## 当前 pass 边界

目标 frame 结构应逐步演进为：

```text
begin frame / acquire
    -> update frame data
    -> shadow passes
    -> optional depth/normal prepass -> SSAO/GTAO compute chain
    -> selected scene-rendering branch
        None / FXAA: native single-sample Forward HDR
        TAA: jittered opaque HDR + motion/depth -> Sorted OR WBOIT/PPLL HDR/reactive -> TAA resolve
        MSAA + Sorted: opaque + sorted transparent -> inline resolve
        MSAA + WBOIT: opaque HDR/depth -> N-sample gather -> per-sample composite -> inline final HDR resolve
        MSAA + PPLL: opaque HDR/depth -> coverage-mask Gather -> per-sample Resolve/Blend -> inline final resolve
    -> native single-sample HDR
    -> tone mapping（已接入）
    -> FXAA only when selected
    -> UI/debug pass
    -> transition to present
    -> submit / present
```

四种 AA mode 是互斥 baseline：MSAA 在最终 scene-color scope 内 resolve（Sorted 为 Forward，WBOIT 为 composite），TAA 在线性 HDR 域执行时间 resolve，FXAA 在 tone-mapped LDR 域工作。mode/resize 改变必须重建受影响的 sample-count-dependent 资源与 pipeline，并在涉及 TAA 时使 history 失效。每个 pass 需要声明输入、输出、期望 layout、访问类型和 queue；frame 层只编排顺序与提交。
