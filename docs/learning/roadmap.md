# rmRenderer 学习与实现路线

本路线同时服务两个目标：逐步建设现代 Vulkan Renderer，以及让学习者能够解释每个系统的原理、工程边界和验证方法。完成状态必须以当前代码和实际验证结果为准。

路线图分开记录实现和验证：`Proposed / In Progress / Implemented` 只描述代码或设计落地程度；build、Validation Layer、RenderDoc、视觉、性能和生命周期检查由具体 checklist 与证据记录。整个目标只有满足文末“每个里程碑的工程完成标准”后才标记为 Complete。理解检查属于可选学习记录，不影响工程完成状态。

## 当前基础

- Vulkan 1.3、dynamic rendering、Synchronization2 和 VMA。
- `ForwardRenderer` 前向 PBR 渲染入口。
- glTF mesh/material/image/sampler 加载与 `RenderScene` GPU 输入。
- bindless-style material texture/sampler tables。
- environment、irradiance、prefiltered environment 和 BRDF LUT 的 IBL 预处理与采样。
- directional、point、spot light 数据路径。
- Stable CSM、point cubemap 和 spot 2D shadow maps。
- cubemap compute 与 Image2D blit mipmap 生成。
- Vulkan object naming 与 frame/shadow/forward/IBL/mipmap debug labels。
- 已完成第一版 Pass/Pipeline 职责拆分：`ForwardRenderer` 固定编排 `ShadowPass`、`ForwardLightingPass` 与 `SkyboxPass`，各 pass 持有自己的 pipeline state 和相关 descriptor。

Pass/Pipeline 抽象已不再作为近期里程碑。RDG（Render Dependency Graph）实现保留为未来目标，从 resource usage metadata、依赖验证和 barrier generation 逐步推进，见 `docs/features/render-graph.md` 及下文的参考要求。

2026-10-30：独立 [Render Debug 面板](../features/render-debug-panel.md) 已代码接入，用于 AA/AO/Transparency/Reflections 设置，不要求先实现目标 10～11 的 World/完整 Editor；本轮构建与 GPU 验收 Pending。场景入口继续直接选用测试函数，已移除 Chess bool/场景反射 CLI。

## 近期目标与依赖

| 顺序 | 目标 | 关键前置 | 可观察结果 |
|---:|---|---|---|
| 1 | HDR 与 Tone Mapping Post-process Pass | 当前 pass 基线、swapchain resize | 可检查的线性 HDR attachment 与正确 sRGB 输出 |
| 2 | App 输入模块 baseline | GLFW window/event loop、明确的 App 生命周期 | 集中采集键鼠状态，并能驱动 Camera 与 Renderer 设置 |
| 3 | FXAA、TAA 与 MSAA 可切换 AA | HDR/Post-process、App 输入模块；TAA 依赖 motion/history；MSAA 依赖可配置 multisample attachments | 四种模式在同一场景、相机和输出分辨率下切换比较 |
| 4 | SSAO 与 GTAO | 单采样 AO depth、view-space 重建、AO/Forward 合成边界 | 可切换 SSAO/GTAO，并只遮蔽间接环境光 |
| 5 | HDR 后处理质量栈 | HDR intermediate、Tone Mapping baseline、稳定 AA 汇合点 | Bloom、自动曝光、ACES 与 color grading 可独立开关和对照 |
| 6 | Clustered Forward+ Lighting | depth 输入、稳定 light buffer、compute 与 overflow 统计 | 大量动态光源时只遍历当前 cluster 的 light list |
| 7 | 透明渲染、WBOIT 与 PPLL reference | glTF alpha mode、HDR/depth load、透明 render queue；PPLL storage/atomic 能力 | OPAQUE/MASK/BLEND 正确，WBOIT 稳定混合；PPLL 提供逐片元排序的质量参考 |
| 8 | Hi-Z 与 SSR/SSSR | 可采样 depth、depth pyramid、normal/roughness、motion/history | 屏幕空间动态反射可回退到现有 IBL，并可观察命中置信度 |
| 9 | 阴影质量升级 | 现有 Stable CSM、point/spot shadow、统一 shadow sampling | cascade 过渡稳定，PCSS 产生可控 contact-hardening soft shadow |
| 10 | 资源管线与 EnTT GameWorld 场景图 | stable asset/version、JSON schema、层级 transform 与 Renderer 同步边界 | JSON 场景可存取；层级与资源 reload 可增量同步模型、灯光和摄像机 |
| 11 | ImGui 简易编辑器 | App 输入模块、World、实体选择、transform dirty 同步 | 可选择实体并修改平移和旋转 |
| 12 | Render Validation 管线 | 确定性场景、线性输出、参考渲染器适配 | 生成差异图、统计误差及最大误差位置 |
| 13 | 基础性能工具 | 稳定 pass label、per-frame 生命周期 | CPU scope 与 GPU pass timestamp 可延迟读取和汇总 |

性能采样和验证夹具是横向基础设施，应在目标 5～9 的性能敏感算法开始前逐步具备最小能力；编号表示完整里程碑的验收顺序，不禁止提前接入 timestamp、固定测试场景和 debug view。

## Vulkan Tutorial 逐项学习与重构轨道

[Khronos Vulkan Tutorial 总参考](../references/khronos-vulkan-tutorial.md) 的全部导航条目都进入长期学习范围。按教程逐项检查时，已有功能先做差异审计再决定是否重构；未有功能先建立 feature 设计。教程顺序是学习/审计顺序，不自动改写上表的实现优先级。

- [ ] 资源管线与 GameWorld 场景图：目标 10 实现时必须参考 “Advanced glTF: High-Performance Character Pipelines”；首阶段固定 asset/import/World/RenderWorldSync 边界，后续再分别推进 compute skinning、animation、physics/IK、morph 和 tooling。
- [ ] [AI-Assisted Vulkan 开发基础设施](../features/ai-assisted-vulkan-tooling.md)：参考 AI + RenderDoc、Vulkan Registry/GPUInfo MCP 和 Agentic Automation；先做只读、可追溯的本地诊断工具。
- [ ] [Synchronization2 最佳实践](../features/synchronization2-best-practices.md)：系统审计 barrier、layout、queue ownership、frames in flight、upload 和 resource retirement；timeline semaphore 按下文专项目标逐步引入，多队列仍需明确契约与 profiling 依据。
- [ ] 其余教程条目按固定版本 nav 顺序登记阅读结果；涉及算法、架构或新扩展时补充论文、Specification/Khronos sample 与成熟 engine 证据。

## 目标 1：HDR 与后处理基础

学习目标：理解 scene-referred HDR 到 display output 的完整颜色数据流。

- [x] 为每个 in-flight frame 创建 `R16G16B16A16_SFLOAT` 原生 HDR color target。
- [x] Forward/Skybox 写入线性 HDR，独立 fullscreen post-process pass 采样它。
- [x] 实现固定 exposure、Reinhard baseline 和正确的 sRGB swapchain 输出。
- [ ] Render Debug overlay 已放在 Tone Mapping/最终 AA 后的单采样 swapchain LOAD scope；待本轮构建、Validation/resize/视觉验收，UI 不进入 HDR/SSR/TAA/FXAA。
- [ ] 验证 resize、minimize/restore 和 format-dependent pipeline 重建。

详细设计：`docs/features/post-process.md`。

## 目标 2：App 输入模块 baseline

学习目标：建立由 App 统一拥有、按帧更新且可显式路由的输入边界，避免 Camera、Renderer 和未来 Editor 分别查询 GLFW 或争抢 callback。

- [x] 由 App 拥有输入模块并统一安装/恢复 GLFW keyboard、mouse button、cursor、scroll、focus callback。
- [x] 记录按键与鼠标按钮的 `down / pressed / released` 状态，以及每帧 cursor delta、scroll delta 和窗口 focus。
- [x] 在 `glfwPollEvents()` 前建立新帧边界，事件轮询后发布当帧只读输入状态；不跨帧保存事件裸指针。
- [x] App 把用户意图显式转换为 Camera 操作与 Renderer 设置；Renderer 不直接依赖 GLFW key code。
- [x] 已接入自由/轨道 Camera 与 `None / MSAA / FXAA / TAA` 运行时选择。
- [ ] 验证持续输入、单次触发、同帧 press/release、失焦、恢复和 cursor capture 行为。
- [ ] Render Debug 已在 App Camera 映射处接入 WantCapture gating；InputSystem 仍采集原始状态，GLFW backend 自动 chain；本轮输入/失焦回归 Pending。完整 Editor 的 viewport hover/focus 策略后续再接入，不新增通用事件总线/action mapping。
- [x] cleanup 时恢复 callback/输入模式，确保 window 销毁前不残留指向 App、Camera 或 Editor 的悬空用户数据。

## 目标 3：三种 AA 对比

学习目标：比较覆盖率多采样、单帧屏幕空间边缘滤波与时间重建的质量、稳定性、资源和性能成本。

- [ ] FXAA：代码已在 tone-mapped linear/LDR color 上实现边缘检测、方向性端点搜索与 sub-pixel blend；待 build、Validation Layer、RenderDoc、视觉和性能验证后完成验收。
- [ ] TAA：baseline 已在 tone mapping 前接入 jittered HDR color、depth、motion vector 和双 history；待 build、Validation Layer、RenderDoc、视觉与性能验证。
- [x] MSAA：以 native resolution 创建 multisampled HDR/depth attachments，并在 Forward dynamic rendering 内 resolve 到单采样 HDR。
- [x] 提供互斥的 `None / FXAA / TAA / MSAA` 运行模式；baseline 不叠加多种 AA。
- [ ] TAA 支持 resize、camera cut、场景重载、算法切换时的 history invalidation。
- [ ] 对静止边缘、camera pan、运动物体、细线和高亮区域建立截图、视频、GPU 时间与资源成本对比。

详细设计：`docs/features/fxaa.md`、`docs/features/taa.md`、`docs/features/msaa.md`。

## 目标 4：SSAO 与 GTAO

学习目标：理解 AO 半球可见度、屏幕空间 height-field 近似、view-space 重建、空间滤波，以及 AO 在前向 PBR 中只调制间接环境光的合成边界。

- [x] 完成 SSAO/GTAO 的初步算法范围、pass 顺序、资源所有权、同步、MSAA/TAA 兼容和分阶段验证设计。
- [ ] 已接入 `DepthNormalPrepass`：单采样 depth 与 view-facing 插值 view-space mesh normal；待中间结果可视化及重建误差验收。
- [ ] correctness-first SSAO、Hammersley cosine hemisphere、8×8 blue-noise rotation、TAA temporal scramble 与 shared depth/normal-aware bilateral filter 已接入代码；首版于 2026-09-06 通过编译和运行检查，2026-09-07 common include/blue-noise 重构待重新编译，之后继续 RenderDoc、视觉正确性与性能验收。
- [ ] 参考 FidelityFX CACAO 评估半分辨率、depth mip/de-interleave、edge-aware upsample 与自适应采样；不直接引入完整 FidelityFX SDK 抽象。
- [ ] GTAO baseline 已接入 weighted linear-depth 5 mip prefilter、Hilbert/R2 slice/step sampling、horizon integration 与 depth/normal-aware 5x5 空间滤波；已完成一次 Sponza 视觉检查，黑色条状伪影明显改善，AO 强度仍待校准；文档所述实现待 build、Validation Layer、RenderDoc 与性能验收。
- [ ] Forward PBR 已采样最终 AO visibility，并修正 glTF 独立 occlusion texture/strength；仅调制 diffuse IBL。待组合场景与 RenderDoc 验收。
- [ ] 已提供互斥的 `None / SSAO / GTAO` AO mode；待完成 None/MSAA/FXAA/TAA 组合、resize、mode switch、Validation Layer、RenderDoc、视觉与性能验证。

详细设计：`docs/features/gtao.md`。

## 目标 5：HDR 后处理质量栈

学习目标：在 scene-linear HDR、display-referred linear color 与最终输出编码之间建立可解释的后处理顺序。

- [ ] 实现独立 `BloomPass`：带 threshold 与 soft-knee 的 prefilter、downsample/upsample mip chain，以及 tone mapping 前的 scene-linear HDR 合成；分阶段目标见下文。
- [ ] 通过 luminance histogram 或等价可验证方案计算自动曝光，支持 percentile clipping、明暗适应速度和 camera cut/reset。
- [ ] 在保留 Reinhard 对照路径的同时实现 ACES fitted tone mapping，明确 working space、白点和输出编码假设。
- [ ] 实现 3D LUT color grading baseline，固定其位于 tone-mapped linear color 与最终 sRGB/显示编码之间的合成位置。
- [ ] 为 Bloom、exposure、tone mapper 与 color grading 提供独立开关、中间纹理可视化、GPU timing 和固定 HDR 测试图。

现有 baseline 与质量阶段共同记录在 `docs/features/post-process.md`；实现前补齐 histogram、Bloom mip 资源和 3D LUT 的具体 Vulkan 契约。

### Bloom Pass（Proposed）

目标：让高亮与 emissive 区域产生可控的屏幕空间光晕。输入为现有 AA 分支汇合后的单采样 scene-linear HDR，输出为低分辨率线性 HDR Bloom texture；首版在 TAA resolve/MSAA resolve 后生成 Bloom，并在 exposure 与 tone mapping 前合成，FXAA 与最终输出编码继续位于其后。

- [ ] Prefilter：提取高亮贡献，通过 threshold 与 soft-knee 平滑过渡；首版 threshold 使用 scene-linear HDR 单位，明确其与后续 exposure 的关系。
- [ ] Downsample：从半分辨率开始构建滤波后的多级 HDR 图像，逐级扩大有效光晕范围，避免只用普通 mipmap blit 代替 Bloom 滤波。
- [ ] Upsample：从最小级向上逐级滤波、加权累积，提供 intensity 与 radius/scatter 控制，并约束不同级数下的亮度增益；可对照 Filament 的 [downsample](https://github.com/google/filament/blob/main/filament/src/materials/bloom/bloomDownsample.mat) 与 [upsample](https://github.com/google/filament/blob/main/filament/src/materials/bloom/bloomUpsample.mat) 滤波实现。
- [ ] 接入：由 `ForwardRenderer` 在当前 `toneMappingInput` 选择完成后编排 `BloomPass`，通过 `PassImageBinding` 传入资源；扩展 `ToneMappingPass` 同时采样原始 HDR 与 Bloom，在 Shader 内先计算 `hdr + intensity * bloom`，再执行现有 exposure/Reinhard，避免回写 TAA history 或额外增加全分辨率 HDR 合成输出。
- [ ] Vulkan 资源契约：frame/resource 层拥有每个 in-flight frame 的浮点 Bloom 图像，首版评估 `R16G16B16A16_SFLOAT` 与 fullscreen graphics 路径；pass 持有采样 descriptor、linear clamp sampler 和录制状态。为各级建立明确 view/subresource 与 Synchronization2 依赖，避免同一 subresource 同时采样和 attachment 写入；覆盖 resize、descriptor 失效、安全更新与销毁。
- [ ] 验收：提供开关、高亮提取及各级滤波 debug view、GPU timing；检查 intensity 为 0 时与现有输出一致，验证高亮小物体移动、屏幕边缘、不同分辨率、resize 和 None/MSAA/FXAA/TAA 组合。先完成可观察 baseline，再校准滤波稳定性与带宽成本。

该目标可基于现有固定 pass 编排实现；后续 RDG 接入时登记相同的读写、subresource 与生命周期契约。

## 目标 6：Clustered Forward+ Lighting

学习目标：理解 screen tile、view-space depth slice、light bounds、compact light list 和 Forward fragment light lookup。

- [ ] 保留当前固定容量 Forward light loop 作为 correctness 与性能对照。
- [ ] 建立 3D cluster indexing、depth slice 和 point/spot light conservative bounds，并提供 cluster ID/light count 可视化。
- [ ] 实现 compute light assignment、cluster offset/count 与 light index buffers，明确容量、overflow 统计和 fallback。
- [ ] 记录 compute write 到 fragment read 的 Synchronization2 barrier，以及 per-frame buffer 创建、复用和销毁责任。
- [ ] 在固定 draw count 下递增 light count，对比当前 Forward loop 与 Clustered Forward+ 的 GPU 时间和带宽。

详细设计：`docs/features/clustered-lighting.md`。

## 目标 7：透明渲染、WBOIT 与 PPLL reference

学习目标：区分 alpha test、传统 alpha blend、精确排序与有界内存的 order-independent approximation。

当前进度：glTF Alpha 语义、按 submesh 的 draw list、opaque/masked 分桶、Sorted Premultiplied Alpha Blend、TAA reactive mask 和 WBOIT（含 MSAA）已接入代码，构建与运行验收仍待执行，因此以下验收项暂不勾选。2026-10-14 PPLL single-sample 与 Coverage-mask MSAA + per-sample Resolve/Blend 已接入，全部编译/GPU/视觉验收 Pending；2026-10-08 将下一步算法选定为 PPLL 高质量 reference，优先正确性与质量对照，性能和显存优化不是首要目标；取消 Depth Peeling / Dual Depth Peeling 实现计划。

- [ ] 正确导入和分类 glTF `OPAQUE / MASK / BLEND`，让 MASK material 的 discard、depth 与 shadow 行为保持一致。
- [ ] 实现 back-to-front sorted alpha blend baseline；透明 pass 读取 opaque HDR/depth、关闭 depth write，并在 TAA/tone mapping 前合成。
- [ ] 实现 Weighted Blended OIT accumulation/revealage attachments 与独立 composite pass，明确 HDR blend equation 和 attachment format。
- [ ] 验收已接入的 PPLL reference：Gather 保存 FP32 片元与 post-depth sample mask，Resolve 按深度排序并逐 sample Blend；显式检查节点溢出和每像素排序/遍历截断，仅完整结果作为 ground truth。
- [ ] 定义透明 motion、TAA history rejection/reactive 标记、折射与阴影的首版边界；未支持项必须显式记录。
- [ ] 使用多层交叠玻璃、粒子、薄片和不同 opacity 的场景，以有效 PPLL reference 对比排序透明与 WBOIT 的顺序误差，并记录显存和 GPU 时间。

详细阶段安排见 `docs/features/transparency.md`，WBOIT 设计见 `docs/features/transparency-wboit.md`；PPLL 的节点布局、容量、AA 支持矩阵、pass 顺序、资源生命周期、同步和 TAA 交互见 `docs/features/transparency-ppll.md`。

## 目标 8：Hi-Z 与 SSR/SSSR

学习目标：理解 hierarchical depth、屏幕空间 ray march、命中置信度、粗糙反射滤波和 temporal denoise。

2026-10-29：全分辨率 Linear/Hi-Z/SSSR、独立降噪历史、IBL composite 和 Chess 场景已代码接入；相关 19 个 Shader 编译及 Debug 增量构建检查通过，GPU/视觉验收 Pending，下面验收项尚未勾选。Tile/ray compaction 与 variance-guided allocation 未实现，详见 [SSSR](../features/screen-space-reflections.md)。

- [ ] 建立可复用 depth pyramid，明确当前 depth convention 下每级的 reduction 语义、format、mip barrier 和 debug view。
- [ ] 先实现固定步长 SSR correctness baseline，验证 view-space reflection ray、screen projection、thickness 和边界退出。
- [ ] 升级为 Hi-Z traversal/SSSR，并用 tile classification、roughness cutoff 与 confidence 控制无效工作。
- [ ] 对命中 radiance 做 depth/normal/roughness-aware spatial filter 和 temporal accumulation，明确 disocclusion、camera cut 与 resize invalidation。
- [ ] 未命中、屏幕外和高 roughness 区域回退到现有 prefiltered environment IBL，不把 screen-space result 当作完整场景反射。

开始实现前建立 `docs/features/screen-space-reflections.md`，并评估 AO linear-depth mip 与 SSR Hi-Z 是否能共享语义而不是只因格式相近强行复用。

## 目标 9：阴影质量升级

学习目标：在现有 Stable CSM、point cubemap 与 spot shadow 基础上比较固定 PCF、PCSS 和 moment-based filtering 的质量/成本。

- [ ] 为 directional CSM 增加 cascade overlap/blend，消除切换边界并验证 stable projection 不回归。
- [ ] 实现 PCSS blocker search、receiver-blocker distance penumbra estimate 与可配置 filtering，先覆盖 directional/spot light。
- [ ] 统一 bias、normal bias、filter radius 与 light size 的空间/单位约定，避免参数随 shadow resolution 或 cascade 漂移。
- [ ] 仅在 PCSS 基线和性能数据稳定后评估 EVSM；明确 moment format、blur/mipmap、light bleeding 与数值范围风险。
- [ ] 对接触区、远处 penumbra、cascade 边界、薄几何、peter-panning 和不同 shadow resolution 建立对照与 GPU timing。

开始实现前建立 `docs/features/shadow-quality.md`，保留当前 PCF 路径作为 correctness 与性能 fallback。

## 目标 10：资源管线与 EnTT GameWorld 场景图

学习目标：分离 source asset、可验证导入结果、可编辑/可序列化的层级世界状态和 GPU 渲染输入。

- [ ] 实现 stable asset handle、导入状态/version 和 `ImportedSceneData` 验证；hot reload 失败不破坏旧版本。
- [ ] Asset Streaming Sync：参考 Khronos Vulkan Tutorial 的 [Synchronization and Streaming](https://docs.vulkan.org/tutorial/latest/Building_a_Simple_Engine/Advanced_Topics/Synchronization_and_Streaming.html)，将当前 upload submit 后由 CPU 等待 transfer fence 的路径演进为后台 I/O/解码与 staging jobs、transfer queue 批量提交，并查询/启用 `timelineSemaphore`、为上传批次递增 signal value；仅在 transfer/graphics queue family 不同时执行 release/acquire ownership transfer；在当前 frame fence 已等待的安全点发布 `GPUReady` asset version 并更新该 frame descriptors，旧版本延迟到所有引用 frame retirement 后销毁；提供 placeholder、失败回退及 queued/uploaded/ready/retired 统计。
- [ ] 引入 `World`，由 `entt::registry` 管理 entity/component。
- [ ] 最小组件集：`NameComponent`、TRS `TransformComponent`、`HierarchyComponent`、`MeshRendererComponent`、灯光组件和 `CameraComponent`。
- [ ] 用 stable UUID parent、cycle validation、dirty subtree 和拓扑有序 flat cache 实现 GameWorld scene graph。
- [ ] 定义带 `schemaVersion` 的 JSON 场景格式，保存稳定 UUID、parent、组件数据和资产 URI，不序列化 Vulkan handle。
- [ ] 支持从 JSON 新建/读档/存档，并由 World 构建或更新 `RenderScene`、`LightingResources` 与 active camera。
- [ ] 保留现有 glTF 路径；接入 OBJ；FBX 先经统一 importer 或离线转换进入相同 `ImportedSceneData`，不让格式分支进入 Renderer。
- [ ] 明确实体删除/reparent、资产重载/version replacement 和 transform/light/camera dirty update 的生命周期。
- [ ] 实现时必须复查 Vulkan Tutorial Advanced glTF 的 Scene Graph Hierarchy 文档和附件源码；后续 compute skinning 等章节另建阶段设计。

详细设计：`docs/features/world-scene.md`。

## 目标 11：ImGui 简易编辑器

学习目标：让编辑器只修改 World，Renderer 通过明确同步步骤消费变化。

- [ ] 当前独立 RenderDebugPanel 已接入官方 GLFW/Vulkan backend 与 Present 前 overlay（运行验收 Pending）；完整 Editor 后续复用或接管该生命周期，不以 World 为 Render Debug 前置。
- [ ] 提供 Scene Hierarchy、Inspector、Viewport 和基础统计窗口。
- [ ] 通过 ImGuizmo 修改选中实体的 position/rotation；首版不支持 scale、层级 parenting、undo/redo。
- [ ] 处理 UI 输入与自由摄像机输入的互斥。
- [ ] 修改后标记 World component dirty，并在下一次 render sync 更新 GPU-facing 数据。

详细设计：`docs/features/editor.md`。

## 目标 12：Render Validation

学习目标：区分 Vulkan 正确性、数据正确性、算法正确性和跨渲染器图像差异。

- [ ] 建立固定场景、摄像机、分辨率、随机种子、灯光、材质和线性 EXR 输出契约。
- [ ] 先对 direct-lighting/IBL 的受控子集建立外部参考映射，再扩展完整场景。
- [ ] 保存 rmRenderer output、reference output、绝对差异图和可选 AOV。
- [ ] 计算 RGB MAE/RMSE、P95/P99、最大误差值与像素坐标；用 mask 排除未对齐背景或无效像素。
- [ ] 结果包含 renderer/GPU/driver、scene schema、git revision、参数和允许阈值。
- [ ] 不以随机 path tracing 的单帧像素相等作为通过条件。

详细设计：`docs/validation/reference-rendering.md`。

## 目标 13：基础性能工具

学习目标：用一致 workload 和非阻塞采样建立优化前 baseline。

- [ ] CPU：基于 `std::chrono::steady_clock` 的 scoped event 与 frame aggregation。
- [ ] GPU：per-frame timestamp query pool，使用 pass debug label 作为稳定事件名。
- [ ] 在对应 frame fence 完成后读取结果，不为统计额外调用 `waitIdle`。
- [ ] 使用 `timestampPeriod` 转换为时间，并记录 unavailable/unsupported 状态。
- [ ] 输出 frame、pass 的 current/mean/min/max 与滑动窗口统计，后续接入 ImGui。
- [ ] 暂不引入完整 trace/profiler SDK、pipeline statistics 或跨 CPU/GPU 时钟校准。

详细设计：`docs/features/profiling.md`。

## 未来目标候选池

本节只保存尚未进入近期里程碑的候选项，不重复目标 1～13。候选项没有承诺顺序；提升为近期目标前必须完成外部调研、建立 feature 页面，并明确输入输出、资源所有权、同步、生命周期、验证与性能预算。

### Vulkan 同步、Shader 与资源绑定重写

- Timeline Semaphore 与 event 机制：以 timeline value 跟踪 GPU 提交进度，建立可组合的任务完成与等待机制，覆盖 CPU 工作、GPU 上传/使用、资源加载与释放、重建等流程；分别定义 CPU 事件通知、GPU 完成、资源可见与安全回收的判定，避免仅凭一个 signal value 推断全部生命周期。目标 10 的 Asset Streaming Sync 可作为首个落地点。
- Shader Objects：评估 `VK_EXT_shader_object` 的设备支持、所需动态状态及图形/计算 pass 的适配范围，分阶段用 Shader Objects 替换现有 Pipeline，使状态组织与当前 Dynamic Rendering 路径一致；迁移时逐项核对 shader stage、descriptor/push constant 接口、状态切换、重建和性能。
- Descriptor Heap：调研并选定具体的 Vulkan 资源绑定机制，统一当前 Global Table 与各 pass 的细分 Descriptor 结构；明确资源索引、slot 分配与复用、generation、in-flight 更新、资源销毁和 Shader 访问契约，再逐步迁移现有绑定；未来 RDG 将逻辑资源解析为统一索引。
- GlobalMaterial Shader 契约重构：统一目前散落在 `pbr_forward.frag`、`depth_normal_prepass.frag` 和 `shadow_mask.frag` 中的 `MAX_MATERIALS / MAX_TEXTURES / MAX_SAMPLERS`、material table/texture/sampler 声明及访问约定；评估共享 Shader include、构建期生成常量或特化常量契约，使容量定义有单一来源，同时允许 Forward 与 Shadow 使用不同的 descriptor set 编号。迁移时同步核对 C++ 容量与 descriptor count、set/binding、std430 布局、non-uniform 索引和缺省资源，并以现有 Forward、masked depth/normal、masked shadow 画面作回归对照；与 Descriptor Heap 和后续 Slang 迁移协调，避免重复重构。
- Slang Shader 迁移：学习 Slang 基本语法、模块与入口组织，再逐个重写现有 GLSL Shader；迁移期间保持 C++/Shader 数据布局、descriptor 与 push constant 接口及渲染结果可对照，最终覆盖全部现有 GLSL Shader。

### 光栅化与屏幕空间算法

- GPU-Driven visibility：复用目标 8 的 depth pyramid，增加 GPU frustum/Hi-Z occlusion culling、draw compaction 与 multi-draw indirect；meshlet/mesh shader 只在 stable draw metadata 后评估。
- Temporal Upscaling：在目标 3 的 TAA motion/history 契约上增加 TAAU 或 FSR2-inspired reconstruction、render/display resolution 映射、reactive mask、history rejection 与 sharpening。
- glTF 高级 PBR：clearcoat、sheen、anisotropy、specular/IOR、transmission 与 volume；按扩展逐个增加 loader、material table、BRDF 和 IBL 契约。
- Volumetric Fog/Lighting：froxel extinction/scattering、clustered light injection、volumetric shadow、integration 与 temporal reprojection。
- Screen-Space GI：screen-space diffuse ray march、scene-color sampling、spatial/temporal denoise，并始终保留 IBL/probe fallback。
- Local Reflection Probes：probe selection/blending、box-projected cubemap/parallax correction 与 probe update policy。
- Motion Blur 与 Depth of Field：复用 motion/depth，但分别建立 tile-max velocity 和 circle-of-confusion/前后景分离数据流。
- SMAA、alpha-to-coverage 与 sample shading：作为现有 FXAA/TAA/MSAA 之外的专项 AA/coverage 对照，不取代当前三套 baseline。
- Screen-Space Contact Shadows：按灯光沿 depth 短距离 march，只补足 shadow-map 接触细节，不作为完整阴影替代。
- Variable Rate Shading：基于 `VK_KHR_fragment_shading_rate` 的 capability-gated 优化，先证明目标 workload fragment-bound。
- Virtual Shadow Maps（Virtual SM，非 Variance SM）：page table、physical page cache、feedback/marking 与 invalidation；只有大场景和 GPU-Driven 基础成熟后再评估。

### 渲染架构与混合路径

- RDG（Render Dependency Graph）实现：从显式 pass/resource 读写声明建立依赖图，逐步实现执行顺序推导、资源生命周期管理和可审计的 Synchronization2 barrier generation；保留 layout、stage/access、queue ownership 与资源所有权的可观察性。先迁移现有固定编排并验证结果一致，再按实际需求评估 transient resource reuse/aliasing、pass culling 与多队列调度。详细设计沿用 [render-graph.md](../features/render-graph.md)。
- 多线程 command recording/upload 与 async compute：只在 profiling 证明 CPU recording 或 queue utilization 是瓶颈后推进。
- Vulkan Ray Tracing、ray-traced reflection/shadow、DDGI、ReSTIR 或 path tracing：作为混合/非纯光栅方向独立规划，不与上述 screen-space baseline 合并验收。

RDG 调研与实现继续沿用 [项目常规参考](../references/engine-pattern-map.md) 中的 Vulkan 规范/权威 sample、Granite、Godot 等来源，并额外参考 [panxinmiao/myth 的 RDG 实现](https://github.com/panxinmiao/myth)及其 [Render Graph 架构文档](https://panxinmiao.github.io/myth/architecture/render-graph)。重点对照 pass/resource 声明、SSA 资源版本、图编译/准备/执行分层、资源复用、无用 pass 消除和图可视化；正式设计时固定实际阅读的 commit 与源码位置。适配时明确其 Rust/wgpu 实现与本项目原生 Vulkan 在同步、资源状态和生命周期责任上的差异。

## 每个里程碑的工程完成标准

一个功能只有同时满足以下条件才视为完成：

1. 原理、输入输出和近似条件可解释。
2. C++/GLSL 数据流和资源所有权有文档。
3. Validation Layer 无新增错误。
4. 有可观察的中间输出或最小测试场景。
5. 明确性能/质量限制和未实现部分。

用户主动请求时，可通过 `review-rendering-change` 记录理解检查结果；该结果不作为功能工程完成的门槛。
