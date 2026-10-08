# GPU 资源所有权

本文记录长期 GPU 资源的创建、使用和销毁责任。临时局部 Vulkan 对象仍应在代码附近说明。

## Device 与 Frame 资源

| 资源 | 所有者 | 创建 | 主要使用者 | 销毁/重建 |
|---|---|---|---|---|
| instance/device/queues/VMA | `VulkanManager` | `init()` | 全部 GPU 模块 | `VulkanManager::cleanup()` |
| swapchain images | swapchain/Vulkan 实现，句柄由 `VulkanManager` 保存 | create/recreate swapchain | Renderer | swapchain cleanup |
| swapchain image views | `VulkanManager` | create swapchain | Forward/基础 Renderer | swapchain cleanup |
| graphics command buffers | `Renderer` | `Renderer::setup()` | 当前 Renderer | `Renderer::cleanup()` |
| acquire semaphore/frame fence | `Renderer` | `Renderer::setup()` | frame loop | `Renderer::cleanup()` |
| render-finished semaphore | `Renderer` | swapchain create callback | submit/present | swapchain destroy callback |
| native HDR `GPUImage` | `ForwardRenderer`，每个 in-flight frame 一份 | setup 或 swapchain create callback | None/FXAA/TAA：Forward/Skybox 写入；MSAA：resolve 写入；TAA 或 Tone Mapping 采样 | swapchain destroy callback 销毁；descriptor set 在下次录制前更新为新 view |
| linear LDR `GPUImage` | `ForwardRenderer`，仅 FXAA 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Tone Mapping 写入；FXAA 采样 | swapchain destroy callback 或 mode 切换时销毁；layout 按 frame slot 跟踪 |
| WBOIT accum/reveal `GPUImage` | `ForwardRenderer`，每个 in-flight frame 一对 | setup、resize、AA/透明算法切换 | Forward weighted gather 写，OitCompositePass fragment 读；1/2/4 samples | waitIdle 后失效 input cache，再销毁 view/allocation；cleanup pass 先于 images |
| WBOIT composite pipeline/layout/sampler/descriptors | `OitCompositePass` | setup 分配逐帧 sets；active WBOIT 才创建 pipeline | composite 读取两个 sampled inputs；输出到 Renderer HDR/reactive | AA/MRT 改变重建 pipeline；frame fence 后写本 slot；cleanup 销毁 |
| MSAA HDR `GPUImage` | `ForwardRenderer`，仅 MSAA 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Forward/Skybox 写入，dynamic rendering resolve 读取 | Sorted scope 最终 DONT_CARE；WBOIT opaque scope STORE，composite LOAD 并 resolve 后 DONT_CARE；swapchain destroy callback 或 mode 切换时销毁 |
| forward depth `GPUImage` | `ForwardRenderer`，每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Forward opaque/skybox depth test；WBOIT gather LOAD/read-only；TAA 采样 current depth，并复用上一有效 temporal frame slot 作为 previous depth | sample count 随 mode；TAA 时增加 sampled usage；TAA/WBOIT 时 STORE 并跟踪 attachment/read-only layout；重建时销毁 |
| AO depth/normal | `ForwardRenderer`，SSAO/GTAO 时每个 frame slot 一份 | setup、resize、AA/AO mode 切换 | `DepthNormalPrepass` 写；SSAO/GTAO sampled read | AO depth 始终是独立单采样 `D32_SFLOAT`，不与 Forward depth 共享写入或 depth test ownership。`DepthNormalPrepass` 将 normal 翻转到可见半球后 oct 编码；SSAO/GTAO/filter 直接消费，不再次改变朝向 |
| AO linear depth/raw/filtered AO | `ForwardRenderer`，SSAO/GTAO 时每个 frame slot 一份 | setup、resize、AA/AO mode 切换 | `AmbientOcclusionPass` 写；Forward 读取 filtered AO | `R16_SFLOAT`；SSAO linear depth 仅 1 mip，GTAO 最多 5 mip并使用远深度锚定权重下采样；独立 mip view 先销毁；filtered AO 在 compute general 与 fragment shader-read 间转换 |
| white AO fallback | `ForwardRenderer` singleton | renderer setup；首次禁用 AO 帧 clear 为 1 | Forward set 5 | 1x1 `R16_SFLOAT`，renderer cleanup 销毁 |
| motion `GPUImage` | `ForwardRenderer`，仅 TAA 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Forward/Skybox MRT 写入；`TaaPass` nearest 采样 | `R16G16_SFLOAT`、单 mip/单 layer；按 frame slot 跟踪 attachment/sampled layout；重建时销毁 |
| reactive mask `GPUImage` | `ForwardRenderer`，仅 TAA 模式每个 in-flight frame 一份 | setup、swapchain create callback 或 AA mode 切换 | Sorted transparent scope 或 WBOIT composite clear/write；`TaaPass` nearest 采样 | 优先 `R8_UNORM`、回退 `R16_SFLOAT`；单 mip/单 layer；按 frame slot 跟踪 attachment/sampled layout；重建时销毁 |
| TAA history `GPUImage[2]` | `ForwardRenderer`，全局 temporal versions，不隶属于 frame slot | setup、swapchain create callback 或 AA mode 切换 | `TaaPass` 交替读取上一 version、写入当前 version；Tone Mapping 读取当前输出 | `R16G16B16A16_SFLOAT`、单 mip/单 layer；按 temporal frame index ping-pong，显式同步 sampled read 与 color write；重建/失效时重置状态 |
| per-frame camera UBO | `ForwardLightingPass` | `setup()` | forward vertex/fragment | `cleanup()` |
| shadow graphics pipeline/layout | `ShadowPass` | `setup()` | directional/point/spot shadow recording | `cleanup()` |
| forward graphics pipelines/layouts | `ForwardLightingPass` | `setup()`，由 opaque、sorted 与 optional weighted `PipelineRenderingConfig` 指定 format/sample count | opaque、mask、sorted/weighted transparent recording | sample count 或 MRT 配置改变时重建；透明 pipeline 关闭 depth write并启用 premultiplied blend；`cleanup()` |
| skybox graphics pipeline/layout | `SkyboxPass` | `setup()`，共享 `PipelineRenderingConfig` | skybox recording | sample count 或 MRT 配置改变时重建；`cleanup()` |
| tone mapping graphics pipeline/layout | `ToneMappingPass` | `setup()`；swapchain format 变化时重建 | fullscreen tone mapping | `cleanup()` |
| shared material descriptor layout/pool/set | `ForwardRenderer` | `setup()`，从 `RenderSceneInput` 写入一次 | Forward set 1；masked depth/normal set 1；masked shadow set 0 | 所有 consumer pass cleanup 后销毁；不随 swapchain 重建；当前静态 scene 不支持运行中直接替换底层资源 |
| forward set 0、2 descriptor layouts/pool/sets | `ForwardLightingPass` | `setup()` | forward vertex/fragment | `cleanup()` |
| forward AO set 5 / AO compute descriptors | `ForwardLightingPass` / `AmbientOcclusionPass` | pass setup，按 frame slot 分配 | Forward fragment / SSAO/GTAO compute chain | 对应 frame fence 完成后更新；pass cleanup 销毁 |
| skybox descriptor layout/pool/set | `SkyboxPass` | `setup()` | skybox fragment | `cleanup()` |
| tone mapping sampler/layout/pool/sets | `ToneMappingPass` | `setup()`；按 frame slot 分配 set | HDR fragment sampling | 对应 frame fence 完成后按本帧 input view 更新；`cleanup()` 销毁 |
| FXAA sampler/layout/pool/sets | `FXAAPass` | `setup()`；按 frame slot 分配 set | linear LDR fragment sampling | 对应 frame fence 完成后按本帧 input view 更新；`cleanup()` 销毁 |
| TAA samplers/layout/pool/sets | `TaaPass` | `setup()`；按 frame slot 分配 set | current/history 使用 linear clamp，motion/current depth/previous depth/reactive mask 使用 nearest clamp | 对应 frame fence 完成后绑定本帧 current/motion/current depth、previous depth、reactive mask 和 temporal history version；`cleanup()` 销毁 |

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
