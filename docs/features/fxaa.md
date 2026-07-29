# Fast Approximate Anti-Aliasing

## 状态

- 当前状态：Proposed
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

Baseline 使用 NVIDIA FXAA 3.11 的质量路径思想，但只暴露少量参数：edge threshold、minimum threshold 和 sub-pixel quality。实现时应依据原始许可文本决定是移植参考 Shader，还是按白皮书重写等价 GLSL。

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
- 当前不预存 FXAA 专用 frame plan。实现 FXAA 时由 renderer 根据 active mode 创建 linear LDR intermediate，并把通用 `PipelineRenderingConfig` 传给 Tone Mapping/FXAA pipeline；最终 swapchain sRGB 编码仍只发生一次。
- `None / FXAA / TAA / MSAA` 在 baseline 中互斥，不形成固定叠加链。
- resize 时重建 LDR intermediate 和 format-dependent pipeline，不保留历史。
- FXAA 使用 graphics fullscreen pass，完整覆盖 swapchain color：`loadOp = DONT_CARE`、`storeOp = STORE`；随后 UI pass 以 `loadOp = LOAD` 叠加。

## 易错点

- 如果 FXAA 输入已经是 sRGB 编码值，亮度与阈值行为会随 gamma 改变；本项目统一让 Shader 在 linear LDR 上工作。
- swapchain 优先选择 sRGB format，因此 Shader 不手动做第二次 gamma encode。
- 不对 HDR 输入直接运行 baseline FXAA，高亮范围会破坏固定阈值假设。
- clamp-to-edge 防止屏幕边缘采样越界。

## 分阶段实现与验证

1. Baseline：实现可切换的 `None / FXAA`，用斜边、细线与高对比棋盘检查锯齿。
2. 正确性：可视化 luma、edge direction 和最终 offset。
3. 质量：测试低对比边缘、纹理细节和 UI，调整默认阈值。
4. 性能：记录 FXAA pass GPU timestamp、纹理采样数和分辨率。

参考：[NVIDIA FXAA White Paper](https://developer.download.nvidia.com/assets/gamedev/files/sdk/11/FXAA_WhitePaper.pdf)，访问于 2026-07-26。
