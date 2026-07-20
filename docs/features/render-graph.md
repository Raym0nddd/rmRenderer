# Render Pass 封装与轻量 Render Graph

## 状态

- 当前状态：Proposed
- 当前实现：`ForwardRenderer::recordCmd` 直接录制 shadow、forward opaque、skybox 和 present transition。
- 近期目标：先建立清晰 pass 边界，再考虑自动依赖与 barrier。

## 学习目标

- 区分 frame orchestration、pass definition、pipeline state 和 scene draw input。
- 理解 Render Graph 如何从资源读写关系推导顺序、layout、barrier 和 lifetime。
- 理解 Granite/Godot 等完整实现中哪些机制适合小型原生 Vulkan Renderer。

## 目标与非目标

### 目标

- 让 `Renderer::drawFrame` 聚焦 acquire、frame fence、submit 和 present。
- 让 shadow、forward、skybox、post-process 具有显式输入输出和记录接口。
- 将 pipeline、pipeline layout、descriptor layout 和 bind-time 状态归到 pass/pipeline 层。
- 记录最小 pass dependency metadata。

### 非目标

- 第一阶段不实现完整资源别名、pass culling、async compute scheduler 或跨 API RHI。
- 不隐藏 Vulkan image layout、stage/access 和资源销毁责任。

## 目标数据流

```text
begin frame / acquire
    -> update per-frame resources
    -> shadow passes
    -> forward opaque pass
    -> skybox pass
    -> post-process pass
    -> transition to present
    -> submit / present
```

## 建议阶段

1. 提取只封装 pipeline state 和 command recording 的 pass 类，不改变资源所有权。
2. 为 pass 参数定义显式输入结构，避免从全局或 Renderer 隐式取数据。
3. 建立 resource usage 描述：resource、subresource、read/write、layout、stage/access。
4. 由 frame orchestrator 按固定顺序执行，并验证结果完全等价。
5. 再引入 dependency validation 和 barrier generation。
6. 只有出现真实需求后再考虑 transient lifetime、aliasing 和 async compute。

## 外部调研重点

- Khronos Vulkan-Samples：Synchronization2、dynamic rendering 和 multi-pass 样例。
- Granite `renderer/render_graph.*`：resource/pass 声明、barrier 与 aliasing。
- Godot RenderingDevice/renderer：设备抽象和 pass 系统边界。
- NVRHI：resource state tracking，但需要还原底层 Vulkan 语义。

实际实现前使用 `design-rendering-feature` 记录具体上游文件、版本和适配结论。

## 验证

- 重构前后相同场景截图和 RenderDoc event 顺序一致。
- 所有 pass debug label 保持稳定。
- Validation Layer 无新增 layout、lifetime、descriptor 错误。
- 能逐个禁用 pass，并观察预期中间结果。
- 用户能解释每个 pass 的输入、输出、所有者和同步边界。
