# Khronos Vulkan Tutorial 总参考

## 来源与固定版本

- 在线入口：[Khronos Vulkan Tutorial](https://docs.vulkan.org/tutorial/latest/00_Introduction.html)。
- 上游仓库：[KhronosGroup/Vulkan-Tutorial](https://github.com/KhronosGroup/Vulkan-Tutorial)。
- 本次核对版本：commit [e8c3ba2](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e)，访问于 2026-08-10。
- 完整目录以该提交的 [nav.adoc](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/antora/modules/ROOT/nav.adoc) 为准；实现时还要复查在线最新版、对应附件源码和 Vulkan Specification。
- “Building a Simple Engine” 同时有较完整教程与附件源码，继续使用独立条目：[Khronos Vulkan Tutorial: Simple Engine](khronos-vulkan-tutorial-simple-engine.md)。

教程当前采用 Vulkan 1.4、Dynamic Rendering、Timeline Semaphore、Slang、C++20 和 Vulkan-Hpp RAII 作为主线教学环境；rmRenderer 当前仍以 Vulkan 1.3、GLSL 和现有 C++/VMA 封装为约束。教程用于核对概念、Vulkan 契约、调试方法和端到端数据流，不构成工具链迁移要求。

许可必须按上游文件分别确认：主教程及 Arm 课程通常为 CC BY-SA 4.0，Holochip advanced tutorials 标注为 Apache-2.0。项目文档只保存摘要与链接；复制代码或图表前必须再次核对源文件许可。

## 在 rmRenderer 中的定位

Vulkan Tutorial 的全部导航条目都纳入项目 reference，后续按上游目录逐项学习。遇到项目已有功能时，使用它做契约复查和重构候选分析；遇到未实现功能时，先形成 feature 设计，再决定是否进入 roadmap。

它可以作为：

- Vulkan API、资源生命周期、Synchronization2、descriptor、dynamic rendering、swapchain 与 debugging 的教学入口；
- 引擎架构、资产导入、场景图、动画、compute、ray tracing、XR 和 ML 集成的方案索引；
- Validation Layer、RenderDoc、GFXReconstruct、MCP 和 AI-assisted workflow 的基础设施参考；
- 对应附件 sample 的调用路径和资源接线参考。

它不能单独作为：

- Vulkan Specification、extension proposal 或 Validation Layer 的替代品；
- 渲染算法论文、跨厂商性能结论或成熟引擎架构的唯一证据；
- 自动采用 Vulkan 1.4、Slang、Vulkan-Hpp RAII、Goose、Jolt 等依赖的理由；
- 跳过 rmRenderer 既有所有权、同步、descriptor/layout 和 C++/GLSL 接口审计的依据。

## 完整课程目录

下表覆盖固定版本的全部顶层导航项；“纳入”表示其所有子章节也一并进入参考范围。逐项实施或重构时，必须打开对应子章节和附件源码，而不是只依赖本页摘要。

| 上游条目 | rmRenderer 参考范围 |
|---|---|
| Introduction、Overview、Development environment | 教程约束、Vulkan 执行模型、工具链与平台准备 |
| Drawing a triangle | instance/device/queue、Validation Layer、surface/swapchain、Dynamic Rendering、pipeline、command buffer、presentation、frames in flight、resize |
| Vertex buffers | vertex input、buffer/staging/index upload |
| Uniform buffers | descriptor set layout、pool、set 与 per-frame uniform |
| Texture mapping | image、view、sampler、combined image sampler |
| Depth buffering、Loading models、Generating Mipmaps、Multisampling | depth、模型加载、mipmap 和 MSAA 契约 |
| Compute Shader | compute pipeline、storage resource 与 graphics/compute 同步 |
| Ecosystem Utilities and GPU Compatibility、Vulkan Profiles、Android | 生态工具、能力基线、兼容性与移动平台 |
| Migrating to Modern Asset Formats: glTF and KTX2 | 现代资产格式、纹理容器与迁移边界 |
| Rendering Multiple Objects、Multithreading | 多对象数据组织、command recording 与线程所有权 |
| Ray Tracing | Dynamic Rendering、AS、Ray Query shadow、TLAS animation、透明阴影与反射 |
| How to write a Vulkan application in 2026 | Arm 的现代 Vulkan 应用课程；实现前核对其版本与平台假设 |
| Building a Simple Engine | 单独维护教程/源码映射，见专页 |
| AI-Assisted Vulkan Development | 环境、模型选择、multimodal、workflow、Validation/RenderDoc/GFXReconstruct、Advanced MCP、部署与 capstone |
| Advanced Vulkan Compute | 执行/内存模型、subgroup、OpenCL、GPU data structure、indirect/GPU-driven、async compute、cooperative matrix、诊断和移动优化 |
| Synchronization 2 | dependency、barrier/layout、timeline、frames in flight、async compute、transfer、dynamic rendering、host copy、sync validation 与 profiling |
| Advanced glTF: High-Performance Character Pipelines | 全局 scene graph、dirty propagation、compute skinning、物理/ragdoll、IK、morph、tooling 与 visual audit |
| Machine Learning Inference | Vulkan compute ML inference、模型/数据管线与性能诊断 |
| OpenXR and Vulkan 1.3 Spatial Computing | OpenXR session/swapchain、stereo rendering、input 与空间计算 |
| FAQ | 常见环境、API 和教程问题 |

## 使用规则

1. 开始相关功能前，从固定版本 nav.adoc 定位精确章节，并复查在线最新版是否已变化。
2. 同时记录教程页、附件源码文件/函数/Shader、所需 Vulkan feature/extension 和设备能力。
3. API 正确性补查 Vulkan Specification、Validation Layer 或 Khronos Vulkan-Samples；算法质量补查论文/作者资料；架构补查成熟 renderer/engine。
4. 写出 rmRenderer 的本地适配：输入输出、所有权、descriptor/layout、barrier、生命周期、fallback 与验证，不复制 sample 的全局结构。
5. 教程中的代码、性能数字、GPU 限制和工具命令都视为待验证材料；以目标硬件、当前 driver 和实际工具版本为准。

## 已建立的专题入口

- [资源管线与 GameWorld 场景图](../features/world-scene.md)：实现时必须参考 Advanced glTF 的 Scene Graph Hierarchy，并按阶段扩展 compute skinning、animation、physics/IK、morph 与 tooling。
- [AI-Assisted Vulkan 开发基础设施](../features/ai-assisted-vulkan-tooling.md)：实现时必须参考 AI + RenderDoc、Vulkan Registry/GPUInfo MCP 和 Agentic Automation。
- [Synchronization2 最佳实践](../features/synchronization2-best-practices.md)：实现时必须参考完整 Synchronization 2 课程，同时以 Vulkan 规范和 Validation Layer 裁决正确性。
