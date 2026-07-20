# HDR 与 Post Process Pass

## 状态

- 当前状态：Not implemented
- 当前约束：Forward pass 直接写 swapchain image，尚无稳定 HDR intermediate color target。

## 学习目标

- 区分 scene-linear HDR、tone-mapped linear 和最终 display/sRGB 输出。
- 理解 fullscreen triangle、sampled color target、exposure、tone mapping 和 gamma 的数据流。
- 理解 post-process chain 如何影响 pass/resource 设计。

## Baseline 数据流

```text
forward PBR
    -> HDR color image (linear, floating point)
    -> post-process sampled input
    -> exposure + tone mapping
    -> final output encoding
    -> swapchain image
```

## 初始方案

- 创建 swapchain-sized HDR color image，优先考虑 `R16G16B16A16_SFLOAT`。
- Forward pass 输出 HDR color，并保留 depth image。
- Post-process pass 使用 fullscreen triangle 采样 HDR color。
- 第一阶段只实现固定 exposure、一个 tone mapper 和正确输出编码。
- FXAA、Bloom、color grading 在 baseline 验证后作为独立阶段接入。

## 关键契约

- HDR image owner、swapchain recreate 和每帧/共享策略。
- Forward color attachment -> fragment sampled image 的 barrier。
- sampler filtering、clamp mode、mipmap 需求。
- swapchain format 是否为 sRGB，以及 Shader 是否应手动 gamma encode。
- UI/debug overlay 位于 tone mapping 前还是后。

## 验证

- 输出 HDR attachment 的浮点值可在 RenderDoc 中检查。
- 灰阶、过曝、高亮和暗部测试场景行为可预测。
- 禁用 tone mapping 时能观察到明确差异。
- 避免重复 gamma 和漏 gamma。
