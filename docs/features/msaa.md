# Multisample Anti-Aliasing

## 状态

- 实现状态：Implemented
- 验证状态：构建、运行时与 RenderDoc 检查 Pending
- 关联里程碑：近期目标 3
- 前置条件：Forward HDR dynamic rendering、swapchain 相关资源重建和 format-dependent pipeline 重建。

## 学习目标

- 理解 coverage sample、depth/stencil sample、fragment invocation 与 color resolve 的区别。
- 理解 attachment sample count、graphics pipeline 和 dynamic rendering 必须保持一致。
- 能区分 MSAA 对几何轮廓的收益与它对 Shader/纹理高频、阴影和时间闪烁的限制。

## Baseline 数据流

```text
native-resolution geometry
    -> multisampled HDR color + multisampled depth
    -> ForwardLightingPass + SkyboxPass
    -> inline average color resolve
    -> native-resolution single-sample HDR
    -> tone mapping
    -> swapchain
    -> UI
```

首版请求 4× MSAA；若设备或目标 format 不支持，则降到共同支持的 2×。不支持至少 2× 时明确禁用 MSAA，不能静默显示为已启用。`None / FXAA / TAA / MSAA` 是互斥对比模式。

## 资源与接口

| 数据 | 约定 | 所有者/消费者 |
|---|---|---|
| MSAA HDR color | `R16G16B16A16_SFLOAT`、native extent、`N` samples、单 mip/layer | `ForwardRenderer`；Forward/Skybox 写入 |
| MSAA depth | `D32_SFLOAT`、native extent、`N` samples、单 mip/layer | `ForwardRenderer`；Forward/Skybox depth test |
| resolved HDR | `R16G16B16A16_SFLOAT`、native extent、1 sample | `ForwardRenderer`；Tone Mapping 读取 |
| sample count | 首版优先 `e4`，fallback `e2` | renderer mode/config；pipeline 创建时读取 |

MSAA color/depth image 按 `MaxFramesInFlight` 分配并由 `currentFrame` 索引，不与 swapchain image 数量绑定。所有 scene image target 复用通用 `GPUImage`/`GPUImageDesc`；descriptor 统一携带 sample count 与 view aspect。resolved HDR 直接复用每帧单采样模式已有的 `nativeHdr`，不增加专用 image target/output 包装结构。MSAA color/depth 的 baseline `storeOp = DONT_CARE`；resolve target 没有独立 storeOp，结束 dynamic rendering 时由 resolve 操作写入原生 HDR。Sorted baseline 后续只读取 resolve 后的颜色。WBOIT 已接入：opaque scope STORE MSAA HDR/depth，N-sample accum/reveal gather 后逐 sample composite LOAD HDR，在 composite scope 最终 resolve；MSAA HDR 无需 sampled usage，OIT targets 为 COLOR_ATTACHMENT|SAMPLED。

## Vulkan 契约

- 从 `framebufferColorSampleCounts & framebufferDepthSampleCounts` 与目标 image format 支持集中选择共同 sample count；WBOIT 还查询 accum/reveal 完整 COLOR_ATTACHMENT|SAMPLED usage、blend 格式能力和 enabled sampleRateShading。resolveRenderSettings 统一选择 AA/透明 active mode，能力不足可降采样数或回退 Sorted。
- `ForwardLightingPass`、`SkyboxPass` 的 `vk::PipelineMultisampleStateCreateInfo::rasterizationSamples` 必须等于 color/depth attachment sample count。
- 最终 scene-color dynamic rendering scope（Sorted 为 Forward，WBOIT 为 composite）的 color attachment 使用 multisample view，并通过 `vk::RenderingAttachmentInfo` 设置 `resolveMode = eAverage`、单采样 `resolveImageView` 和 `resolveImageLayout = eColorAttachmentOptimal`。
- dynamic rendering 不提供隐式 layout transition。录制层负责把 MSAA color、MSAA depth 和 resolved HDR 转到 attachment layout，并在结束后把 resolved HDR 转到 `eShaderReadOnlyOptimal`。
- resolved HDR 的 barrier 覆盖 `ColorAttachmentOutput/ColorAttachmentWrite -> FragmentShader/ShaderSampledRead`。
- 首版不 resolve depth：AA 模式互斥，Tone Mapping 不读取 depth，WBOIT gather 直接读取 multisample depth attachment，仍无需单采样 depth。以后若引入依赖 depth 的后处理，再单独设计 depth resolve 能力与精度。
- sample shading 和 alpha-to-coverage 默认关闭，避免把“每 sample 执行 fragment Shader”或透明覆盖率变化混入 MSAA baseline。

支持 lazily allocated memory 的设备可把不需要保存的 MSAA attachment 作为后续优化，但 baseline 不依赖 transient/lazy memory，资源创建失败时也不能改变算法语义。

## 生命周期

- `ForwardRenderer` 创建、跟踪 layout 并销毁 per-frame 原生 HDR、MSAA color 和匹配 sample count 的 depth targets。
- 各 pass 只拥有与 sample count 相关的 pipeline state，不拥有 attachments。
- resize、swapchain 重建或 AA mode/sample count 改变时，先等待受影响的 in-flight 使用结束，再重建 attachments、views、相关 descriptor 和 graphics pipelines。
- 切入或切出 TAA 时仍需使 TAA history 失效；MSAA 自身没有跨帧 history。

## 配置与 Shader 插值约定

- `include/renderer/anti_aliasing.hpp` 只定义 AA mode 与 MSAA sample count。`ForwardRenderer` 分别保存 requested/active 两份同类型设置，用于表达设备能力 fallback，不再引入额外的 ActiveState 或 FramePlan。`AppInitInfo` 不携带 AA；当前测试入口在 `App::initRenderer()` 创建 renderer 后直接调用 `setAntiAliasingSettings`，运行时由 App 输入映射使用数字键 `1/2/3/4` 选择 None、请求 4x 的 MSAA、FXAA 或 TAA；Shift+2 请求 2x。`PipelineRenderingConfig` 位于 pipeline 目录，只描述 color/depth/stencil format、sample count 与 view mask，可供 Forward、Skybox、Tone Mapping 以及后续 pass 复用。
- `pbr_forward` 的 world position、normal、tangent、bitangent 在 VS/FS 两端统一使用 `centroid`，避免 MSAA coverage 仍存在但默认插值点落在三角形外部时产生外插值。单采样、FXAA 或 TAA 模式下 `centroid` 的有效结果等同普通平滑插值，不需要切换 Shader 变体。
- UV 保持默认 smooth 插值：纹理采样依赖导数进行 mip LOD，统一改成 centroid 可能让边缘处导数不连续。若以后发现特定 alpha-tested/material 路径确有 UV 外插值问题，应只为该路径增加受控 Shader variant，而不是全局切换所有 varying。

## 质量边界

- MSAA 主要改善三角形几何 coverage edge；默认 fragment Shader 通常不是每个 coverage sample 独立执行。
- 三角形内部的 specular aliasing、纹理 aliasing、shadow-map aliasing 和 temporal crawling 可能几乎不变。
- alpha-tested 几何需要 alpha-to-coverage、透明策略或其他专门方案，不属于首版。
- 与 FXAA 相比，MSAA 通常更好地保留几何边缘锐度，但增加 color/depth attachment 容量和带宽。

## 分阶段实现

1. 已实现：查询共同 sample count、记录请求/实际状态，并将 MSAA 接入四种 AA mode 的运行时选择。
2. 已实现：创建 per-frame MSAA HDR/depth targets，接入 Forward/Skybox pipeline sample count 和 inline color resolve。
3. 待验证：resize、mode switch、unsupported fallback 和资源清理。
4. 在 AA Test Scene 中比较斜边、细栅栏、球体内部高光和相机移动。
5. 基线稳定后再评估 transient attachment、alpha-to-coverage 和 sample shading。

## 验证

- Validation Layer 无 attachment/pipeline sample count、layout 或 lifetime 错误。
- RenderDoc 中可确认 Forward 使用 `N` samples，resolve 输出为单采样 HDR。
- 静止几何轮廓应改善；球体内部高光和相机移动时的 temporal shimmer 不应被误判为 MSAA 必须解决的问题。
- 记录实际 sample count、Forward GPU 时间和 MSAA attachment 估算显存，不能只记录开关名称。

外部入口：

- [Khronos Vulkan MSAA sample](https://docs.vulkan.org/samples/latest/samples/performance/msaa/README.html)，访问于 2026-07-27。
- [VkRenderingAttachmentInfo resolve fields](https://docs.vulkan.org/refpages/latest/refpages/source/VkRenderingAttachmentInfo.html)，访问于 2026-07-27。
- [Godot Viewport anti-aliasing controls](https://github.com/godotengine/godot/blob/master/scene/main/viewport.cpp)，master，访问于 2026-07-27。Godot 将 MSAA、screen-space AA、TAA 和 3D scaling 作为独立 viewport 设置；rmRenderer 借鉴这种可独立比较的配置边界，不复制其 renderer abstraction。
