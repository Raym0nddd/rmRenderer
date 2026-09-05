# 阴影质量升级

## 状态

- 实现状态：Proposed，尚未完成详细设计。
- 关联里程碑：近期目标 9。
- 当前代码事实：directional 和 spot shadow 使用 3x3 PCF，point shadow 尚无 PCF；已有 Stable CSM、point cubemap、spot 2D shadow image 和显式 shadow resource 生命周期。

## 范围边界

- correctness/quality baseline 是 directional CSM cascade blend，以及 directional/spot PCSS blocker search、penumbra estimate 和 filtering。
- EVSM 仅作为 PCSS 完成并有性能数据后的可选对照，不与 PCSS 同时作为首版完成条件。
- point-light soft shadow、Virtual Shadow Maps、screen-space contact shadow 和 ray-traced shadow 分别后置，不在本目标中隐式扩展。

路线顺序、验收项和验证场景只在 `docs/learning/roadmap.md` 目标 9 维护，本页不复制 checklist。

## 实现前设计门槛

开始代码修改前，使用 `$study-rendering-algorithm`；如果改变 shadow image format、增加 blur/mipmap pass 或重构 `ShadowResources`/`ShadowPass`，同时使用 `$design-rendering-feature`。详细设计必须固定：

- blocker depth、receiver depth、light size、filter radius 与 bias 的坐标空间和单位。
- depth compare sampler、manual compare、format、mipmap 和 image layout 假设。
- cascade overlap、PCSS 临时资源或 EVSM moment/blur 资源的所有权、同步和生命周期。
- 当前 PCF fallback、unsupported format/capability 行为和逐光源性能预算。

外部入口：[NVIDIA GPU Gems 3：Summed-Area Variance Shadow Maps](https://developer.nvidia.com/gpugems/gpugems3/part-ii-light-and-shadows/chapter-8-summed-area-variance-shadow-maps)。
