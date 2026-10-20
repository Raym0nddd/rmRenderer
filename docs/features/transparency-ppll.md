# PPLL reference 首版（single-sample 与 Coverage-mask MSAA）

## 状态与范围

- 实现状态：Implemented（代码接入，2026-10-14 工作区，未提交）。
- 2026-10-16 基线的 Shader/C++ build、Validation Layer、RenderDoc、视觉、性能、resize/模式切换验收记录为 Pending；不代表后续诊断修改已经通过 GPU 验收。
- 2026-10-20 基于 `510bec5` 加本地 allocator A/B 修改：CAS 重试改为单次 fetch-add。SDK 1.4.341.1 的 `glslc -O` 编译四个 PPLL entry、`spirv-val --target-env vulkan1.3` 校验均通过；现有 Windows x64 Debug/MSVC 2022 配置下 `xmake build rmRenderer` 编译与链接通过（13.485s）。修改后的运行与崩溃回归仍 Pending。
- 静态检查：C++ delimiter、Shader include 路径、共享 PBR 数学/着色主体与原实现的机械对照通过；这不证明编译或 GPU 正确性。
- 定位：Sorted/WBOIT 的分层 Alpha coverage 参考。None/FXAA/TAA 为单采样 PPLL；MSAA 2x/4x 为 Coverage-mask Gather + per-sample Resolve + premultiplied Blend + hardware Average resolve。
- 不包含物理 transmission/refraction、透明阴影、多层 motion、node compression、tail blending、per-sample Gather 或 GPU profiler。

## 数据流与代码边界

```text
opaque + skybox (STORE HDR/depth，OIT 不提前 resolve)
→ per-frame Clear head/status/counters
→ unsorted BLEND Gather (PBR once per pixel-frequency invocation，LESS/no depth write)
→ fragment storage write/read barrier
→ Resolve (sort + premultiplied alpha)
→ LOAD/blend HDR；TAA 同时输出 reactive；MSAA 逐 sample Blend 后 hardware resolve
→ native HDR → optional TAA → Tone Mapping → optional FXAA
→ counter copy → 当前 slot fence 完成后 CPU invalidate/readback
```

- `ForwardRenderer::recordCmd` 只对 Sorted 排序；P 反转三种模式的透明提交序列。
- `src/renderer/forward_renderer_ppll.cpp` 实现同一 Renderer 的 PPLL 创建/销毁、barrier、录制与 readback，不引入另一层 GPU owner。
- `ForwardLightingPass` 拥有 Gather pipeline 与 set 6 layout/per-frame sets；Gather 与 UBO/IBL/AO sets 从同一个 pass pool 分配，绑定现有 camera/material/IBL/light/shadow/AO sets 0～5。
- `PpllResolvePass` 拥有 fullscreen single/MSAA pipeline 与 set 0 的 layout/pool/per-frame sets。
- `renderer/ppll.cpp` 只共享四个 descriptor bindings 的 layout 创建与 descriptor write；各 consumer 显式分配自己的 sets，Renderer 在初始 setup 和 idle 重建后刷新所有 slots，record 只绑定。
- `common/forward_scene.glsl` 定义公共输入、sets 0～5 和 112-byte PC；`common/forward_surface.glsl` 只提供基础色采样与 PBR/IBL/阴影函数，不声明输出或 main。Forward/Gather entries 显式完成 coverage、调试着色和 attachment/storage 输出，PPLL Gather 不再由公共 main 内宏选择。
- GlslCompiler includer 返回拥有内存的绝对 source name，使多层 include 相对实际包含文件解析；ReleaseInclude 释放 name/content。

## GPU 资源与接口

所有数据资源直接平铺在 `SceneFrameTargets`，使用 `ppllHead/ppllPixelStatus/ppllNodes/ppllCounters/ppllReadback` 及 `ppll*` 状态字段，按 currentFrame（两帧并行）持有。只有 active PPLL 分配；不再嵌套 `PpllFrameResources`。

| 资源 | 格式 / usage | Producer / consumer | 初始化 |
|---|---|---|---|
| head | R32_UINT，2D view，1 sample/1 mip/1 layer，STORAGE/TRANSFER_DST | Gather imageAtomicExchange / Resolve imageLoad | 0xffffffff |
| pixelStatus | 同上 | Gather/Resolve 原子 error bits | 0 |
| nodes | device-local SSBO；std430 stride 32 | Gather 独占节点写入 / Resolve 读取 | 不清空，只有当前 head 可达节点有效 |
| counters | 32-byte SSBO，STORAGE/TRANSFER_SRC/TRANSFER_DST | Gather/Resolve atomic / transfer copy | 0 |
| readback | host-visible、persistent mapped、TRANSFER_DST | GPU copy / CPU fence 后读取 | 首次 Pending |

Storage images 无 sampler/mipmap；clear 使用 TransferDstOptimal，Shader 使用 GENERAL。节点 RGB 为 FP32 scene-linear premultiplied radiance，Alpha 为 coverage；depth 为 regular-Z gl_FragCoord.z [0,1]。

`PpllNode`：RGBA offset 0、depth 16、next 20、stableDrawKey 24、coverageMask 28；align 16、stride 32。C++ sizeof/offset 与 GLSL std430 一致。

`PpllCounters` 八个 uint32：allocatedNodes 0、poolOverflowFragments 4、poolOverflowPixels 8、sortOverflowPixels 12、traversalOverflowPixels 16、invalidLinkPixels 20、invalidValuePixels 24、maxChainLength 28。

Gather set 6 / Resolve set 0：binding 0=head storage image、1=node storage buffer、2=counter storage buffer、3=status storage image；全部 fragment stage。每个 consumer 为每帧预留 2 storage images + 2 storage buffers；Gather 配额计入 Forward 现有 pool，Resolve 独立持有 pool。frameCount=F 时 Forward pool 共 F 个 UBO、3+F 个 combined samplers、2F 个 storage images、2F 个 storage buffers、3F+1 个 sets。

所有 Forward push constants 为 112 bytes：保留原 0～92 offsets，追加 stableDrawKey 96、nodeCapacity 100、reserved 104/108；vertex 仍读取 model/material prefix。Resolve PC 为 16 bytes：capacity 0、debugView 4、maxTraversal 8、inspectedLayer 12。Resolve specialization id 0 为 maxSortedFragments，默认 64、API 允许 1～128。

## Gather、排序与 Blend

Gather 只写通过 opaque early depth test 的片元；helper invocation 不访问 storage，Alpha 0 不分配节点。2026-10-20 A/B 诊断版将全局饱和 CAS 重试改为单次 `atomicAdd(allocatedNodes, 1)`，用于隔离 CAS 竞争造成 GPU hang 的假设。返回编号达到 capacity 时只计溢出，不更新 head、不访问 node pool；成功分配后 atomic exchange head，保存旧 head 为 next。Gather 不读取其他节点，Resolve 在完整 storage barrier 后开始读取；descriptor、节点布局、pass 顺序及 barrier 均未因该实验改变。

诊断版的 `allocatedNodes` 表示含溢出的申请数，不再饱和；实际存储数为 `min(allocatedNodes, nodeCapacity)`，CPU 日志分别显示 nodes 与 attempts，capture JSON 的原 `allocatedNodes` 字段也采用申请数语义。单帧申请数必须小于 2^32；若领取到 `0xffffffff`，额外标记 INVALID_LINK 以拒绝该参考帧。这是回绕检测，不是任意过绘制下的安全分配方案；不能据此允许计数回绕后继续作为正确参考输出。

Resolve 对当前 sample 的节点按 depth 近到远、stable draw key、premultiplied RGBA、mask 的确定性 tie-break 排序。完全共面层的顺序是人为约定，没有天然唯一物理顺序。

```text
P = 0; T = 1
P += T * node.premultipliedColor.rgb
T *= 1 - node.alpha
output = (P, 1-T)
```

HDR LOAD，color/alpha blend 均为 ONE/ONE_MINUS_SRC_ALPHA。TAA reactive CLEAR=0，输出 vec4(1-T)，使用与 HDR 完全相同的 blend/write state，得到 coverage，不要求 independentBlend。HDR 通过 attachment Blend 读取，不在 Shader 中采样。

## MSAA 与能力回退

- Gather rasterization/depth 为 2x/4x；head/status 始终单采样，node pool 按 pixel 预算，不乘 sample count。关闭 sample shading/A2C，不读 gl_SampleID。
- MSAA Gather 单独 Shader 必须启用 GL_ARB_post_depth_coverage，声明 early_fragment_tests + post_depth_coverage，保存 gl_SampleMaskIn[0]。仅 early tests 不足以保证 mask 剔除遮挡样本。
- Resolve 用 gl_SampleID，sample shading/minSampleShading=1；每个 sample 筛选其 mask 节点、排序并混合。它可能重复遍历/排序，但不增加 Gather 的 PBR 次数和 node 数量。
- opaque HDR/depth STORE；Resolve LOAD multisample HDR，逐 sample Blend 完毕后 Average resolve 到 native HDR。空透明/关闭透明也执行 Clear/Resolve，保证 native HDR 和 TAA reactive 已初始化。
- 设备按支持启用 fragmentStoresAndAtomics 与 VK_EXT_post_depth_coverage；MSAA 还要求已启用 sampleRateShading。查询 R32 storage atomics/full usage，以及 set/storage/output/PC limits；不支持时保留 requested PPLL，active 回退 Sorted，记录原因。
- PPLL buffer/image/view allocation 失败释放 partial 资源并回退 Sorted；不因请求 MSAA 自动关闭 AA。

## 容量、统计与参考有效性

默认平均 8 nodes/pixel、256 MiB/frame 硬预算；实际 capacity=min(width*height*8, budget/32, maxStorageBufferRange/32, uint32 index limit)，使用 CPU uint64 算术。1080p 未裁剪 8 层 node pool 为 506.25 MiB/frame；默认预算实际最多 256 MiB/frame，head/status 另需约 15.82 MiB/frame，两帧约 543.64 MiB（未含其它 renderer targets）。容量值、内存与请求层数有日志，不承诺任意场景 8 层均可保存。

排序上限默认 64：单采样按像素，MSAA 按 sample 的存活节点；遍历保护默认 1024（允许至 4096），作用于共享链表。maxChainLength 是已遍历的最大链长，超限时仅为下界。

Error bits：1=pool overflow、2=sort overflow、4=traversal overflow、8=bad index/link、16=non-finite node/FP32 result。MSAA 使用 imageAtomicOr 去重，每类 error pixel 只统计一次；任何异常均排除参考帧，并在正常输出显示诊断色。不存在 tail-blended fallback reference。

`PpllStatistics` 带独立 frameSerial、capacity、available、referenceOutput；只能在对应 slot fence 后取得。`isReferenceValid()` 要求正常透明输出（未关闭、未选择 debug view）且所有 error pixel counters 为零。它表示数据完整性和当前采样模型内可作为参考，不证明最终 FP16 attachment 范围、材质输入、驱动行为或视觉验收；高 HDR 数值仍需检查 native HDR 是否发生 FP16 overflow。

Capture manifest 记录即将录制的 PPLL serial/capacity/settings，并单独记录 lastCompletedPpllStatistics，禁止把旧 serial 的零溢出统计当成当前 capture 的证据。

Coverage-mask 节点只有一个共享深度与颜色，无法恢复同一像素内随 sample 改变的透明层顺序。MSAA 参考仅限 pixel-shaded/shared-depth 模型；single-sample 完整排序用于严格层次对照。比较线性 native HDR，置于 TAA/FXAA/tone mapping 前，并对齐相机/jitter/material/lighting。

## 同步与生命周期

| 边界 | Stage/access |
|---|---|
| 上次 head/status → clear | fragment storage read/write → transfer write；GENERAL → TransferDstOptimal |
| clear → Gather | transfer write → fragment storage read/write；→ GENERAL |
| 上次 node read/write → 本帧 write | fragment storage read/write → fragment storage write（覆盖截断后未读节点的 WAW） |
| opaque depth → Gather | early/late depth write → early/late depth read；attachment → read-only |
| Gather → Resolve | fragment storage write → storage read/read-write（head/nodes/status/counters） |
| opaque HDR → Resolve Blend | color attachment write → color attachment read/write |
| reactive reuse/clear → Blend | prior fragment sampled read → color attachment read/write |
| counters → readback | fragment storage write → transfer read；copy write → host read |
| HDR/reactive → post-process | color attachment write → fragment sampled read，沿用 Renderer 现有边界 |

全部同一 graphics queue，barriers 在 rendering scope 外，不转移 queue ownership。CPU statistics 读取前 vmaInvalidateAllocation，不为统计额外 waitIdle。模式、容量、sort specialization、AA 与 resize 重建沿用 waitIdle 安全点；GPU images 的 view/image/allocation 与三份 buffers 在该点销毁。descriptor 引用只在初始 setup 或资源重建后更新；每帧 clear/写入 buffer 内容、TransferDst/GENERAL 转换无需重写 descriptor；consumer pass cleanup 在 images cleanup 前。camera cut/模式/调试变化使 TAA history 失效。

## Descriptor 与统计读回的执行边界

- 初始 setup：创建 targets → lighting/resolve pass 创建 layouts/pools/sets → `passesInitialized=true` → `refreshPpllFrameResourceDescriptors()` 写入全部 slots。
- resize/AA/mode/capacity 等重建：先完成现有 GPU idle 安全点 → 重建 targets → 刷新全部 slots 的 image view、buffer handle/range → 继续录制。allocation fallback 到 Sorted 时不刷新未完成的 PPLL 资源。
- Gather/Resolve record 只绑定各自 set。`getPpllFrameBinding()` 描述 Shader 使用时的 GENERAL layout；descriptor write 本身不进行 image transition，也不复制资源内容。

| 统计阶段 | Producer → consumer / 操作 |
|---|---|
| counters 重用 | 上次 fragment storage/copy read → transfer write；fillBuffer 清零 32 bytes |
| Clear → Gather | transfer write → fragment storage read/write |
| Gather → Resolve | fragment storage write → fragment storage read/write |
| Resolve → copy | fragment storage write → transfer read；copy 32 bytes 到本 slot readback |
| copy → CPU | transfer write → host read barrier；随后随 frame command buffer 提交 |
| slot 下次重用 | base `drawFrame` 等待该 slot fence → `consumePpllStatistics` invalidate → memcpy → 再录制提交 |

每个 slot 的 readback 使用 host-visible persistent mapping；mapping 只保留有效 CPU 指针，fence 证明 GPU copy 完成，invalidate 处理非 coherent 可见性，三者职责不同。CPU 读到的是该 slot 上一次提交的 serial。`statisticsPending` 在录制时表示待消费，不能当作完成信号；CPU 不 flush，也不为统计额外 waitIdle。Resolve 的逐节点 isnan/isinf 检查保持始终开启，不增加诊断 specialization constant。

## 控制、场景与待验收

- T：Sorted/WBOIT/PPLL；P：反转提交；O：透明开关；B：三种透明模式共用基础色验证。
- V：当前 OIT debug；PPLL 显示 chain/coverage/status/sorted depth/sample mask。
- K：PPLL sort 64/16；J：node pool 256/1 MiB；L：观察层；R：已完成 serial 统计。容量键在 requested PPLL（包括 allocation fallback）下仍可操作；资源容量改变会等待 GPU 空闲并重建。
- Showcase 的 `addPpllLayerLimitPatch` 构建 32 层 RGB、alpha=0.08 的透明片（只复用三份材质），K=16 应产生 sort overflow；`addPpllCoverageMaskPatch` 构建 red opaque/alpha=1 green BLEND/blue opaque 的半宽遮挡区域，用于检查 post-depth mask 和逐 sample Blend。层数、间距、尺寸与位置均使用命名常量。

| 检查 | 状态 |
|---|---|
| 本次 allocator A/B 修改的 Shader/C++ 编译与链接 | 2026-10-20，`510bec5` 加本地修改：四个 PPLL entry 的 glslc/SPIR-V 校验通过；Windows x64 Debug `xmake build rmRenderer` 通过；临时 SPIR-V 已清理 |
| Validation + Synchronization Validation | Pending |
| RDC head/node/status/counters/sample mask | Pending |
| 两层解析颜色、Alpha 0/1、32 层/K 边界 | Pending |
| 正反提交，交叉三角形、MSAA partial occlusion | Pending |
| None/FXAA/TAA/MSAA 2x/4x，空透明，fallback | Pending |
| resize/minimize/restore/toggle，全部 frame slots | Pending |
| Gather/Resolve timing，private-array spill，allocator A/B 对照 | Pending |

## 固定外部依据与适配

- NVIDIA nvpro `b1102ac7c779af6539191dfe96cc8e4abc6627fa`：[Gather/post-depth mask](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/b1102ac7c779af6539191dfe96cc8e4abc6627fa/shaders/oitColorDepthDefines.glsl)、[PPLL Shader](https://github.com/nvpro-samples/vk_order_independent_transparency/blob/b1102ac7c779af6539191dfe96cc8e4abc6627fa/shaders/oitLinkedList.frag.glsl)。借鉴共享节点 + mask；不采用压缩颜色、tail blend 或先平均透明结果再 Blend。
- Khronos Vulkan-Samples `177edebf0cd7d4f669667e49f052cfb56b17e004`：[gather](https://github.com/KhronosGroup/Vulkan-Samples/blob/177edebf0cd7d4f669667e49f052cfb56b17e004/shaders/oit_linked_lists/gather.frag)、[combine](https://github.com/KhronosGroup/Vulkan-Samples/blob/177edebf0cd7d4f669667e49f052cfb56b17e004/shaders/oit_linked_lists/combine.frag)。借鉴 head/SSBO/atomic；本项目用 dynamic rendering、显式每帧 clear 与 Sync2。
- [VK_EXT_post_depth_coverage](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_post_depth_coverage.html)：post-depth SampleMask 契约；[SampleId](https://docs.vulkan.org/refpages/latest/refpages/source/SampleId.html)：per-sample Resolve 能力；[Limits](https://docs.vulkan.org/spec/latest/chapters/limits.html)：descriptor/PC/buffer range 边界。
