# rmRenderer 学习与实现路线

本路线同时服务两个目标：逐步建设现代 Vulkan Renderer，以及让学习者能够解释每个系统的原理、工程边界和验证方法。完成状态必须以当前代码和实际验证结果为准。

## 当前基础

- Vulkan 1.3、dynamic rendering、Synchronization2 和 VMA。
- `ForwardRenderer` 前向 PBR 渲染入口。
- glTF mesh/material/image/sampler 加载与 `RenderScene` GPU 输入。
- bindless-style material texture/sampler tables。
- environment、irradiance、prefiltered environment 和 BRDF LUT 的 IBL 预处理与采样。
- directional、point、spot light 数据路径。
- Stable CSM、point cubemap 和 spot 2D shadow maps。
- cubemap compute 与 Image2D blit mipmap 生成。
- Vulkan object naming 与 frame/shadow/forward/IBL/mipmap debug labels。
- 已完成第一版 Pass/Pipeline 职责拆分：`ForwardRenderer` 固定编排 `ShadowPass`、`ForwardLightingPass` 与 `SkyboxPass`，各 pass 持有自己的 pipeline state 和相关 descriptor。

Pass/Pipeline 抽象已不再作为近期里程碑。轻量 Render Graph 的 resource usage metadata、依赖验证和 barrier generation 保留为后续演进，见 `docs/features/render-graph.md`。

## 近期目标与依赖

| 顺序 | 目标 | 关键前置 | 可观察结果 |
|---:|---|---|---|
| 1 | HDR 与 Tone Mapping Post-process Pass | 当前 pass 基线、swapchain resize | 可检查的线性 HDR attachment 与正确 sRGB 输出 |
| 2 | FXAA、TAA、MSAA 与 SSAA 可切换 AA | HDR/Post-process；TAA 依赖 motion/history；MSAA/SSAA 依赖可配置 attachments | 五种模式在同一场景、相机和输出分辨率下切换比较 |
| 3 | EnTT Game World 与 Scene | JSON schema、资产引用与 Renderer 同步边界 | JSON 场景可存取，并能初始化模型、灯光和摄像机 |
| 4 | ImGui 简易编辑器 | World、实体选择、transform dirty 同步 | 可选择实体并修改平移和旋转 |
| 5 | Render Validation 管线 | 确定性场景、线性输出、参考渲染器适配 | 生成差异图、统计误差及最大误差位置 |
| 6 | 基础性能工具 | 稳定 pass label、per-frame 生命周期 | CPU scope 与 GPU pass timestamp 可延迟读取和汇总 |

性能采样和验证夹具是横向基础设施，可在目标 1～4 推进期间逐步接入；它们不应阻塞最小可运行 baseline。

## 目标 1：HDR 与后处理基础

学习目标：理解 scene-referred HDR 到 display output 的完整颜色数据流。

- [x] 为每个 swapchain image 创建 `R16G16B16A16_SFLOAT` HDR color target。
- [x] Forward/Skybox 写入线性 HDR，独立 fullscreen post-process pass 采样它。
- [x] 实现固定 exposure、Reinhard baseline 和正确的 sRGB swapchain 输出。
- [ ] 将 UI/debug overlay 放在 tone mapping 与 AA 之后，避免 UI 进入 HDR/TAA history。
- [ ] 验证 resize、minimize/restore 和 format-dependent pipeline 重建。

详细设计：`docs/features/post-process.md`。

## 目标 2：四种 AA 对比

学习目标：比较覆盖率多采样、全场景超采样、单帧屏幕空间边缘滤波与时间重建的质量、稳定性、资源和性能成本。

- [ ] FXAA：在 tone-mapped linear/LDR color 上执行边缘检测与方向性滤波。
- [ ] TAA：在 tone mapping 前处理 jittered HDR color、depth、motion vector 和 history。
- [ ] MSAA：以 native resolution 创建 multisampled HDR/depth attachments，并在 Forward dynamic rendering 内 resolve 到单采样 HDR。
- [ ] SSAA：以 2× 线性分辨率渲染单采样 HDR/depth，在 tone mapping 前降采样到 native HDR。
- [ ] 提供互斥的 `None / FXAA / TAA / MSAA / SSAA` 运行模式；baseline 不叠加多种 AA。
- [ ] TAA 支持 resize、camera cut、场景重载、算法切换时的 history invalidation。
- [ ] 对静止边缘、camera pan、运动物体、细线和高亮区域建立截图、视频、GPU 时间与资源成本对比。

详细设计：`docs/features/fxaa.md`、`docs/features/taa.md`、`docs/features/msaa.md`、`docs/features/ssaa.md`。

## 目标 3：EnTT Game World 与 Scene

学习目标：分离可编辑/可序列化的世界状态、资产导入结果和 GPU 渲染输入。

- [ ] 引入 `World`，由 `entt::registry` 管理 entity/component。
- [ ] 最小组件集：`NameComponent`、`TransformComponent`、`MeshRendererComponent`、灯光组件和 `CameraComponent`。
- [ ] 定义带 `schemaVersion` 的 JSON 场景格式，保存稳定 UUID、组件数据和资产 URI，不序列化 Vulkan handle。
- [ ] 支持从 JSON 新建/读档/存档，并由 World 构建或更新 `RenderScene`、`LightingResources` 与 active camera。
- [ ] 保留现有 glTF 路径；接入 OBJ；FBX 先经统一 importer 或离线转换进入相同 `ImportedSceneData`，不让格式分支进入 Renderer。
- [ ] 明确实体删除、资产重载和 transform/light/camera dirty update 的生命周期。

详细设计：`docs/features/world-scene.md`。

## 目标 4：ImGui 简易编辑器

学习目标：让编辑器只修改 World，Renderer 通过明确同步步骤消费变化。

- [ ] 接入 Dear ImGui GLFW/Vulkan backend，并在 present 前录制 UI pass。
- [ ] 提供 Scene Hierarchy、Inspector、Viewport 和基础统计窗口。
- [ ] 通过 ImGuizmo 修改选中实体的 position/rotation；首版不支持 scale、层级 parenting、undo/redo。
- [ ] 处理 UI 输入与自由摄像机输入的互斥。
- [ ] 修改后标记 World component dirty，并在下一次 render sync 更新 GPU-facing 数据。

详细设计：`docs/features/editor.md`。

## 目标 5：Render Validation

学习目标：区分 Vulkan 正确性、数据正确性、算法正确性和跨渲染器图像差异。

- [ ] 建立固定场景、摄像机、分辨率、随机种子、灯光、材质和线性 EXR 输出契约。
- [ ] 先对 direct-lighting/IBL 的受控子集建立外部参考映射，再扩展完整场景。
- [ ] 保存 rmRenderer output、reference output、绝对差异图和可选 AOV。
- [ ] 计算 RGB MAE/RMSE、P95/P99、最大误差值与像素坐标；用 mask 排除未对齐背景或无效像素。
- [ ] 结果包含 renderer/GPU/driver、scene schema、git revision、参数和允许阈值。
- [ ] 不以随机 path tracing 的单帧像素相等作为通过条件。

详细设计：`docs/validation/reference-rendering.md`。

## 目标 6：基础性能工具

学习目标：用一致 workload 和非阻塞采样建立优化前 baseline。

- [ ] CPU：基于 `std::chrono::steady_clock` 的 scoped event 与 frame aggregation。
- [ ] GPU：per-frame timestamp query pool，使用 pass debug label 作为稳定事件名。
- [ ] 在对应 frame fence 完成后读取结果，不为统计额外调用 `waitIdle`。
- [ ] 使用 `timestampPeriod` 转换为时间，并记录 unavailable/unsupported 状态。
- [ ] 输出 frame、pass 的 current/mean/min/max 与滑动窗口统计，后续接入 ImGui。
- [ ] 暂不引入完整 trace/profiler SDK、pipeline statistics 或跨 CPU/GPU 时钟校准。

详细设计：`docs/features/profiling.md`。

## 后续方向

- 轻量 Render Graph：resource usage metadata、dependency validation、barrier generation。
- SSAO/GTAO、Bloom、SSSR、透明渲染。
- Clustered/Forward+、GPU-Driven、indirect draw、多线程 recording/upload。
- Vulkan Ray Tracing、reflection、DDGI、ReSTIR 或 path tracing。

这些方向在近期基础稳定并出现真实需求后再重新排序。

## 每个里程碑的完成标准

一个功能只有同时满足以下条件才视为完成：

1. 原理、输入输出和近似条件可解释。
2. C++/GLSL 数据流和资源所有权有文档。
3. Validation Layer 无新增错误。
4. 有可观察的中间输出或最小测试场景。
5. 明确性能/质量限制和未实现部分。
6. 用户能够通过 `review-rendering-change` 解释核心实现。
