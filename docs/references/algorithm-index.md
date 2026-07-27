# 渲染算法索引

本索引用于规划学习资料，不替代原始论文、官方文档或源码调研。每个算法真正开始实现时，在 `docs/features/` 建立或扩展对应页面。

| 领域 | Baseline | 进阶方向 | 当前前置条件 |
|---|---|---|---|
| 材质/BRDF | Metallic-roughness Cook-Torrance | clear coat、sheen、anisotropy、transmission | 线性空间、切线空间、IBL |
| 环境光照 | Split-sum IBL | local probes、parallax correction、probe GI | HDR cubemap、mipmap、BRDF LUT |
| Directional shadow | Stable CSM + PCF | cascade blend、PCSS、EVSM | light frustum、depth bias、array sampling |
| Point/spot shadow | cubemap/2D depth map | PCF/PCSS、cached shadow | per-light resource budget |
| 后处理 | exposure + tone mapping + gamma | bloom、color grading、HDR display | HDR intermediate target |
| 抗锯齿 | FXAA、TAA、MSAA、SSAA 四套互斥 baseline | SMAA、temporal upscaling、sample shading、alpha-to-coverage、宽核 downsample | HDR/Post-process；TAA 需要 motion/history/jitter；MSAA/SSAA 需要可配置 attachments/extent |
| AO | SSAO | GTAO、temporal denoise | depth、normal、noise、blur |
| 反射 | cubemap/IBL | SSR/SSSR、ray traced reflection | depth pyramid、roughness、history |
| 透明 | sorted alpha blending | weighted/PPLL OIT | render queue、depth policy |
| 大量光源 | Forward loop | tiled/clustered Forward+ | depth slicing、light bounds、compute |
| GPU-Driven | CPU culling + direct draw | indirect draw、GPU culling、meshlets | stable scene buffers、draw metadata |
| 全局光照 | baked/probe baseline | DDGI、SSGI、ReSTIR GI、path tracing | profiling、history、ray tracing/compute |

## 单个算法的资料组合

每次至少组织以下证据：

- 一份解释目标、公式和假设的原始论文或作者资料。
- 一份 Vulkan/API 相关的权威用法或 Sample。
- 一至两个工业 renderer/engine 的具体实现。
- 一份针对 rmRenderer 的输入、输出、资源和验证方案。
