# SSAO 与 GTAO

## 状态

- 当前状态：Implemented baseline；GTAO 已完成一次可运行的 Sponza 视觉检查，随摄像机变化的黑色条状伪影明显改善，AO 强度仍待校准；本轮 normal 契约清理后尚未重新 build，并仍缺少 Validation Layer、RenderDoc 与性能验收。
- 关联里程碑：近期目标 4。
- 实现范围：当前实现 `None / GTAO`；SSAO 按路线后续补充，且不包含 de-interleave、half-resolution、importance map 或 adaptive samples。
- 工业参考：SSAO 质量与优化阶段参考 FidelityFX CACAO；GTAO 参考 Activision 原论文与 XeGTAO。
- 前置条件：建立可采样的单采样 AO depth、view-space 重建和 AO/Forward IBL 合成边界。

本文同时记录当前 GTAO baseline 的运行时事实和 SSAO/后续质量阶段的目标设计；已实现接口同步登记到 `docs/architecture/render-pass-catalog.md`、`resource-ownership.md` 与 `gpu-interface-registry.md`。

## 要解决的问题

Ambient occlusion 估计表面点附近半球方向被局部几何遮挡的比例，用于补充低频 IBL、light probe 或 baked GI 难以表达的接触阴影和凹槽遮蔽。它不是直接光阴影，也不能恢复完整的间接光传输。

对表面点 `p`、单位法线 `n`、半球方向 `ω` 和二值可见度 `V(p, ω)`，目标 visibility 为：

```text
A(p) = (1 / π) ∫Ω V(p, ω) max(dot(n, ω), 0) dω
```

`A = 1` 表示无遮挡，`A = 0` 表示完全遮挡。SSAO 以离散深度样本和经验权重近似该积分；GTAO 在 depth buffer 可视为 view-space height field 的假设下，沿多个切片搜索 horizon，并解析积分可见角度范围。两者都会漏掉屏幕外、被前景覆盖和 depth buffer 中不存在的几何。

## 学习目标

- 能从 Vulkan `[0, 1]` depth 和 inverse projection 重建 view-space position，并解释 Y 翻转与右手 view space `-Z` forward。
- 能解释 SSAO sample kernel、随机旋转、radius、bias、range check、噪声与 bilateral filter 的作用。
- 能解释 GTAO horizon slice、projected normal、horizon angle 与解析积分相比传统 SSAO 的差异。
- 能区分 material AO、screen-space diffuse AO、bent normal 和 specular occlusion/GTSO。
- 能沿 Vulkan resource creation、layout、barrier、descriptor、resize 和 destruction 追踪完整 AO 数据流。

## 目标与非目标

### 目标

- 提供 `None / SSAO / GTAO` 互斥运行模式，并与现有 `None / MSAA / FXAA / TAA` AA mode 正交组合。
- 使用 `DepthNormalPrepass` 让单采样 AO depth 与 view normal 在 Forward lighting 前可用；非 MSAA 复用 scene depth，MSAA 使用独立单采样 AO depth，避免依赖 multisample depth resolve。
- SSAO 首先建立全分辨率、可观察、容易与解析场景对照的正确性 baseline。
- SSAO 质量阶段参考 CACAO 的 half-resolution、depth mip/de-interleave、edge-aware blur/upsample 和 adaptive sampling，但不直接引入完整 FidelityFX SDK/RHI。
- GTAO 首先实现基础 depth prefilter、horizon search/integration 和空间降噪；参数与采样模式参考 XeGTAO，但保留本项目 GLSL/Vulkan 接口。
- 最终 AO visibility 只调制间接 diffuse IBL；direct lighting 和 emissive 不受影响。

### 非目标

- 首版不实现 dedicated temporal AO history、async compute、checkerboard AO、multi-view/deep-buffer AO、DFAO、RTAO、SSGI 或完整 GI。
- 首版不实现 bent normal、multi-bounce AO、micro-shadowing 或 GTSO；它们属于 GTAO baseline 验证后的独立质量阶段。
- 不复制 CACAO 的 FidelityFX host API、permutation 系统或 XeGTAO 的 DX12/NVRHI/Vanilla abstractions。
- 不在 tone mapping 后处理 AO，也不把 scalar AO 乘到包含 direct lighting 和 emissive 的完整 HDR color。

## 当前代码事实与约束

- `ForwardRenderer` 当前按 shadow -> optional depth/normal prepass -> optional GTAO -> Forward/Skybox -> optional TAA -> Tone Mapping -> optional FXAA 固定编排。
- 非 MSAA GTAO 复用 prepass 写入的单采样 scene depth，Forward 随后使用只读 depth attachment、`LOAD + EQUAL + depthWrite=false`；MSAA 因 sample count 不同而使用独立单采样 AO depth。
- `DepthNormalPrepass` 输出 oct-encoded view-facing mesh normal；它是 normal 朝向契约的唯一执行者，GTAO 与 bilateral filter 解码后直接消费，不再次翻转。
- `pbr_forward.frag` 通过 set 5 采样 filtered GTAO visibility，并与独立 glTF material occlusion 组合后只调制 diffuse IBL；direct lighting、specular IBL 与 emissive 不受 screen AO 调制。
- GTAO 当前使用插值 mesh normal，不包含材质 normal map 的逐像素细节。
- 所有 AO 工作与 graphics pass 录制在同一个 graphics queue command buffer；compute dispatch 仍运行在 graphics queue，不发生 queue-family ownership transfer。

## 目标 Frame 数据流

```text
update camera / choose AO + AA modes
    -> ShadowPass
    -> DepthNormalPrepass
        -> per-frame single-sample view-facing interpolated view-space mesh normal
        -> non-MSAA: directly writes reusable scene depth
        -> MSAA: writes dedicated single-sample AO depth
    -> AO prepare
        -> view-space reconstruction
        -> optional GTAO/CACAO-inspired weighted linear-depth mip chain
    -> selected AO branch
        -> None: constant white visibility
        -> SSAO: hemisphere sampling -> raw AO
        -> GTAO: horizon slices/integration -> raw AO
    -> depth/normal-aware spatial filter
        -> filtered AO visibility
    -> ForwardLightingPass samples AO
        -> materialAO * screenAO modulates diffuse IBL only
        -> direct light, emissive unchanged
    -> Skybox
    -> optional TAA
    -> Tone Mapping
    -> optional FXAA
    -> present
```

Depth/normal prepass 使用与 scene rasterization 相同的 current projection：TAA 模式使用 current jittered projection，其余模式使用 unjittered projection。非 MSAA 模式直接写 scene depth，随后 Forward 使用只读 depth attachment、`LOAD + EQUAL + depthWrite=false`；MSAA 模式因 sample count 不同，仍使用独立单采样 AO depth，Forward 保留原多采样 depth 的 clear/less/write 路径。

## 输入与输出契约

| 类型 | 数据 | 空间/格式/范围 | 生产者与消费者 |
|---|---|---|---|
| 输入 | AO depth | native extent、`D32_SFLOAT`、1 sample、Vulkan depth `[0, 1]` | `DepthNormalPrepass` -> AO compute |
| 输入 | inverse projection | current jittered/unjittered projection 的 inverse | Camera/frame data -> AO compute |
| 派生 | view position | right-handed view space，camera 看向 `-Z`，单位沿用 scene world unit | depth reconstruction -> SSAO/GTAO |
| 输入 | view normal | 插值 mesh normal，经 inverse-transpose model 与 view 变换，并按逐像素 view direction 翻转到可见半球后 oct 编码；优先 `R16G16_SNORM` | `DepthNormalPrepass` -> GTAO/filter |
| 输入 | rotation/noise | 64×64 Hilbert index 驱动二维 R2 序列；TAA 时使用 0～63 temporal noise index，其他模式固定 0 | `AmbientOcclusionPass` -> GTAO |
| 中间 | linear depth mip | `R16_SFLOAT`、单 layer、最多 5 mip；远深度锚定的 radius/falloff 权重下采样 | GTAO prepare -> horizon pass |
| 中间 | raw AO | `R16_SFLOAT`、visibility `[0, 1]`、1 sample | SSAO/GTAO -> spatial filter |
| 输出 | filtered AO | `R16_SFLOAT`、visibility `[0, 1]`、1 sample | spatial filter -> Forward fragment |
| fallback | white AO | 1x1 visibility `1.0` | AO disabled/资源不可用 -> Forward fragment |

### Sampled image 假设

- AO depth：depth aspect 2D view、nearest clamp、无 mip、`eDepthStencilReadOnlyOptimal`。
- linear depth mip：2D float image、nearest clamp、最多 5 mip；compute 链保持 `eGeneral`，各 mip 通过远深度锚定权重生成，写后以 storage-write -> sampled-read barrier 串联。
- rotation/noise：由 Shader 根据 pixel coordinate 与 UBO noise index 直接生成 Hilbert/R2 序列，不占用 image、sampler 或 descriptor。
- raw/filtered AO：2D `R16_SFLOAT`、无 mip；storage 阶段使用 `eGeneral`，Forward sampled 阶段使用 linear clamp 和 `eShaderReadOnlyOptimal`。
- 所有 format 在 setup 时检查所需 depth attachment、sampled image、storage image 与 linear filtering feature；unsupported 时明确 fallback 到 `None` 并记录原因。

## View-space 重建约定

Fullscreen UV 先转换为 Vulkan NDC：

```text
ndc.xy = uv * 2 - 1
ndc.z  = sampledDepth
viewH  = inverseProjection * vec4(ndc, 1)
viewP  = viewH.xyz / viewH.w
```

当前 Camera 使用 `GLM_FORCE_DEPTH_ZERO_TO_ONE`，并在 projection 中翻转 Y。Shader 必须用实际 inverse projection 完成重建，不再额外套用未经验证的 OpenGL `[-1, 1]` depth 或第二次 Y flip。背景 clear depth `1.0` 不参与 AO；屏幕边界样本使用 clamp 和有效性检查，不能把越界值当作真实 occluder。

## SSAO Baseline

### 核心步骤

1. 从 AO depth 重建中心 view position `P`，并读取 `DepthNormalPrepass` 生成的 view normal `N`。
2. 用固定、分层分布的半球 kernel，通过每像素 rotation 把 sample 方向绕 `N` 旋转。
3. 将 `P + sampleDirection * radius` 投影回 screen UV，采样该位置的 depth 并重建 sample view depth。
4. 用 depth relation、bias 和 radius/range falloff 判断 sample 是否遮挡中心点。
5. 累积 weighted obscurance，输出 `visibility = 1 - obscurance`。
6. 使用 depth/normal-aware bilateral filter，避免跨 silhouette 和几何折角扩散 AO。

SSAO correctness baseline 首先运行全分辨率，不包含 temporal accumulation。这样可把重建错误、采样方向、遮挡比较和半分辨率 upsample artifact 分开定位。正确性稳定后，再参考 CACAO 增加 half-resolution 和其他性能路径。

### CACAO 启发的质量/性能阶段

- 把 depth/normal prepare 与 AO generation 分开，允许观察 prepared inputs。
- 评估 half-resolution AO 和 bilateral upsample，而不是直接把低分辨率 AO 双线性拉伸。
- 评估 linear depth mip，让较远 sample 使用较粗 mip，降低 cache miss 和 undersampling。
- 评估 de-interleaved 2x2 depth/normal 布局；只有 profiler 证明收益后才保留。
- 评估 importance map 和 adaptive extra samples；它不是 SSAO baseline 的前置条件。
- 参考 edge-aware blur 的思想，但使用 rmRenderer 自己的 descriptor、pipeline 和显式 barrier。

## GTAO Baseline

GTAO 沿穿过 view direction 和表面点的多个 2D slice 搜索两侧 horizon。对每个 slice：

1. 选择 screen-space slice angle，并把 view normal 投影到 slice plane。
2. 沿 slice 正/负方向采样 view-space depth，求相对中心点的最大 horizon angle。
3. 对 horizon angle、projected normal angle 和 distance falloff 进行限制。
4. 使用 GTAO 解析形式积分该 slice 的 cosine-weighted visibility。
5. 对多个 slice 求平均，输出 scalar visibility。

基础实现参考 XeGTAO 的工程选择：weighted view-space linear-depth prefilter、Hilbert/R2 slice/step noise、靠近中心更密集的 sample distribution、有限 near-field radius、FP16 center-depth bias、空间降噪与 thin-occluder 问题说明。当前不照搬其 FP16 Shader permutation、bent normal packing、DirectX host glue 或全部 auto-tuned 常量；mip offset 等少量工程常量仍需在 rmRenderer 固定验证场景中校准。

### Weighted linear-depth mip downsample

每个 destination texel 读取上一 mip 的 2×2 positive linear depth，并以其中最远的有效深度 `dFar` 为 anchor。对每个有效样本 `di` 定义 `depthDelta = dFar - di`，再使用：

```text
effectRadius = 0.75 * radius
falloffFrom  = effectRadius * falloffStart
falloffRange = effectRadius - falloffFrom
weight       = saturate((effectRadius - depthDelta) / falloffRange)
```

`depthDelta <= falloffFrom` 时权重为 1；随后在宽度为 `falloffRange` 的区间内线性降到 0；`depthDelta >= effectRadius` 时样本被排除。Shader 将该线性函数预计算为 `depthDelta * falloffMultiplier + falloffAdd`，其中 `falloffMultiplier = -1 / falloffRange`、`falloffAdd = falloffFrom / falloffRange + 1`。最终 mip depth 是有效样本的归一化加权平均。该 AO 专用 prefilter 会排除与远表面相差过大的孤立近深度，减轻 thin occluder 在 coarse mip 中扩张，同时保留连续斜面上相近深度的平均结果；它不是保守的 Hi-Z min/max reduction。

## AO 与 PBR/IBL 合成

Material AO 与 screen-space AO 都表示局部间接可见度，但来源与尺度不同。首版使用可解释的乘法组合：

```text
diffuseVisibility = clamp(materialAO * screenAO, 0, 1)
ambientDiffuse *= diffuseVisibility
```

- material AO 必须来自 glTF `occlusionTexture` R channel，并应用 `occlusionStrength`；不能无条件读取 metallic-roughness texture R channel。
- screen AO 首版只调制 diffuse IBL，不调制 direct lighting、shadow visibility 或 emissive。
- scalar AO 不直接乘 specular IBL。GTAO 后续阶段通过 bent normal + GTSO/specular occlusion 单独设计 specular visibility。
- Skybox 是背景环境本身，不采样 AO。

## 模块职责与接口

| 模块 | 职责 | 输入 | 输出/所有权 |
|---|---|---|---|
| `ForwardRenderer` | 固定编排、创建/销毁 per-frame AO targets、记录 barrier、选择 AO mode/fallback | camera、extent、scene input、settings | AO depth/raw/filter/depth-mip resources |
| `DepthNormalPrepass` | 录制 opaque depth + view-facing 插值 view normal；不采样材质 normal map | scene vertex/index、model、view/current projection | 非拥有 depth 与 normal attachments |
| `AmbientOcclusionPass` | depth prepare、GTAO compute、spatial filter pipeline 与 descriptor | per-frame AO bindings、frame constants | 写入非拥有 raw/filtered AO；拥有 sampler、descriptor 与 pipeline state；noise 在 Shader 内生成 |
| `ForwardLightingPass` | 绑定最终 AO visibility，并只在 IBL 合成处消费 | per-frame filtered/white AO view | set 5 sampled descriptor；不拥有 AO image |
| `RenderScene`/loader | 正确保存 material occlusion texture、sampler、texCoord 和 strength | glTF material | material GPU table/interface |

首版不引入通用 Render Graph。AO pass 沿用现有 `PassImageBinding`/显式 frame orchestration 思路；compute storage binding 可增加对应的轻量 buffer/image binding 描述，但资源所有权仍留在 `ForwardRenderer`。

## 配置与 Shader 接口草案

### CPU 配置

```text
AmbientOcclusionMode = None / Ssao / Gtao

AmbientOcclusionSettings
    mode
    radiusViewSpace
    intensity
    biasOrThickness
    falloffStart / falloffEnd
    halfResolution  // SSAO 质量阶段才启用
```

requested/active settings 分离，和 AA capability fallback 保持一致。改变 mode、resolution path 或影响资源规格的设置时重建对应 targets/pipeline；只改变 radius/intensity 等常量时不重建资源。

### AO frame constants

使用 per-in-flight-frame std140 UBO，包含 current projection、inverse projection、output/input extent、radius、bias/thickness、falloff、intensity、slice/step count、temporal noise index 和 depth mip count。矩阵和 `vec4` 边界显式对齐；当前总大小 176 bytes。

### Descriptor 草案

- AO compute set 0：frame UBO、AO depth、encoded normal、linear-depth sampled view与 5 个 storage mip view、raw AO storage/sampled view、filtered AO storage view。
- Forward set 5/binding 0：当前 frame 的 filtered AO 或 1x1 white fallback，fragment sampled combined image sampler。
- Descriptor set 按 `MaxFramesInFlight` 分配；只有等待对应 frame fence 后才更新该 slot，不能覆盖仍在执行的 descriptor。
- SSAO/GTAO 使用独立 compute pipeline；共享 depth prepare 与 bilateral filter pipeline。算法选择不依赖运行时 dynamic branch 执行另一算法的无用代码。

## 资源、同步与生命周期

| 资源 | 数量/所有者 | 创建与销毁 | 生产者 -> 消费者 | Layout 与 barrier |
|---|---|---|---|---|
| AO depth | per-frame / `ForwardRenderer` | setup、resize、AO mode enable；对应 destroy/cleanup | depth prepass -> AO compute | depth attachment write -> compute sampled read；`eDepthStencilAttachmentOptimal` -> `eDepthStencilReadOnlyOptimal` |
| linear depth mip | per-frame / `ForwardRenderer`，GTAO 路径 | mode/extent 变化重建 | prepare/weighted downsample compute -> GTAO horizon pass | compute storage write -> compute sampled read；各 mip subresource 分别跟踪 |
| raw AO | per-frame / `ForwardRenderer` | AO enable/resize | SSAO/GTAO compute -> filter | compute storage write -> compute sampled/storage read-write |
| filtered AO | per-frame / `ForwardRenderer` | AO enable/resize | filter compute -> Forward fragment | compute storage write -> fragment sampled read；`eGeneral` -> `eShaderReadOnlyOptimal` |
| noise/rotation | 无 GPU 资源 | Shader 根据 pixel coordinate/noise index 生成 | procedural noise -> GTAO slice/step sampling | 无 image layout 或生命周期 |
| white fallback AO | singleton / `ForwardRenderer` 或共享默认资源 | renderer setup/cleanup | initialization -> Forward fragment | immutable sampled image |

所有 pass 首版在同一个 graphics queue、同一个 primary command buffer 中顺序录制：

- AO depth producer：`EarlyFragmentTests | LateFragmentTests` / `DepthStencilAttachmentWrite`。
- AO compute consumer/producer：`ComputeShader` / `ShaderSampledRead | ShaderStorageWrite`。
- Forward consumer：`FragmentShader` / `ShaderSampledRead`。
- 不使用 `waitIdle` 作为正常逐帧同步；resize/mode 切换首版沿用 renderer 当前安全重建策略，之后再统一优化。

## MSAA、TAA 与生命周期约定

- AO depth 始终为单采样，因此 MSAA 无需在首版 resolve depth；Forward MSAA color/depth 流程保持现状，所有 coverage samples 共用当前像素的 AO visibility。
- TAA 模式的 AO depth prepass 使用同一 current jittered projection；最终 TAA 会累积已经应用 AO 的 HDR color，但这不等于 dedicated AO temporal denoise。
- TAA 模式把 `temporalFrameIndex % 64` 传给 GTAO procedural noise；其他 AA 模式固定 noise index 为 0，保留稳定的空间采样图案而不引入无历史支持的闪烁。
- AO mode change 不影响 TAA history 的几何重投影，但会造成大范围 shading discontinuity；切换 `None/SSAO/GTAO` 时应使 TAA history 失效。
- resize、minimize/restore 或 AO extent path 改变时销毁并重建全部 per-frame AO targets，失效 descriptor view cache 和 TAA history。
- dedicated AO temporal history 后续若实现，必须定义 motion producer、history ping-pong、camera cut、disocclusion 和独立 invalidation，不能直接复用当前 TAA history image。

## 外部实现对照与本项目适配

| 来源与具体位置 | 借鉴内容 | 不采用内容 | rmRenderer 适配 |
|---|---|---|---|
| [Activision, Practical Realtime Strategies for Accurate Indirect Occlusion](https://www.activision.com/cdn/research/PracticalRealtimeStrategiesTRfinal.pdf)，2016 | GTAO height-field 假设、horizon 积分、near-field falloff、bent normal/GTSO 后续方向 | 商业引擎外围与参数直接照搬 | 先实现 scalar spatial GTAO，并在固定解析场景校准 |
| [AMD FidelityFX CACAO 1.4](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/combined-adaptive-compute-ambient-occlusion/)，访问于 2026-08-09 | prepare、native/downsampled path、depth mip/de-interleave、adaptive importance、edge-aware blur/upsample | FidelityFX host API、permutation/backend 框架 | SSAO 正确性完成后逐项引入且每项独立测量 |
| [GPUOpen-Effects/FidelityFX-CACAO `ffx-cacao`](https://github.com/GPUOpen-Effects/FidelityFX-CACAO/tree/master/ffx-cacao)，`master`，访问于 2026-08-09 | CACAO library/shader 资源和 pass 拆分 | 整套 host 集成 | 只移植算法必要 GLSL/HLSL 等价逻辑和常量含义 |
| [Intel GameTechDev XeGTAO](https://github.com/GameTechDev/XeGTAO)，archived `master`，访问于 2026-08-09 | `XeGTAO.hlsli`、`vaGTAO.hlsl` 的 weighted depth prefilter、Hilbert/R2 noise、MainPass、sample distribution、FP16 bias 与 thin-occluder 分析 | DX12 glue、auto-tune 工具、默认常量作为普遍真理 | 改写为 GLSL compute、纯 Shader noise 和显式 Vulkan descriptor/barrier |
| [Khronos glTF 2.0 Specification](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html) | `occlusionTexture` R channel、strength 与 metallic-roughness texture 的独立语义 | 假定两种材质输入必须共用同一 texture object | loader 保留独立 texture/sampler/texCoord/strength，再与 screen AO 组合 |
| [Vulkan Synchronization Examples](https://docs.vulkan.org/guide/latest/synchronization_examples.html) | depth/compute/fragment producer-consumer dependency 的 Synchronization2 语义 | sample framework | 在 `ForwardRenderer` 保留可观察的 `vk::ImageMemoryBarrier2` |

XeGTAO 已停止维护，因此只作为可审计算法实现参考，不作为运行时第三方依赖。CACAO 支持 Vulkan，但本项目不会用其 backend 隐藏 image layout、descriptor 和资源生命周期。

## 易错点与失败模式

- 把 Vulkan depth 当 OpenGL `[-1, 1]` depth，或对已经 Y-flipped 的 projection 再翻一次 Y。
- 用 normalized depth difference 代替 view-space/world-space radius，导致 AO 随 near/far 或观察距离漂移。
- prepass normal 朝向、oct 编解码或跨 silhouette 的 bilateral 权重不一致会造成黑 halo；view-facing 契约由 prepass 统一执行，filter 继续使用 depth/normal 保边。
- bias 太小产生 self-occlusion/acne，太大丢失接触阴影；radius 太大暴露 height-field/thin-occluder 假设。
- half-resolution 直接 bilinear upsample，导致 foreground AO 泄漏到背景。
- Hilbert/R2 pattern 仍以 64×64 周期重复；非 TAA 模式固定 noise index，TAA 模式依赖现有 history 缓解 temporal sample variation。
- 把 AO 乘到完整 HDR、direct lighting、shadow visibility 或 emissive，造成不物理的整体变暗。
- 把 material AO 和 screen AO 重复读取同一错误通道，或忽略 glTF occlusion strength。
- 忘记 mode switch/resize 后使 descriptor cache 与 TAA history 失效。

## 分阶段实现计划

### 阶段 0：材质 AO 与前置接口

1. 修正 glTF `occlusionTexture`/strength 的 CPU 与 GPU material interface。
2. 增加 `AmbientOcclusionMode/Settings`，默认 `None`，不改变现有画面。
3. 建立 1x1 white fallback 与 Forward set 5 sampled binding，只验证 disabled path。

可观察结果：AO disabled 时与改动前 HDR 输出一致；RenderDoc 中 Forward set 5 指向 visibility 1。

### 阶段 1：AO depth 与重建可视化

1. 新增 `DepthNormalPrepass`；非 MSAA 复用 scene depth，MSAA 创建 per-frame single-sample AO depth。
2. 实现 view position、linear depth 与 view-facing mesh normal debug views。
3. 验证 None/MSAA/FXAA/TAA 下 projection、extent、resize 和 layout。

可观察结果：平面 depth 单调、球体 normal 连续、背景无效；重建 position 投影回原 UV/depth。

### 阶段 2：SSAO Correctness Baseline

1. 全分辨率 hemisphere SSAO、固定 sample count、tiled rotation。
2. raw AO debug view；radius/bias/range/intensity 参数。
3. depth/normal-aware bilateral filter。
4. Forward 只在 diffuse IBL 合成处采样 filtered AO。

可观察结果：墙角和球面接触处变暗，单平面接近 1；关闭 IBL 后 screen AO 不应压暗 direct/emissive。

### 阶段 3：CACAO-inspired SSAO Quality

1. half-resolution + bilateral upsample。
2. depth mip/de-interleave 的独立 A/B 实验。
3. importance/adaptive sampling，仅在 profiler 证明收益后保留。

可观察结果：相同测试场景保存 quality/GPU time/显存对比，每项优化可独立关闭和回滚。

### 阶段 4：GTAO Baseline

1. weighted linear-depth prefilter/mip chain。
2. Hilbert/R2 slice/step noise、双向 horizon search 和解析积分。
3. XeGTAO-inspired spatial denoise，保留 SSAO 作为对照。
4. 校准 near-field radius、falloff 和 thickness heuristic。

可观察结果：相同 sample budget 下，凹角、曲面与远近尺度比 SSAO 更接近参考；thin occluder artifact 被明确记录而非用 power 参数掩盖。

### 阶段 5：后续质量扩展

- bent normal + diffuse environment directionality。
- GTSO/specular occlusion。
- dedicated temporal AO、variance/history rejection。
- visibility-bitmask AO 或 multi-view/deep-buffer AO 研究。

这些扩展不属于本次 SSAO/GTAO baseline 的完成条件。

## 验证计划

### 数学与数据

- 单平面：除边界和数值 bias 外 visibility 应接近 1。
- 90° 墙角：靠近交线遮蔽增强，远离交线平滑衰减。
- 球体接触平面：接触点最暗，随距离单调减弱。
- view position 投影回 screen 后与原 UV/depth 一致；normal 长度接近 1。
- 极端参数：radius 0、intensity 0 输出 1；增加 radius 不应改变物理单位解释。

### Vulkan 与生命周期

- Validation Layer 无 layout、descriptor、storage format、in-flight overwrite 或销毁顺序错误。
- RenderDoc 核对 AO depth、raw AO、filtered AO、Forward sampled AO 和 barrier 前后 layout。
- 连续切换 None/SSAO/GTAO 与 None/MSAA/FXAA/TAA，检查 pipeline/descriptor/target 组合。
- resize、minimize/restore、camera mode change 和 AO mode change 后资源与 TAA history 状态正确。

### 视觉与性能

- 检查 silhouette halo、薄物体过遮蔽、屏幕边缘缺失、远距离尺度漂移、camera rotation pattern 和 filter leak。
- 分别记录 depth prepass、prepare、AO main、filter/upsample 的 GPU timestamp。
- 实验记录 resolution、AO mode、sample/slice count、radius、AA mode、GPU/driver、raw/filter formats 和显存估算。
- 以 disabled、SSAO、GTAO、CACAO-inspired quality paths 进行同场景截图与 GPU 时间对比；不使用单一 power 参数把不同算法强行调成相同亮度。

## 风险与实现前确认项

- 已选择 `DepthNormalPrepass` 作为首版，换取 Forward 前可用的 depth/normal 与清楚的 IBL 合成边界；非 MSAA 复用其 scene depth，MSAA 仍承担额外的单采样 depth draw。若改为 Forward 后 AO + indirect-light MRT composite，需要重新设计 MRT、MSAA resolve 和 TAA input，不能视为同一计划内的小改动。
- `R16_SFLOAT` storage/linear filtering 能力需要在目标设备查询；不支持时的 fallback format 必须在实现计划中明确。
- 首版使用插值 mesh normal，不包含材质 normal map 细节，AO 与最终材质法线可能不完全一致；在没有视觉证据前不增加额外 normal-mapped MRT。
- AO pass 会显著增加手工 barrier 数量，但首版仍不以此为理由提前实现 Render Graph。

## 理解检查点

- 为什么 AO 应在 Forward lighting 前准备，且只调制间接 diffuse IBL？
- 为什么 SSAO radius 必须在 view/world unit 中解释，而不能直接比较 normalized depth？
- GTAO 的 horizon integration 与传统 SSAO sample-counting 有何区别？
- 为什么首版使用单采样 AO depth，而不是直接读取当前 MSAA depth？
- 哪些资源属于 per-frame，哪些是 immutable/shared，哪些条件会触发重建或 history invalidation？
