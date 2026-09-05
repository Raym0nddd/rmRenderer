# Synchronization2 最佳实践设计

## 状态

- 实现状态：Proposed
- 定位：对现有 Vulkan 1.3 + Synchronization2 基线做系统化契约复查和后续多队列演进。
- 必须参考：[Khronos Vulkan Tutorial 总参考](../references/khronos-vulkan-tutorial.md) 的完整 “Synchronization 2”课程；API 正确性仍以 Vulkan Specification、Synchronization Validation 和实际 capture 为准。
- 当前代码事实：项目已使用 Dynamic Rendering 和 `pipelineBarrier2`；graphics/present 路径仍使用 legacy `SubmitInfo`、frame fence 与 WSI binary semaphore，`UploadManager` 每次提交后同步等待 transfer fence。

## 目标与非目标

### 目标

- 为每个 resource usage 明确 producer/consumer、queue、stage、access、layout、subresource 和所有权。
- 把 barrier、queue submission、frames-in-flight、deferred destruction 和 upload completion 统一为可审计契约。
- 在 correctness 稳定后评估 timeline semaphore、异步 upload/compute、barrier batching 和 queue overlap。
- 把 Synchronization Validation、RenderDoc/trace 和 GPU timestamp 纳入验收。

### 非目标

- 不为了“现代化”一次性替换全部 fence/binary semaphore。
- 不用 ALL_COMMANDS、全局 memory barrier 或 deviceWaitIdle 掩盖未知依赖。
- 不在没有独立 queue family、明确 workload 和 profiling 数据时强行启用 async compute/transfer。
- 不让 layout tracker 或 barrier helper 成为脱离真实 command order 的第二真相源。

## 统一资源使用契约

~~~text
producer usage
  queue/stage/access/layout/subresource
        -> execution dependency
        -> memory availability + visibility
        -> optional layout transition
        -> optional queue-family release/acquire
consumer usage
  queue/stage/access/layout/subresource
~~~

每个 pass/upload/present 边界至少记录：

| 字段 | 要求 |
|---|---|
| Resource | image/buffer、mip/layer/aspect 或 byte range |
| Producer | queue、pipeline stage、access、完成 submission value |
| Consumer | queue、pipeline stage、access |
| Image layout | old/new layout；只有内容确实可丢弃时才从 UNDEFINED 开始 |
| Queue ownership | concurrent sharing，或配对的 release/acquire 与 family indices |
| Lifetime | 最后一次 GPU 使用的完成条件、descriptor/非拥有 handle 刷新时机 |

Dynamic Rendering 不隐式完成 pass 外的 layout transition；attachment write 到 sampled/storage/transfer/present 的转换必须出现在明确边界。

## Primitive 使用策略

- WSI acquire/present 继续使用 Vulkan/平台要求兼容的 binary semaphore；timeline semaphore 不能被假定为 presentation binary 的直接替代品。
- frame fence 可以作为当前 CPU frame-slot 复用的清晰 baseline。只有完成值模型能同时简化 frame reuse、upload、跨队列依赖和 deferred deletion 时，才分阶段迁移。
- timeline semaphore 优先承担单调 submission completion value、跨 graphics/compute/transfer queue 依赖和精确资源退休值。
- 同一资源生命周期只能有一个明确的完成判据；迁移期间若 fence 与 timeline 并存，要规定各自域，不能用两个互相矛盾的“已完成”状态。
- CPU wait 只发生在复用有限 frame slot、读回结果或显式同步点；正常每帧不得调用 deviceWaitIdle。

## Barrier 与 queue ownership 规则

- stage/access 由实际 producer/consumer 推导；先正确，再用 capture/profiler 缩窄，不能凭感觉优化。
- image barrier 必须覆盖正确 aspect/mip/layer；buffer barrier 必须覆盖真实 byte range。
- 只有下一次写入会完全覆盖且旧内容不再需要时才允许 layout discard。
- 不同 queue family 的 exclusive resource 必须成对记录 release/acquire；若选择 concurrent sharing，要测量并记录其简单性与潜在成本。
- 可在同一 dependency point 批量提交独立 barriers，但“批量”不等于扩大 stage/access 或合并不相干的生命周期。
- layout tracking 由实际录制/提交路径更新；command buffer 丢弃、分支 pass、resize 和 external ownership change 都必须避免留下虚假状态。

## 分阶段实施

1. 建立同步清单：swapchain、HDR/depth、shadow、IBL、mipmap、upload、readback 和每个 per-frame buffer 的完整 usage transition。
2. 开启 Synchronization Validation，修复 VUID 和已知 hazards；为关键边界保存 RenderDoc/trace 证据。
3. 统一局部 barrier 构造输入，但保留显式 stage/access/layout；先不引入自动 Render Graph barrier generation。
4. 将 upload 从全局阻塞演进为 submission completion value + staging retirement；验证 descriptor 和非拥有 handle 只在安全点刷新。
5. 如确有多队列收益，再引入 timeline semaphore、queue ownership transfer 和 async compute/transfer。
6. 最后做 barrier batching、stage/access 缩窄和 overlap profiling；与 correctness baseline 对照。

## 验证矩阵

- Validation Layer + Synchronization Validation 无新增错误。
- 1/2/3 frames in flight、resize、minimize/restore、scene reload、AA/mode switch 均无资源过早复用。
- upload 后立即采样、mipmap 各 subresource、depth write 后采样、shadow write/read、HDR attachment 到 post-process、swapchain acquire/render/present 均有单独检查。
- 若启用多队列，覆盖同 family 与不同 family、独立/共享 queue、release/acquire 缺一侧的负例。
- timestamp/RenderDoc/厂商 profiler 证明优化确实减少 stall；仅“barrier 数量更少”不算性能结论。

## 风险

- 教程的“单一 timeline/master clock”是可选架构方向，不是所有引擎和 WSI 路径的普遍替代规则。
- 过度抽象 barrier 容易隐藏 subresource、queue ownership 和真实 producer；过度局部化又会遗漏跨 pass 生命周期。
- timeline value 分配、wait-before-signal、错误的 stage mask 和资源退休值都可能形成 GPU hang 或 use-after-free。
- async queue 可能因 ownership transfer、cache、queue contention 和更复杂调度而变慢，必须以目标硬件测量。

## 外部依据

- [Synchronization 2 课程](https://docs.vulkan.org/tutorial/latest/Synchronization/introduction.html)。
- [固定版本课程源码](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Synchronization)：dependency、barrier、timeline、frame、queue、validation 与 profiling 全部章节。
- [sync2_engine 附件源码](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/sync2_engine)：只作为教学接线参考，不直接复制其 Simple Engine 派生结构。
