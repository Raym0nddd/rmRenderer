# 透明渲染与 Order-Independent Transparency

## 状态

- 实现状态：阶段 0～3 为 Implemented（代码接入）；阶段 4 及之后仍为 Proposed。2026-10-07 已接入 WBOIT，覆盖 None/FXAA/TAA/MSAA 2x/4x；构建、Validation Layer、RenderDoc、视觉和性能验收均 Pending。
- 2026-10-14：PPLL single-sample 与 Coverage-mask MSAA 2x/4x 已接入，使用逐 sample Resolve + Blend；详见 [PPLL 首版](transparency-ppll.md)，全部 GPU/构建验收 Pending。
- 2026-10-08 计划调整：下一步实现 PPLL 高质量 reference；取消 Depth Peeling / Dual Depth Peeling 的实现计划，仅保留算法背景对照。
- 关联里程碑：近期目标 7。
- 本页职责：记录透明渲染的算法选择、rmRenderer 集成约束、分阶段实现顺序、验证方法和该 feature 专用外部依据。
- 路线图仍由 [`docs/learning/roadmap.md`](../learning/roadmap.md) 维护；本页负责给出目标 7 的可执行技术设计，不复制全局里程碑 checklist。

## 学习目标

完成该 feature 后，应能够解释并验证：

1. glTF 的 `OPAQUE / MASK / BLEND` 是覆盖率语义，不等同于玻璃的物理透射。
2. 排序 Alpha Blend、Weighted Blended OIT（WBOIT）、Depth Peeling、Moment-Based OIT（MBOIT）和 Per-Pixel Linked List（PPLL）分别用什么信息近似或恢复每像素片元顺序。
3. 透明几何为何通常读取不透明深度但不写深度，以及它如何影响阴影、AO、TAA、MSAA 和 HDR 合成。
4. 有界显存算法与精确排序算法之间的质量、性能、能力要求和溢出行为差异。
5. Vulkan 中多 render target blending、storage image/SSBO 原子操作、fragment interlock、attachment 生命周期与 Synchronization2 的具体契约。

## 范围与术语

### 当前实现阶段目标

- 完整导入并执行 glTF `alphaMode`、`alphaCutoff` 和 `doubleSided`。
- 先建立正确、可对照的 back-to-front premultiplied Alpha Blend 基线。
- 建立按 submesh 展平的 draw list，并将 opaque/masked 的状态分桶与 transparent 的全局排序分开。
- 在 TAA 前输出透明覆盖 reactive mask；让 attachment、descriptor、layout 和 resize 生命周期显式可追踪。
- WBOIT gather/composite、debug views、提交顺序/权重对照和解析测试区域已接入；PPLL 已接入以提供层次参考（待验证），GPU profiler 留在后续阶段。

### 暂不纳入首版验收

- 精确、无界的每像素片元排序。
- 折射、色散、厚度、多层介质和 colored transmission。
- 半透明阴影、deep opacity map 或体积阴影。
- 透明物体的完整多层 motion vector。
- 将 PPLL、fragment interlock 或 stochastic transparency 作为默认产品路径。

### Coverage 与 transmission 必须分开

glTF 基础材质中的 Alpha 表示表面覆盖率：

- `OPAQUE`：忽略 Alpha，表面完全覆盖。
- `MASK`：用 `alphaCutoff` 二值保留或丢弃片元。
- `BLEND`：Alpha 参与覆盖率混合。

`KHR_materials_transmission` 才描述光穿过介质的物理透射。一个材质可以保持 `OPAQUE` coverage，同时具有 transmission。WBOIT 解决的是多个覆盖片元的合成顺序近似，不会自动提供折射、厚度吸收或多层介质传播。

## 当前代码事实与约束

截至 2026-10-07 当前工作区实现（未编译/运行验证）：

- `PBRMaterial` 与 96-byte GPU material table 已包含 `alphaMode`、`alphaCutoff`、`doubleSided`；glTF loader 显式映射 `OPAQUE / MASK / BLEND`。
- `buildSceneDrawLists` 每帧按 submesh 展平 `SceneDrawItem`。opaque/masked 分为 one-sided 与 double-sided bucket；Sorted transparent 使用变换到 view space 的 submesh AABB 最远深度执行全局 back-to-front 排序，并以稳定序号消除相同深度抖动。transparent 不按 double-sided 二次分桶，以免破坏混合顺序；只在已排序序列中按需切换动态 cull。
- `ForwardLightingPass` 拥有 opaque、mask、sorted transparent 与按 active mode 创建的 weighted transparent pipeline；render domain 用 specialization constant 区分，cull mode 使用 Vulkan 1.3 extended dynamic state，避免为单双面复制 pipeline。
- transparent shader 输出 premultiplied scene-linear HDR，blend 使用 `ONE / ONE_MINUS_SRC_ALPHA`，读取 opaque depth 且关闭 depth write。
- `MASK` 的 base-color Alpha/cutoff 由共享 `material_alpha.glsl` 在 Forward、DepthNormalPrepass 和 Shadow 中一致执行；BLEND 不进入 depth/normal 与 shadow draw lists。
- Depth/normal 的 opaque/masked pipeline 共用 `depth_normal_prepass.frag`，以 `MASKED_PASS` specialization constant（id 0，0/1）选择 Alpha cutoff；两条 pipeline 都绑定共享 material set，但 opaque 分支不执行材质采样。
- Sorted + TAA 模式在 opaque+skybox 后开启独立 transparent scope，load HDR、只读 opaque depth、清零并写 reactive mask；reactive attachment 使用与 HDR 相同的 premultiplied blend，累积为 `1 - Π(1 - alpha)`，因此不要求 `independentBlend`。TAA 采样该 mask 并降低局部 history weight。
- Sorted + None/FXAA/MSAA 模式在主 scene scope 末尾执行 sorted transparent；MSAA 因此沿用相同 sample count 并随 scene color inline resolve。
- 当前材质 descriptor layout/pool/set 由 `ForwardRenderer` 持有，并把非拥有 layout/set 传给 lighting、masked depth/shadow；没有引入独立材质系统或 `SceneMaterialBindings`。
- native HDR 为 `R16G16B16A16_SFLOAT`；depth 为 `D32_SFLOAT`；motion 为 `R16G16_SFLOAT`。
- reactive mask 优先 `R8_UNORM`，缺失 blend/sample 支持时回退 `R16_SFLOAT`；没有候选格式时 TAA 回退 None。
- 设备创建按支持情况启用 optional independentBlend/sampleRateShading，并暴露实际 enabled 状态；未增加 fragment atomics、interlock 或新扩展。
- WBOIT 跳过透明排序，使用逐帧 accum/reveal gather 和独立 OitCompositePass；MSAA 逐 sample 合成后才 resolve；TAA reactive 直接写 coverage。AA/透明请求共同解析，能力不足回退 Sorted 并记录原因。
- PPLL Gather 复用 PBR，共享颜色/深度与 post-depth sample mask；Resolve 逐 sample 混入 MSAA HDR 后 hardware resolve，TAA reactive 输出 coverage。启用 optional fragmentStoresAndAtomics/post-depth-coverage；失败回退 Sorted。
- renderer 使用 graphics queue、dynamic rendering 和显式 Synchronization2；当前没有 render graph。

实现同时维护材质语义、draw queue、depth/shadow policy、frame orchestration 和逐帧资源生命周期。

## 核心数据流

```text
glTF material
    │ alphaMode / cutoff / doubleSided
    ▼
CPU material table + submesh-level draw classification
    ├── OPAQUE ───────────────┐
    ├── MASK ── alpha test ───┤── opaque HDR + opaque depth
    └── BLEND ────────────────┘              │
                 │                            │ depth test, no depth write
                 ├── Sorted Alpha Blend ──────┤
                 └── WBOIT gather             │
                       ├── accumulation        │
                       └── revealage           │
                              │ barrier        │
                              ▼                │
                         HDR composite ◄───────┘
                              │
                     TAA + reactive mask
                              │
                         tone mapping
```

分类粒度必须是 submesh/material，而不是整个 model。透明 draw item 至少保留 geometry、material、transform、对象/实例标识和用于排序的变换后 bounds depth。排序键需要稳定的 tie-breaker，避免相机轻微移动造成 draw order 抖动。

## Alpha 与合成约定

### Premultiplied Alpha 基线

透明颜色在输出前使用 premultiplied Alpha：

```text
Csrc,premul = alpha * Csrc
Cout        = Csrc,premul + (1 - alpha) * Cdst
alphaOut    = alpha + (1 - alpha) * alphaDst
```

对应 blend factor 为 color `ONE / ONE_MINUS_SRC_ALPHA`。不要同时在 shader 和 blend state 中重复乘 Alpha。

材质还需要明确以下两种不同艺术语义：

- transparency：Alpha 主要缩放 diffuse/coverage，镜面反射可保持能量。
- fade：Alpha 缩放整个最终光照，用于物体淡入淡出。

首版可先实现 coverage transparency，但必须在材质 flag 或 shader contract 中保留区分，不能靠隐含约定混用。

### MASK policy

- `OPAQUE`：depth test/write 开启，忽略材质 Alpha。
- `MASK`：forward、depth/normal prepass 和 shadow 中使用同一 Alpha 采样与 cutoff；depth test/write 开启。
- `BLEND`：读取不透明 depth，depth test 开启、depth write 关闭；首版不写 AO depth/normal，也不投射半透明阴影。
- `doubleSided` 必须同时影响正向与阴影 culling。当前 forward 全部不裁剪而 shadow back-face cull 的状态不能作为最终策略。

## 主流算法与项目优先级

| 算法 | 顺序/内存特性 | 优点 | 主要缺陷与 Vulkan 要求 | rmRenderer 定位 |
| --- | --- | --- | --- | --- |
| Back-to-front Alpha Blend | 对 draw order 敏感；常量额外显存 | 最简单、可作为正确性基线；普通玻璃层数少时效果直接 | 物体级排序无法解决自相交和交叉三角形；排序有 CPU 成本 | **第一阶段必须实现** |
| Alpha-to-Coverage | MSAA sample coverage | 适合树叶、栅栏等 `MASK` 边缘；无需透明排序 | 仅在 MSAA 下有效；不是玻璃混合；噪声/样本数相关 | **MSAA 配套项** |
| Alpha Hash / stochastic coverage | 空间或时域随机覆盖 | 适合头发、植被等高深度复杂度素材 | 会产生噪声/闪烁，依赖 TAA；不等价于物理透射 | **可选 coverage 路径** |
| Weighted Blended OIT | 近似顺序无关；常量显存 | 单次 geometry gather、成本稳定，适合粒子和大量薄透明层 | 高 Alpha、强烈颜色变化和深度相近/交错时可能失真；需要 MRT 独立 blending 或双 gather fallback | **默认 OIT 路径** |
| Depth Peeling | 按层精确；每层一个或多个 pass | 可生成有限层 ground truth，容易解释和调试 | pass 数随可见层数增长，带宽与同步昂贵 | **仅背景对照，取消实现计划** |
| Dual Depth Peeling | 每轮同时剥离最近和最远层 | 相比单向 peeling 约减少一半 geometry 轮次 | MRT/min-max blending 复杂，early-Z 收益有限 | **仅背景对照，取消实现计划** |
| Moment-Based OIT | 固定数量 moments；常量显存 | 高深度复杂度下比 WBOIT 更稳，可扩展到透明阴影 | 重建有数值稳定性和 ringing/leaking 风险；格式/参数选择复杂 | **WBOIT 后的质量升级候选** |
| PPLL / A-buffer | 保存每像素片元节点；完整保留并排序时精确 | 可按深度排序后逐层合成，提供 WBOIT 质量参考 | 高显存、随机访存、原子竞争和 overflow；需 `fragmentStoresAndAtomics` | **已接入的高质量 reference，待验证** |
| Fixed K-buffer / MLAB / AOIT | 每像素保存固定 K 个压缩层 | 内存有界，质量可优于 WBOIT | 依赖有序片元访问或复杂原子协议；通常需 `VK_EXT_fragment_shader_interlock` 一类能力 | **能力门控研究项** |
| Stochastic Transparency | sample mask 统计收敛；固定显存 | 理论上可在时间/样本上逼近正确覆盖 | 低样本噪声明显，强依赖 MSAA/TAA，透明运动历史难处理 | **仅在明确头发/粒子需求后评估** |

当前批次已接入 Sorted Blend、WBOIT 和 PPLL（均覆盖 MSAA，待验证）；PPLL 的详细实现契约见 [PPLL 首版](transparency-ppll.md)，优先正确性与质量对照，不以性能或显存优化为首要目标。Alpha-to-Coverage、MBOIT 和 interlock 系列继续保持候选；Depth Peeling / Dual Depth Peeling 不再安排实现。

## 分阶段实施设计

### 阶段 0：材质语义与 draw queue

1. 在 CPU 材质和 GPU material table 增加：
   - `AlphaMode { Opaque, Mask, Blend }`
   - `alphaCutoff`，glTF 默认值 0.5
   - `doubleSided`
   - 必要时增加 transparency/fade 语义 flag
2. glTF loader 显式导入上述字段，并保持 C++/GLSL buffer layout 一致。
3. 将 draw item 按 submesh/material 分类成 opaque、masked 和 transparent；只有 transparent queue 每帧按 view-space depth 由远到近稳定排序。
4. `MASK` 在 forward、depth/normal 和 shadow 使用同一 Alpha 测试函数与纹理通道。
5. 增加 Alpha mode、cutoff、double-sided 和 queue 分类 debug view。

阶段 0 的完成条件是材质语义正确，而不是画面“看起来像透明”。

### 阶段 1：Sorted Premultiplied Alpha Blend

- 在 opaque + skybox 完成后、HDR 转为 sampled image 前插入 transparent lighting。
- 使用 opaque depth 做 depth test，禁止 depth write。
- 对透明 draw queue 使用 back-to-front 顺序和 premultiplied blend。
- 透明 shader 复用 forward lighting/IBL/shadow 的输入语义，但输出 Alpha 不再固定为 1。
- 凸壳、头发或双面薄片可按材质提供可选策略：depth prepass、背面后正面双 pass，或普通双面绘制；不能假设一种策略适合全部透明物体。
- 首版透明物体不参与 AO，也不写 opaque motion/depth；这一限制需在 UI/debug 信息中可见。

该路径既是低复杂度 fallback，也是 WBOIT、MBOIT、PPLL 的视觉对照。

### 阶段 2：Weighted Blended OIT

文件级设计与当前接口见 [Weighted Blended OIT 首版设计（含 MSAA）](transparency-wboit.md)。2026-10-07 用户确认后已接入首版代码，覆盖 None/FXAA/TAA/MSAA；revealage R16 优先，能力缺失时 R8；MSAA 多采样 gather、逐 sample composite 后最终 HDR resolve。验证结果见该页，尚未编译或运行。

#### 数学与 blend contract

对每个透明片元，使用可配置的正权重 `w(alpha, z)`：

```text
accum.rgb += Cpremul * w
accum.a   += alpha   * w
revealage *= 1 - alpha

Cavg       = accum.rgb / max(accum.a, epsilon)
coverage   = 1 - revealage
Cout       = Cavg * coverage + Chdr * revealage
```

权重函数影响层间颜色偏好和数值范围，必须：

- 明确输入深度为 Vulkan `[0, 1]`，并与当前 regular-Z / `LESS` 约定一致。
- 作为可调参数和 debug 输出暴露，不把论文或 sample 常数无条件硬编码为通用真值。
- 校验 CPU 参数、限制正权重并保护极小分母；这不保证任意 HDR/层数下 FP16 不溢出。composite 对 Inf/NaN 输出紫色诊断，后续再按目标负载调整精度。

#### 资源

每个 active WBOIT in-flight frame 拥有：

| 资源 | 首选格式 | Clear | 用途 |
| --- | --- | --- | --- |
| `oitAccumulation` | `R16G16B16A16_SFLOAT` | `(0, 0, 0, 0)` | 加和 weighted premultiplied color 与 weighted Alpha |
| `oitRevealage` | `R16_SFLOAT`；能力缺失时 `R8_UNORM` | `1` | 累乘透过率 |
| `transparentReactiveMask` | `R8_UNORM` 或现有兼容单通道格式 | `0` | 向 TAA 标记透明覆盖变化 |

创建前必须查询候选格式的 `COLOR_ATTACHMENT` 与 `COLOR_ATTACHMENT_BLEND` 支持。不能仅因为格式可创建就假设可用于 blend attachment。

#### Pass 与 blend state

1. WBOIT gather：绑定 accum/reveal 两个 color attachments；读取 opaque depth，depth test 开启、depth write 关闭。
2. accumulation attachment：additive blending，`ONE / ONE`。
3. revealage attachment：乘法透过率，vec4(alpha) 输出、R write、ZERO / ONE_MINUS_SRC_COLOR。
4. composite：fullscreen pass 采样 accum/reveal，以 premultiplied 方式 LOAD/blend HDR；MSAA 为逐 sample 混入 multisample HDR，再 resolve 到 native HDR。
5. transparent reactive mask 可由 `1 - revealage` 生成，供后续 TAA 使用。

两个 MRT 使用不同 blend state，因此必须检查并启用 `independentBlend`。不支持时当前实现回退 Sorted Blend，并报告原因；未实现双 gather fallback。

不允许静默使用错误的统一 blend state。

#### Dynamic rendering 适配

外部 sample 若使用 render pass/subpass input attachment，只能借鉴数据流和 blend contract。rmRenderer 当前采用 dynamic rendering，结束 gather 后显式 barrier，再让 composite 通过 sampled image 读取 accum/reveal；不要为了照抄 sample 强行引入旧式 subpass 架构。

### 阶段 3：PPLL 高质量参考实现

目标是为 Sorted、WBOIT 和后续近似算法提供高质量 reference，用于相交几何、算法回归和 WBOIT 权重比较。保留现有表面 PBR、Alpha coverage 与线性 HDR 语义；精确性仅指该 Alpha Blend 模型内的分层合成，不包含折射或物理 transmission。该阶段替代原有限层 Depth Peeling 计划，单向与双向 Peeling 均不实现。

典型资源为 `R32_UINT` head-pointer storage image、全局 atomic counter、SSBO node pool 和 overflow counter；resolve pass 按每像素链表收集、排序并合成。

- 每帧初始化 head pointers 与 counters；Gather 仅保存通过 opaque depth test 的透明片元，不写 opaque depth。
- Gather 保留各片元颜色、Alpha、depth 和 next；Resolve 按深度排序，以标准预乘 Alpha Blend 逐层合成至 HDR，不使用 WBOIT 加权平均。
- 2026-10-14 已接入 FP32 32-byte nodes、逐帧 head/status/pool/counters/readback，None/FXAA/TAA 与 Coverage-mask MSAA 2x/4x；默认 sort=64、traversal=1024，超限明确标记参考无效；全部编译/GPU 验收 Pending。接口和生命周期见 [PPLL 首版](transparency-ppll.md)。

当前每节点 32 bytes；以 1920×1080、平均 8 个节点粗估，未裁剪 node pool 约为 506.25 MiB/frame；实际默认硬预算为 256 MiB/frame，尚未包含 head image、counter 和对齐开销。该估算用于容量可观察性，不作为首版压缩目标；reference 仍必须：

- 检查并启用 `fragmentStoresAndAtomics`。
- 用深度复杂度预算显式计算容量，而不是固定“足够大”的 buffer。
- 记录 node pool overflow、每像素链长及排序/遍历容量不足，提供 debug heatmap；发生任何丢层或截断时明确标记 reference 无效，不能把近似 fallback 当作 ground truth。
- 与 Sorted/WBOIT 保持相同相机、材质、光照、opaque depth 和输出采样条件，在 tone mapping 前比较线性 HDR，并验证提交顺序置换不改变结果。
- 不将 PPLL 作为默认产品路径；现有 Sorted/WBOIT 路径继续保留。

### 阶段 4：Coverage 与高级 OIT 研究路径

#### Coverage

- 对 `MASK` + MSAA 增加 Alpha-to-Coverage；非 MSAA 模式仍使用确定性 cutoff。
- 对头发、植被等素材可增加 Alpha Hash，但必须配套稳定 hash、TAA 响应和禁用/回退选项。

#### MBOIT

MBOIT 在第一阶段累加光学深度的 moments，在第二阶段根据 moments 重建片元深度处的 transmittance，再进行合成。建议先评估 4-moment 版本，再依据 artifact 和带宽决定是否加入 6/8 moments。

实施前必须单独确认：moment basis、bias、数值边界、attachment 格式、两 pass shader contract，以及 light leaking/ringing 的回退策略。它保留为 PPLL reference 建立后的实时质量升级候选，不直接替换 WBOIT。

#### Fixed K / MLAB / AOIT

这些算法通过固定节点数压缩可见性函数，在内存有界的同时提升层间保真度。Vulkan 路径通常需要 `VK_EXT_fragment_shader_interlock` 或经过严格证明的原子协议。只有在设备能力检查、无 interlock fallback 和跨厂商验证计划确定后才进入实现。

### 阶段 5：独立的光学透射 feature

若后续支持玻璃材质，应单独设计：

- `KHR_materials_transmission`、`KHR_materials_ior`、`KHR_materials_volume` 数据导入。
- opaque scene color 的只读输入，以及避免同一 image 同时读写反馈的中间目标。
- 屏幕空间/环境贴图折射 fallback、thickness 与 Beer-Lambert attenuation。
- 多透明层、屏幕外信息和 opaque/transparent 排序限制。

Beer-Lambert 形式可记为：

```text
T(x) = exp(-sigma_t * x) = attenuationColor ^ (x / attenuationDistance)
```

该阶段不能以“已有 WBOIT”为完成前提；coverage OIT 与物理 transmission 是两条相关但独立的数据流。

## 当前模块职责

- `PBRMaterial` / GPU material table：持有稳定的 Alpha mode、cutoff、double-sided 和 fade/transparency 语义。
- glTF loader：只负责规范字段到运行时数据的无歧义映射，不在 loader 内决定渲染算法。
- scene/draw preparation：按 submesh 生成 draw item，分类；Sorted 排序，WBOIT/PPLL 保留场景遍历顺序；P 在列表生成后反转三种模式的透明提交顺序，供对照验证。
- `ForwardLightingPass`：处理 `OPAQUE`、`MASK`、Sorted Blend 与 Weighted gather，消费 renderer 提供的 material descriptor 及现有 lighting/IBL/shadow descriptor；gather 复用现有 PBR；OitCompositePass 独立负责 fullscreen 合成、debug 输出和 TAA reactive。
- `TaaPass`：采样 reactive mask，并通过 `reactiveStrength` 降低透明覆盖区域的 history weight。
- `ForwardRenderer`：拥有共享 material descriptor 与每帧透明 attachments，选择算法，编排 pass、barrier、resize 和销毁顺序。

当前不新增正式材质系统：`ForwardRenderer` 在 setup 时创建并写入单份 material descriptor，三个 consumer pass 只使用非拥有句柄。待 UI/World/Asset System 明确资源版本与编辑生命周期后，再单独设计材质 binding 更新与资产重载机制。

## Frame 顺序、布局与同步

建议 frame 顺序：

```text
shadow
→ optional opaque depth/normal + AO
→ opaque forward + skybox
→ transparent gather or sorted blend
→ optional OIT composite into native HDR
→ native HDR / depth transition for TAA or tone mapping
→ optional TAA
→ tone mapping
→ optional FXAA
```

关键 Synchronization2 契约：

- opaque depth 写入 → transparent depth test 读取：depth/stencil attachment write 到 early/late fragment tests read；transparent 阶段不写 depth。
- WBOIT accum/reveal color attachment write → composite fragment sampled read：color attachment output/write 到 fragment shader/sampled read，并转为 shader-read layout。
- OIT composite native HDR write → TAA/tone mapping sampled read：color attachment output/write 到 fragment shader/sampled read。
- 若算法切换后 attachment 不再使用，当前在 `waitIdle` 后重建；未来 Asset Streaming 引入 timeline semaphore 后，应以已完成 timeline value 判定版本发布/回收，不把 CPU 等待 frame fence 作为唯一方案。

每帧透明资源应由 `ForwardRenderer` 按 frame slot 创建，并在 resize、swapchain/native extent 变化、AA 模式或透明模式改变时重建。销毁顺序保持 descriptor 不再引用 → image view → image/allocation。所有 layout 状态仍需在现有 image state tracking 中可观察。

## TAA、MSAA、阴影与 AO 注意事项

### TAA

当前 TAA 已增加透明 reactive mask，但仍没有透明 motion/depth：

- Sorted Blend：由透明 coverage 构建；多个透明片元沿用 premultiplied blend，得到累计 coverage `1 - Π(1 - alpha)`。
- WBOIT：由 `1 - revealage` 构建。
- TAA 对高 reactive 区域降低 history 权重，减少透明拖影。

首版可以不输出多层透明 motion，但必须记录限制。后续若需要，可额外输出最近透明层 depth/motion，而不是覆盖 opaque depth/motion。

### MSAA

当前 opaque depth 为多采样且没有单采样 resolve，不能把它直接绑定给单采样 accum/reveal pass。[首版实现](transparency-wboit.md) 采用以下路径：

1. accum/reveal、opaque HDR/depth 与 gather pipeline 使用相同 sample count（2x/4x）。
2. 主 scene scope STORE MSAA HDR/depth，暂不 resolve。
3. composite 用 sampler2DMS + gl_SampleID，逐 sample 归一化并混合到 MSAA HDR。
4. composite scope 结束时才将最终 HDR Average resolve 到单采样 native HDR；不提前 resolve accum/reveal，因为除法与覆盖率合成不与平均操作交换。
5. 查询并启用 independentBlend/sampleRateShading，按完整 image usage 选择共同 sample count；仅能力不足时回退 Sorted，并报告原因。

该设计不需要 depth resolve。attachment sample count 必须匹配。WBOIT gather 关闭 Alpha-to-Coverage，材质 alpha 已由 accumulation/revealage 表达；A2C 仍作为独立 MASK 配套项研究。

### 阴影与 AO

- `MASK` 必须在 shadow 和 depth/normal pass 使用相同 cutoff，避免主体与阴影轮廓不一致。
- `BLEND` 首版不投射半透明阴影，也不贡献 AO depth；UI/debug 中需明确显示这一 policy。
- 后续透明阴影应单独评估 stochastic、moment/deep opacity 等方法，不把 surface OIT attachment 直接当作 shadow transmittance。

## 验证与可观察性

### Debug views / 统计

- Alpha mode、材质 Alpha、cutoff、double-sided 和 render queue。
- WBOIT `accum.rgb`、`accum.a`、revealage、weight 与 reactive mask。
- depth complexity、PPLL 排序后的片元深度与层次。
- PPLL node usage、每像素链长、全局容量、overflow/截断 heatmap 和 reference 有效性。
- 当前透明算法、fallback 原因、attachment 格式和 sample count。

### 最小验证场景

- 同一模型同时包含 `OPAQUE`、`MASK`、`BLEND` submeshes。
- 两组交叉的红/绿/蓝透明四边形，并从不同观察方向旋转。
- 嵌套玻璃壳、双面薄片、相交几何与高 Alpha 近远层。
- 树叶/栅栏、头发卡片、粒子和 opaque occluder。
- Alpha 0/1、cutoff 0/1、WBOIT weight 极值。
- 相机移动、快速运动、camera cut 和静止积累，检查 TAA ghosting。

### 生命周期与组合回归

- resize、最小化/恢复、scene reload、透明算法热切换。
- None / FXAA / TAA / MSAA 与透明模式的支持矩阵。
- 连续多帧、所有 frame slots 和 swapchain recreation 后无旧 descriptor/image 引用。
- Validation Layer 无 layout、sample count、descriptor、blend capability 和同步错误。

### 质量与性能对照

- 用未发生 overflow 或截断的 PPLL 作为小场景 ground truth，对比 Sorted、WBOIT 和后续 MBOIT；Depth Peeling 不再是验证依赖。
- 分别记录 CPU 排序时间、gather/composite GPU 时间、attachment/node 显存、overdraw/depth complexity 和 overflow。
- 对高 Alpha、强色差、深度相近、层数突增的场景做专门 artifact 对比，不能只用低 Alpha 粒子证明质量。

代码接入阶段 0～3 已完成；静态差异格式检查不等同编译/运行验证。Shader/C++ 构建、Validation Layer、RenderDoc、运行画面与性能验证均为 Pending，具体验收矩阵见 WBOIT 页面。

## 主要失败模式与回退

| 失败模式 | 可观察症状 | 计划回退/处理 |
| --- | --- | --- |
| draw-level 排序无法处理自相交 | 局部层次翻转 | 切换 WBOIT 或参考 PPLL；记录这是算法限制 |
| WBOIT 权重不合适 | 近层/高 Alpha 颜色被稀释或过度偏置 | 暴露权重参数/debug view，保持 Sorted/PPLL 对照 |
| revealage 精度或 blend 不支持 | banding、coverage 错误或 pipeline 创建失败 | `R8_UNORM`/`R16_SFLOAT` 能力检查并选择；否则回退 Sorted |
| 不支持 independent blend | accum/reveal 使用错误公式 | 双 gather fallback 或禁用 WBOIT |
| PPLL node pool 溢出或每像素排序/遍历容量不足 | 丢层、闪烁、结果偏差 | 显式 overflow/截断 counter 与 heatmap，标记 reference 无效；增加容量后重新验证，近似 fallback 不作为参考结果 |
| 透明 TAA 历史错误 | 拖影、残影 | reactive mask 降低 history；必要时透明 pass 后置于 TAA 并记录质量取舍 |
| MSAA sample count 不一致 | Validation 错误或未定义结果 | 禁止该组合或实现明确的多采样/resolve 路径 |
| Alpha policy 在 pass 间不一致 | MASK 主体、depth、AO、阴影轮廓不一致 | 共用 Alpha 测试函数与材质字段，加入对照 debug view |

## 透明 feature 专用外部仓库与 sample

以下项目仅作为本 feature 的实现与对照依据。引用时应锁定实际采用的 commit；下列路径基于各仓库 `main` 分支在 2026-09-09 的状态。

### 1. NVIDIA nvpro Vulkan OIT sample

- 仓库：[nvpro-samples/vk_order_independent_transparency](https://github.com/nvpro-samples/vk_order_independent_transparency)
- 重点文件：
  - [`README.md`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/README.md)：Simple、Linked List、Loop32/64、Spinlock、Interlock、WBOIT 的功能/显存对比。
  - [`oitRender.cpp`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/oitRender.cpp)：clear、gather、barrier、resolve/composite 的 frame 调度。
  - [`oit.cpp`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/oit.cpp)：A-buffer、counter、storage resources、WBOIT attachments 和 descriptors。
  - [`shaders/oitWeighted.frag.glsl`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/shaders/oitWeighted.frag.glsl)：WBOIT gather 输出与权重实现。
  - [`shaders/oitLinkedList.frag.glsl`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/shaders/oitLinkedList.frag.glsl)：PPLL 节点写入。
  - [`shaders/oitLoop.frag.glsl`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/shaders/oitLoop.frag.glsl)、[`oitLoop64.frag.glsl`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/shaders/oitLoop64.frag.glsl)、[`oitSpinlock.frag.glsl`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/shaders/oitSpinlock.frag.glsl)、[`oitInterlock.frag.glsl`](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/main/shaders/oitInterlock.frag.glsl)：固定存储、atomic/spinlock/interlock 方法的能力和 shader 对照。
- 可借鉴：资源规模、clear/barrier 顺序、feature gating、算法横向对比和 overflow 思路。
- 不直接照搬：sample framework、render pass/subpass 结构、descriptor 组织和固定权重参数；rmRenderer 需适配 dynamic rendering、现有 ownership 和 Sync2。

### 2. Khronos Vulkan-Samples OIT samples

- 仓库：[KhronosGroup/Vulkan-Samples](https://github.com/KhronosGroup/Vulkan-Samples)
- Linked Lists 专项目录：[`samples/api/oit_linked_lists`](https://github.com/KhronosGroup/Vulkan-Samples/tree/main/samples/api/oit_linked_lists)
  - [`README.adoc`](https://github.com/KhronosGroup/Vulkan-Samples/blob/main/samples/api/oit_linked_lists/README.adoc)：head storage image、node SSBO、gather/combine、链表容量和每像素排序限制。
  - [`oit_linked_lists.cpp`](https://github.com/KhronosGroup/Vulkan-Samples/blob/main/samples/api/oit_linked_lists/oit_linked_lists.cpp)：Vulkan resource、descriptor、pipeline 和 dispatch/draw 调度。
- Depth Peeling 资料仅用于背景比较，已取消本项目实现计划：[`samples/api/oit_depth_peeling`](https://github.com/KhronosGroup/Vulkan-Samples/tree/main/samples/api/oit_depth_peeling)
  - [`README.adoc`](https://github.com/KhronosGroup/Vulkan-Samples/blob/main/samples/api/oit_depth_peeling/README.adoc)：多 gather pass 与最终 combine 的算法说明。
  - [`oit_depth_peeling.cpp`](https://github.com/KhronosGroup/Vulkan-Samples/blob/main/samples/api/oit_depth_peeling/oit_depth_peeling.cpp)：ping-pong depth、per-layer color、resize 生命周期和 composite。
- 可借鉴：原生 Vulkan 资源创建、descriptor/barrier、固定层数与 overflow 的可观察实现。
- 不直接照搬：sample 的每像素最大排序层数、固定 image 格式和框架生命周期；这些必须由 rmRenderer 的预算与设备能力决定。

### 3. Intel Adaptive Order Independent Transparency

- 仓库：[GameTechDev/AOIT-Update](https://github.com/GameTechDev/AOIT-Update)
- 论文：[Adaptive Transparency（HPG 2011）](https://www.intel.com/content/dam/develop/external/us/en/documents/37944-adaptive-transparency-hpg11.pdf)
- 用途：理解 2/4/8 个压缩 visibility nodes、质量/显存取舍和 ordered fragment access。
- 限制：该仓库是已停止维护的 Direct3D/ROV 实现，只能参考算法和数据布局；Vulkan 集成必须重新设计为 interlock/atomic 能力门控路径，不能复制 API glue。

### 4. 多算法 shader 对照仓库（可选）

- 仓库：[chrismile/PixelSyncOIT](https://github.com/chrismile/PixelSyncOIT)
- 用途：横向查看 WBOIT、Depth Peeling、PPLL、MBOIT、MLAB、K-buffer 等方法的 shader 与质量对比。
- 限制：该项目以 OpenGL 为主且已停止维护，仅用于算法阅读和测试场景构思；同步、资源访问和扩展能力必须按 Vulkan 重新证明。

## 论文、规范与引擎策略参考

### 核心论文/规范

- McGuire、Bavoil：[Weighted Blended Order-Independent Transparency](https://jcgt.org/published/0002/02/09/)：WBOIT 累积、revealage 和 composite 的原始依据。
- Bavoil、Myers：[Order Independent Transparency with Dual Depth Peeling](https://developer.download.nvidia.com/SDK/10/opengl/src/dual_depth_peeling/doc/DualDepthPeeling.pdf)：双向 Depth Peeling。
- Münstermann 等：[Moment-Based Order-Independent Transparency](https://publikationen.bibliothek.kit.edu/1000119988)：power/trigonometric moments、transmittance 重建和数值取舍。
- Enderton 等：[Stochastic Transparency](https://enderton.org/eric/pub/stochtransp-tvcg.pdf)：随机 sample coverage 与统计收敛。
- Khronos：[glTF 2.0 Alpha Coverage](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#alpha-coverage)：`OPAQUE / MASK / BLEND` 规范语义。
- Khronos：[KHR_materials_transmission](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_transmission/README.md) 与 [KHR_materials_volume](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_volume/README.md)：coverage、transmission、thickness 和 attenuation 边界。

### 工业材质策略参考

- Filament [`MaterialBuilder.h`](https://github.com/google/filament/blob/main/libs/filamat/include/filamat/MaterialBuilder.h)：two-pass transparency、double-sided、culling、Alpha-to-Coverage 与 refraction 的材质策略。
- Filament glTF [`base.mat.in`](https://github.com/google/filament/blob/main/libs/gltfio/materials/base.mat.in)：透明材质的 premultiplied 输出约定。
- Godot [`StandardMaterial3D`](https://github.com/godotengine/godot-docs/blob/master/tutorials/3d/standard_material_3d.rst)：Alpha、Alpha Scissor、Alpha Hash、Depth Pre-Pass 与 Alpha-to-Coverage 的内容分类经验。

这些大型引擎只用于透明材质 policy 和内容分类参考，不作为 rmRenderer 架构模板。

## 实现前设计门槛

进入代码实现前，至少确认以下决策并更新本页：

1. 首版的透明 draw item 结构、排序 depth 定义与稳定 tie-breaker。
2. CPU/GPU material table 的字段、对齐、Alpha 测试共享方式。
3. Sorted/WBOIT pipeline、descriptor 和 shader interface 的文件级设计。
4. `independentBlend`、format blend support、MSAA/depth resolve 的 capability/fallback 矩阵。
5. accum/reveal/reactive attachments 的 per-frame ownership、layout、barrier 和 resize 生命周期。
6. WBOIT 权重函数、默认参数、debug view 和 PPLL 对照场景；PPLL reference 的节点精度、容量完整性、AA 支持矩阵、per-frame 资源与同步设计。
7. TAA reactive mask 的写入、读取和 history 权重策略。

代码提交必须同时更新本文中的“当前代码事实”、支持矩阵和验证状态，避免文档只记录目标而不反映实际实现。
