# rmRenderer 架构总览

本文记录当前代码的模块职责和依赖方向。目标设计或尚未实现的系统应写入 `docs/features/` 或 `docs/decisions/`，不能混入当前事实。

## 应用与设备层

| 模块 | 当前职责 | 主要所有权 |
|---|---|---|
| `App` | 初始化窗口、Vulkan、上传系统、场景、光照、阴影和 Renderer；运行主循环；按依赖逆序清理 | `RenderScene`、`LightingResources`、`ShadowResources`、`Renderer` |
| `VulkanManager` | 创建 Vulkan 1.3 instance/device/swapchain/queue/command pool/VMA；提交与 present；swapchain 生命周期回调；debug utils | Vulkan device 级对象和 swapchain |
| `UploadManager` | 使用 transfer queue、staging buffer 和一次性 command buffer 上传 buffer/image 数据 | 上传命令与 staging buffer |

`App` 是当前最高层生命周期所有者。清理顺序是 Renderer、Shadow/Lighting、Mipmap、RenderScene、UploadManager、VulkanManager、GLFW，保证 GPU 资源在 device 销毁前释放。

## 场景与 GPU 输入

`RenderScene` 同时保存 CPU 导入数据和可直接渲染的 GPU 数据：

```text
GLTFLoader / GeometryFactory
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
| `ForwardRenderer` | camera、per-frame UBO、forward/skybox pipeline、descriptor、depth target、IBL；调用 shadow pass 并录制前向渲染 | pipeline、pass、descriptor 和 frame recording 仍集中在一个类中 |
| `LightingResources` | CPU light 列表、`GPULightData` 构建与上传、light descriptor | 当前使用一个持久映射 SSBO 和一个 descriptor set |
| `ShadowResources` | shadow slot、shadow image/sampler/view、per-frame shadow SSBO、depth pipeline、CSM/cubemap/spot pass | 同时负责分配、数据计算、资源和 pass 录制 |
| `IBL` | 将 equirectangular HDR 预处理成 environment/irradiance/prefiltered cubemap 和 BRDF LUT | 初始化阶段同步完成计算并由 `ForwardRenderer` 持有 |
| `MipmapGenerator` | cubemap compute mipmap 与 Image2D blit mipmap | singleton，按需初始化 |

## 当前依赖方向

```text
App
├── VulkanManager
├── UploadManager
├── RenderScene
├── LightingResources
├── ShadowResources
└── ForwardRenderer
    ├── RenderSceneInput (non-owning)
    ├── LightingResources (reference)
    ├── ShadowResources (reference)
    └── IBL (owned)
```

## 架构不变量

- Vulkan device、allocator、queue 和 swapchain 的根生命周期由 `VulkanManager` 控制。
- `App` 拥有的 scene/light/shadow 对象必须比 `ForwardRenderer` 活得更久。
- C++ descriptor set layout、pipeline layout、CPU/GPU struct 和 GLSL 声明必须同步修改。
- 每帧写入且可能被多个 in-flight frame 使用的数据需要 per-frame 存储，或证明覆盖写不会与 GPU 读取并发。
- image 的 layout、生产者、消费者和销毁点必须能从模块边界追踪。
- 目标架构仍保持原生 Vulkan 语义显式，不为模仿多 API RHI 而隐藏同步和所有权。

## 当前演进方向

近期目标是把 `ForwardRenderer::recordCmd` 中的 shadow、forward opaque、skybox 和未来 post-process 拆成职责明确的 pass，同时让 `Renderer::drawFrame` 专注 acquire、同步、提交和 present。详细方案见 `docs/features/render-graph.md` 和 `docs/features/post-process.md`。
