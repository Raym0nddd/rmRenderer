# Temporal Anti-Aliasing

## 状态

- 当前状态：Implemented baseline（baseline 已接入，待构建与运行验证）
- 关联里程碑：近期目标 3
- 前置条件：独立 HDR/post-process pass、motion vector、稳定 depth、history resource 管理。

## 学习目标

- 理解 camera jitter、motion vector、reprojection、history sampling 和 resolve。
- 理解 temporal accumulation 为什么产生 ghosting、shimmering 和 disocclusion 错误。
- 能区分算法质量问题与 history 资源生命周期/同步问题。

## 当前实现范围

- 已实现 16-sample Halton(2,3) projection jitter、静态物体的 camera motion、Skybox rotation-only motion、3x3 closest-depth motion 选择、RGB neighborhood clamp 和固定 history weight resolve。
- 已实现 per-frame motion/sampleable current/previous depth、全局双 HDR history、前景/背景 history 分类拒绝（混合轮廓邻域允许 accumulation）、同 graphics queue 上的显式 Synchronization2 barrier，以及 resize/AA mode/resource rebuild history invalidation。
- `ForwardRenderer::invalidateTemporalHistory()` 为 camera cut、Camera mode 切换和场景重载提供显式失效入口；当前 App 输入 baseline 默认选择 None，并使用数字键 `1/2/3/4` 选择 None、MSAA、FXAA 或 TAA。
- 尚未实现 previous object transform、同类 geometry 的精细 depth disocclusion test、透明/reactive mask、YCoCg/variance clip、Catmull-Rom history sampling、锐化或 temporal upscaling。

## 目标数据流

```text
jittered camera + current geometry
    -> current HDR color + depth + motion vectors
    -> reproject previous history
    -> validity/disocclusion test
    -> neighborhood clamp
    -> temporal resolve
    -> new HDR history
    -> tone mapping
    -> swapchain
```

## 输入与输出

| 数据 | 约定 | 生产者/消费者 |
|---|---|---|
| current HDR color | scene-linear `R16G16B16A16_SFLOAT` | Forward/Skybox -> TAA |
| motion vector | current pixel 到 previous UV 的偏移，首版 `R16G16_SFLOAT` | Forward vertex/fragment -> TAA |
| current depth | 当前 in-flight frame 的 `D32_SFLOAT`、Vulkan depth `[0, 1]`、nearest clamp sampler | Forward -> TAA motion 选择与分类 |
| previous depth | 上一有效 temporal frame slot 的既有 `D32_SFLOAT`；失效帧安全绑定 current depth | Forward frame targets -> TAA history 分类拒绝 |
| history color | scene-linear HDR ping-pong、linear clamp sampler | previous TAA -> current TAA |
| resolved HDR | scene-linear HDR | TAA -> Tone Mapping/current history |

Motion vector baseline 定义为 `previousUnjitteredUV - currentUnjitteredUV`，单位为 UV；Shader 采样 `historyUV = currentUV + motion`。Forward 光栅化继续使用 jittered projection，但 current/previous motion 端点都由 unjittered view-projection 计算。这样静态 geometry 在静态相机下输出零 motion，不会把 Halton jitter 泄漏到 resolved history 的采样位置中。

TAA 模式下 forward depth target 增加 `SAMPLED` usage 与 `storeOp = STORE`，使用现有 2D view 和 nearest clamp sampler；motion target 按 in-flight frame 创建为单 mip/单 layer，使用 color attachment + sampled usage、nearest clamp sampler。

Forward 完成后，depth 转到 `eDepthStencilReadOnlyOptimal`，motion 转到 `eShaderReadOnlyOptimal`；barrier 分别覆盖 depth attachment write/color attachment write 到 TAA fragment sampled read。下一帧再次写 depth/motion 前再转回 attachment layout。

TAA 模式下 Forward dynamic rendering 增加 motion MRT，`ForwardLightingPass` 与 `SkyboxPass` 的 pipeline rendering formats/attachment blend state 必须一致更新。Skybox 颜色使用当前 jittered rotation-only VP 采样，motion 使用 current/previous unjittered rotation-only VP；相机平移不会产生天空 motion，相机旋转会把天空重投影到 previous UV。

资源需求直接由 active AA mode 派生；TAA 模式通过 `PipelineRenderingConfig::colorAttachmentFormats` 让 Forward/Skybox pipeline 按相同 MRT 契约重建。设备缺少 motion color/sample 或 depth attachment/sample format feature 时才 fallback 到 None。

## Pass 资源设计前置

TAA 会让 Tone Mapping 的 input 在 `nativeHdr` 与 temporal resolve/history output 之间切换，并且 history ping-pong 会使实际 view 随 temporal frame 改变。FXAA 阶段已经建立最小的逐帧 pass 资源契约，TAA 直接沿用：

- `TaaPass::record` 显式接收 current HDR、motion、current depth、previous history、previous depth，并显式输出 current resolved/history target。
- `ToneMappingPass::record` 每帧接收由 frame orchestration 选择的 post-AA HDR input，不长期假定它一定是 `nativeHdr`。
- history image 仍由 frame/history resource 层拥有；pass binding 只引用当前 temporal frame 选出的非拥有 view、subresource、format、extent、layout 和读写 usage。
- actual input view 变化但 sampled format/pipeline compatibility 不变时，不重建 Tone Mapping pipeline；需要选择或安全更新对应 descriptor。TAA 自身也按 previous/current history 版本绑定 descriptor，不能覆盖仍在执行的 descriptor。
- TAA 的 history ping-pong 是 temporal resolve pass 的输入输出，不是 Forward/Skybox dynamic rendering scope 的额外 MRT。scene scope 首版只新增一个 motion color attachment。

`PassImageBinding`、attachment binding 与 `DynamicRenderingScope` 已实现；TAA baseline 只扩展 current/history/motion/depth 组合及其状态跟踪，不同时实现完整 Render Graph。

## Dynamic Rendering Scope、逻辑 Pass 与 Pipeline

后续设计必须明确区分三层概念，不能假定它们一一对应：

| 概念 | 职责 | 当前示例 |
|---|---|---|
| Dynamic Rendering Scope | 一次 `vkCmdBeginRendering` 到 `vkCmdEndRendering`；绑定实际 attachments、render area、load/store/resolve | scene scope 同时覆盖 opaque 与 skybox |
| 逻辑 Pass/Render Phase | 一个具有明确算法职责和资源语义的录制阶段 | `ForwardLightingPass`、`SkyboxPass` |
| Graphics Pipeline | draw state；其 rendering compatibility signature 必须与活动 scope 兼容 | forward pipeline、skybox pipeline |

在 Vulkan 1.3 baseline 下，pipeline 声明的 color attachment count/formats 必须与活动 dynamic rendering scope 兼容。因此 scene scope 挂载 motion MRT 后，Skybox pipeline 也兼容该 MRT 签名并输出 rotation-only motion。当前保持 Forward opaque 与 Skybox 共用一个 scope，随后只执行一次 fullscreen TAA resolve；不需要为背景拆出第二个 resolve pass。

## 核心步骤

1. 用低差异序列 jitter projection，当前帧产生 sub-pixel shifted sample。
2. 根据 current/previous transform 与 view-projection 计算 motion vector。
3. 用 motion 重投影 previous history。
4. 检查 UV 范围、current/previous depth 的前景背景类别与 history validity；混合轮廓邻域允许 history accumulation，避免 jitter 覆盖变化被误判为 disocclusion。
5. 在 current neighborhood 的颜色范围内 clamp history，降低 ghosting。
6. 根据有效性和运动程度混合 current 与 history，写入本帧 history。

Baseline 先用 3x3 RGB min/max clamp 与固定 history weight；质量阶段再研究 YCoCg/variance clip、Catmull-Rom history sampling、responsive mask 与锐化。

## 实现阶段

1. [已实现] 加入可开关的 projection jitter。
2. [已实现] 针对静态 geometry 输出 camera motion vector；motion debug view 与 RenderDoc 数值检查仍待补充。
3. [已实现] 创建双 history、显式 layout tracking 和 invalidation 条件。
4. [已实现] reprojection、固定权重 blend、closest-depth motion selection 与 RGB neighborhood clamp。
5. [已实现] 复用上一有效 temporal frame slot 的 depth，在重投影 UV 处区分 geometry/skybox；内部像素拒绝类别不匹配的 history，混合轮廓邻域保留 accumulation 并依靠颜色邻域 clamp 限制 history。
6. [待验证/改进] 增加同类 geometry 的精细 disocclusion、responsive weighting 和中间结果 debug view。
7. [后续] World 提供 previous object transform 后支持运动物体，并验证 camera cut、resize、快速移动、细小高亮和透明物体。

## 关键约定

- 明确 motion vector 是 current-to-previous 还是 previous-to-current。
- 明确 UV、NDC、pixel 单位和 Y 方向。
- projection jitter 只改变当前帧光栅采样位置；resolved history 的 motion 必须由 current/previous unjittered 坐标计算。
- resize、camera cut、场景重载和算法开关必须使 history 失效。
- history image 不能被仍在执行的 frame 覆盖。
- 第一次有效帧只使用 current color 初始化 history。
- TAA 位于 tone mapping 前；UI 不进入 motion/history。
- `None / FXAA / TAA / MSAA` 互斥；切出或切入 TAA，以及改变 sample mode，都使 history 失效。
- 在 World/previous object transform 接入前，baseline 只保证静态 geometry + camera motion；直接修改物体 transform 时无法生成正确 object motion，调用方应使 history 失效，否则可能出现拖影。

## 生命周期与同步

- `TaaPass` 持有 descriptor/pipeline state；history image 由 frame/history resource 层持有。
- `TaaPass` 首版使用 graphics fullscreen resolve，history output attachment 为 `loadOp = DONT_CARE`、`storeOp = STORE`；完成后转为 tone mapping sampled input，并作为下一 temporal frame 的 history。
- history baseline 使用两个 image，并由单调递增的 rendered/temporal frame 序号选择 previous read 与 current write，不能按 swapchain image index 选择。
- previous depth 不复制为全局 history；它复用每个 in-flight frame 已有的 depth，并显式记录上一有效 temporal frame 的 slot。首次或 history 失效时绑定 current depth，同时禁止 history blend。
- 当前所有 frame 都提交到同一个 graphics queue；同队列 submission 顺序加显式 image barrier 可以保证上一 temporal frame 的 write 在下一帧 sampled read 前可见，不需要为此增加 CPU wait。若未来跨 queue，则必须增加 semaphore/ownership transfer。
- resize 时销毁 history 前等待受影响 frame 完成，重建后标记 invalid。
- barrier 覆盖 current HDR/motion/depth producer write 到 TAA sampled read，以及 TAA color attachment write 到后续 tone mapping/history read。上一 temporal depth 已保持在 `eDepthStencilReadOnlyOptimal`，等对应 frame slot 再次复用时才转回 attachment layout。

## 工业调研入口

- Playdead《Temporal Reprojection Anti-Aliasing in INSIDE》（GDC 2016）及公开 `TemporalReprojection.shader`、`VelocityBuffer.shader`、`FrustumJitter.cs`：Halton jitter、closest-depth velocity、history clipping 与 current-to-previous velocity 约定；本项目首版只采用 3x3 closest depth 与 RGB clamp。
- NVIDIA Donut commit `6908263` 的 `TemporalAntiAliasingPass.cpp/.h` 与 `shaders/passes/taa_cs.hlsl`：双 feedback texture、pass 输入组织、固定 new-frame weight 和 variance clamp；本项目保留双 history 与 per-frame descriptor 安全边界，但使用原生 Vulkan graphics fullscreen pass，不引入 NVRHI/compute/variance/PQ 包装。
- Khronos dynamic rendering 与 Synchronization2 文档：dynamic rendering 不隐式处理 layout transition 或 producer/consumer memory dependency；本项目在 `ForwardRenderer` 显式记录 color/depth/history barrier。
- 上游默认参数不视为通用理论；当前 `historyWeight = 0.9` 是 baseline，可通过 `TaaSettings` 调整。
- [VkPipelineRenderingCreateInfo](https://docs.vulkan.org/refpages/latest/refpages/source/VkPipelineRenderingCreateInfo.html)，访问于 2026-07-30：用于核对 pipeline rendering compatibility signature。
- [VK_EXT_dynamic_rendering_unused_attachments](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_dynamic_rendering_unused_attachments.html)，访问于 2026-07-30：仅作为可选 scope/pipeline 解耦方案，不作为 baseline 依赖。
