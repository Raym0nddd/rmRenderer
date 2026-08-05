# 轻量 Render Graph

## 状态

- Pass/Pipeline 封装：Implemented baseline
- 里程碑 A（逐帧 pass image binding）：Implemented
- 里程碑 B（dynamic rendering scope 与 pipeline compatibility 分离）：Implemented
- 轻量 Render Graph：Deferred
- 已实现基线：`ForwardRenderer` 持有并编排 `ShadowPass`、`ForwardLightingPass` 和 `SkyboxPass`；各 pass 持有自己的 pipeline state 和相关 descriptor。
- 路线定位：该功能已移出近期目标。先通过 HDR、AA、UI 等真实 pass 验证固定编排边界，只有手工依赖开始难以核对时再增加 resource usage metadata、自动依赖与 barrier。

## 学习目标

- 区分 frame orchestration、pass definition、pipeline state 和 scene draw input。
- 理解 Render Graph 如何从资源读写关系推导顺序、layout、barrier 和 lifetime。
- 理解 Granite/Godot 等完整实现中哪些机制适合小型原生 Vulkan Renderer。

## 目标与非目标

### 目标

- 让 `Renderer::drawFrame` 聚焦 acquire、frame fence、submit 和 present。
- 让 shadow、forward、skybox、post-process 具有显式输入输出和记录接口。
- 将 pipeline、pipeline layout、descriptor layout 和 bind-time 状态归到 pass/pipeline 层。
- 记录最小 pass dependency metadata。

### 非目标

- 第一阶段不实现完整资源别名、pass culling、async compute scheduler 或跨 API RHI。
- 不隐藏 Vulkan image layout、stage/access 和资源销毁责任。

## 目标数据流

```text
begin frame / acquire
    -> update per-frame resources
    -> shadow passes
    -> forward opaque pass
    -> skybox pass
    -> post-process pass
    -> transition to present
    -> submit / present
```

## 当前本地架构

| 模块 | 当前职责 | 明确不负责 |
|---|---|---|
| `Renderer` | acquire、frame fence、submit、present；提供首个 swapchain 使用阶段 | pass 顺序和 attachment 录制 |
| `ForwardRenderer` | camera/IBL、swapchain-sized depth targets、dynamic rendering 边界、barrier、固定 pass 顺序 | pass 内 pipeline/descriptor/draw 细节 |
| `ShadowPass` | shadow pipeline、逐 layer layout transition、三类 shadow draw | shadow image/SSBO 的创建与销毁 |
| `ShadowResources` | shadow slots、image/view/sampler、per-frame SSBO/descriptor、矩阵数据 | graphics pipeline 和 draw recording |
| `ForwardLightingPass` | set 0～2、per-frame UBO、forward pipeline、opaque draw | light/shadow set 3～4 的资源所有权 |
| `SkyboxPass` | environment descriptor、skybox pipeline、fullscreen draw | IBL image/sampler 所有权 |
| `GraphicsPipeline` | `vk::Pipeline` 与 `vk::PipelineLayout` 的唯一销毁责任 | descriptor layout、shader module 或缓存系统 |

当前 descriptor 数据流保持 set 0～4 不变。`ForwardRenderer` 不再拥有 descriptor pool；`ForwardLightingPass` 使用一个 pool 分配 global、IBL 和每帧 UBO sets，`SkyboxPass` 使用独立的单用途 pool。

forward depth target 使用 `D32_SFLOAT`、单 mip、单 layer、无 sampler，仅作 depth attachment；每个 in-flight frame slot 一份，由 `currentFrame` 选择，与 swapchain `imageIndex` 独立。shadow map 仍由 `ShadowResources` 持有，`ShadowPass` 负责 `depth attachment <-> shader read` 的逐 layer Synchronization2 barrier。

## AA 驱动的前置接口

FXAA/TAA 已产生第一个明确需求：后处理的实际 input/output view 可能按 active mode、`currentFrame` 或 history ping-pong 改变，但 format 等 pipeline compatibility 条件保持不变。在实现完整 Render Graph 前，先提取一个最小的逐帧 pass 资源契约：

- frame/resource 层拥有 image/view/sampler 和生命周期，pass record 接收非拥有的 input/output binding。
- binding 描述实际资源、subresource、format/extent/sample count、read/write、layout、stage/access；attachment output 额外描述 load/store/clear。
- 固定 frame orchestration 仍负责顺序和显式 Synchronization2 barrier，usage metadata 先用于核对契约，不立即自动生成 barrier。
- `PipelineRenderingConfig` 只描述 pipeline compatibility signature；实际 attachment view 属于 dynamic rendering scope，sampled input view 属于本次 pass resource binding。
- descriptor 绑定策略、自动 barrier 和 transient allocation 分阶段决定，不随这个接口一次引入。

当前落地结果：

- `PassImageBinding` 合并物理 image/view 描述与本次 pass 所需的 layout/stage/access usage；它不拥有资源，也不保存物理资源的当前状态。
- `PassColorAttachmentBinding`、`PassDepthAttachmentBinding` 增加 load/store/clear/resolve 语义。
- `DynamicRenderingScope` 只负责一次 begin/end rendering 和实际 attachments。
- Tone Mapping/FXAA 每帧显式接收 input/output；sampled descriptor 使用 per-frame set，只在对应 frame slot 首次使用或 input view 改变时更新。scene target 销毁前显式失效 view cache，写入时点仍由 `currentFrame` fence 保护。
- `ForwardRenderer` 仍显式跟踪 `nativeHdrLayout`、`linearLdrLayout` 并记录 barrier，没有把实际状态藏入 pass binding。

同时规范三个非一一对应的对象：

```text
logical pass / render phase
    -> records GPU work with explicit resource semantics
dynamic rendering scope
    -> owns one begin/end interval and actual attachment contract
graphics pipeline
    -> must be compatible with the active scope signature
```

当前 Forward opaque 与 Skybox 是两个逻辑 phase、两条 pipeline，但共享一个 scene dynamic rendering scope。TAA motion MRT 暴露了这种共享 scope 的兼容约束；下一轮需在保持共享 scope、拆分 scope、或可选 unused-attachment extension 之间明确取舍。

## 已记录但暂缓：Rendering Signature 检查

当前 `PipelineRenderingConfig` 保存 color/depth/stencil format、rasterization samples 和 view mask；`DynamicRenderingScope` 从实际 attachment binding 构造 `VkRenderingInfo`。FXAA/Tone Mapping 已在 `record` 中检查单一输出的 format/sample count，但 scope 不会自动核对其中录制的每条 graphics pipeline，Forward/Skybox 共享 scene scope 也尚无统一检查。

暂时继续依赖 Debug Validation Layer 与现有局部断言，不在本阶段增加 command context 或运行时 signature 系统。未来 RDG dependency validation 阶段增加 Debug-only 检查：

- 从 `DynamicRenderingScopeInfo` 的实际 color/depth/stencil attachments 推导 scope signature。
- 在 logical pass record 前，将 pipeline 的 `PipelineRenderingConfig` 与活动 scope 比较。
- 同时检查 attachment 数量/顺序、format、view mask、主 attachment sample count，以及 multisample resolve source/target 约束。
- Release 不为每次 draw 重复执行通用比较；pipeline/RDG cache key 应从相同 signature 产生，使不兼容组合尽量无法被选择。
- 该检查补充而不替代 Vulkan Validation Layer，也不接管 image layout、barrier 或资源生命周期。

## 未来目标：系统级 Bindless 与全局 Descriptor Indexing

当前只有材质 texture/sampler table 具有 bindless-style 访问，其余 Forward、IBL、light、shadow 和 post-process 仍由各模块维护 descriptor layout/pool/set。完整 RDG 稳定后，规划一次系统级 descriptor 重构：

- 建立全局 sampled image、sampler、storage image 和 storage/uniform buffer descriptor arrays；pass/材质通过稳定资源索引访问，不再为每种 pass 重复长期 descriptor set。
- 使用带 generation 的资源句柄管理 descriptor slot；销毁资源的 slot 必须延迟到所有引用它的 in-flight frame 完成后才能复用。
- RDG compile/execute 将 logical resource/subresource 解析为物理资源及全局 descriptor index；layout、stage/access、queue ownership 仍由资源 usage 与 barrier 明确表达。
- 静态资源只在创建、替换或销毁时更新 descriptor；逐帧可变 buffer/history 继续使用 per-frame/versioned storage，不能用 bindless 隐藏 CPU/GPU 并发覆盖。
- 接入前核对 `descriptorIndexing`、runtime descriptor array、partially bound、update-after-bind 和 non-uniform indexing 等 feature/limit，并为不满足目标能力的设备保留明确 fallback 或提高 renderer baseline。
- 分阶段迁移：先统一资源 handle/index 与 slot allocator，再迁移材质/IBL/shadow，最后让 post-process/RDG 消费全局索引；不把 descriptor buffer 与 bindless 首次重构绑定为同一里程碑。

该目标旨在降低大规模资源/Pass 的 descriptor 分配与重复更新成本；当前 Tone Mapping/FXAA 每帧最多两个小型 binding 不构成提前引入全局系统的理由。

## 已核对的外部参考与本项目适配

| 来源与具体位置 | 借鉴内容 | 不采用内容 | rmRenderer 适配 |
|---|---|---|---|
| [Khronos Dynamic Rendering sample](https://docs.vulkan.org/samples/latest/samples/extensions/dynamic_rendering/README.html)，访问于 2026-07-26 | pipeline 通过 `VkPipelineRenderingCreateInfo` 声明 attachment format，实际 view/load/store 在 record 时提供 | sample framework glue | pass 持有 format-dependent pipeline，Renderer 提供实际 swapchain/depth attachments |
| [VK_KHR_dynamic_rendering proposal 3.1](https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_dynamic_rendering.html#_proposal)，访问于 2026-07-26 | dynamic rendering 不执行 layout transition 或隐式同步 | 无 | barrier 继续显式保留在 frame/shadow 编排层 |
| [Granite `renderer/render_graph.hpp`](https://github.com/Themaister/Granite/blob/master/renderer/render_graph.hpp) 与 [`render_graph.cpp`](https://github.com/Themaister/Granite/blob/master/renderer/render_graph.cpp)，master，访问于 2026-07-30 | pass setup/build 分离；输入输出记录 stage、access、layout，显式区分 color/resolve/history/texture usage | async compute、aliasing、pass merge、自动 mipmap 等完整引擎能力 | 先建立直接的逐帧 input/output binding 与可核对 usage metadata；保留手工资源所有权和 barrier |
| [VK_EXT_dynamic_rendering_unused_attachments](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_dynamic_rendering_unused_attachments.html)，访问于 2026-07-30 | 说明 baseline dynamic rendering pipeline/attachment compatibility 约束，并提供未使用 attachment 的可选放宽机制 | 将扩展作为必需条件 | Vulkan 1.3 baseline 仍要求 scope/pipeline 显式兼容；扩展只作为未来可选优化 |

## 后续阶段

1. 已完成：从 Tone Mapping/FXAA 建立逐帧 pass input/output binding，不改变资源所有权和固定执行顺序。
2. 已完成：分离 logical pass/render phase、dynamic rendering scope 与 pipeline compatibility signature，并覆盖共享 scene scope 与独立 fullscreen scopes。
3. 已完成：TAA 扩展 motion/current depth/previous depth/history usage，并保持固定顺序下的显式 dependency。
4. 后续增加 Debug-only scope/pipeline rendering signature 核对，不改变 Release draw 路径。
5. 再生成可审计的 Synchronization2 barrier，并与手工 barrier 做 RenderDoc/Validation 对照。
6. RDG 资源模型稳定后，按上述阶段迁移到系统级 bindless/global descriptor indexing。
7. 只有出现真实需求后再考虑 transient lifetime、aliasing、pass culling 和 async compute。

## 验证

- 静态检查：所有 C++ 源文件无 NUL 损坏字节，`git diff --check` 通过。
- 重构前后相同场景截图和 RenderDoc event 顺序一致。
- 所有 pass debug label 保持稳定。
- Validation Layer 无新增 layout、lifetime、descriptor 错误。
- 能逐个禁用 pass，并观察预期中间结果。
- 用户能解释每个 pass 的输入、输出、所有者和同步边界。
