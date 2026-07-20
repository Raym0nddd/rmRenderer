# Temporal Anti-Aliasing

## 状态

- 当前状态：Not implemented
- 前置条件：独立 HDR/post-process pass、motion vector、稳定 depth、history resource 管理。

## 学习目标

- 理解 camera jitter、motion vector、reprojection、history sampling 和 resolve。
- 理解 temporal accumulation 为什么产生 ghosting、shimmering 和 disocclusion 错误。
- 能区分算法质量问题与 history 资源生命周期/同步问题。

## 目标数据流

```text
jittered camera + current geometry
    -> current HDR color + depth + motion vectors
    -> reproject previous history
    -> validity/disocclusion test
    -> neighborhood clamp
    -> temporal resolve
    -> new history + displayed color
```

## 实现阶段

1. 加入可开关的 projection jitter，验证静态图像采样位置。
2. 输出 motion vector，并用 debug color 检查方向、单位和 jitter compensation。
3. 创建 ping-pong history images 和明确的 invalidation 条件。
4. 实现最简单的 reprojection + blend。
5. 加入 depth rejection、neighborhood clamp 和 responsive weighting。
6. 测试 camera cut、resize、快速移动、细小高亮和透明物体。

## 关键约定

- 明确 motion vector 是 current-to-previous 还是 previous-to-current。
- 明确 UV、NDC、pixel 单位和 Y 方向。
- current/previous jitter 必须进入矩阵和 motion 计算。
- resize、camera cut、场景重载和算法开关必须使 history 失效。
- history image 不能被仍在执行的 frame 覆盖。

## 工业调研入口

- Donut TAA pass：pass 输入和 history 组织。
- Filament/Godot temporal pipeline：完整 frame 集成。
- 原始论文/演讲：reprojection、clamp 和 reconstruction filter 的设计依据。
