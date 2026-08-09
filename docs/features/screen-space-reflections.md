# Hi-Z 与 Screen-Space Reflections

## 状态

- 当前状态：Proposed，尚未完成详细设计。
- 关联里程碑：近期目标 8。
- 当前代码事实：Renderer 已有 HDR、TAA motion/history 和部分模式下可采样的 depth，但没有通用 depth pyramid、reflection trace、hit confidence、reflection denoise 或 IBL fallback composite pass。

## 范围边界

- correctness baseline 是固定步长 SSR，用于验证 view-space reflection ray、screen projection、depth comparison、thickness 和边界退出。
- 质量阶段是 Hi-Z traversal/SSSR、roughness-aware sampling、hit confidence 和 spatial/temporal denoise。
- screen-space 未命中、屏幕外和被遮挡信息必须回退到现有 prefiltered environment IBL；首版不是完整场景反射方案。

路线顺序、验收项和验证场景只在 `docs/learning/roadmap.md` 目标 8 维护，本页不复制 checklist。

## 实现前设计门槛

开始代码修改前，使用 `$study-rendering-algorithm`；涉及共享 depth hierarchy、多个 compute pass、history 和 frame orchestration 时，同时使用 `$design-rendering-feature`。详细设计必须固定：

- depth convention、pyramid reduction 语义、format、mip views 和逐级 barrier。
- depth/normal/roughness/motion/HDR 的生产者、坐标空间、采样器和 layout。
- reflection hit、confidence、filtered history 与最终 composite 的 per-frame/temporal ownership。
- 与 AO linear-depth mip 的共享条件；只有数学含义、精度和生命周期一致时才共用资源。

外部入口：[AMD FidelityFX SSSR](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/stochastic-screen-space-reflections/)。
