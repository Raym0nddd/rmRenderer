# 主流实现参考地图

本表用于选择调研入口。开始实际重构时必须再次检查上游当前分支和具体源码，不能只依赖本页摘要。

| 主题 | 主要参考 | 建议定位 | 适合借鉴 | 需要剥离 |
|---|---|---|---|---|
| Vulkan 正确性 | [Khronos Vulkan-Samples](https://github.com/KhronosGroup/Vulkan-Samples) | `samples/`、performance 文档 | API 用法、同步、descriptor、扩展和性能建议 | sample framework glue |
| 独立功能 | [SaschaWillems/Vulkan](https://github.com/SaschaWillems/Vulkan) | `examples/`、对应 shaders | 小范围 PBR/deferred/compute/ray tracing 数据流 | demo 级全局结构 |
| 教学型现代 Vulkan | [Vulkan Guide](https://github.com/vblanco20-1/vulkan-guide) | `vkguide_new_source/`、教程章节 | 动态渲染、资源封装、GPU-driven 入门路径 | 教程阶段性简化 |
| Render Graph | [Granite](https://github.com/Themaister/Granite) | `renderer/render_graph.*`、`vulkan/` | pass/resource 声明、layout、barrier、async compute、aliasing | 完整个人引擎外围系统 |
| 成熟开源引擎 | [Godot](https://github.com/godotengine/godot) | RenderingDevice 与 Vulkan driver、renderer scene | 系统边界、跨平台 device abstraction、完整 frame 集成 | 编辑器、平台层和多后端复杂度 |
| PBR/Clustered/Post | [Filament](https://github.com/google/filament) | renderer、materials、官方 PBR 文档 | BRDF、IBL、Clustered Forward、HDR、物理光照 | 移动平台和多后端专用抽象 |
| RHI 与资源状态 | [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) | `include/nvrhi`、Vulkan backend | resource state、barrier、descriptor、command list、multi-queue | 多 API 接口表面 |
| 通用渲染 Pass | [Donut](https://github.com/NVIDIA-RTX/Donut) | `include/donut/render`、`src/render`、shaders | glTF scene、forward/deferred、TAA、SSAO、tone mapping | NVRHI 和 sample framework 依赖 |
| GPU-Driven/高级管线 | [The Forge](https://github.com/ConfettiFX/The-Forge) | `Examples_3`、renderer/resource loader | visibility buffer、多线程、异步加载和大型 demo | 跨平台框架和产品化基础设施 |
| ECS/Scene 序列化 | [EnTT](https://github.com/skypjack/entt) | ECS wiki 的 registry、snapshot、loader、archive | entity/component 存储与可插拔 archive 边界 | 不把 ECS 直接暴露给 Renderer |
| 多格式资产导入 | [Assimp](https://github.com/assimp/assimp) | importer、`aiScene` 与 post process | 多格式到统一 CPU 中间表示的边界 | 不传播 `aiScene` 到 GPU/render pass |
| 参考渲染 | [Mitsuba 3](https://github.com/mitsuba-renderer/mitsuba3) | scene format、direct/path/AOV integrators | 高采样线性输出、AOV 与受控参考场景 | spectral/plugin/JIT 系统与 rmRenderer 不同的材质默认值 |

## 使用方法

1. 先写出 rmRenderer 当前约束和要解决的问题。
2. 选择一个 Vulkan 权威/聚焦样例和一个成熟 renderer/engine。
3. 记录实际阅读的 commit/tag、文件、类、函数和 Shader。
4. 比较输入输出、所有权、同步、descriptor、buffer layout 和扩展要求。
5. 只迁移可解释、可验证且符合当前规模的职责边界或算法步骤。

详细执行流程由 `design-rendering-feature` 和 `study-rendering-algorithm` Skills 提供。
