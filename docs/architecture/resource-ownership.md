# GPU 资源所有权

本文记录长期 GPU 资源的创建、使用和销毁责任。临时局部 Vulkan 对象仍应在代码附近说明。

## Device 与 Frame 资源

| 资源 | 所有者 | 创建 | 主要使用者 | 销毁/重建 |
|---|---|---|---|---|
| instance/device/queues/VMA | `VulkanManager` | `init()` 或 `initHeadless()`，仅交互模式选择 present 队列族 | 全部 GPU 模块。逻辑设备、swapchain、command pool 和 ImGui 后端使用保存的队列族索引 | `VulkanManager::cleanup()` 清除索引，swapchain 重建复用索引 |
| swapchain images | swapchain/Vulkan 实现，句柄由 `VulkanManager` 保存 | create/recreate swapchain | Renderer | swapchain cleanup |
| swapchain image views | `VulkanManager` | create swapchain | Renderer 借给 ForwardRenderer | swapchain cleanup |
| graphics command buffers 和 fence | `Renderer::FrameSlot` | `createFrameResources()` | 两种渲染路径 | `Renderer::cleanup()` |
| 离屏颜色图、映射的 readback buffer | `Renderer::OffscreenResources` | `setupOffscreen()` | 最终全屏 pass、copy、PNG 编码 | 等待 GPU 完成，在 VMA 销毁前释放 |
| acquire semaphore | `Renderer` | `Renderer::setup()` | frame loop | `Renderer::cleanup()` |
| render-finished semaphore | `Renderer` | swapchain create callback | submit/present | swapchain destroy callback |
| Render Debug context / GLFW backend / Vulkan backend / descriptor pool | `App::renderDebugPanel` | Renderer 与 Input 初始化后 `RenderDebugPanel::setup()` | UI 控件、字体/纹理、backend 动态 vertex/index buffers | Panel cleanup 注销独立 callbacks 并 waitIdle，shutdown Vulkan backend/释放 pool，恢复 GLFW callbacks，最后释放 context；先于 Renderer/device/window |
| ImGui draw-data pointer + swapchain generation | `RenderDebugPanel` 非拥有记录 | `endFrame()` | `recordOverlay()` 只消费匹配 generation 的数据 | 消费或下一次 beginFrame 时清空 |
| native HDR `GPUImage` | `ForwardRenderer`，每个 in-flight frame 一份 | setup 或 swapchain create callback | reflections：prepare source 与最终 composite 顺序写入，中间 Trace 读取；关闭 reflections：Forward/Skybox 写入；MSAA：resolve 写入；TAA 或 Tone Mapping 采样 | 输出重建或 cleanup 时销毁；descriptor set 在下次录制前更新为新 view |
| linear LDR `GPUImage` | `ForwardRenderer`，仅 FXAA 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Tone Mapping 写入；FXAA 采样 | 输出重建、cleanup 或 mode 切换时销毁；layout 按 frame slot 跟踪 |
| WBOIT accum/reveal `GPUImage` | `ForwardRenderer`，每个 in-flight frame 一对 | setup、resize、AA/透明算法切换 | Forward weighted gather 写，OitCompositePass fragment 读；1/2/4 samples | waitIdle 后失效 input cache，再销毁 view/allocation；cleanup pass 先于 images |
| WBOIT composite pipeline/layout/sampler/descriptors | `OitCompositePass` | setup 分配逐帧 sets；active WBOIT 才创建 pipeline | composite 读取两个 sampled inputs；输出到 Renderer HDR/reactive | AA/MRT 改变重建 pipeline；frame fence 后写本 slot；cleanup 销毁 |
| PPLL head/status/node pool/counters/readback | `ForwardRenderer::SceneFrameTargets` 的 `ppll*` 平铺字段，每个 frame slot 一份 | active PPLL setup/resize/AA/mode/capacity rebuild | Gather 写；Resolve 读与诊断；copy/host readback | waitIdle 后 destroy view/image/allocation 与 buffers；初始 setup 或 idle 重建后由 Renderer 完整重写所有 slots 的 consumer descriptors，record 只绑定 |
| PPLL Gather descriptors/pipeline | `ForwardLightingPass` | setup 创建 layout，逐帧 sets 从 Forward 现有 pool 分配；active PPLL 创建 depth-only pipeline | set 6，fragment storage image/SSBO | 同 Renderer 重建 pipeline；pass cleanup 先于数据资源 |
| PPLL Resolve descriptors/pipeline | `PpllResolvePass` | setup 分配 layout/pool/逐帧 sets；active PPLL 创建 fullscreen 1x/Nx pipeline | set 0；TAA reactive 或 per-sample HDR Blend | sort specialization/AA 改变重建；pass cleanup 先于数据资源 |
| MSAA HDR `GPUImage` | `ForwardRenderer`，仅 MSAA 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Forward/Skybox 写入，dynamic rendering resolve 读取 | Sorted scope 最终 DONT_CARE；WBOIT/PPLL opaque scope STORE，composite LOAD 并 resolve 后 DONT_CARE；输出重建、cleanup 或 mode 切换时销毁 |
| scene depth `GPUImage` | `ForwardRenderer` per-frame | setup、resize、AA/AO/reflections mode 切换 | single-sample Prepass 写，Forward EQUAL/只读；无 Prepass/MSAA 时 Forward LESS/write；AO、SSR、TAA sampled read；透明只读 test | sample count 跟随 AA；单采样 Prepass/TAA 时 SAMPLED；上一有效 depth slot 由 temporal systems 分别记录；slot reuse 包含跨提交读依赖 |
| Prepass normalRoughness / optional aoDepth | `ForwardRenderer` per-frame | AO 或 reflections 开启、resize、模式切换 | Prepass 写 cache；AO/Forward/SSR 读；单采样共享 scene depth | RGBA16F=oct world shading normal RG / roughness B / valid A；仅 MSAA + AO 创建额外 D32 single-sample depth；mip views 先于 image 销毁 |
| AO linear depth/raw/filtered AO | `ForwardRenderer`，SSAO/GTAO 时每个 frame slot 一份 | setup、resize、AA/AO mode 切换 | `AmbientOcclusionPass` 写；Forward 读取 filtered AO | `R16_SFLOAT`；SSAO linear depth 仅 1 mip，GTAO 最多 5 mip并使用远深度锚定权重下采样；独立 mip view 先销毁；filtered AO 在 compute general 与 fragment shader-read 间转换 |
| white AO fallback | `ForwardRenderer` singleton | renderer setup；首次禁用 AO 帧 clear 为 1 | Forward set 5 | 1x1 `R16_SFLOAT`，renderer cleanup 销毁 |
| motion `GPUImage` | `ForwardRenderer`，TAA 或 reflections 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Forward/Skybox MRT 写入；`TaaPass` nearest 采样 | `R16G16_SFLOAT`、单 mip/单 layer；按 frame slot 跟踪 attachment/sampled layout；重建时销毁 |
| reactive mask `GPUImage` | `ForwardRenderer`，仅 TAA 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Sorted transparent scope 或 WBOIT composite / PPLL Resolve clear/write；`TaaPass` nearest 采样 | 优先 `R8_UNORM`、回退 `R16_SFLOAT`；单 mip/单 layer；按 frame slot 跟踪 attachment/sampled layout；重建时销毁 |
| TAA history `GPUImage[2]` | `ForwardRenderer`，全局 temporal versions，不隶属于 frame slot | setup、swapchain create callback 或 AA mode 切换 | `TaaPass` 交替读取上一 version、写入当前 version；Tone Mapping 读取当前输出 | `R16G16B16A16_SFLOAT`、单 mip/单 layer；按 temporal frame index ping-pong，显式同步 sampled read 与 color write；重建/失效时重置状态 |
| per-frame camera UBO | `ForwardLightingPass` | `setup()` | forward vertex/fragment | `cleanup()` |
| shadow graphics pipeline/layout | `ShadowPass` | `setup()` | directional/point/spot shadow recording | `cleanup()` |
| forward graphics pipelines/layouts | `ForwardLightingPass` | `setup()`，由 opaque、sorted 与 optional weighted `PipelineRenderingConfig` 指定 format/sample count | opaque、mask、sorted/weighted transparent recording | sample count 或 MRT 配置改变时重建；透明 pipeline 关闭 depth write并启用 premultiplied blend；`cleanup()` |
| skybox graphics pipeline/layout | `SkyboxPass` | `setup()`，共享 `PipelineRenderingConfig` | skybox recording | sample count 或 MRT 配置改变时重建；`cleanup()` |
| tone mapping graphics pipeline/layout | `ToneMappingPass` | `setup()`；swapchain format 变化时重建 | fullscreen tone mapping | `cleanup()` |
| shared material descriptor layout/pool/set | `ForwardRenderer` | `setup()`，从 `RenderSceneInput` 写入一次 | Forward set 1；masked depth/normal set 1；masked shadow set 0 | 所有 consumer pass cleanup 后销毁；不随 swapchain 重建；当前静态 scene 不支持运行中直接替换底层资源 |
| forward set 0、2 descriptor layouts/pool/sets | `ForwardLightingPass` | `setup()` | forward vertex/fragment | `cleanup()` |
| Forward set 5（AO 与 surface）/ AO compute descriptors | `ForwardLightingPass` / `AmbientOcclusionPass` | pass setup，按 frame slot 分配 | Forward fragment / SSAO/GTAO compute chain | 对应 frame fence 完成后更新。场景目标销毁前清空 Forward set 5 的绑定缓存，pass cleanup 销毁 sets |
| skybox descriptor layout/pool/set | `SkyboxPass` | `setup()` | skybox fragment | `cleanup()` |
| tone mapping sampler/layout/pool/sets | `ToneMappingPass` | `setup()`；按 frame slot 分配 set | HDR fragment sampling | 对应 frame fence 完成后按本帧 input view 更新；`cleanup()` 销毁 |
| FXAA sampler/layout/pool/sets | `FXAAPass` | `setup()`；按 frame slot 分配 set | linear LDR fragment sampling | 对应 frame fence 完成后按本帧 input view 更新；`cleanup()` 销毁 |
| TAA samplers/layout/pool/sets | `TaaPass` | `setup()`；按 frame slot 分配 set | current/history 使用 linear clamp，motion/current depth/previous depth/reactive mask 使用 nearest clamp | 对应 frame fence 完成后绑定本帧 current/motion/current depth、previous depth、reactive mask 和 temporal history version；`cleanup()` 销毁 |

PPLL readback 为 VMA host-visible persistent mapping；GPU 先建立 fragment counter write → transfer read，copy 32 bytes 后建立 transfer write → host read。仅当前 slot fence 已完成后 invalidate + memcpy，状态对应其独立 frameSerial，不能代表当前录制帧。Node/counter device-local buffers 不经 CPU 写入；Clear 用 transfer commands，全部工作在 graphics queue。资源内容每帧变化不要求重写 descriptor；view/buffer/range 重建后才刷新全部 slots。

## Reflection resources（2026-10-29 接入，GPU 验收 Pending）

| 资源 | 唯一所有者 | 写入 / 读取 | 生命周期与同步 |
|---|---|---|---|
| opaqueBase、specularResponse | `ForwardRenderer::SceneFrameTargets` | Forward/Skybox MRT -> prepare/composite | RGBA16F、1 mip/layer/sample，color attachment -> compute sampled；resize/enable change idle 重建 |
| depthPyramid + mip views | 同上 | Prepass compute -> Trace | R32F 全 mip min chain，GENERAL；per-mip write/read barrier；views 先销毁 |
| rawReflection、rayLength、reprojectedReflection、filteredReflection | 同上 | Trace -> Reproject/Prefilter/Resolve | radiance RGBA16F、length R32F；GENERAL；各阶段 write/read barrier，slot reuse 覆盖上一提交读写 |
| radiance/moments history `[2]` | `ForwardRenderer` global | Resolve -> Composite / 下一帧 Reproject | RGBA16F GENERAL，独立 reflection serial ping-pong；camera/settings/resize 失效 |
| Hi-Z sampler/layout/pool/sets/pipeline | `DepthNormalPrepass` | 每帧每 mip 独立 descriptor | UBO/图形资源之外的 compute phase；不拥有 image；cleanup 销毁 |
| reflection UBO/layout/pool/samplers/pipelines/sets | `SssrPass` / `ReflectionCompositePass` | CPU fence 后 flush；GPU compute read | per-frame mapped UBO，Trace/Reproject/Prefilter/Resolve 各自 set；prepare/composite 各自 set；cleanup consumer 在 images 之前 |

资源在 `createReflectionTargets()` / `destroyReflectionTargets()` 成对处理。格式能力/MSAA 决定 active mode；保留 requested mode 与 fallback reason。调试/算法参数变化可直接切换本帧 UBO 并失效历史，不重建 image；开启/关闭及 AA/资源改变在 waitIdle 后重建。

## Scene 与 Lighting 资源

| 资源 | 所有者 | 写入者 | 读取者 | 生命周期说明 |
|---|---|---|---|---|
| CPU meshes/materials/images/samplers | `RenderScene` | loader、GeometryFactory、App | `RenderScene` upload/rebuild | scene cleanup |
| shared vertex/index buffer | `RenderScene` | rebuild/upload path | forward + shadow draw | dirty rebuild 时替换；Renderer 持有非拥有句柄 |
| material table SSBO | `RenderScene` | material table rebuild | forward fragment set 1/binding 0；masked depth/normal set 1/binding 0；masked shadow set 0/binding 0 | 与 `GlobalMaterialTableItem`/GLSL 保持一致；`ForwardRenderer` 持有 descriptor，三个 pass 使用非拥有句柄 |
| GPU images/samplers | `RenderScene` | UploadManager/scene sampler creation | forward global tables | image 采样 layout 为 shader-read-only |
| light SSBO | `LightingResources` | `rebuildGPUData` + `uploadGPUData` | forward set 3 | 持久映射，当前为单份 buffer |
| shadow SSBO | `ShadowResources` | per-frame shadow update | forward set 4/binding 0 | 每个 in-flight frame 一份 |
| shadow image/sampler/views | `ShadowResources` | slot allocation/rebuild | shadow depth pass + forward sampling | slot release 或 shadow cleanup |

## IBL 与 Mipmap 资源

没有 IBL 时，`IBL::initBlack()` 独立创建三张 1×1、6 层、单 mip 的黑色 Cubemap。初始化在 graphics queue 清零并转为采样布局，跳过全景图上传和环境卷积，仅执行 BRDF LUT 计算。三张图和 LUT 始终由 `IBL::cleanup()` 销毁，窗口 resize 不重建环境。

| 资源 | 所有者 | 创建/写入 | 运行时读取 | 销毁 |
|---|---|---|---|---|
| environment cubemap | `IBL` | equirectangular compute | skybox | `IBL::cleanup()` |
| irradiance cubemap | `IBL` | convolution compute | forward IBL | `IBL::cleanup()` |
| prefiltered cubemap | `IBL` | per-mip compute | forward IBL | `IBL::cleanup()` |
| BRDF LUT | `IBL` | integration compute | forward IBL | `IBL::cleanup()` |
| mipmap pipeline/descriptors/sampler | `MipmapGenerator` | lazy `init()` | mip generation | singleton cleanup |
| upload staging buffer/command/fence | `UploadManager` | `init()` | scene/IBL uploads | `cleanup()` |

## 非拥有视图与引用

- `ForwardRenderer` 保存 `RenderSceneInput`，它不拥有任何 scene GPU 资源。
- `ForwardRenderer` 保存 `LightingResources&` 与 `ShadowResources&`，由 `App` 保证其生命周期。
- `IBLResource` 是从 `IBL` 复制出的 Vulkan handle 集合，不转移所有权。
- swapchain getter 返回 handle/vector 的副本，但底层 Vulkan 对象仍由 `VulkanManager` 所有。

## 修改检查

每次增加资源时回答以下问题：

1. 谁创建并持有唯一销毁责任？
2. CPU 何时可以重写或替换它？
3. 哪些 queue/pass 读写哪些 subresource？
4. layout 和 barrier 由谁记录？
5. 是否按 frame、swapchain image、scene 或 slot 分配？
6. swapchain/device 重建时是否受影响？
7. 外部保存的 span、reference、descriptor 或 handle 是否会失效？

## Render Debug 所有权边界

ImGui v1.92.7 通过 xmake 的 `glfw=true / vulkan_no_proto=true` 使用官方 backend，独立 UI pool 不与场景 material/AO/SSR sets 混用。Panel 的 swapchain callbacks 不依赖其他注册者；仅 format/image count 变化时更换 backend，extent-only resize 不销毁 UI pipeline。旧 swapchain generation 的 draw data 不得提交到新 backend。Font/纹理与绘制 buffers 的具体资源由官方 backend 管理，不转交 RenderScene/ForwardRenderer 所有。详见 [Render Debug](../features/render-debug-panel.md)，本轮构建/运行/Validation 验收 Pending。
