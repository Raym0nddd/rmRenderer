# ImGui 简易编辑器设计

## 状态

- 实现状态：Proposed
- 关联里程碑：近期目标 11
- 前置条件：App 输入模块、可运行的 `World`、stable entity UUID、World 到 Renderer 的 dirty sync。
- 当前代码事实：已先行接入独立 [Render Debug 面板](render-debug-panel.md)，由 App 拥有官方 GLFW/Vulkan backend 与最终 swapchain overlay；2026-10-30 本轮编译/运行验收 Pending。它不依赖 World，不代表本文的 Hierarchy/Inspector/Viewport/ImGuizmo 已实现。

本文以下部分仍为完整 Editor 的 Proposed 设计；当前 RenderDebugPanel 生命周期/输入/资源以独立文档为准，未来 Editor 接入需复用或明确接管现有 ImGui context/backend，不能把两个生命周期所有者并行初始化。

## 目标与非目标

### 目标

- 提供 Scene Hierarchy、Inspector、Viewport 和基础统计。
- 选择一个 entity，并编辑 position/rotation。
- UI 只修改 World component；Renderer 在明确同步点消费 dirty 数据。

### 非目标

- 首版不实现 scale、parenting、undo/redo、copy/paste、prefab、asset browser、multi-select 或 docking layout 持久化。
- 不允许 UI 直接写 `RenderScene` 容器或 Vulkan buffer。

## Frame 数据流

```text
poll input
    -> ImGui new frame
    -> editor reads World selection/components
    -> Inspector/ImGuizmo patches TransformComponent
    -> mark transform dirty
    -> RenderWorldSync updates renderable transform
    -> scene rendering
    -> tone mapping / AA
    -> UI pass
    -> present
```

UI pass 应位于 tone mapping 和最终 AA resolve/filter 之后，使文字和 gizmo 不进入 HDR exposure、MSAA scene targets、FXAA filter 或 TAA history。若首版直接在 swapchain attachment 上录制 ImGui，使用 `loadOp = LOAD` 并保持 `eColorAttachmentOptimal`，随后再 transition 到 present。

## 模块职责

| 模块 | 职责 |
|---|---|
| `EditorLayer` | ImGui context/backend 生命周期、窗口编排、selection |
| `SceneHierarchyPanel` | entity 列表、按 UUID 维护选择 |
| `InspectorPanel` | component 显示与 position/rotation 编辑 |
| `ViewportPanel` | 显示 render view、计算 gizmo rect、输入焦点 |
| `EditorUIPass` | ImGui Vulkan draw data 的 command recording |

## Transform 编辑契约

- Inspector position 直接编辑 `glm::vec3`。
- Inspector rotation 以 degrees Euler 显示，提交时转换并归一化为 quaternion。
- ImGuizmo 接收 object world matrix 与 camera view/projection，操作模式只提供 translate/rotate。
- World 首版包含 parent/hierarchy；Inspector 编辑 local transform，ImGuizmo 操作 world matrix 后必须通过 parent world inverse 转回 local transform。root entity 的 local transform 才等于 world transform。
- gizmo 操作期间持续 patch component；操作结束后保留最终值，不引入命令历史。

[ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo)（访问于 2026-07-26）原生操作 4x4 matrix 并支持 translation/rotation/scale；World 保存完整 TRS 与 hierarchy，但编辑器首版只开放 translation/rotation，避免同时引入 scale UI、reparent 和负/非均匀 scale 交互。

## Vulkan 与生命周期

- Dear ImGui 使用官方 GLFW/Vulkan backend；descriptor pool、font image 和 backend objects 由 `EditorLayer` 唯一清理。
- swapchain format 或 image count 变化时重建 format-dependent UI backend/pipeline 状态。
- UI draw data 只在生成它的 frame 内有效，不跨 frame 保存裸指针。
- UI pass 使用 graphics queue，与 scene/post-process 在同一 command buffer 顺序执行，首版不引入额外 queue 同步。
- `io.WantCaptureMouse`/`WantCaptureKeyboard` 和 viewport hover/focus 决定是否向 free camera 转发输入。

## 分阶段实现与验证

1. 复用或接管当前 RenderDebugPanel 的 ImGui context/backend，验证完整 Editor 的 resize 与 cleanup。
2. Hierarchy/Inspector 只读显示 World。
3. position/rotation 编辑与 dirty sync，固定 entity 的 GPU transform 正确更新。
4. ImGuizmo、selection outline/状态提示和输入互斥。
5. 统计窗口接入基础 CPU/GPU profiler。

参考：[Dear ImGui GLFW/Vulkan integration](https://github.com/ocornut/imgui/wiki/Getting-Started)，访问于 2026-07-26。首版不依赖 docking branch，避免把编辑器布局能力作为 World/transform 交互的前置条件。
