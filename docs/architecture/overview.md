# rmRenderer 架构总览

本文记录当前代码的模块职责和依赖方向。目标设计或尚未实现的系统应写入 `docs/features/` 或 `docs/decisions/`，不能混入当前事实。

## 应用与设备层

| 模块 | 当前职责 | 主要所有权 |
|---|---|---|
| `App` | 初始化窗口、输入、Vulkan、上传系统、场景、光照、阴影和 Renderer；发布原始输入、构建 Render Debug 面板并映射 Camera/调试采集交互；按依赖逆序清理 | `InputSystem`、`RenderScene`、`LightingResources`、`ShadowResources`、`ForwardRenderer`、`RenderDebugPanel` |
| `RenderDebugPanel` | 官方 Dear ImGui GLFW/Vulkan backend、ImGui context、渲染设置 UI、输入 capture 查询 | App 所有的 context/backend/descriptor pool 与独立 swapchain callbacks |
| `InputSystem` | 累计 GLFW keyboard/mouse/cursor/scroll/focus callback，发布帧级只读状态并管理 cursor capture | pending input state、published frame state |
| `VulkanManager` | 创建 Vulkan 1.3 instance/device/swapchain/queue/command pool/VMA；提交与 present；swapchain 生命周期回调；debug utils | Vulkan device 级对象和 swapchain |
| `UploadManager` | 使用 transfer queue、staging buffer 和一次性 command buffer 上传 buffer/image 数据 | 上传命令与 staging buffer |

`App` 是当前最高层生命周期所有者。清理顺序是 RenderDebugPanel（等待 GPU 并恢复 App callbacks）、Renderer、Shadow/Lighting、Mipmap、RenderScene、UploadManager、VulkanManager、InputSystem、GLFW，保证 GPU 资源在 device 销毁前释放，并在 window 销毁前恢复 cursor mode 和 GLFW callbacks。

`VulkanManager` 先按 Vulkan 1.3、当前 graphics/transfer 共用队列模型、present、swapchain extension/format/mode 和实际启用的 Vulkan 1.2/1.3 features 过滤物理设备，再按 discrete、integrated、virtual、CPU 的顺序选择；没有合格独显时自动回退。`RMRENDERER_ENABLE_GPU_SELECTION_TRACE` 控制候选设备属性、拒绝原因和优先级日志，常规日志只报告最终设备。

## 场景与 GPU 输入

`RenderScene` 同时保存 CPU 导入数据和可直接渲染的 GPU 数据：

```text
GltfLoader / GeometryFactory
    -> RenderAssetData
    -> RenderScene CPU meshes/materials/images/samplers
    -> uploadPendingResources()
    -> shared vertex/index/material buffers + GPU images/samplers
    -> RenderSceneInput spans and Vulkan handles
    -> ForwardRenderer and shadow caster recording
```

`RenderSceneInput` 是只读视图，不拥有资源。它的 buffer、span、image 和 sampler 都依赖 `RenderScene` 的生命周期；修改底层容器或重建资源后，需要重新检查这些视图是否仍然有效。

## 渲染层

| 模块 | 当前职责 | 当前边界问题 |
|---|---|---|
| `Renderer` | 两帧并行的 command buffer、acquire/submit/present、frame fence 和 semaphore | frame orchestration 与派生类 command recording 通过虚函数连接 |
| `ForwardRenderer` | camera、IBL、共享材质 descriptor、每个 in-flight frame 的原生 HDR/depth target、可选 AO/motion/MSAA HDR/FXAA linear LDR/WBOIT accum-reveal target、全局双 TAA history、dynamic rendering 边界与固定 pass 编排 | 当前由固定顺序和 usage metadata 显式编排，尚未引入自动 barrier |
| `ShadowPass` | shadow depth pipeline、shadow image layer transition、directional/point/spot shadow draw recording | 通过非拥有的 scene input 和 `ShadowResources` 工作 |
| `DepthNormalPrepass` | AO/SSR 所需的单采样 depth、world shading normal/roughness cache、可选 Hi-Z、per-frame UBO 与 scene draw recording | target 和 pass 间 barrier 由 `ForwardRenderer` 提供 |
| `AmbientOcclusionPass` | shared linear-depth prepare、SSAO 或 GTAO integrate、shared 双边过滤 compute pipeline 与 per-frame descriptor | AO image 所有权、layout 和 dispatch 顺序由 `ForwardRenderer` 提供 |
| `ForwardLightingPass` | forward pipeline、自有 set 0/2、AO set 5 与 PPLL set 6 descriptors（共用一个 pool）、per-frame camera UBO、opaque/mask/sorted/weighted/PPLL Gather draw recording | material set 1 由 `ForwardRenderer` 提供，light/shadow set 3～4 由外部资源模块提供 |
| `PpllResolvePass` | PPLL storage descriptors、single/per-sample fullscreen pipeline、排序与 HDR 预乘 Blend、reactive 和错误诊断 | Renderer 拥有逐帧 head/status/node/counter/readback，MSAA 在此 scope 最终 resolve |
| `OitCompositePass` | WBOIT sampled descriptors、单采样/MSAA per-sample pipeline、HDR 预乘合成与 optional reactive output | Renderer 拥有 images/layout/barriers，MSAA 在此 scope 最终 resolve |
| `SkyboxPass` | skybox pipeline、environment cubemap descriptor、jittered 天空采样与 rotation-only motion、fullscreen draw recording | 与 lighting pass 共享同一 dynamic rendering scope |
| `ToneMappingPass` | HDR sampled descriptor/sampler、tone mapping pipeline、显式 input/output、fullscreen scope 和 draw recording | HDR/LDR image 所有权与 pass 间 barrier 仍由 `ForwardRenderer` 提供 |
| `FXAAPass` | linear LDR sampled descriptor/sampler、FXAA pipeline、fullscreen scope 和 draw recording | LDR image 所有权和 pass 间 barrier 仍由 `ForwardRenderer` 提供 |
| `TaaPass` | current HDR/motion/current depth/previous history/previous depth sampled descriptor、HDR temporal resolve pipeline、fullscreen scope 和 draw recording | history/motion/depth 所有权、版本选择与 barrier 由 `ForwardRenderer` 提供 |
| `LightingResources` | CPU light 列表、`GPULightData` 构建与上传、light descriptor | 当前使用一个持久映射 SSBO 和一个 descriptor set |
| `ShadowResources` | shadow slot、shadow image/sampler/view、per-frame shadow SSBO 与 light-view-projection 数据 | 不再持有 pipeline 或录制 pass |
| `IBL` | 将 equirectangular HDR 预处理成 environment/irradiance/prefiltered cubemap 和 BRDF LUT | 初始化阶段同步完成计算并由 `ForwardRenderer` 持有 |
| `MipmapGenerator` | cubemap compute mipmap 与 Image2D blit mipmap | singleton，按需初始化 |

## 当前依赖方向

```text
App
├── InputSystem
├── RenderDebugPanel (owned; ImGui lifecycle/settings)
├── VulkanManager
├── UploadManager
├── RenderScene
├── LightingResources
├── ShadowResources
└── ForwardRenderer
    ├── RenderSceneInput (non-owning)
    ├── LightingResources (reference)
    ├── ShadowResources (reference)
    ├── IBL (owned)
    ├── ShadowPass (owned)
    ├── DepthNormalPrepass (owned)
    ├── AmbientOcclusionPass (owned)
    ├── ForwardLightingPass (owned)
    ├── SkyboxPass (owned)
    ├── ToneMappingPass (owned)
    ├── FXAAPass (owned)
    └── TaaPass (owned)
```

## 架构不变量

- Vulkan device、allocator、queue 和 swapchain 的根生命周期由 `VulkanManager` 控制。
- `App` 拥有的 scene/light/shadow 对象必须比 `ForwardRenderer` 活得更久。
- C++ descriptor set layout、pipeline layout、CPU/GPU struct 和 GLSL 声明必须同步修改。
- 每帧写入且可能被多个 in-flight frame 使用的数据需要 per-frame 存储，或证明覆盖写不会与 GPU 读取并发。
- image 的 layout、生产者、消费者和销毁点必须能从模块边界追踪。
- 目标架构仍保持原生 Vulkan 语义显式，不为模仿多 API RHI 而隐藏同步和所有权。

## 当前演进方向

当前固定编排已经包含 shadow、可选 depth/normal + SSAO/GTAO、forward HDR、skybox、TAA、tone mapping 与 FXAA。SSAO/GTAO 输出 filtered visibility，只调制 Forward 的间接环境光；关闭 AO 时 set 5 绑定白色 fallback。集中 AA 配置接入互斥的 None/MSAA/FXAA/TAA branch：None 直接写原生单采样 HDR，MSAA 在最终 scene-color scope 结束时 resolve 到同一原生 HDR（WBOIT 为 per-sample composite scope），TAA 以 jittered HDR、motion、current/previous depth 和双 history 在线性 HDR 域 resolve，FXAA 在 tone-mapped linear LDR 上执行后再输出 swapchain。透明支持 Sorted、WBOIT 与 PPLL（single/Coverage-mask MSAA）：gather 复用 ForwardLightingPass，OitCompositePass 负责 sampled 合成与 TAA reactive；Renderer 统一协调 AA/透明能力、逐帧 images/layout 和生命周期。WBOIT 与 PPLL 代码接入完成，编译/运行/Validation/RDC/性能均待验证。PPLL 由 ForwardLightingPass Gather + PpllResolvePass 逐 sample Blend，逐帧资源平铺于 SceneFrameTargets，容量和带 serial 的 stats 由 ForwardRenderer 持有；PPLL descriptors 在 setup/idle 重建后刷新，record 只绑定；具体见 `docs/features/transparency-ppll.md`。逐帧 pass image binding 与 dynamic rendering scope 封装已经落地；Render Debug 面板已代码接入（运行验收 Pending），不依赖完整 Editor/World；UI 在最终单采样 swapchain 上叠加，不进入 HDR/SSR/TAA/FXAA。自动依赖验证与 barrier generation 尚未实现。近期路线见 `docs/learning/roadmap.md`，AA 共同数据流见 `docs/features/post-process.md`。

当前测试入口由 `App::init()` 直接选择 `app_test_scenes.cpp` 中的 Chess 函数；AA/AO/SSR 初始值在 `initRenderer()` 明确填写，Transparency 沿用自身默认设置。已移除场景/反射 CLI 特殊分支，运行设置通过 [Render Debug 面板](../features/render-debug-panel.md) 调整。glTF 通用 camera/light 导入仍待确认。
