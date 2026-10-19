# 图形学概念与代码映射

本表帮助从理论概念快速定位到 rmRenderer 当前实现。未实现项指向对应 feature 页面。

| 概念 | 核心问题 | 当前代码入口 | 延伸方向 |
|---|---|---|---|
| Frame in flight | CPU 如何安全地领先 GPU | `Renderer::drawFrame` | timeline semaphore、多队列 |
| Resource ownership | 谁创建、使用、同步、销毁 | `App::cleanup`、各 `cleanup()` | deferred destruction、RDG transient resources |
| Input routing | 谁采集 GLFW 输入，谁决定 Camera、Renderer 与 Editor 是否消费 | `InputSystem` 采集并发布帧状态，`App::processInput` 映射当前 Camera/AA 交互 | `docs/features/input-system.md`、后续 Editor capture |
| Dynamic rendering | 不使用传统 render pass 对象如何声明 attachments | `ForwardRenderer::recordCmd` 与现有 pass classes | HDR/Post-process、deferred render graph |
| Descriptor set | Shader 如何访问 buffer/image/sampler | `ForwardLightingPass::createDescriptorSetLayouts`、`ShadowResources` | descriptor indexing、bindless |
| CPU/GPU layout | C++ 数据如何匹配 GLSL | `light.hpp`、`shadow.hpp`、common shaders | reflection、自动校验 |
| glTF PBR | 材质纹理和因子如何进入 BRDF | `GltfLoader`、`RenderScene`、`pbr_forward.frag` | material variants、clear coat |
| IBL | 环境光如何近似 diffuse/specular integration | `IBL`、IBL compute shaders | importance sampling、probe GI |
| Shadow mapping | 从 light view 生成并采样深度 | `ShadowPass`、`ShadowResources`（stable CSM） | `docs/features/shadow-quality.md` |
| Tone mapping | HDR radiance 如何映射到显示范围 | `ToneMappingPass`、`tone_mapping.frag`、`ForwardRenderer::recordCmd` | `docs/features/post-process.md` |
| MSAA | 如何用多个 coverage/depth sample 改善几何轮廓 | `ForwardRenderer` inline color resolve baseline，待验证 | `docs/features/msaa.md`、depth resolve/alpha-to-coverage |
| FXAA | 如何用单帧亮度边缘滤波降低锯齿 | `FXAAPass`、`fxaa.frag`、`ForwardRenderer::recordCmd` | 可视化 luma/edge offset、GPU timing |
| Temporal AA | 如何利用历史帧降低锯齿 | `ForwardRenderer`、`TaaPass`、`taa.frag` baseline，待验证 | `docs/features/taa.md` |
| ECS World | 可编辑世界如何同步到 GPU render data | 未实现 | `docs/features/world-scene.md` |
| Editor | UI 如何修改 World 而不直接耦合 Renderer | 未实现 | `docs/features/editor.md` |
| Render validation | 如何用确定性输入和参考输出量化颜色误差 | 手工视觉检查 | `docs/validation/reference-rendering.md` |
| CPU/GPU profiling | 如何区分 CPU scope 与 GPU pass cost | debug labels，无 timestamp | `docs/features/profiling.md` |
| Ambient occlusion | 如何近似局部可见性并只遮蔽间接环境光 | 全分辨率 SSAO 与 GTAO baseline 均已接入；GTAO Sponza 条状伪影已改善，SSAO 及整体 build/Validation/RenderDoc/视觉/性能验收待完成 | `docs/features/gtao.md`、CACAO-inspired 优化、bent normal/GTSO |
| Transparency | 如何处理 alpha test、混合顺序和交叠半透明 | Sorted + WBOIT（含 MSAA per-sample composite）代码已接入，待验证；PPLL single-sample/Coverage-mask MSAA reference 已接入，待验证，取消 Depth Peeling 实现计划 | `docs/features/transparency.md` |
| Screen-space reflection | 如何用当前帧可见几何近似动态反射并回退到 IBL | 未实现 | `docs/features/screen-space-reflections.md` |
| Clustered lighting | 如何限制每个像素需要遍历的灯光 | 未实现 | `docs/features/clustered-lighting.md` |
| Render Graph | 如何声明 pass/resource 依赖并生成同步 | Pass/Pipeline baseline 已实现，metadata 未实现 | `docs/features/render-graph.md` |

## 学习顺序原则

- 先理解数据在哪里产生和消费，再研究封装形式。
- 先做可观察的 baseline，再加入高质量近似和优化。
- 先验证坐标、颜色、深度和资源状态，再调整视觉参数。
- 阅读工业实现时，区分算法本体、平台抽象、缓存系统和编辑器需求。
