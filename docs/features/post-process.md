# HDR 与 Post Process Pass

## 状态

- 实现状态：In Progress（HDR/Tone Mapping baseline 已实现；质量栈尚未实现）
- 验证状态：build、Validation Layer、RenderDoc、视觉与生命周期检查 Pending
- 关联里程碑：近期目标 1（HDR/Tone Mapping baseline）与目标 5（HDR 后处理质量栈）
- 当前实现：Forward/Skybox 已写入 per-frame 原生 HDR target；MSAA 可在同一 dynamic rendering scope 内 resolve；None/MSAA 由 `ToneMappingPass` 直接输出 swapchain，FXAA 由 Tone Mapping 写入 per-frame linear LDR 后再输出 swapchain；尚未完成构建、运行时与 RenderDoc 验证。

## 学习目标

- 区分 scene-linear HDR、tone-mapped linear 和最终 display/sRGB 输出。
- 理解 fullscreen triangle、sampled color target、exposure、tone mapping 和 gamma 的数据流。
- 理解 post-process chain 如何影响 pass/resource 设计。

## Baseline 数据流

```text
shadow passes
    -> scene rendering branch
        None / FXAA: native-resolution single-sample HDR
        TAA: jittered native-resolution HDR + motion/current/previous depth -> temporal resolve
        MSAA: native-resolution multisample HDR/depth -> inline color resolve
    -> native-resolution single-sample HDR
    -> exposure + tone mapping
    -> linear LDR color
    -> FXAA only when selected
    -> sRGB attachment conversion or UNORM fallback encoding
    -> UI
    -> present
```

TAA 与 MSAA 都在 tone mapping 前产出 native-resolution 单采样 HDR；FXAA 在 tone mapping 后处理 linear LDR。四种 baseline 模式互斥，以保证同一场景、相机和输出分辨率下的成本与质量可归因。

## 模块与资源

| 资源/模块 | 所有者 | Format/采样 | 生产者 | 消费者 |
|---|---|---|---|---|
| native HDR targets | `ForwardRenderer`，每个 in-flight frame 一份 | `R16G16B16A16_SFLOAT`、native extent、1 sample | Forward 或 MSAA resolve | TAA 或 Tone Mapping |
| MSAA HDR/depth targets | `ForwardRenderer`，仅 MSAA 模式每个 in-flight frame 一份 | native extent、优先 4 samples | Forward + Skybox | inline color resolve；depth baseline 不 resolve |
| TAA motion/depth/history | motion/depth 按 frame slot，history 为全局双版本，仅 TAA 模式 | native extent、单采样 | Forward/TAA | TAA resolve |
| HDR sampled views / sampler | views：`ForwardRenderer`；sampler：`ToneMappingPass` | 2D view、linear、clamp-to-edge、无 mip | 同上 | Post-process fragment |
| `ToneMappingPass` | `ForwardRenderer` | fullscreen triangle | native single-sample HDR | LDR intermediate 或 swapchain |
| LDR intermediate | `ForwardRenderer`，仅 FXAA 模式 | 首版 `R8G8B8A8_UNORM`、linear | Tone Mapping | FXAA |

所有会被后处理采样的 HDR target 使用 `COLOR_ATTACHMENT | SAMPLED` usage。producer 完成后由 `eColorAttachmentOptimal` 转到 `eShaderReadOnlyOptimal`，barrier 至少覆盖 color attachment write 到 fragment sampled read。MSAA attachment 与 graphics pipeline 使用相同 sample count，并在最终 scene-color scope 内 resolve（Sorted 为 Forward，WBOIT 为 per-sample composite）。swapchain resize 或 AA mode 改变时同步销毁/创建受影响的 color/depth targets、views、descriptor 和 format/sample-count-dependent pipeline。

`ToneMappingPass` 与 `FXAAPass` 持有各自的 per-frame sampled descriptor、linear clamp sampler 和 format-dependent pipeline，不拥有输入 image/view。它们通过逐帧 `PassImageBinding` 接收实际 input/output，并各自使用 `DynamicRenderingScope` 绑定 output attachment；相同 frame slot 的 sampled view 未变化时复用已有 descriptor 内容，target 重建时由 `ForwardRenderer` 显式失效缓存。`ForwardRenderer` 继续负责固定顺序和显式 barrier。

None 分支的原生 HDR attachment 使用 `loadOp = CLEAR`、`storeOp = STORE`；Sorted + MSAA 分支的多采样 color/depth 使用 `storeOp = DONT_CARE`；WBOIT 主 scope STORE color/depth，后续 gather/composite 读取，再于 composite 最终 resolve，原生 HDR 由 resolve 操作写入。Tone Mapping 是 graphics fullscreen pass，完整覆盖输出：对 LDR intermediate 或 swapchain 使用 `loadOp = DONT_CARE`、`storeOp = STORE`；后续 FXAA/UI 需要读取或保留内容时再执行对应 layout transition/load。

## Post-AA HDR 边界

`Post-AA HDR` 是各 AA 分支交给 Tone Mapping 的逻辑契约，不是固定新增的 pass，也不要求专门的 `SceneHdrOutput` 结构体。None 分支直接使用 `SceneFrameTargets::nativeHdr`，MSAA 分支在 `vkCmdEndRendering` 对应的结束操作中 resolve 到同一 target，TAA 分支使用当前 temporal history-write 输出；frame orchestration 每帧通过 `PassImageBinding` 选择 Tone Mapping input。FXAA 位于 Tone Mapping 之后。

## 最小 Pass 资源契约

TAA/FXAA 会让后处理的实际输入或输出 `imageView` 随 active mode、history ping-pong 和 `currentFrame` 改变。当前使用类似 RDG pass input/output、但仍保持手工编排的最小资源契约：

- frame/resource 层继续拥有 `GPUImage`、view、sampler 和生命周期；pass 只接收非拥有的逐帧资源绑定。
- pass 的 record 接口显式接收本次执行的 input/output。绑定至少能表达实际 image/view、subresource、extent、format、sample count、读写语义和期望 layout；输出还要表达 load/store/clear。
- `PipelineRenderingConfig` 只描述 pipeline 与 rendering scope 的兼容签名，例如 color/depth format、sample count 和 view mask，不保存实际 image/view。
- stage/access、进入/离开 layout 先作为可核对的 usage metadata；barrier 仍由 `ForwardRenderer` 的固定 frame orchestration 显式记录。等手工依赖确实难以维护后，再评估自动生成 barrier。
- actual `imageView` 改变但 format/sample count 等兼容签名不变时，不重建 graphics pipeline。采样输入需要在资源安全的时点更新或选择对应 descriptor，attachment output 则在 `vkCmdBeginRendering` 时绑定实际 view。

预期调用关系为：

```text
selected scene/AA branch
    -> current post-AA HDR resource
    -> ToneMappingPass::record(input HDR, output LDR/swapchain)
    -> optional FXAAPass::record(input LDR, output swapchain)
```

该最小资源契约已经由 FXAA 与 TAA 接入：descriptor 采用 per-frame set，在对应 frame fence 完成后比较本次 `PassImageBinding::imageView`；只有首次绑定、view 改变或资源重建失效后才执行 descriptor write。TAA 的 history version 选择、layout tracking 和 invalidation 保持在 `ForwardRenderer`，契约仍不包含资源别名、pass culling、自动调度或隐式资源所有权。

## Tone Mapping Baseline

1. exposure：`exposed = hdr * exp2(exposureEV)`。
2. Reinhard：`mapped = exposed / (1 + exposed)`，用于易推导的 baseline。
3. sRGB swapchain view 由 Vulkan attachment conversion 编码；UNORM + `eSrgbNonlinear` fallback 由 Shader 手动执行标准 linear-to-sRGB。

Tone Mapping 与 FXAA 通过 `shaders/common/color_space.glsl` 共享标准 linear-to-sRGB 函数；输出编码仍由最后一个写入 swapchain 的 pass 决定，不增加独立颜色编码 pass。质量阶段再加入 ACES fitted curve、auto exposure、Bloom 与 color grading，不能在 baseline 中同时引入，避免颜色错误难以定位。

## 关键契约

- `VulkanManager` 当前优先选择 `B8G8R8A8_SRGB`/`R8G8B8A8_SRGB`；当 fallback 不是 sRGB format 时，必须显式选择输出编码策略，不能无条件手写 gamma。
- HDR alpha 首版固定为 1，不参与 exposure/tone mapping。
- HDR sampler 使用 linear filtering、clamp-to-edge、`eShaderReadOnlyOptimal`，无 mipmap。
- UI/debug overlay 位于 tone mapping 与 AA 后，避免进入 exposure 和 TAA history。
- `ToneMappingPass` 持有自己的 descriptor layout/pool/set、pipeline layout 和 format-dependent pipeline；HDR image 所有权仍属于 frame/resource 层。

## 分阶段实现

1. HDR attachment + copy/debug view，确认 forward 输出可超过 1。
2. 独立 Tone Mapping pass + fixed exposure + Reinhard。
3. 正确处理 sRGB/fallback swapchain format 与 resize。
4. 作为 FXAA/TAA/MSAA 的共同汇合点接入互斥 AA mode。
5. 在近期目标 5 中分别实现 Bloom、auto exposure、ACES fitted curve 和 3D LUT color grading；每项保持独立开关与验证边界。

## 验证

- 输出 HDR attachment 的浮点值可在 RenderDoc 中检查。
- 用 constant color 验证 exposure 与 Reinhard 解析值。
- 灰阶、过曝、高亮和暗部测试场景行为可预测。
- 禁用 tone mapping 时能观察到明确差异。
- 避免重复 gamma 和漏 gamma。
- resize/minimize/restore 后 attachment、descriptor 和 pipeline 都指向新资源。

外部入口：

- [Khronos Vulkan HDR sample](https://docs.vulkan.org/samples/latest/samples/api/hdr/README.html)，访问于 2026-07-26。rmRenderer 只借鉴 float intermediate 与显式 post-process 数据流。
- [Khronos Vulkan MSAA sample](https://docs.vulkan.org/samples/latest/samples/performance/msaa/README.html)，访问于 2026-07-27。rmRenderer 采用 attachment/pipeline sample count 一致与 inline resolve 约束。
- [VkPipelineRenderingCreateInfo](https://docs.vulkan.org/refpages/latest/refpages/source/VkPipelineRenderingCreateInfo.html)，访问于 2026-07-30。pipeline 创建时声明 rendering compatibility formats/view mask；实际 attachment view 仍由每次 dynamic rendering scope 提供。
