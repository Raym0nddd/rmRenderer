# Fast Approximate Anti-Aliasing

## 状态

- 实现状态：Implemented
- 验证状态：build、Validation Layer、RenderDoc、视觉和性能检查 Pending
- 关联里程碑：近期目标 3
- 前置条件：HDR/Tone Mapping baseline 能产生独立的 tone-mapped color。

## 要解决的问题

FXAA 用单帧屏幕空间滤波减弱几何轮廓和高对比边缘的锯齿。它不需要 multisample attachment、motion vector 或 history，适合作为低成本 baseline 和 MSAA/TAA 的对照组，但无法稳定处理 temporal shimmering，且可能模糊纹理与 UI。

## 输入与输出

| 类型 | 数据 | 约定 | 生产者或消费者 |
|---|---|---|---|
| 输入 | tone-mapped color | `RGBA8` 或等价 LDR、linear RGB、单 mip | Tone Mapping pass |
| 输入 | inverse resolution | `1 / width, 1 / height` | per-frame constant/push constant |
| 输出 | anti-aliased color | 写入 sRGB swapchain view，由 attachment conversion 编码 | Present/UI 前的 FXAA pass |

输入 sampler 使用 linear filtering、clamp-to-edge、无 mipmap，期望 layout 为 `eShaderReadOnlyOptimal`。

## 核心步骤

1. 从中心及邻域颜色计算感知亮度。
2. 用邻域亮度范围判断当前像素是否需要滤波。
3. 根据水平/垂直亮度梯度估计边缘方向。
4. 沿边缘方向搜索端点并计算 sub-pixel offset。
5. 在原像素与偏移采样之间选择或混合。

Baseline 依据 NVIDIA FXAA 质量路径的边缘梯度、端点搜索和 sub-pixel blend 思路重写为独立 GLSL，没有直接复制 `Fxaa3_11.h`。公开参数为 edge threshold、minimum threshold 和 sub-pixel quality，默认值分别为 `0.166`、`0.0833` 和 `0.75`。

## rmRenderer 接入

```text
Forward/Skybox HDR
    -> Tone Mapping to LDR intermediate
    -> FXAA
    -> swapchain sRGB attachment
    -> UI
```

- FXAA 位于 tone mapping 之后，以符合亮度边缘检测的 LDR 假设。
- UI 在 FXAA 后绘制，避免文字和 gizmo 被滤波。
- `None` 模式可让 tone mapping 直接写 swapchain；`FXAA` 模式需要一个 LDR intermediate。
- renderer 直接由 active mode 派生分支：仅 FXAA 模式创建 per-frame linear LDR intermediate，并分别把 LDR/swapchain compatibility signature 传给 Tone Mapping/FXAA pipeline；最终 swapchain sRGB 编码仍只发生一次。
- `None / FXAA / TAA / MSAA` 在 baseline 中互斥，不形成固定叠加链。
- resize 时重建 LDR intermediate 和 format-dependent pipeline，不保留历史。
- FXAA 使用 graphics fullscreen pass，完整覆盖 swapchain color：`loadOp = DONT_CARE`、`storeOp = STORE`；随后 UI pass 以 `loadOp = LOAD` 叠加。

## Pass 资源与 Scope 设计前置

FXAA 接入前先让 fullscreen post-process 使用显式的逐帧 input/output，而不是把某个固定 view 烘焙成 pass 的长期输入：

- `ToneMappingPass::record` 接收当前 post-AA HDR input 和本次 LDR output；`FXAAPass::record` 接收 LDR input 和当前 swapchain output。两个 pass 都使用受 `currentFrame` fence 保护的 per-frame descriptor set，并缓存该 slot 已写入的 sampled view。
- None 路径让 Tone Mapping 输出到 swapchain；FXAA 路径让 Tone Mapping 输出到 per-frame LDR intermediate，再由 FXAA 输出到 swapchain。两条路径共享算法实现，但可以按 output compatibility signature 选择 pipeline variant。
- 仅实际 output view 改变而 format/sample count 不变时，不需要重建 pipeline；format 等 dynamic rendering compatibility 条件改变时才重建或选择另一 pipeline。
- LDR intermediate 由 frame/resource 层创建和销毁，首版为 `R8G8B8A8_UNORM`、单 mip、单 layer、1 sample，具备 color attachment + sampled usage。Tone Mapping 写完后显式执行 `color attachment write -> fragment sampled read` barrier。
- input sampled image descriptor 只在该 frame slot 首次使用、实际 `imageView` 改变或 scene target 重建使 cache 失效后更新；`Renderer::drawFrame` 等待 `inFlightFences[currentFrame]` 后才录制和写入该 set，因此不会覆盖仍由同一 frame slot 使用的 descriptor。每个 fullscreen pass 在一帧中只录制一次，这是当前更新策略的显式约束。

里程碑 A 已以 `PassImageBinding`、`PassColorAttachmentBinding` 落地；里程碑 B 已以 `DynamicRenderingScope` 和保持纯 compatibility signature 的 `PipelineRenderingConfig` 落地。没有引入完整 RDG、自动 barrier、transient aliasing 或 pass culling。

## 易错点

- 如果 FXAA 输入已经是 sRGB 编码值，亮度与阈值行为会随 gamma 改变；本项目统一让 Shader 在 linear LDR 上工作。
- swapchain 优先选择 sRGB format，因此 Shader 不手动做第二次 gamma encode。
- 不对 HDR 输入直接运行 baseline FXAA，高亮范围会破坏固定阈值假设。
- clamp-to-edge 防止屏幕边缘采样越界。
- FXAA 与 Tone Mapping 共享 `shaders/common/color_space.glsl`；输出 transfer function 仍内联在最后一个活动 pass，不单独增加全屏 encode pass。

## 分阶段实现与验证

1. Baseline：已实现四种 AA mode 的运行时选择；当前 App 默认选择 None，仍需用斜边、细线与高对比棋盘完成 FXAA 运行时验证。
2. 正确性：可视化 luma、edge direction 和最终 offset。
3. 质量：测试低对比边缘、纹理细节和 UI，调整默认阈值。
4. 性能：记录 FXAA pass GPU timestamp、纹理采样数和分辨率。

参考：[NVIDIA FXAA White Paper](https://developer.download.nvidia.com/assets/gamedev/files/sdk/11/FXAA_WhitePaper.pdf)；[Filament `PostProcessManager::fxaa`](https://github.com/google/filament/blob/main/filament/src/PostProcessManager.cpp#L2597-L2644)，其中 frame graph 明确声明 sampled input、独立 output、linear sampler 与 `texelSize`。访问于 2026-07-30。
