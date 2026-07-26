# rmRenderer 学习与实现路线

本路线同时服务两个目标：逐步建设现代 Vulkan Renderer，以及让学习者能够解释每个系统的原理、工程边界和验证方法。完成状态必须以当前代码和实际验证结果为准。

## 当前基础

- Vulkan 1.3、dynamic rendering、Synchronization2 和 VMA。
- `ForwardRenderer` 前向 PBR 渲染入口。
- glTF mesh/material/image/sampler 加载与 `RenderScene` GPU 输入。
- bindless-style material texture/sampler tables。
- environment、irradiance、prefiltered environment 和 BRDF LUT 的 IBL 预处理与采样。
- directional、point、spot light 数据路径。
- CSM、point cubemap 和 spot 2D shadow maps。
- cubemap compute 与 Image2D blit mipmap 生成。
- Vulkan object naming 与 frame/shadow/forward/IBL/mipmap debug labels。

## 阶段 1：Frame、资源与同步

学习目标：能够从 CPU 主循环追踪到 GPU submit/present，并解释每个长期资源的所有权。

- [ ] 能解释 acquire semaphore、render-finished semaphore、frame fence 和 frame index/image index 的区别。
- [ ] 能为一个 image 写出生产者、消费者、layout、stage/access 和销毁点。
- [ ] 能使用 Validation Layer 与 debug labels 定位资源。
- [ ] 建立 timestamp query 的 per-frame pool、reset、resolve 和非阻塞读取路径。

对应文档：`docs/architecture/frame-lifecycle.md`、`resource-ownership.md`、`docs/validation/`。

## 阶段 2：Pass 与 Pipeline 封装

学习目标：理解工业渲染器如何分离 frame orchestration、pass command recording 和 pipeline state ownership。

- [x] 从 `ForwardRenderer::recordCmd` 提取 shadow、forward opaque 和 skybox pass 边界。
- [x] 让 pass 持有自己的 pipeline/descriptor 状态，并通过 setup/record 参数接收依赖。
- [ ] 记录 pass dependency metadata，为轻量 Render Graph 做准备。
- [x] 保持 layout transition 和资源生命周期可追踪。

详细设计：`docs/features/render-graph.md`。

## 阶段 3：HDR 与后处理基础

学习目标：理解 scene-referred HDR 到 display output 的完整颜色数据流。

- [ ] Forward pass 输出 HDR color target，而不是直接写最终 swapchain color。
- [ ] 独立 fullscreen post-process pass。
- [ ] Tone mapping、exposure 和最终 gamma/sRGB 输出。
- [ ] FXAA 作为第一个低成本 screen-space AA。
- [ ] Bloom 与基础 debug visualization。

详细设计：`docs/features/post-process.md`。

## 阶段 4：屏幕空间与时间算法

学习目标：掌握 depth/normal/motion/history 等屏幕空间输入的生产与消费。

- [ ] SSAO，随后在输入稳定后实现 GTAO。
- [ ] Camera jitter、motion vector、history buffer 和 TAA resolve。
- [ ] History invalidation、reprojection、clamp 和 ghosting 调试。
- [ ] SSSR，在 depth pyramid、normal/roughness 和 temporal resolve 可用后推进。

详细设计：`docs/features/taa.md`、`docs/features/gtao.md`。

## 阶段 5：场景规模化

学习目标：理解 CPU submission、light culling 和 GPU work generation 的工业优化路径。

- [ ] Transparent render queue 与排序 alpha blending。
- [ ] Clustered/Forward+ light assignment。
- [ ] Frustum/occlusion culling、indirect draw 和 GPU-Driven rendering。
- [ ] 多线程 command recording 和资源上传。

详细设计：`docs/features/clustered-lighting.md`。

## 阶段 6：Ray Tracing 与全局光照

前置条件：稳定的 pass/resource 模型、bindless geometry/material、history 管理和 GPU profiling。

- [ ] Vulkan ray tracing pipeline 与 acceleration structure 生命周期。
- [ ] Ray traced shadow/reflection 作为局部可验证功能。
- [ ] DDGI、probe-based GI、ReSTIR 或 path tracing 等方案调研。
- [ ] 明确实时预算、降噪、temporal accumulation 和 fallback 路径。

## 每个里程碑的完成标准

一个功能只有同时满足以下条件才视为完成：

1. 原理、输入输出和近似条件可解释。
2. C++/GLSL 数据流和资源所有权有文档。
3. Validation Layer 无新增错误。
4. 有可观察的中间输出或最小测试场景。
5. 明确性能/质量限制和未实现部分。
6. 用户能够通过 `review-rendering-change` 解释核心实现。
