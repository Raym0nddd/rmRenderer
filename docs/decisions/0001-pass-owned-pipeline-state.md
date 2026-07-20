# ADR-0001: Pass 拥有其 Pipeline State

- 状态：Proposed
- 日期：2026-07-17
- 相关 Feature：`docs/features/render-graph.md`

## 背景

当前 `ForwardRenderer` 同时创建 forward/skybox pipeline、descriptor layout、render targets，并录制所有 pass。随着 post-process、AO、TAA 等 pass 增加，集中式 Renderer 会扩大职责并隐藏 pass 的真实依赖。

## 候选方案

### 保持 Renderer 集中管理

- 优点：代码路径直接，当前规模实现简单。
- 缺点：新增 pass 会继续扩大 setup/record/cleanup，pipeline 与资源边界不清晰。

### Pass 拥有 Pipeline State

- 优点：pipeline、layout、descriptor 和 command recording 责任集中；便于独立验证和未来 dependency metadata。
- 缺点：需要设计显式 pass 输入，避免把 Renderer 全部状态转移成隐藏依赖。

## 建议决定

逐步让每个 pass 或紧密关联的 pipeline 模块拥有其 shader modules、descriptor set layout、pipeline layout 和 pipeline。Render target 可由 frame/resource 层拥有，但必须通过显式参数传给 pass。

## 边界

- 第一阶段不引入统一基类或大型 pass registry。
- 只有出现真实复用时才抽取公共 pipeline builder。
- 资源 layout 和 barrier 仍在 pass 边界显式可见。

## 重新评估条件

当 pass 数量、pipeline variants、异步队列或 transient resources 使手工编排难以验证时，评估更完整的 Render Graph。
