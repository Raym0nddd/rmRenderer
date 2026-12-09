# Render Validation 与参考渲染设计

## 状态

- 实现状态：Proposed
- 关联里程碑：近期目标 12
- 目标：用确定性输入、可解释 AOV 和量化误差验证渲染算法，不把“画面看起来相近”当作唯一证据。
- 阶段 1 的 [Verify CLI](../../verify/README.md) 支持在 Blender EEVEE 和 Filament 中直接打开 glTF，以及按 case 显式的相机和投影出最终颜色图。下面的 AOV 与 Mitsuba 方案作为后续算法验证候选。
- 阶段 2 的共享 case 支持屏幕空间反射和关闭 AA。预设固定缺省行为及各后端的实现映射，运行记录保存解析和读回结果。参见 [Verify 渲染设置](../../verify/README.md#渲染设置)。

## 验证边界

Render Validation 分为三层：

1. 自身回归：同一 rmRenderer 配置与已批准 baseline 比较，发现非预期变化。
2. 解析/单元场景：对 constant color、Lambert、normal、depth 等可推导结果比较。
3. 外部参考：把受控场景映射到权威开源 renderer，比较共同定义的物理量。

外部参考不能替代 Validation Layer、RenderDoc 和 GPU interface 检查。不同 BRDF、IBL 卷积、shadow filter、tone mapper、采样器和浮点实现会产生合理差异，因此先对齐契约，再设阈值。

## 推荐参考与适配

首选候选为 [Mitsuba 3 integrator/AOV 文档](https://mitsuba.readthedocs.io/en/stable/src/generated/plugins_integrators.html)（stable，访问于 2026-07-26）：

- path/direct integrator 能为受控光照提供高采样参考。
- HDR/EXR 与 AOV integrator 可输出 color、albedo、depth、position 和 normal。
- 不直接复制其 XML scene 作为 rmRenderer 存档格式；由独立 adapter 从 validation scene schema 生成 Mitsuba scene。
- 首版只覆盖双方能够精确对齐的 geometry、camera、point/directional light 和简单材质，不宣称任意 glTF PBR 场景完全等价。

后续可增加 Khronos glTF Sample Viewer 或 Filament 作为实时 glTF PBR 语义对照，但它们与 Mitsuba 解决的问题不同，不共享一套默认容差。

## Canonical Scene 契约

```text
validation scene.json
    -> rmRenderer adapter -> linear EXR + AOV
    -> reference adapter  -> linear EXR + AOV
    -> alignment/preflight
    -> metric + heatmap + report
```

固定记录：

- scene schema version、asset hash、camera transform/FOV/near/far。
- resolution、sample position/jitter、random seed。
- geometry transform、material 参数、light type/intensity/unit 和 environment。
- linear RGB working space、exposure、tone mapping 状态、alpha/background 约定。
- renderer revision、reference renderer version、GPU/driver 和运行参数。

Baseline 优先比较 tone mapping 前的线性 float EXR。只有在比较最终显示输出时才应用共同 tone mapper，并可额外计算感知色差。

## 输出与指标

| 输出 | 目的 |
|---|---|
| candidate/reference EXR | 保存原始线性数据 |
| absolute/relative heatmap | 定位空间误差 |
| validity/object mask | 排除背景、未覆盖或未对齐像素 |
| normal/depth/albedo AOV | 判断误差来自几何、材质还是光照 |
| JSON report | 供本地或 CI 读取 |

首版指标：

- 每通道与 RGB aggregate MAE、RMSE。
- P50/P95/P99 与最大绝对误差。
- 最大误差的 `(x, y)`、candidate/reference 值。
- 超过 absolute/relative threshold 的像素数量与比例。

HDR 接近零值时 relative error 不稳定，使用带 epsilon 的相对误差并同时报告 absolute error。随机 reference output 先以足够 sample 收敛并冻结结果，不要求每次在线重算。

## Pass/Shader 输出路径

- 增加 offscreen capture mode，直接保存选定 pass 的 linear attachment。
- capture 的 copy/readback buffer 由 validation runner 持有，在对应 frame fence 完成后读取。
- image 从 producer layout 转到 `eTransferSrcOptimal`，copy 后恢复后续 consumer 需要的 layout。
- row pitch、channel order、float/half conversion 和图像 Y 方向必须写入报告。
- validation capture 不进入正常交互 frame 的性能样本。

## 分阶段实现与验证

1. Constant/gradient offscreen capture，验证 EXR 写入、方向和通道。
2. rmRenderer 自身 baseline + heatmap/metric CLI。
3. normal/depth/albedo AOV 和解析场景。
4. Mitsuba direct-lighting adapter：平面、球、单灯、无纹理材质。
5. 扩展 metallic-roughness、environment/IBL，并为无法对齐项记录明确 mask/容差。
6. 在结果稳定后接入自动化；reference 更新必须人工确认并记录原因。

## 风险与待确认

- Mitsuba 与实时 glTF renderer 的材质、光源单位和 environment filtering 不天然等价，adapter 是主要风险。
- TAA、FXAA、MSAA、shadow filtering 等采样/图像空间算法应先做自身回归；固定 AA mode、MSAA sample count 与相机序列，不直接用 path-traced pixel equality 判定。
- CI 是否具备稳定 Vulkan GPU/driver 尚未确定；首版应先支持本地离线 runner。
