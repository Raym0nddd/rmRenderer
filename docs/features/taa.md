# Temporal Anti-Aliasing

## 状态

- 当前状态：Proposed
- 关联里程碑：近期目标 3
- 前置条件：独立 HDR/post-process pass、motion vector、稳定 depth、history resource 管理。

## 学习目标

- 理解 camera jitter、motion vector、reprojection、history sampling 和 resolve。
- 理解 temporal accumulation 为什么产生 ghosting、shimmering 和 disocclusion 错误。
- 能区分算法质量问题与 history 资源生命周期/同步问题。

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
| depth | `D32_SFLOAT`、Vulkan depth `[0, 1]`、nearest clamp sampler | Forward -> TAA rejection |
| history color | scene-linear HDR ping-pong、linear clamp sampler | previous TAA -> current TAA |
| resolved HDR | scene-linear HDR | TAA -> Tone Mapping/current history |

Motion vector baseline 定义为 `previousUV - currentUV`，单位为 UV；Shader 采样 `historyUV = currentUV + motion`。计算必须使用 current/previous unjittered clip position，并显式补偿 projection jitter，避免静止场景产生伪运动。

当前 forward depth target 只有 attachment usage 且 `storeOp = DONT_CARE`；TAA 接入必须增加 `SAMPLED` usage、`storeOp = STORE`、sampled view/sampler，以及 depth attachment write 到 fragment sampled read 的 barrier。motion target 按 in-flight frame 创建为单 mip/单 layer，使用 color attachment + sampled usage、nearest clamp sampler。

Forward 完成后，depth 转到 `eDepthStencilReadOnlyOptimal`，motion 转到 `eShaderReadOnlyOptimal`；barrier 分别覆盖 depth attachment write/color attachment write 到 TAA fragment sampled read。下一帧再次写 depth/motion 前再转回 attachment layout。

TAA 模式下 Forward dynamic rendering 增加 motion MRT，`ForwardLightingPass` 与 `SkyboxPass` 的 pipeline rendering formats/attachment blend state 必须一致更新。首版 skybox 写零 motion，并利用 depth 为 1 的判断拒绝 history；以后再加入 camera rotation 下的 skybox reprojection。

当前不为尚未实现的 TAA 预存 `needsSampledDepth`、`needsMotionTarget` 或 temporal resolve 状态。接入 TAA 时由 active mode 直接派生资源与 pass 分支，并通过通用 `PipelineRenderingConfig::colorAttachmentFormats` 让 Forward/Skybox pipeline 按相同 MRT 契约重建；当前请求 TAA 仍会明确 fallback 到 None。

## 核心步骤

1. 用低差异序列 jitter projection，当前帧产生 sub-pixel shifted sample。
2. 根据 current/previous transform 与 view-projection 计算 motion vector。
3. 用 motion 重投影 previous history。
4. 检查 UV 范围、depth discontinuity 与 history validity。
5. 在 current neighborhood 的颜色范围内 clamp history，降低 ghosting。
6. 根据有效性和运动程度混合 current 与 history，写入本帧 history。

Baseline 先用 3x3 RGB min/max clamp 与固定 history weight；质量阶段再研究 YCoCg/variance clip、Catmull-Rom history sampling、responsive mask 与锐化。

## 实现阶段

1. 加入可开关的 projection jitter，验证静态图像采样位置。
2. 先针对静态 geometry 输出 camera motion vector，并用 debug color 检查方向、单位和 jitter compensation。
3. 创建与 in-flight frame 安全兼容的 history images 和明确的 invalidation 条件。
4. 实现最简单的 reprojection + blend。
5. 加入 depth rejection、neighborhood clamp 和 responsive weighting。
6. World 可提供 previous object transform 后，再支持运动物体并测试 camera cut、resize、快速移动、细小高亮和透明物体。

## 关键约定

- 明确 motion vector 是 current-to-previous 还是 previous-to-current。
- 明确 UV、NDC、pixel 单位和 Y 方向。
- current/previous jitter 必须进入矩阵和 motion 计算。
- resize、camera cut、场景重载和算法开关必须使 history 失效。
- history image 不能被仍在执行的 frame 覆盖。
- 第一次有效帧只使用 current color 初始化 history。
- TAA 位于 tone mapping 前；UI 不进入 motion/history。
- `None / FXAA / TAA / MSAA` 互斥；切出或切入 TAA，以及改变 sample mode，都使 history 失效。
- 在 World/previous object transform 接入前，baseline 明确只保证静态 geometry + camera motion；被外部直接修改 transform 的物体必须拒绝 history。

## 生命周期与同步

- `TaaPass` 持有 descriptor/pipeline state；history image 由 frame/history resource 层持有。
- `TaaPass` 首版使用 graphics fullscreen resolve，history output attachment 为 `loadOp = DONT_CARE`、`storeOp = STORE`；完成后转为 tone mapping sampled input，并作为下一 temporal frame 的 history。
- history baseline 使用两个 image，并由单调递增的 rendered/temporal frame 序号选择 previous read 与 current write，不能按 swapchain image index 选择。
- 当前所有 frame 都提交到同一个 graphics queue；同队列 submission 顺序加显式 image barrier 可以保证上一 temporal frame 的 write 在下一帧 sampled read 前可见，不需要为此增加 CPU wait。若未来跨 queue，则必须增加 semaphore/ownership transfer。
- resize 时销毁 history 前等待受影响 frame 完成，重建后标记 invalid。
- barrier 覆盖 current HDR/motion/depth producer write 到 TAA sampled read，以及 TAA color attachment write 到后续 tone mapping/history read。

## 工业调研入口

- Donut TAA pass：pass 输入和 history 组织。
- Filament/Godot temporal pipeline：完整 frame 集成。
- 原始论文/演讲：reprojection、clamp 和 reconstruction filter 的设计依据。
- 每次实现前需记录具体版本、源码位置、motion convention 和 history ownership，不把上游默认参数当作通用理论。
