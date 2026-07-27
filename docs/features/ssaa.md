# Supersample Anti-Aliasing

## 状态

- 当前状态：Proposed
- 关联里程碑：近期目标 2
- 前置条件：Forward HDR offscreen target、可配置 render extent、独立 fullscreen post-process pass。

## 学习目标

- 理解提高空间采样频率后再重建到目标像素的 SSAA 本质。
- 区分线性分辨率倍率、实际渲染像素数和每输出像素样本数。
- 理解降采样 filter、pixel-center 对齐、资源容量和 Shader 成本如何影响质量。

## Baseline 数据流

```text
scene camera at high render extent
    -> high-resolution single-sample HDR + depth
    -> ForwardLightingPass + SkyboxPass
    -> SsaaDownsamplePass
    -> native-resolution single-sample HDR
    -> tone mapping
    -> swapchain
    -> UI
```

首版 `scale = 2.0`，即宽高各为输出分辨率的 2×、总像素约为 4×。它等价于每个输出像素获得规则 2×2 空间样本后再降采样，不应称为“2× 总采样”。`None / FXAA / TAA / MSAA / SSAA` 是互斥对比模式。

## 资源与接口

| 数据 | 约定 | 所有者/消费者 |
|---|---|---|
| high-resolution HDR | `R16G16B16A16_SFLOAT`、`ceil(outputExtent * scale)`、1 sample | `ForwardRenderer`；Forward/Skybox 写，SSAA 读 |
| high-resolution depth | `D32_SFLOAT`、同 high-resolution extent、1 sample | `ForwardRenderer`；Forward/Skybox 使用 |
| native HDR | `R16G16B16A16_SFLOAT`、output extent、1 sample | `ForwardRenderer`；SSAA 写，Tone Mapping 读 |
| downsample sampler | linear filtering、clamp-to-edge、无 mip | `SsaaDownsamplePass` |
| scale | baseline 固定 `2.0` | AA mode/config；资源创建与 viewport/scissor 读取 |

首版只放大 scene color/depth。Shadow map resolution 保持不变；UI 在 AA 和 tone mapping 后以 native resolution 绘制。这样不会把 shadow budget 或 UI 清晰度变化混入 SSAA 对比。

## 降采样约定

当 scale 精确为 2、输入和输出 pixel center 对齐时，native 像素中心的 bilinear sample 可对规则 2×2 texel 做等权平均：

```text
Cout(x, y) = 1/4 * sum(Cin(2x + i, 2y + j)), i,j in {0,1}
```

baseline 使用一个 graphics fullscreen pass，在 scene-linear HDR 域完成该重建。输入 high-resolution HDR 为 `eShaderReadOnlyOptimal`，输出 native HDR 为 `eColorAttachmentOptimal`；完成后再转为 Tone Mapping 需要的 `eShaderReadOnlyOptimal`。不要先 tone map 再降采样，否则高亮能量和非线性曲线会改变结果。

质量阶段可比较 separable Gaussian、Lanczos 或其他低通 filter，但必须同时记录 tap 数、锐度、ringing 和 GPU 成本，不能在 baseline 中无说明地更换。

## Vulkan 与生命周期

- high-resolution extent 必须检查 `maxImageDimension2D`、format 支持和资源创建结果；窗口尺寸乘 scale 后不能溢出。
- viewport、scissor、projection aspect 使用 high-resolution render extent；projection FOV 与 native 模式保持一致。
- `ForwardLightingPass` 和 `SkyboxPass` 仍使用单采样 pipeline，不需要 multisample state 变化。
- `ForwardRenderer` 创建并销毁 high-resolution color/depth 与 native resolved HDR；`SsaaDownsamplePass` 只拥有 sampler、descriptor 和 pipeline state。
- resize、swapchain 重建或 AA scale/mode 改变时，安全重建两组 extent 相关资源与 descriptor。
- 切入或切出 TAA 时使 TAA history 失效；SSAA 自身不保留跨帧 history。

## 质量与成本边界

- SSAA 同时提高几何 coverage 与三角形内部 Shader 的空间采样，对细几何和 specular spatial aliasing 都可能有收益。
- 2× 线性分辨率会产生约 4× scene pixels，Forward shading、depth/color 容量和带宽通常接近按面积增长；shadow 和 UI 因不放大而不按该比例增长。
- SSAA 没有历史重用，不能像 TAA 一样利用跨帧样本稳定低成本 jitter；相机运动下仍可能出现剩余 temporal shimmer。
- texture mip/anisotropic filtering、shadow filtering 和透明策略仍是独立问题。

## 分阶段实现

1. 让 Forward render extent 与 swapchain output extent 解耦，实现高分辨率 viewport/scissor。
2. 创建 high-resolution HDR/depth 和 native HDR，完成 layout/barrier 与 `SsaaDownsamplePass`。
3. 固定 2× scale，验证 pixel-center 对齐、边缘采样和 resize/mode switch。
4. 在 AA Test Scene 中比较几何轮廓、细栅栏、球体高光、静止截图与运动序列。
5. 基线稳定后再评估动态 scale、宽核重建 filter 或独立 rendering-resolution 系统。

## 验证

- 1920×1080 输出时记录的 scene render extent 应为 3840×2160，render pixels 约为 4×。
- RenderDoc 中 high-resolution HDR 的细节与 native resolve 的 filter 结果可分别检查。
- constant color 在 downsample 前后保持不变；单像素/棋盘合成图案的平均值符合预期。
- 记录 Forward、SSAA downsample GPU 时间、high-resolution attachment 估算显存与实际 scale。

外部入口：

- [NVIDIA GPU Gems 2：High-Quality Antialiased Rasterization](https://developer.nvidia.com/gpugems/gpugems2/part-iii-high-quality-rendering/chapter-21-high-quality-antialiased-rasterization)，访问于 2026-07-27。
- [AMD SSAA11 sample](https://gpuopen.com/learn/ssaa11-directx-11-sdk-sample/)，访问于 2026-07-27。
- [Godot Viewport 3D scaling controls](https://github.com/godotengine/godot/blob/master/scene/main/viewport.cpp)，master，访问于 2026-07-27。rmRenderer 首版只采用明确的 2× render extent 与独立 resolve，不引入动态分辨率或多 upscaler abstraction。
