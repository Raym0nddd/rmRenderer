# Frame 生命周期

本文描述当前 `Renderer` 与 `ForwardRenderer` 的单帧数据流和同步职责。

`App::parseCommandLine()` 在 Vulkan 初始化前读取可选的 `--settings`，检查尺寸和帧数冲突。默认场景是程序化 Reflections。指定 `--scene` 时，`setupGltfScene()` 上传活动 glTF 场景的模型、材质与灯光，优先使用第一个透视相机，否则按世界包围盒取景。灯光强度直接使用 glTF 原值。

`App::initRenderer()` 按功能选择文件配置或场景默认值，在 setup 前设置环境、AA、AO 和反射。setup 后调用 `setCameraView()` 应用最终机位，更新 previous view-projection 并使 temporal history 失效。交互模式只在启动时应用文件设置。

## 静默渲染

在仓库根目录执行 `build\windows\x64\debug\rmRenderer.exe --headless --size 960x540 --frames 4 --output reflections.png`。默认尺寸为 1920×1080，默认 4 帧。输出路径必填。静默入口与交互模式共享场景和渲染设置，使用固定机位，跳过 GLFW、surface、swapchain、ImGui 和 RDC。

`Renderer::setupOffscreen()` 创建单张颜色图和映射的回读 buffer。`drawOffscreenFrame()` 每次在 graphics queue 提交后等待本帧 fence，下一帧可丢弃旧颜色。两套 frame slot 继续轮转，反射历史按实际渲染帧推进。最后一帧在同一 command buffer 追加 image-to-buffer copy 和 host barrier，完成后 invalidate 并写 PNG。

## 交互主循环

静默模式可用 `--export-settings` 在末帧 PNG 保存后导出实际生效的 AA、AO 和反射模式。静态场景仅按帧数推进历史，保存的固定时间步长暂不驱动动画。交互模式通过 [Render Debug](../features/render-debug-panel.md) 调整参数。

```text
App::run()
    -> calculate clamped delta time
    -> InputSystem::beginFrame()
    -> glfwPollEvents()
        -> App GLFW callbacks
        -> InputSystem pending state
    -> InputSystem::publishFrame()
    -> RenderDebugPanel::beginFrame() / drawSettings()
        -> submit changed Renderer settings
    -> App::processInput()
        -> gate Camera input by ImGui capture
        -> optional C camera mode / F11 RDC request
    -> RenderDebugPanel::endFrame()
    -> [RMRENDERER_ENABLE_RDC_DEBUG only]
        -> freeze camera/render settings metadata
        -> optional RdcDebugCaptureController::beginFrame()
    -> Renderer::drawFrame()
        -> skip minimized window
        -> wait current-frame fence
        -> acquire swapchain image
        -> ForwardRenderer::recordScene()
            -> build per-frame SceneDrawLists
            -> ShadowPass
            -> optional DepthNormalPrepass (AO or reflections)
            -> optional conservative Hi-Z compute phase
            -> optional AmbientOcclusionPass
            -> ForwardLightingPass opaque/mask
            -> SkyboxPass
            -> optional opaque radiance prepare / SSR trace / reflection denoise / composite
            -> Sorted Blend OR WBOIT/PPLL gather + composite (MSAA: final resolve here)
            -> optional TaaPass
            -> ToneMappingPass
            -> optional FXAAPass
        -> RenderDebugPanel::recordOverlay() (LOAD/STORE)
        -> Present transition
        -> end commands, reset fence, submit and advance currentFrame modulo 2
        -> present queue present
    -> [active RDC capture only]
        -> attach actual swapchain image index
        -> RdcDebugCaptureController::endFrame()
```

Camera 在 command recording 前消费当帧发布的输入，因此 shadow、forward、skybox 与 motion vector 使用同一份当前 Camera 状态。`ForwardRenderer` 在帧末保存 current view-projection，供下一帧 TAA motion 使用。

RDC debug hook 只存在于 `RMRENDERER_ENABLE_RDC_DEBUG=1` 构建。capture 从 command recording 前开始，在该帧 submit/present 返回后结束，因此覆盖完整 GPU frame；controller 不拥有 Vulkan resource，也不改变 barrier、queue submit、descriptor 或 swapchain 生命周期。窗口最小化时不启动 capture。正常构建的主循环不包含这些分支。

## Command buffer 录制顺序

`ForwardRenderer::recordScene` 当前按以下顺序录制到当前 frame 的 primary command buffer：

1. `Renderer` 重置并开始 command buffer，开启 frame debug label，再调用 `recordScene()`。
2. 按 LOD 0/submesh 展平 `SceneDrawItem`：opaque/masked 按 one-sided/double-sided 分桶，Sorted transparent 按 view-space AABB 最远深度全局 back-to-front 排序；WBOIT/PPLL 跳过 depth key/排序，保留场景遍历顺序。面板的反转提交顺序选项对三种模式都在列表生成完成后生效，Sorted 的反转发生在排序之后。
3. 根据 light 和 camera 更新当前 frame 的 `GPUShadowData`；`ShadowPass` 只绘制 opaque/masked caster，其中 MASK 采样 base-color Alpha 并执行 cutoff。
4. `ForwardLightingPass` 写入当前 frame 的 camera/IBL UBO；TAA 模式使用 jittered projection 光栅化，并写入 current/previous unjittered VP 生成不含 jitter 的 motion。
5. AO 或 reflections 开启时更新 Prepass UBO，写 D32 depth 与 RGBA16F world shading normal/roughness/validity。单采样共享 scene depth，LEQUAL + write；MSAA + AO 保留独立单采样 prepass depth。需要 reflections 时，在 rendering scope 外逐 mip 生成 R32F min Hi-Z。
6. SSAO/GTAO 模式把 prepass 输出转为 compute sampled input；`AmbientOcclusionPass` 先生成 positive linear-depth mip 0。SSAO 直接进行 hemisphere integration；GTAO 继续生成 weighted depth mips 后执行 horizon integration。两者共享 bilateral filter，再把 filtered AO 转为 fragment sampled input。关闭 AO 时 Forward 使用 1x1 white fallback。
7. 转换当前 frame attachments；有共享 Prepass 时保留只读 scene depth，Forward EQUAL + no write；无 Prepass 或 MSAA 时清理并以 LESS + write 生成 scene depth。TAA/reflections 挂载 motion；reflections 再挂载 W response，并将 B 写入独立 opaqueBase。
8. 开始 Forward dynamic rendering，CLEAR color，按上述约定 LOAD/CLEAR depth；MSAA Sorted 在此 resolve，OIT 延后 resolve。两次 opaque/mask 遍历使用相同 draw order、共享位置函数和 invariant gl_Position，等深覆盖归属保持一致。
9. `ForwardLightingPass` 分别绑定 opaque/mask pipeline、scene vertex/index buffer 与 set 0～5，其中 material set 1 由 `ForwardRenderer` 传入；直接消费对应 draw buckets，Vulkan 1.3 dynamic cull 在 one-sided/double-sided 边界切换。
10. 每个 `SceneDrawItem` 推送 model/material index 并 `drawIndexed`；MASK 在 Forward、AO prepass 和 Shadow 使用同一 Alpha/cutoff 语义。
11. `SkyboxPass` 绑定 skybox pipeline，以 fullscreen triangle 绘制线性 HDR 环境背景；颜色使用 jittered rotation-only VP，motion 使用 current/previous unjittered rotation-only VP。
12. Reflections 开启时先准备 opaque HDR source、trace、reproject、prefilter、temporal resolve 和 composite。最终 nativeHdr 写入结束后再绘制透明物体；反射 source 不含透明物体。没有 reflections/TAA 时 Sorted 继续在原 scene scope 内绘制。
13. Sorted + TAA 或 reflections 使用独立透明 scope，LOAD nativeHdr 和只读 depth；只有 TAA 挂载并 CLEAR reactive mask。WBOIT/PPLL 仍走各自 scope，在反射 composite 后执行。
14. WBOIT 模式结束 opaque scope 后，读取 stored opaque depth，CLEAR accum=0/reveal=1，再 gather；两个 targets 转为 sampled read，composite LOAD scene HDR 并混合。MSAA 时所有 scene/gather attachments 为同一 2x/4x，composite 用 gl_SampleID 逐 sample 归一化/混合，并在此 scope 结束时 Average resolve 到 native HDR；TAA 时 composite 写 coverage reactive。然后将 HDR、motion、depth 与 reactive mask 转为 sampled layout，把按 temporal frame index 选出的 history-write 转为 color attachment；`TaaPass` 读取 current HDR、motion、current depth、previous history、上一有效 temporal frame slot 的 previous depth 和 reactive mask，写入另一张 history；reactive coverage 降低局部 history weight。
15. TAA 输出从 color-write 转为 sampled-read，既作为 Tone Mapping input，也作为后续 temporal frame 的 previous history；首次/失效帧绑定 current HDR 作为安全的 history descriptor 并只输出 current color。
16. None/MSAA/TAA 由 Tone Mapping 写外部颜色目标。FXAA 先写逐帧 linear LDR，再由 FXAA 写外部目标。两条路径都返回 ColorAttachmentOptimal 和 color-write 状态。
17. fullscreen pass 使用逐帧 `PassImageBinding`，由 `DynamicRenderingScope` 绑定实际 output view；sampled descriptor 按受 fence 保护的 `currentFrame` set 更新。
18. 交互分支有同 swapchain generation 的当帧 ImGui draw data 时，在最终 Tone Mapping/FXAA 后执行 color-write -> color-read/write 同 layout barrier，LOAD 单采样 swapchain 并录制 `UI.RenderDebug`；随后转 `ePresentSrcKHR` 并结束 command buffer。旧 generation 的 draw data 跳过 overlay。

## PPLL frame 分支（代码接入，运行验收 Pending）

`recordScene` 进入时消费当前 slot 上次完成的 PPLL statistics；调用方已保证该 slot 可复用。只有 Sorted 生成深度排序键；WBOIT/PPLL 保持 scene order，P 随后反转。

PPLL 在 opaque+skybox scope 后调用 `recordPpll`：transfer clear head/status/counters → depth read-only + storage GENERAL → depth-only Gather → storage barriers → fullscreen Resolve。MSAA 使用 post-depth mask，共享单采样节点池；Resolve 逐 gl_SampleID 排序并固定功能 Blend，scope 结束才 resolve native HDR。None/FXAA/TAA 为单采样；TAA reactive 在 Resolve clear/write 后转 sampled input。

Resolve 后 copy counters 到本 slot readback；next slot reuse fence 完成后 invalidate/read，携带原 frameSerial。Debug/透明关闭输出不标记 referenceOutput；所有 overflow/index/value error 排除参考。模式/容量/sort specialization/resize 在 waitIdle 后重建。详细见 `docs/features/transparency-ppll.md`。

## Reflection 跨帧同步

`forward_renderer_reflections.cpp` 在同一 graphics queue 上显式串联 compute phases。每个 frame slot 的 UBO 和各阶段 descriptor set 受本 slot fence 保护；Hi-Z 每个 mip 独立 set，prepare/composite 也分别持有 set。全局 reflection/moments history 按 reflection serial 双缓冲，previous depth/normal 记录实际上一帧 slot；slot 覆写前 barrier 的 source 包含 earlier submissions 的 sampled reads，不能只依赖本 slot fence。

Reflection reprojection 从 actual raster inverse projection/previous raster VP 重建和投影，已包含 TAA jitter，不额外添加 jitter delta。没有 object motion。camera cut、resize、mode/settings 变化失效 history；资源/AA/透明模式重建在 waitIdle 后执行。所有 images/views 由 Renderer 所有，passes 不借用 swapchain image。

## UI 生命周期与 resize

`App` 在 Renderer/输入初始化后创建 `RenderDebugPanel`，拥有 ImGui context、官方 backends 和专用 descriptor pool；cleanup 在 Renderer/device/window 之前。面板独立注册 swapchain callbacks，仅依赖 VulkanManager 当前资源，不依赖 Renderer callback 执行顺序。仅 swapchain format/image count 改变重建 Vulkan backend，extent-only resize 复用 backend。acquire/recreate 若发生在 UI 数据生成之后，`RenderDebugPanel::endFrame()` 记录的 generation 与录制时不匹配，跳过一次旧 overlay，下一 CPU frame 再生成。

`RenderDebugPanel` 在 beginFrame 清空旧指针，endFrame 保存本帧 draw data，recordOverlay 消费。官方 GLFW backend chain App callbacks，InputSystem 继续收原始状态。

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
- AO 或 reflections 为每个 frame slot 创建 normalRoughness cache。单采样 Prepass 共享 scene depth；仅 MSAA + AO 创建额外单采样 aoDepth。AO linear-depth/raw/filter 保持独立，GTAO 最多 5 级 weighted depth mip。
- AO 关闭时使用 Renderer 持有的 1x1 `R16_SFLOAT` white fallback，保证 Forward set 5 始终有效。
- FXAA 模式为每个 in-flight frame 额外创建 `R8G8B8A8_UNORM` linear LDR image/view。
- TAA 模式为每个 in-flight frame 创建 `R16G16_SFLOAT` motion 与 reactive mask，并让 `D32_SFLOAT` depth 支持 sampled usage；reactive mask 优先 `R8_UNORM`、回退 `R16_SFLOAT`，要求 color attachment、blend 与 sampled 支持；上一帧 depth 直接复用上一有效 temporal frame slot 的资源；另创建不隶属于 frame slot 的两张全局 HDR history。
- WBOIT 模式每个 in-flight frame 创建 accumulation/revealage（RGBA16F、R16F 优先/R8 fallback），sample count 跟随 active scene；Renderer 拥有 image/layout，OitCompositePass 只拥有 pipeline/sampler/逐帧 descriptors。
- `DepthNormalPrepass`、`AmbientOcclusionPass`、`ToneMappingPass`、`FXAAPass`、`OitCompositePass` 、`SssrPass`、`ReflectionCompositePass` 与 `TaaPass` 各维护所需的 per-frame buffer/descriptor；在 frame fence 完成后按本帧显式 binding 更新，所以 resize 后不需要按 view 重建 descriptor pool。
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
    -> UI.RenderDebug (single-sample swapchain LOAD/STORE)
    -> transition to present
    -> submit / present
```

四种 AA mode 是互斥 baseline：MSAA 在最终 scene-color scope 内 resolve（Sorted 为 Forward，WBOIT 为 composite），TAA 在线性 HDR 域执行时间 resolve，FXAA 在 tone-mapped LDR 域工作。mode/resize 改变必须重建受影响的 sample-count-dependent 资源与 pipeline，并在涉及 TAA 时使 history 失效。每个 pass 需要声明输入、输出、期望 layout、访问类型和 queue；frame 层只编排顺序与提交。
