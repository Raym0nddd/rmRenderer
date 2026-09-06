# 主流实现参考地图

本表用于选择调研入口。开始实际重构时必须再次检查上游当前分支和具体源码，不能只依赖本页摘要。

| 主题 | 主要参考 | 建议定位 | 适合借鉴 | 需要剥离 |
|---|---|---|---|---|
| NVIDIA Vulkan 性能 | [NVIDIA Vulkan Dos and Don'ts](nvidia-vulkan-dos-donts.md) | submission、pipeline、memory、barrier、profiling 建议 | NVIDIA 硬件上的性能假设、检查表和测量方向 | 厂商/GPU 世代特定结论；不作为 API 正确性或跨厂商保证 |
| Vulkan 教程总入口 | [Khronos Vulkan Tutorial](khronos-vulkan-tutorial.md) | 主线教程、全部 advanced course、对应 attachments | 现代 Vulkan 契约复查、debugging、资源/场景、Sync2、compute、RT、XR/ML 与开发基础设施索引 | Vulkan 1.4/Hpp/Slang/工具依赖、教学简化和未经复测的性能结论 |
| Vulkan 正确性 | [Khronos Vulkan-Samples](https://github.com/KhronosGroup/Vulkan-Samples) | `samples/`、performance 文档 | API 用法、同步、descriptor、扩展和性能建议 | sample framework glue |
| 独立功能 | [SaschaWillems/Vulkan](https://github.com/SaschaWillems/Vulkan) | `examples/`、对应 shaders | 小范围 PBR/deferred/compute/ray tracing 数据流 | demo 级全局结构 |
| 教学型现代 Vulkan | [Vulkan Guide](https://github.com/vblanco20-1/vulkan-guide) | `vkguide_new_source/`、教程章节 | 动态渲染、资源封装、GPU-driven 入门路径 | 教程阶段性简化 |
| 教学型引擎集成 | [Khronos Vulkan Tutorial: Simple Engine](khronos-vulkan-tutorial-simple-engine.md) | `en/Building_a_Simple_Engine/`、`attachments/simple_engine/` | Dynamic Rendering、Sync2/streaming、Forward+、glTF/PBR、透明、Ray Query 的端到端接线 | 集中式 `Renderer`、Vulkan-Hpp/Slang/自定义内存池、教程近似和文档/源码漂移 |
| Render Graph | [Granite](https://github.com/Themaister/Granite) | `renderer/render_graph.*`、`vulkan/` | pass/resource 声明、layout、barrier、async compute、aliasing | 完整个人引擎外围系统 |
| 成熟开源引擎 | [Godot](https://github.com/godotengine/godot) | RenderingDevice 与 Vulkan driver、renderer scene | 系统边界、跨平台 device abstraction、完整 frame 集成 | 编辑器、平台层和多后端复杂度 |
| 实时渲染参考 | [Blender EEVEE](https://github.com/blender/blender/tree/main/source/blender/draw/engines/eevee)、[架构文档](https://developer.blender.org/docs/features/eevee/) | `source/blender/draw/engines/eevee/` 的 instance、module、pipeline 与 shaders | deferred/forward pipeline、shadow、probe、screen-space effect、film 与 render pass 拆分 | GPL-2.0-or-later 代码复制约束；Blender Draw Manager、scene/editor 与多后端 GPU abstraction |
| PBR/Clustered/Post | [Filament](https://github.com/google/filament) | renderer、materials、官方 PBR 文档 | BRDF、IBL、Clustered Forward、HDR、物理光照 | 移动平台和多后端专用抽象 |
| RHI 与资源状态 | [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) | `include/nvrhi`、Vulkan backend | resource state、barrier、descriptor、command list、multi-queue | 多 API 接口表面 |
| 通用渲染 Pass | [Donut](https://github.com/NVIDIA-RTX/Donut) | `include/donut/render`、`src/render`、shaders | glTF scene、forward/deferred、TAA、SSAO、tone mapping | NVRHI 和 sample framework 依赖 |
| GPU-Driven/高级管线 | [The Forge](https://github.com/ConfettiFX/The-Forge) | `Examples_3`、renderer/resource loader | visibility buffer、多线程、异步加载和大型 demo | 跨平台框架和产品化基础设施 |
| ECS/Scene 序列化 | [EnTT](https://github.com/skypjack/entt) | ECS wiki 的 registry、snapshot、loader、archive | entity/component 存储与可插拔 archive 边界 | 不把 ECS 直接暴露给 Renderer |
| 多格式资产导入 | [Assimp](https://github.com/assimp/assimp) | importer、`aiScene` 与 post process | 多格式到统一 CPU 中间表示的边界 | 不传播 `aiScene` 到 GPU/render pass |
| 参考渲染 | [Blender Cycles](https://github.com/blender/blender/tree/main/intern/cycles) | `intern/cycles/` 的 integrator、kernel、scene、device 与 render pass | Apache 2.0 的高采样 path tracing、BSDF/lighting、AOV 和 CPU/GPU 数据流参考 | 离线 path tracer 的 BVH、device 与 kernel 复杂度；材质、光源和颜色管理默认值差异 |
| 参考渲染 | [Mitsuba 3](https://github.com/mitsuba-renderer/mitsuba3) | scene format、direct/path/AOV integrators | 高采样线性输出、AOV 与受控参考场景 | spectral/plugin/JIT 系统与 rmRenderer 不同的材质默认值 |

## 使用方法

1. 先写出 rmRenderer 当前约束和要解决的问题。
2. 选择一个 Vulkan 权威/聚焦样例和一个成熟 renderer/engine。
3. 记录实际阅读的 commit/tag、文件、类、函数和 Shader。
4. 比较输入输出、所有权、同步、descriptor、buffer layout 和扩展要求。
5. 只迁移可解释、可验证且符合当前规模的职责边界或算法步骤。

Khronos Vulkan Tutorial 的所有导航条目都已纳入长期参考，但它是学习和检索入口，不是 Specification 或工业实现的替代品。逐项学习的记录、固定版本和专题入口见总参考。

Khronos Simple Engine 横跨多个主题，但主要价值是 Vulkan 集成与教学 baseline。它因为同时有教程和附件源码而单独维护。选中它时应先看专页中的适用边界，并继续搭配规范/权威 sample 与成熟 renderer；不能用一个综合 sample 同时充当算法论文、API 正确性和工业架构三类证据。

NVIDIA Vulkan Dos and Don'ts 只用于形成有待 profiling 验证的性能假设。引用其中的 sharing mode、async compute、depth format 或 memory 行为时，必须记录 NVIDIA GPU 世代和 driver 前提，并补充跨厂商证据。

Blender 的两个 renderer 应按职责分开使用：Cycles 适合提供完整场景下的高采样光照与可见性参考，但不能作为 SSAO、GTAO、SSR 或 TAA 等 screen-space/temporal 算法的逐像素真值；EEVEE 适合比较实时 pass 数据流、质量策略与典型 artifact，但必须先对齐材质、光源单位、颜色管理和 feature 参数。研究 EEVEE 时默认只迁移可解释的算法和职责边界，不直接复制 GPL 源码；适配 Cycles 代码时也应固定版本并记录 Apache 2.0 来源。

详细执行流程由 `design-rendering-feature` 和 `study-rendering-algorithm` Skills 提供。
