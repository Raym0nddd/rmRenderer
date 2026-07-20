# ADR-0002: 保持资源转换显式可追踪

- 状态：Accepted
- 日期：2026-07-17
- 相关 Feature：全部多 pass 与资源系统

## 背景

Render Graph、RHI 或 state tracker 可以自动生成 barrier，但 rmRenderer 同时承担 Vulkan 学习目标。如果自动化只暴露一个模糊的“使用资源”接口，学习者和 AI 都难以追踪真实 stage/access/layout 和所有权。

## 决定

允许逐步引入基于 usage declaration 的 barrier 生成，但每个 pass 必须仍能声明和查看：

- 读写类型与 subresource。
- 所需 image layout。
- producer/consumer stage 与 access。
- queue family/ownership（如果涉及）。
- 资源创建、复用和销毁责任。

自动系统的生成结果必须可调试、可输出，且允许与手写 baseline 对照。

## 后果

- 初期代码会比完全隐藏状态的抽象更显式。
- 新增 pass 需要补充完整 usage metadata。
- Validation、RenderDoc 和文档能够对照同一套资源语义。

## 重新评估条件

如果未来形成成熟且可视化的 Render Graph compiler，可以减少手写 barrier；但不能移除对生成结果的观察能力。
