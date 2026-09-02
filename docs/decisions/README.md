# 架构决策记录

本目录保存会长期约束 rmRenderer 设计和实现方式的 Architecture Decision Record（ADR）。当前架构事实以 `docs/architecture/` 为准；feature 的目标、阶段和未实现内容写入 `docs/features/`。

## 状态

- `Proposed`：方案仍在评审，不能视为项目约束。
- `Accepted`：方案已经接受，后续实现应遵守其边界。
- `Superseded`：决策被新的 ADR 替代；保留原文和替代关系，不删除历史。

实现落地后更新 ADR 的“当前落实”部分，不把原始背景改写成仿佛从未存在过。若实现与 Accepted 决策冲突，应新增或明确 superseding ADR。

## 当前决策

| ADR | 状态 | 约束 |
|---|---|---|
| [ADR-0001：Pass 拥有其 Pipeline State](0001-pass-owned-pipeline-state.md) | Accepted | Pass 持有 pipeline/layout/descriptor；Renderer 显式编排资源和同步 |
| [ADR-0002：保持资源转换显式可追踪](0002-explicit-resource-transitions.md) | Accepted | barrier、layout、stage/access 和所有权保持可观察 |

## 维护要求

- 使用递增四位编号和简短文件名。
- 至少记录状态、日期、背景、决定、边界或后果、当前落实和重新评估条件。
- 接受或替代决策时同步更新本索引。
- 只记录具有长期架构约束的取舍；局部实现说明留在代码或对应 feature 文档。
