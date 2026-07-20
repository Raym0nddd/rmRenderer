# <Rendering Bug> 诊断记录

## 现象与复现

- 画面/错误信息：
- 稳定复现步骤：
- GPU、driver、build：
- 最近相关改动：

## 问题分类

- [ ] 编译/链接
- [ ] Validation Layer
- [ ] 崩溃/GPU hang
- [ ] 画面错误
- [ ] 性能退化
- [ ] 资源加载/Shader 接口

## Frame 与资源路径

```text
producer -> resource/layout -> consumer
```

## 假设与证据

| 假设 | 支持证据 | 反证 | 验证实验 | 结果 |
|---|---|---|---|---|
|  |  |  |  |  |

## RenderDoc / Validation 检查

- Event/Pass：
- Pipeline state：
- Descriptor：
- Attachment/texture 内容：
- Barrier/layout：

## 根因与修复

- 根因：
- 修复点：
- 为什么有效：

## 回归验证

- [ ] 原场景恢复。
- [ ] 极端参数/边界场景。
- [ ] 无新增 Validation 错误。
- [ ] 无明显性能回退。
