# 透明渲染与 Weighted Blended OIT

## 状态

- 当前状态：Proposed，尚未完成详细设计。
- 关联里程碑：近期目标 7。
- 当前代码事实：glTF loader 和 material table 尚未形成 `OPAQUE / MASK / BLEND` 运行时分类；现有 graphics pipelines 均关闭 color blending，也没有透明 render queue 或透明专用 pass。

## 范围边界

- correctness baseline 是 glTF alpha mode、alpha cutoff、back-to-front sorted alpha blend 和一致的 depth/shadow policy。
- 质量阶段是使用有界 accumulation/revealage attachments 的 Weighted Blended OIT，以及 tone mapping/TAA 前的 HDR composite。
- 首版不承诺精确 per-pixel 排序、PPLL、折射、多层介质、colored transmission 或透明阴影。

路线顺序、验收项和验证场景只在 `docs/learning/roadmap.md` 目标 7 维护，本页不复制 checklist。

## 实现前设计门槛

开始代码修改前，使用 `$study-rendering-algorithm`；如果新增透明 pass、MRT/composite、TAA reactive 数据或大幅改变 frame orchestration，同时使用 `$design-rendering-feature`。详细设计必须固定：

- opaque/skybox/transparent/TAA/tone-mapping 的 pass 顺序。
- accumulation、revealage 和 HDR input/output 的 format、blend equation、sampler 与 layout。
- attachment/descriptor 的 per-frame 所有权、resize、barrier 和销毁责任。
- MASK/BLEND material 对 depth write、shadow caster、motion 和 history rejection 的影响。

外部入口：[Weighted Blended Order-Independent Transparency](https://jcgt.org/published/0002/02/09/)。
