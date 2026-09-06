# 输入与交互

## 状态

- 实现状态：Implemented
- 验证状态：build、运行和失焦行为检查 Pending
- 关联里程碑：`docs/learning/roadmap.md` 目标 2。
- 当前范围：单 GLFW window、键盘、鼠标、自由/轨道 Camera、AA/AO 测试开关和可选 RenderDoc capture 请求。

本文集中记录 rmRenderer 当前可用交互。以后增加 Editor、World 选择、调试视图或渲染设置交互时，应继续更新本文，避免快捷键散落在实现和 README 中。

## 当前交互

### 全局

| 输入 | 操作 |
|---|---|
| `C` | 在 Free Camera 与 Orbit Camera 之间切换 |
| `1` | 选择 `None` |
| `2` | 选择请求 4x 的 `MSAA`；不支持时由 Renderer fallback 到 `None` |
| `3` | 选择 `FXAA` |
| `4` | 选择 `TAA` |
| `G` | 按 `None -> SSAO -> GTAO -> None` 循环切换 AO；默认模式为 `GTAO` |
| `F11` | 仅 `RMRENDERER_ENABLE_RDC_DEBUG=1` 时请求一次 RenderDoc capture |

`C`、数字键、`G` 和 debug 构建中的 `F11` 使用当帧 `pressed` 边沿，只在一次物理按下时触发一次；GLFW key repeat 不会重复切换。数字键选择的 AA mode 已经处于 active 状态时，App 不调用 Renderer，因此不会重建 AA 资源或输出切换日志。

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
GLFW callbacks
    -> InputSystem pending state
    -> publish immutable InputState
    -> App::processInput()
        -> CameraControlInput
        -> Camera mode / AA / AO settings
        -> optional RenderDoc capture request
    -> ForwardRenderer::drawFrame()
```

- `App` 拥有 `InputSystem`、安装和恢复 GLFW callbacks，并完成当前硬编码交互映射。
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

未来 Dear ImGui GLFW backend 如果自动安装 callback，生命周期必须保持后安装先清理：

```text
Input callbacks install
    -> ImGui callbacks install and chain Input callbacks
    -> ImGui shutdown restores Input callbacks
    -> Input cleanup restores earlier callbacks
    -> destroy window
```

Editor 输入互斥将在 App 映射处根据 `io.WantCaptureMouse`、`io.WantCaptureKeyboard` 和 viewport hover/focus 进行简单 gating，不改变 InputSystem 的设备状态采集职责。

## 验证清单

- 持续按住移动键时，`down` 每帧有效。
- 快速点击与 GLFW repeat 不会让模式重复切换。
- 同帧 press/release 同时保留两个边沿。
- 多个 cursor/scroll callback 的 delta 会累计。
- 拖动开始、结束、失焦和恢复后 Camera 不跳变或继续移动。
- Free/Orbit 切换后 cursor capture 与 Camera 状态连续。
- None/MSAA/FXAA/TAA 与 None/SSAO/GTAO 组合切换、设备能力 fallback、resize 和资源清理无新增 Validation Layer 错误。
