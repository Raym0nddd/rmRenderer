# Render Debug 面板

## 状态与范围

- 实现状态：In Progress（2026-10-30 代码接入）。
- 验证状态：本轮未构建、启动程序或进行 Validation Layer、RenderDoc、视觉、性能验证。2026-10-29 的 SSSR 编译记录不验证本面板及新 backend 配置。
- 面板用于调整现有 AA、AO、Transparency、Reflections 设置和读取 active mode、fallback reason、PPLL 完成帧统计。不依赖 World、实体选择、Inspector、ImGuizmo 或完整 Editor。
- 初始设置继续在 `App::initRenderer()` 明确填写；运行时由面板修改。原有渲染模式/参数热键已移除，保留 Camera 的 `C` 和 RDC 构建中的 `F11`。

## 数据流与职责

```text
GLFW poll -> InputSystem 发布原始 InputState
 -> RenderDebugPanel::beginFrame / drawSettings
 -> 通过既有 Renderer setters 提交变化的设置
 -> App 按 wantsMouse/wantsKeyboard 过滤 Camera 输入
 -> RenderDebugPanel::endFrame -> ImDrawData*
 -> ForwardRenderer::setDebugDrawData -> drawFrame
 -> scene / SSR / transparency / TAA / Tone Mapping / optional FXAA
 -> UI.RenderDebug: swapchain LOAD -> ImGui draw -> STORE
 -> Present；清除当帧非拥有 draw-data 指针
```

`App` 独占 `RenderDebugPanel`；该类拥有 ImGui context、官方 GLFW/Vulkan backend、专用 descriptor pool 和 swapchain callbacks。`setup()` 在 Renderer 与输入初始化后执行；`cleanup()` 在 Renderer/device/window 销毁前执行，并先停止 GPU 使用 UI 资源。

`ForwardRenderer` 只接收本帧非拥有的 `ImDrawData*`，同时记录 `VulkanManager::getSwapchainGeneration()`；不创建或销毁 ImGui context/backend。`recordCmd()` 在最终显示输出完成后录制 UI scope，使用单采样 swapchain format、无 depth、`LOAD/STORE`，`ColorAttachmentWrite -> ColorAttachmentRead|Write` 同 layout barrier，再沿原路径转 Present。UI 不进入 HDR radiance source、SSSR 降噪、TAA history、MSAA scene target 或 FXAA。

## 输入与 settings

官方 GLFW backend 自动安装 callbacks 并 chain 已安装的 App callbacks。InputSystem 继续完整采集键鼠/focus 状态；App 不再手工重复转发同一事件给 ImGui。

面板先建立当帧 UI，再通过 `wantsMouse()` / `wantsKeyboard()` 将对应输入从 Camera 意图中屏蔽；UI 捕获鼠标时清零 Camera pointer/scroll 并释放 Camera cursor capture。失焦仍执行原有释放规则。`F11` 保留为全局 RDC 请求，`C` 在 UI 没有捕获键盘时切换相机。

面板读取 requested settings 并显示 active/fallback 信息，通过现有 `setAntiAliasingSettings`、`setAmbientOcclusionSettings`、`setTransparencySettings`、`setReflectionSettings` 提交控件改动；不直接修改 Vulkan target、descriptor 或 mapped buffer。重建/历史失效继续由 Renderer 既有 setters 负责。

AA 模式和 MSAA sample count 变化即时提交；FXAA/TAA 数值先保留在面板 draft，点击 `Apply AA parameters` 后提交，避免拖动滑块时反复重建目标。

AO、WBOIT 和 Reflections 数值变化即时通过对应 setter 提交；每组控件每帧至多提交一次。PPLL 沿用已有的 1/256 MiB pool budget、16/64 sorting limit 两组预设，并提供 inspected layer 滑条。统计读取最后完成帧的 readback 与 frame serial，未完成时显示 pending，面板不为读取统计等待 GPU。

## Backend、resize 与生命周期

- xmake 固定 Dear ImGui `v1.92.7`，启用 `glfw=true`、`vulkan_no_proto=true`；对 `imguizmo.imgui` 使用 `add_requireconfs` 定向覆盖为相同版本与配置，统一传递依赖。使用官方 `imgui_impl_glfw` / `imgui_impl_vulkan`，通过 Vulkan 动态加载入口提供 backend function pointers。
- Vulkan backend 使用 dynamic rendering、graphics queue 和单采样输出；字体/纹理、内部 vertex/index buffers 与 UI pipeline 由 backend 管理，UI descriptor pool 与场景 descriptor pool 分离。
- 面板自行注册 swapchain create/destroy callbacks，只查询 VulkanManager 当前 swapchain 状态，不依赖 Renderer callbacks 的注册/执行顺序。
- swapchain format 或 image count 改变时重建 backend；仅 extent 改变无需重建 pipeline/backend。最小化期间不使用无效 swapchain。
- 若 acquire/recreate 发生在生成 UI draw data 之后，旧 draw data 的 generation 不匹配，Renderer 跳过该次 overlay；下一 CPU frame 再生成新数据。不能把旧字体 descriptor 或 draw-data 裸指针带到新 swapchain/backend。
- callback 生命周期按安装逆序清理：ImGui backend shutdown 恢复 App callbacks，随后 InputSystem cleanup 恢复更早 callbacks，最后销毁 window。

## 验收

待验证：backend 依赖配置与 C++ 编译/链接；四组设置及 fallback 显示；UI hover/输入与 Free/Orbit Camera 互斥；快速 resize/minimize/restore、format/image-count 变化和退出清理；MSAA scene 下 UI 仍为单采样；UI 不残留于反射 source、TAA history 或 FXAA 输入；Validation Layer 无新增错误。

glTF camera/light 导入和 SSSR 在特定视角下反射减弱的修正属于独立待确认工作，本面板接入不代表这些问题已修复。

完整 Editor 的目标见 [editor.md](editor.md)，输入采集契约见 [input-system.md](input-system.md)。官方 backend 参考：[Dear ImGui v1.92.7](https://github.com/ocornut/imgui/tree/v1.92.7/backends)。
