# SSAO 与 GTAO

## 状态

- 当前状态：Not implemented
- 建议路径：先建立可验证 SSAO baseline，再实现或替换为 GTAO。
- 前置条件：稳定 depth、可用 normal、post-process/pass 输入管理。

## 学习目标

- 理解 ambient visibility 的屏幕空间近似。
- 理解 view-space reconstruction、sampling kernel、noise/rotation 和 bilateral filtering。
- 理解 SSAO 与 GTAO 的遮蔽估计、质量和性能差异。

## 输入输出

| 数据 | 约定 |
|---|---|
| depth | 明确 Vulkan depth range、projection 和 view position reconstruction |
| normal | 明确 world/view space、编码格式和采样精度 |
| noise/rotation | 控制采样方向分布，避免固定 pattern |
| AO output | 单通道 linear visibility，后续与 ambient/IBL 合成 |

## 实现阶段

1. 可视化 linear/view-space depth 和 normal。
2. 半分辨率 SSAO baseline，不包含 temporal accumulation。
3. bilateral blur，使用 depth/normal 防止跨边缘泄漏。
4. 检查 AO 应只调制间接 diffuse/适当的环境项，而不是直接光。
5. 对照 GTAO 公式与工业实现替换 horizon search/积分。
6. 评估 temporal filter、upsample 和 bent normal 等扩展。

## 验证场景

- 平面与墙角、球体接触、薄物体、远近尺度变化。
- 旋转 camera 时 pattern 是否稳定。
- AO radius、thickness 和 falloff 的极端值。
- depth discontinuity 处是否 halo/leak。
