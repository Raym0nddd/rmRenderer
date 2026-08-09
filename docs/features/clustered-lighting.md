# Clustered / Forward+ Lighting

## 状态

- 当前状态：Not implemented
- 关联里程碑：近期目标 6
- 当前实现：Forward fragment Shader 遍历固定容量的 directional、point、spot light arrays。
- 前置条件：稳定 light buffer、depth 输入、compute pass 与 profiling。

## 学习目标

- 理解 tiled、Forward+ 和 clustered lighting 的区别。
- 理解 screen tile、depth slice、light bounds 和 compact index list。
- 理解 GPU light culling 的同步、容量和 overflow 策略。

## 目标数据流

```text
camera + depth bounds + light bounds
    -> cluster grid
    -> compute light assignment
    -> cluster offset/count + light index list
    -> forward fragment selects cluster
    -> iterate only affecting lights
```

## Baseline 设计问题

- 2D tile + min/max depth，还是完整 3D logarithmic depth slices。
- cluster dimensions 与 screen resolution 的关系。
- point/spot light bounds 的 conservative intersection。
- 固定容量、prefix sum 或 append buffer 的选择。
- overflow 的检测、debug visualization 和 fallback。
- compute writes 到 fragment reads 的 barrier。

## 实现阶段

1. 保留当前 light loop 作为 correctness baseline。
2. 建立 cluster index debug visualization。
3. CPU 计算 cluster/light assignment，验证数学和 Shader 索引。
4. 替换为 compute assignment，并明确 SSBO ownership/sync。
5. 加入 overflow 统计、GPU timing 和大量光源场景。
6. 只有瓶颈明确后再研究更复杂的 compact list 和 async compute。

## 工业调研入口

- Filament Clustered Forward：物理光照和 cluster 系统集成。
- Godot clustered renderer：完整场景和阴影交互。
- The Forge/Donut 样例：compute culling 与高负载测试方式。
