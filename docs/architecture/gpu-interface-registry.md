# CPU/GPU 接口登记表

本文件是 C++ 与 GLSL 接口的导航，不替代源码。修改 Shader 接口时必须同步更新 C++ layout、pipeline layout、descriptor 写入和本表。

## Forward Pipeline Descriptor Sets

| Set | Binding | 语义 | Vulkan 类型 | Shader stage | C++ 提供者 |
|---:|---:|---|---|---|---|
| 0 | 0 | camera/view/jittered projection/current 与 previous unjittered VP/IBL mip count | uniform buffer | vertex + fragment | `ForwardLightingPass` per-frame UBO |
| 1 | 0 | global material table | storage buffer | fragment | `RenderScene` buffer / `ForwardRenderer` descriptor |
| 5 | 0 | 当前 frame filtered SSAO/GTAO visibility 或 1x1 white fallback | combined image sampler，nearest clamp | fragment | `ForwardRenderer` view / `ForwardLightingPass` per-frame descriptor |
| 5 | 1 | shared world normalRoughness cache（禁用时绑定有效 fallback） | combined image sampler，nearest clamp | fragment | 同上 |
| 1 | 1 | global texture table | sampled image array | fragment | `RenderSceneInput::images` |
| 1 | 2 | global sampler table | sampler array | fragment | `RenderSceneInput::samplers` |
| 2 | 0 | irradiance cubemap | combined image sampler | fragment | `IBLResource` |
| 2 | 1 | prefiltered environment cubemap | combined image sampler | fragment | `IBLResource` |
| 2 | 2 | BRDF LUT | combined image sampler | fragment | `IBLResource` |
| 3 | 0 | light data | storage buffer | fragment | `LightingResources` |
| 4 | 0 | shadow matrices/splits/bias | storage buffer | fragment | `ShadowResources[currentFrame]` |
| 4 | 1 | directional shadow arrays | combined image sampler array | fragment | `ShadowResources` |
| 4 | 2 | point shadow cubemaps | combined image sampler array | fragment | `ShadowResources` |
| 4 | 3 | spot shadow maps | combined image sampler array | fragment | `ShadowResources` |

Forward set 5 的 surface binding 按 frame slot 缓存 image view 和 descriptor layout。对应 fence 完成后，首次使用或绑定变化时才写入。场景目标销毁前同时清空 AO 和 surface 的绑定缓存。

## Masked Depth/Shadow Material Descriptor

`ForwardRenderer` 拥有全局 material descriptor layout/pool/set，初始化时从 `RenderSceneInput` 写入 material SSBO、sampled image array 与 sampler array。`ForwardLightingPass`、`DepthNormalPrepass` 和 `ShadowPass` 只接收非拥有 layout/set；该 descriptor 在当前静态 scene 生命周期内只写入一次，不支持在 GPU 使用期间直接替换资源。

| Consumer | Set | Binding | 语义 | Vulkan 类型 | Shader stage |
|---|---:|---:|---|---|---|
| masked depth/normal | 1 | 0 / 1 / 2 | material table / texture array / sampler array | storage buffer / sampled image / sampler | fragment |
| masked shadow | 0 | 0 / 1 / 2 | material table / texture array / sampler array | storage buffer / sampled image / sampler | fragment |

## AO Compute Pipeline Descriptor Set

SSAO、GTAO prepare/downsample/main 与 bilateral filter 共享 set 0 layout；每个 Shader 只静态使用所需 binding。SSAO 只有一个有效 linear-depth mip，descriptor array 的其余元素重复绑定 mip 0。

| Set | Binding | 语义 | Vulkan 类型 | Shader stage | C++ 提供者 |
|---:|---:|---|---|---|---|
| 0 | 0 | projection/inverse/view、viewport、mode-specific AO 参数 | uniform buffer | compute | `AmbientOcclusionPass` per-frame UBO |
| 0 | 1 | nonlinear AO depth | combined image sampler，nearest clamp | compute | `ForwardRenderer` AO depth |
| 0 | 2 | RGBA16F world shading normal RG / roughness B / valid A | combined image sampler，nearest clamp | compute | `ForwardRenderer` normalRoughness |
| 0 | 3 | positive linear-depth sampled view | combined image sampler，nearest clamp | compute | `ForwardRenderer` linear depth |
| 0 | 4 | linear-depth storage mip views `[5]` | storage image array | compute | `ForwardRenderer` mip views |
| 0 | 5 | raw AO output | storage image | compute | `ForwardRenderer` raw AO |
| 0 | 6 | raw AO filter input | combined image sampler，nearest clamp | compute | `ForwardRenderer` raw AO |
| 0 | 7 | filtered AO output | storage image | compute | `ForwardRenderer` filtered AO |

## 最终颜色目标

`RenderOutputInfo` 指定尺寸、格式和 shader sRGB 编码开关。`recordScene()` 借用单采样 `PassImageBinding`，以 DONT_CARE/STORE 覆盖全图。离屏目标为 2D R8G8B8A8_SRGB，单 mip、单 layer，ColorAttachment | TransferSrc，无 sampler。硬件进行一次 sRGB 编码，末帧转 TransferSrcOptimal，按每行 width × 4 字节原序写入 PNG。

## Tone Mapping Pipeline Descriptor Set

| Set | Binding | 语义 | Vulkan 类型 | Shader stage | C++ 提供者 |
|---:|---:|---|---|---|---|
| 0 | 0 | 当前 post-AA scene-linear HDR；None/MSAA/FXAA 来自原生 HDR，TAA 来自当前 history-write 输出 | combined image sampler | fragment | `ForwardRenderer` view / `ToneMappingPass` sampler 与 per-frame descriptor |

## FXAA Pipeline Descriptor Set

| Set | Binding | 语义 | Vulkan 类型 | Shader stage | C++ 提供者 |
|---:|---:|---|---|---|---|
| 0 | 0 | 当前 in-flight frame 的 tone-mapped linear LDR color | combined image sampler | fragment | `ForwardRenderer` view / `FXAAPass` linear clamp sampler 与 per-frame descriptor |

## TAA Pipeline Descriptor Set

| Set | Binding | 语义 | Vulkan 类型 | Shader stage | C++ 提供者 |
|---:|---:|---|---|---|---|
| 0 | 0 | 当前 in-flight frame 的 scene-linear HDR color | combined image sampler，linear clamp | fragment | `ForwardRenderer` view / `TaaPass` per-frame descriptor |
| 0 | 1 | 当前 in-flight frame 的 UV motion vector | combined image sampler，nearest clamp | fragment | `ForwardRenderer` view / `TaaPass` per-frame descriptor |
| 0 | 2 | 当前 in-flight frame 的 Vulkan `[0, 1]` depth | combined image sampler，nearest clamp | fragment | `ForwardRenderer` view / `TaaPass` per-frame descriptor |
| 0 | 3 | previous temporal history；失效帧安全绑定 current HDR | combined image sampler，linear clamp | fragment | `ForwardRenderer` history version / `TaaPass` per-frame descriptor |
| 0 | 4 | 上一有效 temporal frame slot 的 Vulkan `[0, 1]` depth；失效帧安全绑定 current depth | combined image sampler，nearest clamp | fragment | `ForwardRenderer` frame target / `TaaPass` per-frame descriptor |
| 0 | 5 | 当前 frame 的 transparent reactive coverage mask | combined image sampler，nearest clamp | fragment | `ForwardRenderer` frame target / `TaaPass` per-frame descriptor |

## WBOIT Composite Descriptors

| Set | Binding | 数据 | 类型 / 采样 | Stage / 所有者 |
|---:|---:|---|---|---|
| 0 | 0 | RGBA16F weighted premultiplied accumulation | combined image sampler；1x sampler2D / Nx sampler2DMS | fragment；Renderer image，OitCompositePass sampler/逐帧 set |
| 0 | 1 | R16F 优先、R8 fallback multiplicative revealage | 同上 | 同上 |

均为 2D view、单 mip/layer、COLOR_ATTACHMENT|SAMPLED、ShaderReadOnlyOptimal；1x nearest clamp + texelFetch，Nx 按 gl_SampleID 读取，无过滤。HDR 不通过 sampled descriptor 读取，避免反馈。MSAA shader/pipeline 仅在 sampleRateShading 已启用时创建。

## Push Constants

| Pipeline | C++ 类型 | Shader | Stage | 内容 |
|---|---|---|---|---|
| Forward | `ForwardLightingPass::PushConstants` | forward/PPLL Gather entries 与 `forward_scene.glsl` | vertex + fragment | 112 bytes：原 96-byte prefix，追加 stableDrawKey/nodeCapacity/reserved |
| WBOIT composite | uint32_t debugView | `oit_composite.frag` / `oit_composite_msaa.frag` | fragment | offset 0、size 4；与 WboitDebugView 数值一致 |
| Shadow depth/mask | `ShadowPass::PushConstants` | `shadow_depth.vert` / `shadow_mask.frag` | vertex + fragment | combined light-view-projection-model、material index |
| Depth/normal opaque/mask | `DepthNormalPrepass::PushConstants` | `depth_normal_prepass.vert/.frag` | vertex + fragment | model、material index；fragment specialization constant `MASKED_PASS`（id 0，0/1） |
| Skybox | `SkyboxPass::PushConstants` | `sky_box.frag` | fragment | inverse current jittered rotation-only VP、current-to-previous unjittered rotation-only clip transform |
| Tone mapping | `ToneMappingPass::PushConstants` | `tone_mapping.frag` | fragment | exposure EV、是否手动执行 linear-to-sRGB |
| FXAA | `FXAAPass::PushConstants` | `fxaa.frag` | fragment | inverse resolution、edge threshold、minimum threshold、sub-pixel quality、是否手动执行 linear-to-sRGB |
| TAA | `TaaPass::PushConstants` | `taa.frag` | fragment | inverse resolution、history weight、reactive strength、history validity |
| AO compute | `AmbientOcclusionPass::PushConstants` | `ao_linearize_depth.comp`、`gtao_downsample.comp`、`ssao.comp`、`gtao.comp`、`ao_bilateral.comp` | compute | source/destination mip、dispatch extent |
| IBL equirect | `PushConstantsCubemap` | `equirec_to_cubic.comp` | compute | output size |
| IBL irradiance/prefilter | `PushConstantsEnvMap` | IBL compute shaders | compute | size、roughness、sample count |
| BRDF LUT | `PushConstantsBRDFLUT` | `brdf_lut.comp` | compute | width、height、sample count |
| Cubemap mipmap | `PushConstantsGenerateMipmap` | `generate_mipmap_cubemap.comp` | compute | source/destination dimensions |

Forward PC offsets：model=0（64 bytes）、materialIndex=64、weightMode=68、debugFlags=72、depthScale=76、alphaScale=80、weightScale=84、minWeight=88、maxWeight=92；追加 stableDrawKey=96、nodeCapacity=100、reserved=104/108；C++ alignas(16)、sizeof=112 与逐字段 static_assert。vertex 仍只读 model/material prefix；fragment 显式声明新 offsets。debugFlags bit 0=权重显示、bit 1=基础色验证。所有 Forward pipelines 的 range 为 vertex|fragment、offset 0、size 112。

## 共享结构体

| CPU 结构 | GLSL 结构/Block | Layout | 关键约束 |
|---|---|---|---|
| `ForwardLightingPass::UBOData` | `UniformBufferObject` | std140 | offsets 为 camera 0、view 16、jittered projection 80、current unjittered VP 144、previous unjittered VP 208、IBL mip count 272；总大小 288 bytes |
| `GlobalMaterialTableItem` | `GlobalMaterialTable` items | std430 | array stride 256 bytes；offset 96 起为十个 vec4 UV transform row（baseColor/MR/normal/emissive/occlusion 各两行）；`materialFactors.w` 为 alpha cutoff，`textureFlags.y/z` 为 alpha mode/render flags；独立 occlusion texture/sampler indices 与 strength，见 `material.glsl` |
| `AmbientOcclusionPass::UBOData` | `AmbientOcclusionData`（`ao_common.glsl`） | std140 | projection 0、inverse projection 64、view 128、viewport 192、params 208、sample params 224；SSAO 使用 bias/sampleCount/blue-noise index，GTAO 使用 thickness/slice/step/Hilbert-R2 noise index；非 TAA index 固定 0，TAA 使用 temporal index；总大小 240 bytes |
| `GPULightData` 及子结构 | `LightDataBuffer` | std430 | counts 与固定容量数组顺序一致 |
| `GPUShadowData` 及子结构 | `ShadowDataBuffer` | std430 | CSM matrices、splits、bias、metadata 顺序一致 |

## PPLL GPU interface（2026-10-14 代码接入，GPU 验收 Pending）

Gather set 6 / Resolve set 0，fragment stage：binding 0=R32_UINT head storage image；1=std430 node SSBO；2=counter SSBO；3=R32_UINT pixel-status storage image。每个 consumer 持有 layout/每帧 set，共用 `createPpllDescriptorSetLayout`/`writePpllFrameDescriptors`；Gather sets 合入 Forward pool，Resolve 自有 pool。Renderer 在 setup/idle 资源重建后刷新所有 slots，record 只绑定；两张 storage image 均单采样 2D view、单 mip/layer、GENERAL，无 sampler。

Node stride 32、align 16：vec4 premultiplied scene-linear color=0，float depth=16，uint next=20、stableDrawKey=24、coverageMask=28。Counter 为八个连续 uint32、stride 32，字段见 `renderer/ppll.hpp` 与 `common/ppll_resources.glsl`。2026-10-20 allocator A/B 诊断版中，offset 0 的 `allocatedNodes` 保留名称/layout，但改为含溢出的申请总数；实际存储数为 `min(allocatedNodes, nodeCapacity)`，Resolve 已按此限制读取。单帧申请数须小于 2^32；触及回绕边界时额外标记 INVALID_LINK，使该帧失去参考有效性。

Gather 原有 specialization id 6 的 domain 新增值 4；独立 single/MSAA Gather entry 共用 `forward_scene.glsl` 的接口及 `forward_surface.glsl` 的材质/光照函数，entry 各自持有 main 和 storage 输出。MSAA wrapper 声明 early_fragment_tests + post_depth_coverage，并读取 gl_SampleMaskIn[0]；Gather 关闭 sample shading/A2C，使用匹配 opaque depth 的 2x/4x rasterization samples。

Resolve specialization id 0=maxSortedFragments，默认64、1～128；16-byte fragment PC：nodeCapacity=0、debugView=4、maxTraversalNodes=8、inspectedLayer=12。单采样 Resolve 不声明 gl_SampleID；MSAA Resolve 读取该 built-in、sampleRateShading/minSampleShading=1。输出预乘 RGB+coverage，HDR 与 optional cleared reactive 使用相同 ONE/ONE_MINUS_SRC_ALPHA blend/write state。无 HDR sampled descriptor，MSAA Blend 后 hardware Average resolve。

设备 optional fragmentStoresAndAtomics/post-depth-coverage 与 sampleRateShading enabled 状态分开暴露；PPLL 按 shader、descriptor、R32 storage atomic、maxStorageBufferRange 和 PC limits 回退 Sorted。基础色验证设置属于 `TransparencySettings`，用于三种透明模式。更多见 `docs/features/transparency-ppll.md`。

## Vertex Interface

| Location | C++ `Vertex` 字段 | Vulkan format | Vertex Shader 输入 |
|---:|---|---|---|
| 0 | `position` | `R32G32B32_SFLOAT` | `vec3 inPos` |
| 1 | `normal` | `R32G32B32_SFLOAT` | `vec3 inNormal` |
| 2 | `texCoord` | `R32G32_SFLOAT` | `vec2 inTexCoord` |
| 3 | `tangent` | `R32G32B32A32_SFLOAT` | `vec4 inTangent` |

Shadow pipeline 使用精简映射：location 0 为 position，location 1 直接映射 `Vertex::texCoord`，只供 masked shadow fragment 执行 Alpha cutoff。Depth/normal pipeline 使用与 Forward 相同的 location 0/1/2/3 position/normal/texCoord/tangent。

## Forward Fragment Outputs

| Render domain / AA | Location 0 | Location 1 | Blend/depth contract |
|---|---|---|---|
| OPAQUE/MASK + TAA | scene-linear HDR | `R16G16_SFLOAT` motion（Shader 声明 `vec4`，仅 RG 落盘） | blend off；shared Prepass 为 EQUAL/no write，否则 LESS/write |
| OPAQUE/MASK + non-TAA | scene-linear HDR | 未绑定 | blend off；shared Prepass 为 EQUAL/no write，否则 LESS/write |
| BLEND + TAA | premultiplied scene-linear HDR | reactive coverage | 两个 attachment 使用相同 `ONE / ONE_MINUS_SRC_ALPHA` blend；depth test、no depth write |
| BLEND + non-TAA | premultiplied scene-linear HDR | 未绑定 | `ONE / ONE_MINUS_SRC_ALPHA` blend；depth test、no depth write |

WBOIT gather domain 为 specialization id 6 的值 3（原 opaque/mask/blend=0/1/2）。location 0 输出 vec4(C*alpha,alpha)*w，location 1 输出 vec4(alpha)；accum ONE/ONE，reveal ZERO/ONE_MINUS_SRC_COLOR，R write。两张 MRT 与 opaque depth 的 samples 一致；sample shading 和 alpha-to-coverage 均关闭。权重使用 positive linear view depth（世界单位），depth test 仍为 regular-Z LESS。

Composite 输出预乘 RGB + coverage；HDR ONE/ONE_MINUS_SRC_ALPHA。TAA 第二 attachment 写 coverage、R write、blend disabled。MSAA composite 启用 sampleRateShading、minSampleShading=1，gl_SampleID 逐 sample 归一化并混合，最后 resolve；1x Shader 不声明该 built-in。independentBlend 是 WBOIT gather/双输出 composite 的能力门控。

## Forward 插值约定

- `pbr_forward.vert/.frag` 的 world position、normal、tangent、bitangent 在两端匹配使用 `centroid`，降低 MSAA 覆盖边缘处的三角形外插值风险。
- UV 保持默认 smooth 插值，以维持纹理隐式导数和 mip LOD 的连续性。
- location 5/6 的 current/previous unjittered clip position 使用默认 smooth 插值；fragment Shader 分别透视除法后输出 `previousUnjitteredUV - currentUnjitteredUV` 到 motion MRT。实际 `gl_Position` 仍使用 jittered projection，因此 jitter 只影响当前帧光栅采样位置，不进入 resolved-history motion。
- sample count 为 1 时，`centroid` 与普通 smooth 插值具有相同有效采样位置；None、FXAA、TAA 不需要额外 Shader variant。

## Depth/Normal Prepass 接口

- Vertex 输出 location 0 world normal、1 tangent、2 UV、3 bitangent、4 world position；除 UV 外使用 centroid。Forward/Prepass 共用位置与 basis helper，并声明 invariant gl_Position。
- Fragment 输出 RGBA16F（oct world shading normal RG、perceptual roughness B、valid A）。normal map、normal UV transform、double-sided gl_FrontFacing 规则与 Forward 共用；缺失 TANGENT 使用位置/UV 导数建立 basis，不按 N·V 翻面。
- 两条 pipeline 都采样 material；MASK specialization id 0 决定 Alpha cutoff。LEQUAL/write 与 Forward EQUAL/只读重放的 draw order 一致。MSAA + AO 使用独立单采样 depth，Forward MSAA 仍 LESS/write。
- AO integrate 乘 mat3(view) 转换 normal；bilateral 直接比较 world normal 点积。Hi-Z 为同一 pass class 的 scope 外 compute phase，set 0 binding 0=nearest source sampled view、1=R32F storage mip；16-byte PC 为 source/destination uvec2 extent。

## Reflection Compute 接口

`ReflectionFrameData` / `ReflectionData` std140：projection=0、inverseProjection=64、view=128、inverseView=192、previousRasterVP=256、previousView=320、previousInverseRasterVP=384、viewport=448、traceParams=464、denoiseParams=480、uvec4 frameParams=496、environmentParams=512，总大小 528 bytes。每个 compute consumer 拥有受 frame fence 保护的 mapped UBO，写入后 flush。

`SssrPass` set 0：binding 0 UBO；1 depth、2 normalRoughness、3 Hi-Z、4 opaqueRadiance、5 raw、6 ray length、7 previous radiance、8 previous depth、9 previous surface、10 previous moments、11 reprojected、12 filtered 均 combined sampler；13 RGBA16F radiance storage、14 RGBA16F moments storage、15 R32F ray-length storage。每帧四组 set，分别属于四个 dispatch phase。颜色/历史使用 linear clamp，depth/cache/Hi-Z/ray length 使用 nearest clamp；depth 为 depth-read-only、cache shader-read-only，compute scratch/history 为 GENERAL。未使用 binding 仍绑定有效资源。

`ReflectionCompositePass` set 0：0 UBO、1 opaqueBase、2 depth、3 surface、4 W、5 reflection、6 prefiltered cubemap、7 RGBA16F storage output、8 ray length。除 storage/UBO 外均 combined sampler。借用 IBL cube sampler；screen inputs nearest clamp。prepare/composite 每帧独立 set，4-byte uint phase PC。

Forward specialization id 7=REFLECTIONS_ENABLED、8=USE_SURFACE_CACHE，均只对 opaque/mask 生效。反射开启时 location 0=B、1=motion、2=W；Skybox location 2 输出零。透明仍计算完整自身 IBL，不使用 opaque cache。矩阵包含实际 raster jitter，SSSR 不叠加额外 UV jitter 差。

材质 UV 变换按 `offset + rotation * scale * uv` 在 CPU 生成两行 affine coefficients，五张贴图分别存储；fragment helper 对 Forward/Prepass/Shadow 的 color、Alpha、MR、normal、occlusion、emissive 采样一致应用。仅接受 TEXCOORD_0，包含 KHR_texture_transform.texCoord 覆盖规则；有效非零 UV set 明确加载失败。

## 纹理和颜色假设

- glTF base color/emissive 等颜色纹理由 loader 决定 sRGB；数据纹理保持 linear。
- scene sampled images 在 forward descriptor 中声明为 `eShaderReadOnlyOptimal`。
- IBL cubemap 使用线性 HDR `R16G16B16A16_SFLOAT`，prefiltered map 具有 mip chain。
- Forward/Skybox 输出 scene-linear HDR 到每个 in-flight frame 的 `R16G16B16A16_SFLOAT` 原生 target；单 mip、单 layer、linear clamp sampler、`eShaderReadOnlyOptimal` 采样。MSAA 模式先写多采样 target，再在最终 dynamic rendering scope 结束时 resolve 到同一原生 target（WBOIT 为 composite scope）。
- Tone Mapping set 0/binding 0 是 combined image sampler。sRGB swapchain format 由 attachment 自动编码；UNORM + `eSrgbNonlinear` fallback 由 shader 手动编码一次。
- FXAA 输入为单 mip、单 layer、`R8G8B8A8_UNORM` linear LDR，使用 linear filtering、clamp-to-edge、无 mipmap，并处于 `eShaderReadOnlyOptimal`；最终输出沿用相同的 sRGB/UNORM fallback 编码规则。
- TAA motion 为单 mip/单 layer `R16G16_SFLOAT`、nearest clamp；current/previous depth 为按 frame slot 复用的 `D32_SFLOAT`、nearest clamp、`eDepthStencilReadOnlyOptimal`；两张 history 为 scene-linear `R16G16B16A16_SFLOAT`、linear clamp、按 temporal frame index ping-pong。
- TAA reactive mask 为单 mip/单 layer，优先 `R8_UNORM`、回退 `R16_SFLOAT`，使用 nearest clamp；Sorted pipeline 的 location 1 输出 coverage，以与 HDR 相同的 blend 累积重叠层，无 independentBlend 要求；WBOIT composite 直接写 1-revealage，blend disabled。
- BRDF LUT 使用 `R16G16_SFLOAT`，由独立 2D sampler 采样。
- shadow maps 当前使用 `D32_SFLOAT`；directional 为 2D array，point 为 cube，spot 为 2D。

## Render Debug backend 接口

`RenderDebugPanel::endFrame()` 保存当帧 ImGui draw data 和 swapchain generation。`recordOverlay()` 消费同 generation 的数据。

官方 Dear ImGui v1.92.7 GLFW/Vulkan backend 由 xmake `glfw=true / vulkan_no_proto=true` 构建，Vulkan function pointers 通过动态 loader 提供。ImGui pipeline/layout、字体/纹理 descriptors、vertex/index buffers 与专用 descriptor pool 独立于 Forward 的 sets 0～6；场景 CPU/GPU block、push constants、material table 不因面板新增字段。backend 内部 Shader 接口由同版本官方实现管理，不把它改写为项目自定义 scene layout。

输出为当前 swapchain color format、1 sample、1 mip/layer 的 dynamic rendering attachment，无 depth/stencil；在 Tone Mapping/FXAA 之后以 `ColorAttachmentOptimal` LOAD/STORE。barrier 为 ColorAttachmentOutput/ColorAttachmentWrite -> ColorAttachmentOutput/ColorAttachmentRead|Write，之后沿原路径 Present。UI 不参与 HDR exposure、reflection radiance、temporal history 或 FXAA。format/image-count 变化重建 backend；extent-only 变化复用。具体生命周期见 [Render Debug](../features/render-debug-panel.md)。本轮编译与 GPU 验收 Pending。

## 未来 Descriptor 架构（未实现）

当前 set 0～4、Tone Mapping/FXAA/TAA set 0 仍是有效接口事实，不因未来规划改变。后续 RDG 资源模型稳定后，目标是将材质以外的 sampled image、sampler、storage image 和 buffer 逐步迁移到系统级 bindless/global descriptor indexing：

- Shader/pass 通过稳定资源 index 访问全局 descriptor arrays；CPU handle 同时携带 generation，防止复用旧 slot。
- slot 回收必须等待引用它的所有 in-flight frame 完成；update-after-bind 能力不能替代资源生命周期同步。
- per-frame UBO/SSBO、TAA history 等可变数据继续保持 frame/version 维度；RDG 负责 logical resource 到物理资源和 descriptor index 的解析。
- 详细阶段、feature/limit 前置和迁移顺序见 `docs/features/render-graph.md`。

## 更新规则

变更任何 set、binding、结构体字段、array capacity、push constant 或 vertex attribute 时，同时检查：

1. C++ descriptor set layout。
2. descriptor pool 和 descriptor write。
3. pipeline layout 与 stage flags。
4. GLSL block、set/binding 和 specialization constants。
5. `sizeof`、`alignof`、offset 和 std140/std430 array stride。
6. 本登记表、相关 feature 文档和验证步骤。
7. 使用全局 descriptor index 时同时检查 slot generation、in-flight 延迟回收、non-uniform indexing 和 update-after-bind 同步契约。

## 外部场景和无环境光输入

- glTF 点光源和聚光灯未指定范围时，现有 Light Buffer 的 range 写 0。Forward Shader 对非正范围仅使用距离平方反比衰减。正范围沿用原衰减曲线。
- 无环境光时沿用原有绑定。三张黑色 Cubemap 使用 RGBA16F，线性采样、ClampToEdge、Max LOD 0。全部六个面从 Undefined 转入 TransferDstOptimal，Clear 写入后切换至 ShaderReadOnlyOptimal，供 fragment 和 compute 采样。预过滤 mip 数为 1，BRDF LUT 保持 RG16F。
- 关闭天空盒时将 backgroundSrgb 解码至线性 HDR 清屏色，再走现有色调映射和输出编码。未改变 Push Constant 和 Descriptor Layout。
