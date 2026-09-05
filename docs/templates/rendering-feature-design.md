# <Feature Name> 设计

## 状态

- 实现状态：Proposed / In Progress / Implemented
- 验证状态：逐项列出检查结果、日期或 revision；未执行项明确写 Pending
- 学习状态（可选）：Not reviewed / Explained / Understanding checked
- 负责人：
- 关联里程碑：

## 学习目标

- 需要掌握的算法或工程概念：
- 完成后应能够解释的问题：

## 目标与非目标

### 目标

- `<目标>`

### 非目标

- `<非目标>`

## 当前代码与约束

- 入口模块：
- 当前数据流：
- Vulkan 版本/扩展：
- 已知限制：

## 外部参考与本项目适配

| 来源与具体位置 | 借鉴内容 | 不采用内容 | rmRenderer 适配 |
|---|---|---|---|
|  |  |  |  |

## 设计

### 数据流

```text
producer
    -> resource
    -> pass
    -> consumer
```

### 模块职责与接口

| 模块 | 职责 | 输入 | 输出 |
|---|---|---|---|
|  |  |  |  |

### 资源、同步与生命周期

| 资源 | 所有者 | 创建/销毁 | 生产者 | 消费者 | Layout/同步 |
|---|---|---|---|---|---|
|  |  |  |  |  |  |

### Descriptor、Pipeline 与 Shader 影响

- Set/binding：
- Push constant：
- CPU/GPU struct：
- Format/sampler/mipmap：

## 分阶段实现

1. Baseline：
2. 可视化与正确性验证：
3. 质量改进：
4. 性能优化：

## 验证

| 检查 | 状态 | 证据/revision |
|---|---|---|
| Shader/C++ build | Pending / Passed / Failed / Not applicable |  |
| Validation Layer | Pending / Passed / Failed / Not applicable |  |
| RenderDoc/中间输出 | Pending / Passed / Failed / Not applicable |  |
| 视觉基线 | Pending / Passed / Failed / Not applicable |  |
| 性能指标 | Pending / Passed / Failed / Not applicable |  |

## 风险与待确认取舍

- `<风险或取舍>`

## 可选理解检查点

- `<完成后应能解释的问题>`
