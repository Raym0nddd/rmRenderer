# 输入与交互

## 状态

- 实现状态：InputSystem 与 Camera 交互已 Implemented；Render Debug 输入互斥接入 In Progress。
- 验证状态：build、运行和失焦行为检查 Pending
- 关联里程碑：`docs/learning/roadmap.md` 目标 2。
- 当前范围：单 GLFW window、原始键鼠状态、自由/轨道 Camera、Render Debug 的输入 capture 互斥和可选 RenderDoc capture 请求。2026-10-30 新 UI 接入的构建/运行/失焦回归 Pending。

本文集中记录 rmRenderer 当前可用交互。以后增加 Editor、World 选择、调试视图或渲染设置交互时，应继续更新本文，避免快捷键散落在实现和 README 中。

## 当前交互

### 全局与渲染设置

| 输入 | 操作 |
|---|---|
| `C` | UI 未捕获键盘时，在 Free Camera 与 Orbit Camera 之间切换 |
| `F11` | 仅 `RMRENDERER_ENABLE_RDC_DEBUG=1` 时，全局请求一次 RenderDoc capture |
| Render Debug 面板 | AA、AO、Transparency、Reflections 的模式/参数、debug views、active mode/fallback 与 PPLL 完成帧统计 |

原数字键、G、透明模式/调试键与 F5/F6/F7 渲染设置热键已移除；初始设置在 `App::initRenderer()` 填写，运行时通过面板调用既有 setters。`C`、`F11` 使用当帧 pressed 边沿；GLFW repeat 不会重复切换。面板独立于未来完整 Editor/World，见 [Render Debug](render-debug-panel.md)。

### Free Camera

| 输入 | 操作 |
|---|---|
| `W` / `S` | 前进 / 后退 |
| `A` / `D` | 左移 / 右移 |
| `Q` / `E` | 上移 / 下移 |
| `Left Shift` 或 `Right Shift` | 加速移动 |
| 按住鼠标右键并移动 | 捕获 cursor 并旋转视角 |

### Orbit Camera

| 输入 | 操作 |
|---|---|
| 按住鼠标左键并移动 | 围绕 orbit target 旋转 |
| 按住鼠标右键并移动 | 平移 orbit target |
| 鼠标滚轮 | 调整 orbit distance |

Camera 拖动开始、结束、窗口失焦或重新聚焦时会重新建立 cursor delta 基准，避免视角跳变。窗口失焦会释放所有仍处于 down 的键和鼠标按钮，并恢复普通 cursor；最终 cleanup 会恢复 InputSystem 初始化前的 cursor mode。

## 模块边界

```text
GLFW callbacks (ImGui 官方 backend 自动 chain App callbacks)
    -> InputSystem 原始 pending state
    -> publish immutable InputState
    -> RenderDebugPanel::beginFrame() / drawSettings()
        -> ImGui capture 状态 / 变化的 Renderer settings
    -> App::processInput()
        -> 按 wantsMouse/wantsKeyboard 过滤 CameraControlInput
        -> Camera mode / optional RenderDoc capture request
    -> RenderDebugPanel::endFrame() / setDebugDrawData()
    -> ForwardRenderer::drawFrame()
```

- `App` 拥有 `InputSystem`、安装和恢复 GLFW callbacks，并完成 Camera 与全局 capture 的交互映射；渲染参数由 App 所有的 RenderDebugPanel 映射。
- `InputSystem` 依赖 GLFW，累计按键、鼠标、cursor、scroll 和 focus 状态；不依赖 Camera、Renderer 或 Vulkan。
- `CameraControlInput` 只表达移动、旋转、平移和缩放意图。`Camera` 不查询 GLFW，也不持有 callback。
- `ForwardRenderer` 继续拥有当前 Camera，并提供语义输入与模式切换入口；以后接入 World active camera 时再重新评估所有权。
- 当前不引入通用事件总线、Action Mapping、Controller/Router 对象、gamepad 或文本输入系统。

## 帧状态语义

每个键和鼠标按钮包含：

- `down`：发布时最终是否按住。
- `pressed`：本帧是否出现过 press 边沿。
- `released`：本帧是否出现过 release 边沿。

同一帧快速按下并释放时，合法结果是：

```text
down = false
pressed = true
released = true
```

GLFW callback 写入内部 pending state；`glfwPollEvents()` 后，`InputSystem::publishFrame()` 将累计结果复制为 App 当帧读取的 `InputState`，随后只清理 pending state 的瞬时字段。发布后才到达的 callback 会保留到下一帧，不修改已经消费的当前帧语义。

## Callback 生命周期

App 安装 callback 时保存 GLFW 返回的旧 callback，并在自己的状态更新前调用旧 callback。cleanup 时恢复进入 InputSystem 前的 cursor mode 和旧 callback，之后才销毁 window。

Dear ImGui 官方 GLFW backend 自动安装并 chain App callbacks，不在 App 再做同一事件的手工双转发；生命周期保持后安装先清理：

```text
Input callbacks install
    -> ImGui callbacks install and chain Input callbacks
    -> ImGui shutdown restores Input callbacks
    -> Input cleanup restores earlier callbacks
    -> destroy window
```

Render Debug 输入互斥在 App 映射处通过 `RenderDebugPanel::wantsMouse()` / `wantsKeyboard()` 查询 ImGui capture；捕获鼠标时 Camera pointer/scroll 为零并释放 cursor capture，捕获键盘时不产生移动/加速或 C 切换。F11 是独立的全局 RDC 操作。InputSystem 不因 UI capture 丢掉 down/release/focus 等原始事件；未来 Viewport hover/focus 仍属于完整 Editor 的策略。

## 验证清单

- 持续按住移动键时，`down` 每帧有效。
- 快速点击与 GLFW repeat 不会让 Camera mode 重复切换。
- 同帧 press/release 同时保留两个边沿。
- 多个 cursor/scroll callback 的 delta 会累计。
- 拖动开始、结束、失焦和恢复后 Camera 不跳变或继续移动。
- Free/Orbit 切换后 cursor capture 与 Camera 状态连续。
- None/MSAA/FXAA/TAA 与 None/SSAO/GTAO 组合切换、设备能力 fallback、resize 和资源清理无新增 Validation Layer 错误。
