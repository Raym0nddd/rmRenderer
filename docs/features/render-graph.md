# 轻量 Render Graph

## 状态

- Pass/Pipeline 封装：Implemented baseline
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

forward depth target 使用 `D32_SFLOAT`、单 mip、单 layer、无 sampler，仅作 depth attachment；每个 swapchain image 一份。shadow map 仍由 `ShadowResources` 持有，`ShadowPass` 负责 `depth attachment <-> shader read` 的逐 layer Synchronization2 barrier。

## 已核对的外部参考与本项目适配

| 来源与具体位置 | 借鉴内容 | 不采用内容 | rmRenderer 适配 |
|---|---|---|---|
| [Khronos Dynamic Rendering sample](https://docs.vulkan.org/samples/latest/samples/extensions/dynamic_rendering/README.html)，访问于 2026-07-26 | pipeline 通过 `VkPipelineRenderingCreateInfo` 声明 attachment format，实际 view/load/store 在 record 时提供 | sample framework glue | pass 持有 format-dependent pipeline，Renderer 提供实际 swapchain/depth attachments |
| [VK_KHR_dynamic_rendering proposal 3.1](https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_dynamic_rendering.html#_proposal)，访问于 2026-07-26 | dynamic rendering 不执行 layout transition 或隐式同步 | 无 | barrier 继续显式保留在 frame/shadow 编排层 |
| [Granite `renderer/render_graph.hpp`](https://github.com/Themaister/Granite/blob/master/renderer/render_graph.hpp) 与 [`render_graph.cpp`](https://github.com/Themaister/Granite/blob/master/renderer/render_graph.cpp)，master，访问于 2026-07-26 | pass setup/build 分离；输入输出记录 queue、stage、access、layout；graph 持有 pass | async compute、aliasing、history、pass merge、自动 mipmap 等完整引擎能力 | 已先建立具体 pass 类与显式输入；未来出现真实依赖复杂度后再增加最小 usage metadata |

## 后续阶段

1. 从 HDR、Tone Mapping、FXAA/TAA/MSAA/SSAA 与 UI pass 的真实资源契约提取 usage 描述：resource、subresource、sample count/extent、read/write、layout、stage/access。
2. 先对现有固定顺序做 dependency validation，不改变 command recording 结果。
3. 再生成可审计的 Synchronization2 barrier，并与手工 barrier 做 RenderDoc/Validation 对照。
4. 只有出现真实需求后再考虑 transient lifetime、aliasing、pass culling 和 async compute。

## 验证

- 静态检查：所有 C++ 源文件无 NUL 损坏字节，`git diff --check` 通过。
- 重构前后相同场景截图和 RenderDoc event 顺序一致。
- 所有 pass debug label 保持稳定。
- Validation Layer 无新增 layout、lifetime、descriptor 错误。
- 能逐个禁用 pass，并观察预期中间结果。
- 用户能解释每个 pass 的输入、输出、所有者和同步边界。
