# 渲染算法索引

本索引用于规划学习资料，不替代原始论文、官方文档或源码调研，也不维护独立的实现优先级；近期里程碑和未来候选的唯一排序见 `docs/learning/roadmap.md`。每个算法真正开始实现时，在 `docs/features/` 建立或扩展对应页面。

| 领域 | Baseline | 进阶方向 | 当前前置条件 |
|---|---|---|---|
| 材质/BRDF | Metallic-roughness Cook-Torrance | clear coat、sheen、anisotropy、transmission | 线性空间、切线空间、IBL |
| 环境光照 | Split-sum IBL | local probes、parallax correction、probe GI | HDR cubemap、mipmap、BRDF LUT |
| Directional shadow | Stable CSM + PCF | cascade blend、PCSS、EVSM | light frustum、depth bias、array sampling |
| Point/spot shadow | cubemap/2D depth map | PCF/PCSS、cached shadow | per-light resource budget |
| 后处理 | exposure + tone mapping + gamma | bloom、color grading、HDR display | HDR intermediate target |
| 抗锯齿 | FXAA、TAA、MSAA 三套互斥 baseline | SMAA、temporal upscaling、sample shading、alpha-to-coverage | HDR/Post-process；TAA 需要 motion/history/jitter；MSAA 需要可配置 multisample attachments |
| AO | correctness-first SSAO + bilateral filter | CACAO-inspired half-resolution/adaptive sampling、GTAO/XeGTAO、bent normal/GTSO | 单采样 AO depth、view-space 重建、Forward IBL 合成边界；专用 temporal history 后置 |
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

[Khronos Vulkan Tutorial 总参考](khronos-vulkan-tutorial.md) 的全部条目可作为 Vulkan 集成、debugging 和工具链伴随参考；实现相关功能时必须检查对应章节。它不替代下列算法证据组合，也不自动决定 rmRenderer 的 feature 优先级。

[Khronos Vulkan Tutorial: Simple Engine](khronos-vulkan-tutorial-simple-engine.md) 可作为 HDR composite、Clustered Forward+ 接线、sorted transparency、glTF material、streaming descriptor 和 Ray Query 的 Vulkan 集成伴随参考。它不替代算法论文或成熟引擎：其 IBL、AO、TAA、SSR/SSSR、PCSS、WBOIT、GPU-Driven 等实现不足以作为对应目标的主要算法来源。

AO 当前资料组合固定为：Activision GTAO 原论文用于积分与近场假设，AMD FidelityFX CACAO 1.4 文档/Shader 用于 SSAO 资源准备、质量档与滤波参考，Intel XeGTAO archived `master` 用于基础 GTAO 的 depth prefilter、horizon sampling、空间降噪与可选 bent normal 实现参考。CACAO 和 XeGTAO 的 RHI/SDK 包装不直接复制到 rmRenderer；本项目保留原生 Vulkan 资源所有权和 Synchronization2 barrier。
