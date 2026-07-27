# HDR 与 Post Process Pass

## 状态

- 当前状态：In Progress
- 关联里程碑：近期目标 1
- 当前实现：Forward/Skybox 已写入 per-swapchain HDR target，独立 `ToneMappingPass` 直接输出 swapchain；尚未完成运行时与 RenderDoc 验证。

## 学习目标

- 区分 scene-linear HDR、tone-mapped linear 和最终 display/sRGB 输出。
- 理解 fullscreen triangle、sampled color target、exposure、tone mapping 和 gamma 的数据流。
- 理解 post-process chain 如何影响 pass/resource 设计。

## Baseline 数据流

```text
shadow passes
    -> scene rendering branch
        None / FXAA: native-resolution single-sample HDR
        TAA: jittered native-resolution HDR + motion/depth -> temporal resolve
        MSAA: native-resolution multisample HDR/depth -> inline color resolve
        SSAA: high-resolution single-sample HDR/depth -> spatial downsample
    -> native-resolution single-sample HDR
    -> exposure + tone mapping
    -> linear LDR color
    -> FXAA only when selected
    -> sRGB attachment conversion or UNORM fallback encoding
    -> UI
    -> present
```

TAA、MSAA 与 SSAA 都在 tone mapping 前产出 native-resolution 单采样 HDR；FXAA 在 tone mapping 后处理 linear LDR。五种 baseline 模式互斥，以保证同一场景、相机和输出分辨率下的成本与质量可归因。

## 模块与资源

| 资源/模块 | 所有者 | Format/采样 | 生产者 | 消费者 |
|---|---|---|---|---|
| native HDR targets | `ForwardRenderer`，每个 swapchain image 一份 | `R16G16B16A16_SFLOAT`、native extent、1 sample | Forward、TAA、MSAA resolve 或 SSAA downsample | Tone Mapping |
| MSAA HDR/depth targets | `ForwardRenderer`，仅 MSAA 模式 | native extent、优先 4 samples | Forward + Skybox | inline color resolve；depth baseline 不 resolve |
| SSAA HDR/depth targets | `ForwardRenderer`，仅 SSAA 模式 | 2× linear extent、1 sample | Forward + Skybox | `SsaaDownsamplePass` |
| TAA motion/history | frame/history resource 层，仅 TAA 模式 | native extent、单采样 | Forward/TAA | TAA resolve |
| HDR sampled views / sampler | views：`ForwardRenderer`；sampler：`ToneMappingPass` | 2D view、linear、clamp-to-edge、无 mip | 同上 | Post-process fragment |
| `ToneMappingPass` | `ForwardRenderer` | fullscreen triangle | native single-sample HDR | LDR intermediate 或 swapchain |
| `SsaaDownsamplePass` | `ForwardRenderer` | fullscreen triangle、linear clamp | high-resolution HDR | native HDR |
| LDR intermediate | `ForwardRenderer`，仅 FXAA 模式 | 首版 `R8G8B8A8_UNORM`、linear | Tone Mapping | FXAA |

所有会被后处理采样的 HDR target 使用 `COLOR_ATTACHMENT | SAMPLED` usage。producer 完成后由 `eColorAttachmentOptimal` 转到 `eShaderReadOnlyOptimal`，barrier 至少覆盖 color attachment write 到 fragment sampled read。MSAA attachment 与 graphics pipeline 使用相同 sample count，并在 Forward dynamic rendering 内 resolve；SSAA high-resolution HDR 先由 `SsaaDownsamplePass` 写入 native HDR。swapchain resize、AA mode 或 render scale 改变时同步销毁/创建受影响的 color/depth targets、views、descriptor 和 format/sample-count-dependent pipeline。

当前 baseline 直接输出 swapchain。`ToneMappingPass` 持有 sampled descriptor、linear clamp sampler 和 format-dependent pipeline，不拥有 HDR image/view；`ForwardRenderer` 负责两个 dynamic rendering scope、attachment 选择和显式 barrier。

Forward HDR attachment 使用 `loadOp = CLEAR`、`storeOp = STORE`。Tone Mapping 是 graphics fullscreen pass，完整覆盖输出：对 LDR intermediate 或 swapchain 使用 `loadOp = DONT_CARE`、`storeOp = STORE`；后续 FXAA/UI 需要读取或保留内容时再执行对应 layout transition/load。

## Tone Mapping Baseline

1. exposure：`exposed = hdr * exp2(exposureEV)`。
2. Reinhard：`mapped = exposed / (1 + exposed)`，用于易推导的 baseline。
3. sRGB swapchain view 由 Vulkan attachment conversion 编码；UNORM + `eSrgbNonlinear` fallback 由 Shader 手动执行标准 linear-to-sRGB。

质量阶段再加入 ACES fitted curve、auto exposure、Bloom 与 color grading，不能在 baseline 中同时引入，避免颜色错误难以定位。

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
4. 作为 FXAA/TAA/MSAA/SSAA 的共同汇合点接入互斥 AA mode。
5. baseline 稳定后再研究 ACES、auto exposure 和 Bloom。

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
- [NVIDIA GPU Gems 2 supersampling chapter](https://developer.nvidia.com/gpugems/gpugems2/part-iii-high-quality-rendering/chapter-21-high-quality-antialiased-rasterization)，访问于 2026-07-27。rmRenderer 采用高分辨率 scene-linear render 后低通降采样的数据流。
