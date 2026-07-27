# Multisample Anti-Aliasing

## 状态

- 当前状态：Proposed
- 关联里程碑：近期目标 2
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

首版请求 4× MSAA；若设备或目标 format 不支持，则降到共同支持的 2×。不支持至少 2× 时明确禁用 MSAA，不能静默显示为已启用。`None / FXAA / TAA / MSAA / SSAA` 是互斥对比模式。

## 资源与接口

| 数据 | 约定 | 所有者/消费者 |
|---|---|---|
| MSAA HDR color | `R16G16B16A16_SFLOAT`、native extent、`N` samples、单 mip/layer | `ForwardRenderer`；Forward/Skybox 写入 |
| MSAA depth | `D32_SFLOAT`、native extent、`N` samples、单 mip/layer | `ForwardRenderer`；Forward/Skybox depth test |
| resolved HDR | `R16G16B16A16_SFLOAT`、native extent、1 sample | `ForwardRenderer`；Tone Mapping 读取 |
| sample count | 首版优先 `e4`，fallback `e2` | renderer mode/config；pipeline 创建时读取 |

MSAA color/depth image 与当前 swapchain image 一一对应。resolved HDR 复用单采样模式已有的 HDR target。MSAA color/depth 的 baseline `storeOp = DONT_CARE`，resolved HDR 使用 `storeOp = STORE`；因为后续只读取 resolve 后的颜色，首版不保存或采样 multisample attachment。

## Vulkan 契约

- 从 `framebufferColorSampleCounts & framebufferDepthSampleCounts` 与目标 image format 支持集中选择共同 sample count。
- `ForwardLightingPass`、`SkyboxPass` 的 `vk::PipelineMultisampleStateCreateInfo::rasterizationSamples` 必须等于 color/depth attachment sample count。
- Forward dynamic rendering 的 color attachment 使用 multisample view，并通过 `vk::RenderingAttachmentInfo` 设置 `resolveMode = eAverage`、单采样 `resolveImageView` 和 `resolveImageLayout = eColorAttachmentOptimal`。
- dynamic rendering 不提供隐式 layout transition。录制层负责把 MSAA color、MSAA depth 和 resolved HDR 转到 attachment layout，并在结束后把 resolved HDR 转到 `eShaderReadOnlyOptimal`。
- resolved HDR 的 barrier 覆盖 `ColorAttachmentOutput/ColorAttachmentWrite -> FragmentShader/ShaderSampledRead`。
- 首版不 resolve depth：AA 模式互斥，Tone Mapping 不读取 depth，保留 multisample depth 没有消费者。以后若引入依赖 depth 的后处理，再单独设计 depth resolve 能力与精度。
- sample shading 和 alpha-to-coverage 默认关闭，避免把“每 sample 执行 fragment Shader”或透明覆盖率变化混入 MSAA baseline。

支持 lazily allocated memory 的设备可把不需要保存的 MSAA attachment 作为后续优化，但 baseline 不依赖 transient/lazy memory，资源创建失败时也不能改变算法语义。

## 生命周期

- `ForwardRenderer` 创建、跟踪 layout 并销毁 per-swapchain MSAA color/depth targets。
- 各 pass 只拥有与 sample count 相关的 pipeline state，不拥有 attachments。
- resize、swapchain 重建或 AA mode/sample count 改变时，先等待受影响的 in-flight 使用结束，再重建 attachments、views、相关 descriptor 和 graphics pipelines。
- 切入或切出 TAA 时仍需使 TAA history 失效；MSAA 自身没有跨帧 history。

## 质量边界

- MSAA 主要改善三角形几何 coverage edge；默认 fragment Shader 通常不是每个 coverage sample 独立执行。
- 三角形内部的 specular aliasing、纹理 aliasing、shadow-map aliasing 和 temporal crawling 可能几乎不变。
- alpha-tested 几何需要 alpha-to-coverage、透明策略或其他专门方案，不属于首版。
- 与 FXAA 相比，MSAA 通常更好地保留几何边缘锐度，但增加 color/depth attachment 容量和带宽。

## 分阶段实现

1. 查询并显示可用 sample count，实现 `None / MSAA` 切换。
2. 创建 MSAA HDR/depth targets，接入 Forward/Skybox pipeline sample count 和 inline color resolve。
3. 验证 resize、mode switch、unsupported fallback 和资源清理。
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
