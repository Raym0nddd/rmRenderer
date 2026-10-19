# Weighted Blended OIT 首版设计（含 MSAA）

## 状态与审查范围

- 实现状态：Implemented（代码接入）；2026-10-07 用户确认后按本设计实施，首版同时覆盖 MSAA + WBOIT。
- 关联里程碑：路线图目标 7、[透明 feature](transparency.md) 阶段 2。
- 本页记录本次 WBOIT 的具体实现提案；材质语义、其他透明算法和长期路线仍由透明 feature 页面维护。
- 已完成：当前代码静态追踪、固定版本外部源码调研。未执行：Shader/C++ 编译、运行、Validation Layer、RenderDoc、视觉或性能验收。
- 本地分析基线：Git HEAD `c27df3b`，同时核对当前工作区文件；已有路线图改动不属于本次设计修改。
- 本轮按已批准文件批次接入代码，并更新架构/接口事实；`docs/learning/roadmap.md` 的用户已有修改保持原样。

## 已采用架构与目标

保留 Sorted Blend 作为对照和能力回退。`ForwardLightingPass` 增加 weighted gather pipeline，复用现有 PBR 光照与 set 0～5；新增 `OitCompositePass` 专门读取 accumulation/revealage，合成到已有 native HDR，并在 TAA 模式生成已有 reactive mask。`ForwardRenderer` 继续拥有所有 image，负责 pass 顺序、layout、Synchronization2、重建和销毁。

首版目标是：交叠透明无需物体级排序；改变提交顺序不引入明显颜色翻转；不透明物体仍正确遮挡透明片段；None/FXAA/TAA/MSAA、算法切换和 resize 有明确契约。学习目标是理解加权颜色与总覆盖率的分离，以及逐 sample 合成必须位于 MSAA resolve 之前的原因。

首版采用单次双 MRT gather，需要已启用的 `independentBlend`。MSAA + WBOIT 采用多采样 gather、逐 sample composite、最终 HDR resolve，需要额外启用 `sampleRateShading`；支持项目现有 2x/4x MSAA。只在硬件能力不足时回退 Sorted Blend，不再因选择 MSAA 本身而回退。不实现双 gather、depth resolve、Depth Peeling、PPLL、折射、物理 transmission、透明阴影、多层 motion 或完整 GPU profiler。

## 设计前代码事实（基线 c27df3b）

| 当前入口 | 已确认行为 | 本次影响 |
|---|---|---|
| `buildSceneDrawLists` | 每帧分类，透明以 view-space AABB 最远深度排序 | WBOIT 分支跳过 depth key 计算与排序，保留场景遍历顺序 |
| `ForwardLightingPass` | opaque/mask/blend 共用 PBR Shader；透明预乘、LESS、no depth write | 增加 weighted domain 和不同 MRT blend state |
| `ForwardRenderer::recordCmd` | None/FXAA/MSAA 的 Sorted Blend 在主 scope 内；TAA 独立透明 scope | WBOIT 的 gather/composite 都在主 scope 结束后 |
| 主 scene depth attachment | 非 TAA 的 `storeOp` 为 DONT_CARE | WBOIT 必须改为 STORE，供后续 gather LOAD |
| `VulkanManager::createLogicalDevice` | 核心 `PhysicalDeviceFeatures` 当前全部未启用 | 查询并按支持情况启用 independentBlend/sampleRateShading；记录 enabled 状态 |
| 逐帧资源 | native HDR/depth/reactive 由 Renderer 拥有；MaxFramesInFlight=2 | 同样管理两份 accum/reveal 和 layout |
| MSAA | 主 scope 内 resolve HDR，MSAA color DONT_CARE；depth 多采样，无 depth resolve | WBOIT 时主 scope STORE color/depth，resolve 移至 composite scope |
| `PassColorAttachmentBinding` / `DynamicRenderingScope` | 已支持 resolveImage + resolveMode | composite 复用现有接口，不扩展 scope helper |
| TAA | 输入 coverage reactive mask，无透明 motion/depth | composite 写 coverage，保持现有 TAA 输入语义 |

当前 material SSBO 的 96-byte stride 和 camera UBO 的 288-byte layout 不需要改变。BLEND 不写 AO depth、不投射半透明阴影；其 PBR shading 目前仍接收 shadow 并采样 opaque AO，本次沿用该行为以隔离透明合成变化。

## 外部实现与适配

### 作者资料与 Vulkan 规范

算法依据为 McGuire/Bavoil 的 [WBOIT 原论文入口](https://jcgt.org/published/0002/02/09/)和作者于 2015-03-26 发布的[实现说明](https://casual-effects.blogspot.com/2015/03/implemented-weighted-blended-order.html)。本次实际阅读了实现说明；论文 PDF 的 web 读取因文件过大失败，不宣称已阅读全文。采用其中 weighted premultiplied accumulation、multiplicative revealage 和独立 fullscreen composite 的契约。

API 依据为 [VkPhysicalDeviceFeatures](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceFeatures.html)、[SampleId](https://docs.vulkan.org/refpages/latest/refpages/source/SampleId.html) 和 [Vulkan framebuffer blending](https://docs.vulkan.org/spec/latest/chapters/framebuffer.html#framebuffer-blending)：不同 MRT blend state 需要 independentBlend；gl_SampleID 对应的 SampleId 会使 sample shading 按 1.0 执行，需要 sampleRateShading 能力；格式必须支持 attachment、blend、sampled 用途。首版仍使用 Vulkan 1.3，不增加扩展。

### NVIDIA 原生 Vulkan OIT

固定 commit：`b1102ac7c779af6539191dfe96cc8e4abc6627fa`。

| 实际阅读位置 | 上游行为 | rmRenderer 适配 |
|---|---|---|
| [oit.h](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/b1102ac7c779af6539191dfe96cc8e4abc6627fa/oit.h)，weighted format 定义 | RGBA16F accumulation、R16F revealage | 采用精度优先的同类格式 |
| [oit.cpp](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/b1102ac7c779af6539191dfe96cc8e4abc6627fa/oit.cpp)，`createFrameImages`、`createDescriptorSets`、`createRenderPasses` | 两张 weighted image；gather/composite 两个 subpass；input attachment 与 subpass dependency | 使用 color-attachment + sampled image，两个 dynamic rendering scope 和显式 Sync2 |
| [oitRender.cpp](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/b1102ac7c779af6539191dfe96cc8e4abc6627fa/oitRender.cpp)，`drawTransparentWeighted` | clear accumulation=0、revealage=1；几何 gather 后 fullscreen combine | 同样的执行顺序，复用本项目逐帧资源规则 |
| [main.cpp](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/b1102ac7c779af6539191dfe96cc8e4abc6627fa/main.cpp)，`createGraphicsPipeline` | accumulation ONE/ONE；revealage ZERO/ONE_MINUS_SRC_COLOR；关闭 depth write | 沿用 blend 数学，显式区分两个 attachment |
| [oitWeighted.frag.glsl](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/b1102ac7c779af6539191dfe96cc8e4abc6627fa/shaders/oitWeighted.frag.glsl) | 线性视深度与颜色/Alpha 加权；MSAA combine 逐 sample 读取；输出 Alpha 用 revealage | 不照搬场景单位、常数、颜色依赖权重；本项目 composite 输出 coverage 预乘色，与现有 blend 约定统一 |

采用上游多采样 gather + 逐 sample combine 的算法顺序；将 subpassInputMS 改为 sampler2DMS + texelFetch，将 subpass dependency 改为显式 Sync2。上游多算法 storage/atomic/interlock 框架、传统 subpass 和 sRGB scene color 不迁入。先平均 accum/reveal 再相除，一般不等价。

### bgfx 框架 OIT 示例

固定 commit：`4f2bad0c9d53b105679e24762588afdae1601fcb`。

实际阅读了 [examples/19-oit/oit.cpp](https://github.com/bkaradzic/bgfx/blob/4f2bad0c9d53b105679e24762588afdae1601fcb/examples/19-oit/oit.cpp) 中 `ExampleOIT::init/update/shutdown`，以及该目录的 `fs_oit_wb.sc`、`fs_oit_wb_blit.sc`、`fs_oit_wb_separate.sc` 和 `fs_oit_wb_separate_blit.sc`。

借鉴：RGBA16F/R16F render target 配对、尺寸变化时重建、fullscreen sampled composite、传统混合与 OIT/提交顺序的交互对照。其 separate 变体改变了 channels 的含义，将乘积存于 color target Alpha、加权分母存于另一 target；不与本项目的 accumulation.a 契约混用。

示例的 WBOIT 使用 DEPTH_TEST_ALWAYS，不能借此决定本项目的 opaque depth policy；rmRenderer 必须继续 LESS test opaque depth。bgfx 的多 API、view 调度和框架资源退役由框架承担，本项目仍显式处理，权重常数也不复制。

## 数学、深度与数值范围

输入 `C` 是完成 PBR lighting 后的 scene-linear HDR，`alpha` 是现有 coverage，`w` 为正的有限权重：

```text
accum.rgb += (C * alpha) * w
accum.a   += alpha * w
revealage *= 1 - alpha

coverage = 1 - clamp(revealage, 0, 1)
Cavg     = accum.rgb / max(accum.a, 1e-5)
outHDR   = Cavg * coverage + opaqueHDR * (1 - coverage)
```

gather 的预乘只执行一次；revealage 必须使用原始 alpha，不能使用 alpha*w。Coverage 在实数运算中与顺序无关，加权颜色是对真实层次的近似。高 Alpha、强色差和相近深度仍可能混色，不能以通过顺序稳定性检查宣称精确遮挡。

### 首版权重

提供 `Uniform` 和 `DepthWeighted` 两种模式；Uniform 固定 w=1，供解析检查和隔离视角变化使用。DepthWeighted 采用以下小范围、可解释的函数：

```text
d  = max(-(view * vec4(worldPosition, 1)).z, 0)  // positive linear view depth
u  = d / depthScale
wa = pow(clamp(alpha * alphaScale + 0.01, 0.01, 1), 3)
wz = 1 / (1 + u^4)
w  = clamp(weightScale * wa * wz, minWeight, maxWeight)
```

当前默认值：depthScale=20 世界单位、alphaScale=10、weightScale=1、minWeight=0.01、maxWeight=32。它们是待校准的本项目参数，不是论文原式或工业通用默认。GPU 深度测试仍采用 Vulkan regular-Z `[0,1]`、LESS；权重单独使用既有 view 矩阵计算线性深度，不直接把非线性 gl_FragCoord.z 当世界距离，也不新增深度纹理采样。

这是对总 feature 中“明确 Vulkan 深度输入”的细化：区分硬件 z 与权重的距离变量。视深度会随原地转动改变，因此 DepthWeighted 可能产生连续色彩变化；顺序无关不意味着任意视角下逐像素颜色相同。Uniform 用于验证纯提交顺序影响。

CPU 校验有限值、depthScale>0、alphaScale/weightScale>0、0<minWeight<=maxWeight<=32；极低/零 Alpha 的行为纳入验证。首版不增加 HDR radiance 截断来隐藏 overflow。FP16 最大有限值约 65504，仅限权重不能保证任意层数和亮度下的累计值有限；检查 accum 中 Inf/NaN，异常像素使用诊断色使失败可观察。若目标场景超预算，后续再评估 FP32 格式或调整尺度，不能静默把错误画面当成通过。

## 资源与 capability 矩阵

### 新增资源

| Image | 实际格式选择 | Clear | 所有者/写入者/读取者 |
|---|---|---|---|
| `SceneFrameTargets::oitAccumulation` | R16G16B16A16_SFLOAT | 0 | Renderer / lighting gather / composite |
| `SceneFrameTargets::oitRevealage` | 首选 R16_SFLOAT；能力缺失时 R8_UNORM | 1 | Renderer / lighting gather / composite |
| 已有 `reactiveMask` | 现有 R8_UNORM/R16_SFLOAT 选择 | 0 | Renderer / composite / TAA，仅 TAA |

两张新 image 均为原生分辨率、2D view、单 mip/单 layer、optimal tiling，usage=COLOR_ATTACHMENT|SAMPLED。sampleCount 与 active scene samples 一致：None/FXAA/TAA 为 1，MSAA 为 2/4。accum 是线性 HDR 加权和，reveal 是线性标量，均不执行 sRGB 编码。单采样 composite 使用 nearest、clamp-to-edge、无 mipmap 的 sampler，并用 texelFetch 读取；多采样使用 sampler2DMS 的整数像素坐标和 sample index，无过滤或 mip 选择。

已确认采用 R16 reveal 精度优先、R8 能力回退。64 球压力场景适合先观察数值误差；R8 可作为能力回退，并明确报告实际格式。1080p、两个 frame slots，RGBA16F+R16F 的额外像素存储约 39.6 MiB（1x）、79.1 MiB（2x）、158.2 MiB（4x），不计 allocation 对齐；R8 为每 sample 35.6 MiB。reactive mask、MSAA HDR、opaque depth 均复用已有资源，不新增 OIT resolve 中间图。

创建前查询 optimal tiling 的 COLOR_ATTACHMENT、COLOR_ATTACHMENT_BLEND、SAMPLED_IMAGE，使用现有 getSupportedImageSampleCounts 查询完整 COLOR_ATTACHMENT|SAMPLED usage，验证所选 sample count 与 maxColorAttachments>=2。不能只查询 COLOR_ATTACHMENT 后推断 sampled MSAA 支持；格式可创建也不等于可 blending。

| 用户请求 | 实际选择 |
|---|---|
| transparency disabled | 不提交透明 draw；TAA reactive 保持/清为 0 |
| Sorted + 任意现有 AA | 现有 Sorted 路径 |
| WBOIT + None/FXAA/TAA，能力全部满足 | 单次 MRT gather + composite |
| WBOIT + MSAA，能力全部满足 | N-sample gather + per-sample composite + 最终 HDR resolve |
| WBOIT，independentBlend 未启用或格式不满足 | Sorted，并报告 fallback 原因 |
| WBOIT + MSAA，sampleRateShading 不满足或无共同 2x/4x | 保持既有可用 AA、回退 Sorted，并报告具体能力缺口 |

`VulkanManager` 对已选设备查询 independentBlend/sampleRateShading，分别按支持情况启用并保存 enabled 状态，暴露对应 getters 和 getMaxColorAttachmentCount()；不新增强制设备筛选条件。unsupported 时不创建依赖该能力的 pipeline 或 MSAA shader module。

在 Renderer 中用一个私有 resolveRenderSettings() 协调 AA 与 transparency 的实际选择，避免两套 resolver 互相覆盖：先检查基础 WBOIT 能力，再按不超过请求的 4x、2x，检查 HDR attachment、depth attachment、accum/reveal attachment|sampled 的共同支持。相同 sample count 下优先 R16，缺失时尝试 R8；允许降至 2x 并报告。如果没有可用组合，则按现有 AA 规则选择 Sorted fallback。任何设置变更都重新求解这一对 active settings；requested 设置保留。

## Pipeline、Descriptor 和 CPU/GPU 接口

### Gather

- `RenderDomain::WeightedBlend=3`，延续 fragment specialization constant id 6；opaque/mask/blend 的 0/1/2 不变。
- 使用已有 pbr_forward.vert/frag、vertex layout 和 set 0～5。无新增 material 字段、descriptor binding、camera UBO 或 light/shadow buffer layout。
- location 0=`vec4(C*alpha,alpha)*w`，对应 accum；location 1=`vec4(alpha)`，对应 reveal。使用 vec4 显式提供所有分量，格式仅保存 R。
- accum：RGBA write mask，ADD，RGB/Alpha 都为 ONE/ONE。
- reveal：R write mask，ADD，RGB 为 ZERO/ONE_MINUS_SRC_COLOR；Alpha 为 ZERO/ONE_MINUS_SRC_ALPHA，虽不落盘也明确声明。
- depth test=true、depth write=false、LESS；保留材质 doubleSided 动态 cull 与背面 normal 翻转。
- rasterizationSamples=N，与两个 MRT 和 opaque depth 一致；gather 保持 sampleShadingEnable=false，使用 MSAA 逐 sample coverage/depth/blend，PBR 不强制逐 sample 计算。alphaToCoverageEnable=false，避免再对材质 alpha 进行 sample coverage 调制。
- `recordWeightedBlend(const TransparentRecordInfo&, const WboitSettings&)` 与现有 `recordTransparent` 并列。PBR 计算复用，仅最终输出 domain 和 pipeline blend 不同；不复制整套 lighting shader。
- SetupInfo/rebuildPipelines 增加 optional weighted rendering config；能力/active mode 不满足时不创建 weighted pipeline。Sorted pipeline 与 material bindings 继续可用。

WBOIT 原始参数占 Forward push constant 前 96 bytes；PPLL 接入后总 range 扩为 112 bytes，保留当前 vertex 读取的 prefix；fragment 增加参数，所有 Forward pipeline 使用相同 push range，避免内部 layout 不兼容：

| 字段 | Offset / bytes |
|---|---|
| model，column-major mat4 | 0 / 64 |
| materialIndex | 64 / 4 |
| weightMode | 68 / 4 |
| debugFlags，bit 0=visualizeWeight、bit 1=useBaseColorForValidation | 72 / 4 |
| depthScale | 76 / 4 |
| alphaScale | 80 / 4 |
| weightScale | 84 / 4 |
| minWeight | 88 / 4 |
| maxWeight | 92 / 4 |

C++ 使用 alignas(16)，逐字段 static_assert offsetof，sizeof=112（尾部追加 PPLL stableDrawKey/nodeCapacity/reserved，原 WBOIT offsets 保持）；GLSL push block 使用相同 offsets。vertex 当前只声明并读取 model/materialIndex，prefix 仍为 0/64；其余字段只在 fragment 使用。push range 为 vertex|fragment、offset=0、size=112，低于 Vulkan 保证的 128-byte 最小容量。

### Composite

新增 `OitCompositePass`，采用现有 fullscreen pass 风格，拥有 pipeline/layout、sampler、descriptor layout/pool、每 frame slot 的 descriptor set 与两张 view 的缓存；不拥有 image。

- `setup(SetupInfo{device,frameCount,renderingConfig})`。
- `record(RecordInfo{commandBuffer,frameIndex,accumulation,revealage,hdrOutput,optionalReactiveOutput,debugView})`，inputs 使用 PassImageBinding，outputs 使用 PassColorAttachmentBinding。
- `rebuildPipeline(renderingConfig)`、`invalidateInputDescriptorCache()`、`cleanup()`；在 unsupported/inactive 状态不录制或创建不兼容 pipeline。
- 独立 pipeline layout：set 0 binding 0=accum，binding 1=reveal，均 fragment combined image sampler。单采样 shader 类型为 sampler2D，多采样为 sampler2DMS，binding/layout 不变；后者 sampler 字段不参与过滤。pool 容量为 2*frameCount descriptors，frameCount sets。
- fragment push constant 为 uint debugView，offset=0、sizeof=4；不引入 fullscreen UBO。
- 复用 fullscreen_triangle.vert，新增 oit_composite.frag 和 oit_composite_msaa.frag。sampler 类型在编译时确定，不能仅靠 specialization constant 将 sampler2D 变为 sampler2DMS；两者共用 oit_composite_common.glsl 中的归一化/debug 数学。无 depth attachment、无 depth test/write。
- HDR 输出 location 0=`vec4(Cavg*coverage,coverage)`；ONE/ONE_MINUS_SRC_ALPHA 预乘 blend。1x 为 native HDR LOAD/STORE；Nx 为 multisampleHdr LOAD，最终 scope 附加 nativeHdr resolveImage、Average resolve；MSAA 源最终可 DONT_CARE，不供后续读取。
- MSAA composite rasterizationSamples=N、sampleShadingEnable=true、minSampleShading=1.0；以 gl_SampleID 对 accum/reveal 执行 texelFetch，按同一 sample index 混入 opaque HDR。1x 变体不声明 gl_SampleID，sampleShadingEnable=false。
- TAA 时 location 1=`vec4(coverage)` 写已有 reactive，R write mask、blend disabled、CLEAR 0/STORE。两个 attachment 的不同 state 同样受 independentBlend gate 保护。
- 非 TAA 只有 HDR attachment。Shader location 1 在未绑定时不落盘；按实际 attachment formats 建立 pipeline。
- composite 不采样 HDR，而由固定功能 blending 读取 nativeHdr 或 multisampleHdr 目标色；避免同一 image 的 sampled-read/color-write 反馈。multisampleHdr 仍只需 COLOR_ATTACHMENT usage。
- 空覆盖输出零预乘色/零 Alpha 和零 reactive，背景保持不变。

## 设置、模式与可观察性

扩展 `TransparencySettings`：保留 enabled，增加 `TransparencyMode {SortedBlend,WeightedBlendedOit}`、`WboitSettings`、debug view 和用于实验的 `Scene/ReverseScene` 提交顺序。默认模式先保持 SortedBlend，以便验收对照；App 可显式选择 WBOIT。

`WboitSettings` 增加默认关闭的 useBaseColorForValidation；打开时以线性 albedo.rgb 直接作为 C，绕过 PBR/AO/阴影，供无纹理恒定色材料的解析验证使用。与 weight view 共用上述 debugFlags，不增加 GPU buffer 或扩展 PC 大小；正常模式仍使用完整 PBR 输出。

Renderer 分开保存 requested/active 设置和 fallback reason。已有 getTransparencySettings 保持返回用户请求，新增 getActiveTransparencySettings/getTransparencyFallbackReason。AA 或透明模式切换都调用 resolveRenderSettings；不以 fallback 覆盖用户请求。

App 当前使用 T 循环 Sorted/WBOIT/PPLL；P 对三种提交序列生效，B 为三种透明模式共用的基础色验证。V 在 active WBOIT/PPLL 下切换相应 debug views，U 仅切换 WBOIT 权重。PPLL 的 K/J/L/R 容量/层次/统计控制见 [PPLL 首版](transparency-ppll.md)。O 启用/禁用透明；2 选择 4x、Shift+2 选择 2x MSAA。算法、enabled、order、weight、validation/debug 变化使 TAA history 失效；WBOIT 只改参数不重建 images，mode/AA 或 PPLL capacity/sort specialization 改变沿用 waitIdle 安全点。

debug views：accum.rgb、accum.a、revealage、coverage、平均颜色，以及 isolated geometry 上的权重。HDR 累积使用 x/(1+x) 等显示映射；显示经过现有 tone mapping，不能用屏幕色直接验证原始数值。权重视图由 gather 用 w/maxWeight 灰度替换 C 再合成；重叠处是加权混合的可视化，不是每像素 min/max 权重。原始数据用 RenderDoc 读取。

增加 labels：Forward.TransparentWeighted、Transparency.WboitComposite；image names 含 frame slot。日志/可选 RDC snapshot 记录 requested/active mode、fallback、实际格式、sample count、权重参数与 debug view；不触发自动 capture。

## Frame、同步与生命周期

### 前后数据流

```text
当前 Sorted：
opaque/mask + skybox -> Sorted Blend HDR/(TAA reactive) -> TAA? -> tone mapping -> FXAA?

拟议 WBOIT：
opaque/mask + skybox -> opaque HDR + stored opaque depth
    -> weighted gather：accum clear 0 / reveal clear 1 / depth LOAD read-only
    -> barrier：accum/reveal color write -> fragment sampled read
    -> fullscreen composite：HDR LOAD/blend + (TAA reactive CLEAR/write)
    -> existing TAA? -> tone mapping -> FXAA?
```

WBOIT 主 scope 不画 Sorted，opaque depth STORE。TAA 主 scope 继续保存 opaque depth/motion；WBOIT 替代其 Sorted 透明 scope。Sorted 路径保留原有主 scope resolve。MSAA WBOIT 的完整顺序为：

```text
opaque/mask + skybox -> multisampleHdr[N] STORE + depth[N] STORE（此处不 resolve）
    -> gather：accum[N]/reveal[N] CLEAR，depth[N] LOAD/read-only
    -> Sync2：accum/reveal -> fragment sampled read，HDR -> attachment read/write
    -> composite：逐 sample 读取并混合到 multisampleHdr[N] LOAD
       scope 结束时 Average resolve -> nativeHdr[1]
    -> tone mapping -> present
```

每个 sample s 独立计算 `F_s=(A.rgb_s/max(A.a_s,epsilon))*(1-R_s)+opaque_s*R_s`，最后对 F_s 求平均。不能先 resolve A/R 或 opaque 再套用该式；除法、覆盖率和背景乘积一般不与平均操作交换。MSAA/TAA 是现有互斥 AA 模式，不增加二者组合，也不需要 depth resolve。

### 明确的 Sync2 边界

所有 pass 在 graphics queue，不新增 queue ownership transfer。image barriers 指定实际 image、color/depth aspect、mip 0、layer 0，queue family ignored。

| 边界 | Stage / access | Layout |
|---|---|---|
| frame slot 重用 accum/reveal | FragmentShader/ShaderSampledRead -> ColorAttachmentOutput/ColorAttachmentRead\|Write | ShaderReadOnlyOptimal -> ColorAttachmentOptimal；首次 Undefined、src None |
| opaque depth -> gather | Early\|LateFragmentTests/DepthStencilAttachmentWrite -> Early\|LateFragmentTests/DepthStencilAttachmentRead | DepthStencilAttachmentOptimal -> DepthStencilReadOnlyOptimal |
| gather -> composite inputs | ColorAttachmentOutput/ColorAttachmentWrite -> FragmentShader/ShaderSampledRead | ColorAttachmentOptimal -> ShaderReadOnlyOptimal |
| opaque HDR -> composite target（1x nativeHdr / Nx multisampleHdr） | ColorAttachmentOutput/ColorAttachmentWrite -> ColorAttachmentOutput/ColorAttachmentRead\|Write | ColorAttachmentOptimal -> 同 layout |
| reactive 上次读 -> 本帧 composite | FragmentShader/ShaderSampledRead -> ColorAttachmentOutput/ColorAttachmentWrite | ShaderReadOnlyOptimal -> ColorAttachmentOptimal；首次 Undefined |
| composite/resolve nativeHdr、reactive -> TAA/tone mapping | ColorAttachmentOutput/ColorAttachmentWrite -> FragmentShader/ShaderSampledRead | ColorAttachmentOptimal -> ShaderReadOnlyOptimal |

gather depth LOAD/STORE，保持 opaque 内容；不把 AO prepass depth 替换为 gather depth。TAA 后续 sampled-read barrier 使用已经 read-only 的 depth layout，不重复声称它仍为 attachment-write layout。

Renderer 在 SceneFrameTargets 中跟踪 oitAccumulationLayout/oitRevealageLayout/multisampleHdrLayout，不能在 opaque 与 composite 之间把 MSAA HDR 当成 Undefined 丢弃。跨帧 MSAA HDR 内容无需保留，可在已完成 fence 的 slot 上以 Undefined 开始 CLEAR；depth 同理，TAA 已有 history 读取规则仍沿用。nativeHdr 从前帧 sampled read 转为 resolve write，resolve 后再转 sampled read；无需提前写入 opaque resolve。

每帧只重用当前 fence 已完成的 slot。composite descriptors 也只更新该 slot，防止 CPU/GPU 并发改写。没有 draw/透明禁用时，TAA 仍须生成零 reactive；首版统一执行 clear+空 gather+composite，MSAA 仍在 composite 末尾完成必需 resolve，避免空透明时漏掉最终 HDR。

setup、resize、AA/算法切换按 active mode 创建所需 targets；新资源/layout 初始化为 Undefined。重建前 waitIdle，invalidate descriptor view caches，再销毁 image view/allocation；旧 descriptor set 不再使用，下次该 slot 录制前写入新 view/layout。最终 cleanup 等待 GPU，先清理 composite pass descriptors/pipeline/sampler，再销毁 Renderer images；scene/lighting/IBL 的依赖顺序沿用当前流程。

## 文件级实施范围

| 文件 | 主要修改区域与职责 |
|---|---|
| `include/renderer/transparency.hpp` | mode、weight/debug/order settings；可比较的 CPU 设置 |
| `include/vulkan_manager.hpp`、`src/vulkan_manager.cpp` | 查询/启用 optional independentBlend/sampleRateShading、enabled/attachment-limit getters；复用完整 usage 的 sample count 查询 |
| `include/renderer/scene_draw_list.hpp`、`src/renderer/scene_draw_list.cpp` | buildSceneDrawLists 增加明确的 sortTransparentBackToFront 参数；WBOIT 不计算 depth key/不排序 |
| `include/renderer/passes/forward_lighting_pass.hpp`、`src/renderer/passes/forward_lighting_pass.cpp` | weighted config/pipeline/record；96-byte PC；两套 attachment blend；创建、重建、清理 |
| `shaders/pbr_forward.frag` | domain 3、weighted outputs、权重与 isolated weight debug；保留同一 PBR 计算 |
| 新 `shaders/common/oit_weight.glsl` | 有界权重函数及 Uniform 对照，不包含资源所有权或光照 |
| 新 `include/renderer/passes/oit_composite_pass.hpp`、`src/renderer/passes/oit_composite_pass.cpp` | 1x/Nx fullscreen pipelines、逐帧 descriptor、optional reactive output；通过已有 attachment binding 传入 resolve target |
| 新 `shaders/oit_composite.frag`、`oit_composite_msaa.frag`、`common/oit_composite_common.glsl` | 分别读取 sampler2D/sampler2DMS，复用归一化、coverage、debug/Inf/NaN 数学 |
| `include/renderer/forward_renderer.hpp`、`src/renderer/forward_renderer.cpp` | resolveRenderSettings、requested/active/fallback、N-sample targets/layout；主 scope 延迟 resolve、composite scope 最终 resolve；生命周期 |
| `src/app.cpp` | 模式/debug/order 对照输入；不改变现有 AA/AO/Camera 控制 |
| `src/app_test_scenes.cpp` | 在现有 showcase 中增加可控解析验证子场景/alpha 极值；避免重新布局整个场景 |
| `include/debug/rdc_debug_frame_snapshot.hpp`、`src/debug/rdc_debug_capture_controller.cpp` | 可选 debug 构建中记录透明参数/实际模式，与 Renderer snapshot 对齐 |
| `docs/features/transparency.md`、本页 | 将批准设计转为阶段 2 的实现状态、矩阵、验证记录 |
| `docs/architecture/overview.md`、`frame-lifecycle.md`、`render-pass-catalog.md`、`resource-ownership.md`、`gpu-interface-registry.md` | 实施时登记真实新增 pass、资源、scope、PC/descriptor/format |
| `docs/learning/concept-map.md` | 实施时把过期的 Transparency 未实现条目改为实际状态 |

现有 xmake 使用 src/**.cpp，Shader 由路径加载并编译，新 pass 不要求修改构建清单。现有 material table、loader、ShadowPass、DepthNormalPrepass、TaaPass 的 Shader/descriptor 契约保持原样。PPLL reference 属于独立实现（见 transparency-ppll.md），不在该文件批次；Depth Peeling 已取消实现计划。

## 分阶段实施与验收

以下是同一首版内的实施/验证顺序，MSAA 不作为后续 feature 延期：

1. **能力/模式基础**：实现 optional independentBlend/sampleRateShading、共同 sample count 选择、requested/active/fallback 与排序选择。先证明 Sorted 画面和 AA 切换不回归；通过模拟 capability false 验证 fallback，无需强制更换 GPU。
2. **None AA WBOIT**：新增 targets、weighted gather、独立 composite、STORE depth 和 barriers。先 Uniform 权重、恒定色解析层，再打开既有 PBR 和 DepthWeighted。
3. **MSAA 2x/4x**：匹配 gather samples，主 scope 保存 MSAA HDR/depth，逐 sample composite 与最终 resolve；检查 opaque/透明交界覆盖和空透明 resolve。
4. **FXAA/TAA 与可观察性**：沿用原 post-process 汇合点；composite 输出 reactive；debug views、模式/order 输入、capture metadata；验证禁用/空透明清零与 history invalidation。
5. **压力/生命周期/成本**：showcase 多球、R16/R8、权重极值、高 HDR、resize/minimize/restore、多 slot 与反复切换。记录 gather/composite GPU 时间、CPU 排序省略、资源存储；可用 RenderDoc 测量，不为本 feature 实现完整 profiler。

| 验证内容 | 判据 | 当前状态 |
|---|---|---|
| 无透明 / alpha=0 | HDR 保持 opaque/skybox；reactive=0 | Pending |
| 单层透明 | 非极小数值范围内应与普通预乘混合一致；weight 在分子/分母约去 | Pending |
| 两层恒定色、alpha=0.5、Uniform | accum.a=1、reveal=0.25、coverage=0.75；红/蓝 Cavg=(0.5,0,0.5)，黑背景 HDR=(0.375,0,0.375) | Pending |
| 同相机 Scene/ReverseScene/固定重排 | 原始 HDR 在合理浮点误差内一致；差异图需与 FP16 累积误差区分 | Pending |
| opaque occluder | 被 opaque depth 遮挡的片段不改变 accum/reveal | Pending |
| alpha=1、高 Alpha/强色差 | coverage 正确；记录 WBOIT 颜色近似，不能要求等同精确分层 | Pending |
| 原地旋转与多球穿插 | 不出现整球排序交换造成的跳变；区分权重、PBR、AO/阴影产生的变化 | Pending |
| TAA | reactive=1-reveal；透明开关/切换无旧覆盖率；拖影限制独立记录 | Pending |
| MSAA 2x/4x 完全覆盖解析像素 | 每 sample 与 1x 解析值一致；最终 HDR 为 sample 结果平均 | Pending |
| MSAA 透明轮廓 / opaque occluder 交界 | 分 sample 读取 A/R/opaque 并计算 F_s；对照最终 resolve；遮挡只影响对应 sample | Pending |
| MSAA 无透明 / alpha=0 / 禁用透明 | opaque HDR 仍完成最终 resolve；与 Sorted 的 opaque-only 画面一致 | Pending |
| unsupported / sample count 降级 | requested/active AA、透明模式与原因可观察，不创建错误 pipeline/shader | Pending |
| resize/多 slot/反复切换 | 无旧 view/layout/descriptor 使用，Validation Layer 无新增错误 | Pending |
| Shader/C++ build | 仅在用户明确要求编译后执行，分别记录结果 | Pending |
| GPU 时间/显存 | 同工作负载记录 Sorted 与 gather+composite，硬件与 revision 固定 | Pending |

数值误差阈值在实现后按解析场景、FP16/UNORM 格式和深度复杂度建立，不能要求浮点逐位一致。Sorted 只作为行为/成本对照，不是相交球体的 ground truth；复杂场景的质量对照使用已接入、待验证的 PPLL reference，并要求参考帧未发生节点溢出或排序/遍历截断。

## 已确认的主要取舍

1. 首版覆盖 None/FXAA/TAA/MSAA；MSAA 采用逐 sample composite 后 resolve，不增加 depth resolve 或 OIT 中间 resolve 图。
2. 采用 R16 reveal 精度优先、R8 能力回退。
3. 采用 optional independentBlend/sampleRateShading + 能力不足时 Sorted fallback，暂不做双 gather/其他 packing fallback；相同能力组合优先 4x 后 2x。
4. gather 保留在 ForwardLightingPass、新增独立 OitCompositePass；使用现有 PBR Shader 的 specialization domain 扩展。
5. 采用可调线性视深度权重 + Uniform 对照，以及默认保留 Sorted 便于验收；参数视觉校准不能由静态设计代替。

上述取舍已由用户确认并接入代码。FP32 accumulation、PPLL reference 等扩大范围的工作需另行设计；2026-10-08 已将后续 reference 选定为 PPLL，并取消 Depth Peeling 实现计划。Implemented 表示代码接入，不能代替下表 Pending 的 GPU/视觉验收。


## 本轮静态核对与运行入口

- 2026-10-07：代码接入 None/FXAA/TAA/MSAA 2x/4x，静态核对 PC offsets/descriptor 数量、sample count、主 scope STORE 与 composite 最终 resolve、空透明路径和 image/cache 销毁顺序。
- 已执行 git diff --check；20 个涉及源码文件的词法括号/include 检查、PC offset 声明与 Shader 对照、descriptor 容量/Shader 变体/方法声明检查通过。该检查不执行 C++ static_assert，也不证明类型检查或 Vulkan 运行时正确。
- 独立数学参考计算通过：Uniform 红/蓝 alpha=.5 得到黑背景 (.375,0,.375)；构造的不同 sample 输入显示逐 sample 合成与提前 resolve 的结果不同。未将这些 CPU 算式结果当作 GPU 验证。
- Showcase 保留既有布局，增加下方红/蓝 alpha=.5 的平面重叠区及 alpha=0/1 小卡片；T 进入 WBOIT，U 切 Uniform，B 使用基础色，V=0 为正常输出，P 比较提交顺序。默认仍为 Sorted。
- 原始解析量：accum=(.5,0,.5,1)、reveal=.25、coverage=.75。最终 HDR=(.375,0,.375)+.25*opaqueHDR；只有 opaqueHDR=0 时最终 RGB 才为 (.375,0,.375)。黑色 PBR 背板仍可能有反射，需用 O 关闭透明读取同相机 opaque HDR，不能把屏幕黑色当数学零。
- MSAA 先读每 sample 的 A/R/background 计算 F_s，再核对 native HDR 为平均 F_s；透明/不透明轮廓边界不使用全覆盖像素的解析常量。
- 未执行 Shader/C++ 编译、应用启动、Validation Layer、RenderDoc、截图比较或 GPU 时间/显存实测。上述运行验收保持 Pending。
