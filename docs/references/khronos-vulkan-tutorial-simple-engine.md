# Khronos Vulkan Tutorial：Building a Simple Game Engine

本文记录 Khronos Vulkan Tutorial 新增的 `Building a Simple Game Engine` 教程与 `attachments/simple_engine` 示例，供后续渲染算法设计选择外部参考时快速定位。它是现代 Vulkan 教学型集成参考，不替代 Vulkan Specification、Khronos Vulkan-Samples、原始论文或成熟引擎实现。

## 来源与快照

- 官方发布：[New Vulkan Game Engine Tutorial](https://www.khronos.org/blog/new-vulkan-game-engine-tutorial-build-your-own-production-ready-rendering-engine)，2026-02-25。
- 在线教程：[Building a Simple Engine](https://github.khronos.org/Vulkan-Site/tutorial/latest/Building_a_Simple_Engine/introduction.html)。
- 上游仓库：[KhronosGroup/Vulkan-Tutorial](https://github.com/KhronosGroup/Vulkan-Tutorial)。
- 本次核对提交：[`e8c3ba2ec309219a61f39a0eb5d32fc565eb233e`](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e)，提交时间 2026-07-31；核对日期 2026-08-10。
- 固定源码入口：[`attachments/simple_engine`](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine)。
- 许可：`REUSE.toml`、教程目录和已检查的 Simple Engine 源文件均标注 `Apache-2.0`。复制代码前仍应检查目标文件的 SPDX header，并保留许可要求。

本项目只保存调研结论和上游链接，不 vendoring 示例源码。开始具体功能时应重新检查上游当前分支，并在功能设计中记录实际使用的 commit。

## 上游技术基线

Simple Engine 的设备选择代码实际要求 Vulkan 1.3，并启用 dynamic rendering、Synchronization2 和 timeline semaphore。仓库首页所说的 Vulkan 1.4 是新版核心教程的总体基线，不能直接当作这个 sample 的最低要求。

其主要技术选择如下：

- C++20、Vulkan-Hpp `vk::raii`、dynamic dispatcher；C++20 Vulkan module 是可选 CMake 开关，默认关闭。
- Slang shader，经 `slangc` 编译到 SPIR-V。
- tinygltf、KTX、GLM、GLFW、Dear ImGui、OpenAL；Android 使用 GameActivity。
- 自定义 `MemoryPool` 和资源管理代码，而 rmRenderer 当前使用原生 Vulkan 接口与 VMA。
- 可选启用 descriptor indexing、`VK_EXT_robustness2`、`VK_KHR_dynamic_rendering_local_read`、`VK_EXT_shader_tile_image`、Ray Query、acceleration structure 和 opacity micromap 等能力。

因此应迁移明确的数据流、Vulkan contract 和算法步骤，不应直接移植 Vulkan-Hpp/RAII、Slang、内存池或平台框架。

## 具体能力与源码入口

| 主题 | 文档与源码 | 已验证的数据流 | 适合 rmRenderer 借鉴 | 限制与适配要求 |
|---|---|---|---|---|
| Frame/pass 编排 | [`Rendering_Pipeline_Overview.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Rendering_Pipeline_Overview.adoc)、[`renderer_rendering.cpp`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/renderer_rendering.cpp)、[`composite.slang`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/shaders/composite.slang) | 可选 planar reflection -> depth/Forward+ -> opaque HDR target -> fullscreen composite/tone mapping -> sorted transparent -> UI -> present | HDR 中间目标、显式 tone mapping、透明与 UI 的 pass 顺序 | 没有 Render Graph；主循环集中在一个大型函数中，只参考 pass 输入输出和 layout 转换 |
| 同步与纹理流式加载 | [`Synchronization_and_Streaming.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Synchronization_and_Streaming.adoc)、[`Synchronization_2_Frame_Pacing.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Synchronization_2_Frame_Pacing.adoc)、[`renderer_resources.cpp`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/renderer_resources.cpp) | CPU 解码/任务排队 -> staging 与 transfer submit -> timeline semaphore -> 当前 frame fence 后刷新该帧 descriptor -> graphics wait 后采样 | per-frame safe point、批量上传、placeholder 到真实纹理的切换、Sync2 barrier 可读性 | 复用前必须重新审计 queue-family ownership、stage/access、提交顺序和资源销毁；不能把 timeline semaphore 当作资源生命周期管理器 |
| Forward+/Clustered Lighting | [`ForwardPlus_Rendering.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/ForwardPlus_Rendering.adoc)、[`renderer_compute.cpp`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/renderer_compute.cpp)、[`forward_plus_cull.slang`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/shaders/forward_plus_cull.slang)、[`pbr_full.slang`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/shaders/pbr_full.slang) | per-frame light/parameter SSBO -> compute 为 tile/Z slice 写 `TileHeader` 和 light indices -> compute-to-fragment barrier -> PBR fragment 读取当前 cluster list | 3D cluster index、对数 Z slice、per-frame buffer/descriptor、compute 到 fragment barrier 的教学 baseline | 固定提交的 shader 已使用 Z slice，但部分文档仍称 2D tiled 并把 clustered 列为未来工作；每个 cluster 用单线程遍历全部灯且容量固定，不能作为高性能或 overflow 方案 |
| glTF 与直接光 PBR | [`Loading_Models`](https://github.khronos.org/Vulkan-Site/tutorial/latest/Building_a_Simple_Engine/Loading_Models/01_introduction.html)、[`model_loader.cpp`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/model_loader.cpp)、[`pbr_utils.slang`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/shaders/pbr_utils.slang)、[`pbr_full.slang`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/shaders/pbr_full.slang) | tinygltf 解析 mesh/material/texture/light/animation -> MikkTSpace fallback tangent -> material textures 与 push constants -> GGX direct lighting -> HDR composite | glTF metallic-roughness channel、alpha mode、normal/tangent、emissive strength、transmission、punctual light 的端到端接线 | shader 的环境项主要是常量 ambient，不是完整 split-sum IBL；BRDF/IBL 质量继续以 Filament、glTF 规范和本项目现有实现为主 |
| 透明与平面反射 | [`Planar_Reflections.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Planar_Reflections.adoc)、`Renderer::renderReflectionPass`、`pbr_full.slang::GlassPSMain` | mirror camera -> off-screen color/depth -> shader-read transition -> transparent glass sampling 与 Fresnel/roughness mix | 单一平面反射 baseline、mirror camera、reflection target 生命周期、sorted alpha baseline | 只适合少量平面；roughness 只是强度近似，无预滤波；不能替代 SSR/SSSR、probe 或 WBOIT 设计 |
| Ray Query 主路径 | [`Ray_Query_Rendering.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Ray_Query_Rendering.adoc)、[`renderer_ray_query.cpp`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/renderer_ray_query.cpp)、[`ray_query.slang`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/shaders/ray_query.slang) | unique mesh BLAS + instance TLAS -> geometry/material tables + fixed texture table -> compute primary rays -> HDR storage image -> composite | BLAS/TLAS 与 scene table 的索引关系、alpha candidate、显式 texture LOD、storage image 到 sampled image barrier | 这是独立 compute renderer，不是完整 RT pipeline；AS build/update、scratch、compaction 和动态场景策略需要与更聚焦的权威 sample 对照 |
| Ray Query 阴影/反射/折射 | [`07_shadows.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Lighting_Materials/07_shadows.adoc)、[`Ray_Query_Reflections_and_Transparency.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Ray_Query_Reflections_and_Transparency.adoc) | raster/compute shader inline query -> visibility 或一次 secondary bounce -> PBR 合成 | hard/多样本 soft shadow、alpha mask candidate acceptance、thin-glass 一次反射/折射的教学路径 | 教程对 Ray Query 的复杂度、内存和精度比较过于乐观；它不是 CSM/PCSS 参考，也没有通用 temporal/spatial denoiser |
| CPU culling 与简单 LOD | [`Culling.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Culling.adoc)、`renderer_rendering.cpp` 顶部 helper | 每帧提取 frustum plane -> transform local AABB -> CPU test -> projected-size threshold -> pass render list | correctness-first CPU culling 和可观察阈值 | 不是 HZB、GPU culling、indirect draw、meshlet 或真实 mesh LOD 参考 |
| Scene、组件与动画 | [`Engine_Architecture`](https://github.khronos.org/Vulkan-Site/tutorial/latest/Building_a_Simple_Engine/Engine_Architecture/01_introduction.html)、[`entity.h`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/entity.h)、[`scene_loading.cpp`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/scene_loading.cpp)、[`animation_component.cpp`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/animation_component.cpp) | glTF node/animation -> OO Entity/Component -> transform composition -> renderer resources | glTF animation sampler/channel、层级 transform 和渲染输入衔接 | 它是自定义面向对象组件容器，不是 data-oriented ECS；rmRenderer 的 World/Scene 仍以 EnTT 边界设计为主 |
| Descriptor indexing | [`Descriptor_Indexing_UpdateAfterBind.adoc`](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Advanced_Topics/Descriptor_Indexing_UpdateAfterBind.adoc)、`renderer_pipelines.cpp`、`renderer_ray_query.cpp` | 大型 non-uniform texture table + 默认纹理槽；普通 material descriptor 在 frame fence 后更新 | descriptor feature chain、fallback slot、safe update | sample 主要回避真正的 mid-flight update-after-bind；不能替代 slot generation、延迟复用和 bindless lifetime 设计 |
| OMM 与可选扩展 | [`Opacity Micromaps course`](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/Building_a_Simple_Engine/Courses/Opacity_Micromaps)、[`attachments/simple_engine/Courses`](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/attachments/simple_engine/Courses)、`renderer_core.cpp` feature chain | capability detection -> micromap build/integration -> acceleration-structure use | 将 OMM 放入现有 Ray Query scene 的完整教学入口 | 高度依赖扩展、驱动和 AS 路径；只有项目进入 alpha-tested RT 性能阶段后再选用 |

## 与 rmRenderer 路线的对应关系

- HDR/Post-process：可参考 off-screen HDR、composite、透明和 UI 的顺序；tone mapper 的数学与颜色空间仍需独立核对。
- Clustered Forward+：很适合建立第一版 Vulkan 资源/descriptor/barrier 接线，但必须补充可扩展 light assignment、容量/overflow 统计和工业实现对照。
- 透明：只参考 back-to-front baseline、reflection texture 与 opaque color 的边界；WBOIT 需要另选论文和实现。
- glTF 高级材质：可参考 loader 到 shader 的接口，但应逐个扩展核对 Khronos glTF 规范，不能复用其启发式玻璃规则作为标准语义。
- Ray Tracing/Ray Query：可作为混合路径入门与完整场景接线参考，AS 生命周期和同步必须再与 Khronos/NVIDIA 聚焦 sample 对照。
- World/Scene：可参考导入后如何建立 renderer-facing 数据，不能代替 EnTT、序列化和稳定 UUID 的本地设计。
- 当前 AO、TAA、SSR/SSSR、PCSS、IBL 和 GPU-Driven 目标在该 sample 中没有足够的实现深度，不应把它列为主要算法来源。

## 使用规则与已知风险

1. 先读对应教程页，再沿本页固定源码入口检查实际实现；不要只根据章节描述推断代码。
2. 文档与源码已有漂移。例如 Forward+ 文档称 2D tiled 并把 Z slicing 列为未来工作，而固定提交的 `forward_plus_cull.slang` 已计算 logarithmic Z slices。
3. `Renderer` 被拆到多个 `.cpp`，但 `renderer.h` 仍超过两千行，渲染、上传、descriptor、Ray Query 和调试状态高度集中。只提取职责边界，不复制这个集中式对象。
4. 扩展“已检测/已启用”不等于已有可复用算法。`dynamic_rendering_local_read` 页面明确说明当前没有直接 same-pass consumer。
5. 上游教程是学习起点，不是正确性证明。涉及同步、layout、queue ownership、descriptor 和 C++/Shader layout 时，仍执行本项目的 Vulkan contract 审计。
6. 引入代码时按 `Apache-2.0` 处理 Simple Engine 教程与源码，并在实际文件级 SPDX/REUSE 信息与本项目许可之间再做一次确认。
