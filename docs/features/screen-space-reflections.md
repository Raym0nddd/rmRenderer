# Hi-Z 与 Screen-Space Reflections

## 状态与范围

- 实现状态：In Progress（2026-10-29 代码接入）。提供 None、Linear SSR、Hi-Z SSR、Stochastic SSR。
- 验证状态：2026-10-29 修复 `surface_vertex.glsl` 的重复函数定义后，Vulkan SDK 1.4.341.1 的 `glslc -O -I shaders` 编译全部 19 个受影响入口通过。`xmake build rmRenderer` 在既有 Debug/x64/MSVC 2022、rdc_debug=false 配置下增量检查通过；目标已是最新，本轮未重新编译/链接 C++，并确认 SSSR/Hi-Z/Chess 新增源文件的对象文件存在。临时 SPIR-V 已清理。未启动程序，Validation Layer、RenderDoc、视觉和性能验收 Pending；旧 AO 验证结果不覆盖本次共享 Prepass 改动。
- 检查 revision：基于 `9549718` 的本次未提交工作树。源码括号/本地 include/Shader 路径/空白检查通过；Hi-Z 的 16 组 thin/odd/edge min-reduction 用例通过；UV identity/V flip/rotation-order 数学检查通过；Chess/Sponza 引用文件与有效 UV set 检查通过。它们不验证 Shader 编译或 GPU 执行。
- 另检查了 4 组量化等深下 LEQUAL/EQUAL 的最后覆盖归属，以及 Reflection CPU/GLSL 字段顺序与 528-byte std140 计数；这些属于 CPU/源码证据，旧 FBX 等深案例仍待 GPU 回归。
- 首版全分辨率、每像素最多一条 ray；随机模式使用 GGX VNDF + Hilbert/R2 noise，包含空间滤波与独立的 reflection history。尚未实现 tile/ray compaction、indirect dispatch、half resolution、variance-guided ray allocation 或物体运动。
- MSAA 使 active reflection mode 回退 None，保留 requested mode 和原因；切回单采样后恢复请求。不改变用户选择的 AA。
- 屏幕外、遮挡缺失、粗糙度超阈值和无效命中回退 prefiltered IBL。仅追踪 opaque/mask；透明物体在反射合成后绘制，不进入 hit source。

## 数据流与合成

```text
Shadow
 -> Prepass: shared D32 depth + RGBA16F normalRoughness
 -> Prepass compute phase: R32F conservative min Hi-Z
 -> optional AO: independent weighted linear-depth mip chain -> visibility
 -> Forward opaque/mask + Skybox: B / motion / W
 -> PrepareOpaqueRadiance: B + W*E -> nativeHdr
 -> reflection trace: Qraw / confidence / ray length
 -> reproject -> spatial prefilter -> temporal resolve -> reflection history
 -> composite: B + W*(Q + (1-C)*E) -> nativeHdr
 -> Sorted / WBOIT / PPLL transparency
 -> optional TAA -> Tone Mapping -> optional FXAA -> Render Debug overlay -> present
```

`B` 是 direct lighting（含 direct specular）+ AO 调制的 diffuse IBL + emissive，`W = F_IBL*BRDFLUT.x + BRDFLUT.y` 是接收面的 specular response，`E` 是按粗糙度读取的 prefiltered environment。`Q` 已乘 confidence，`C` 为 confidence。滤波和 temporal mix 对 RGB/A 使用相同权重，避免 miss 被错误当成黑色反射，也避免重复相加 specular IBL。

`recordPrepareOpaqueRadiance()` 准备的是 ray 命中处可以采样的 opaque scene-linear HDR：补上该表面原本的 IBL，避免追踪到被拆掉 specular 的暗源。源由当帧不透明光照组成，不递归采样本帧 SSSR。Trace/denoise 结束后，最终 composite 可以覆写 nativeHdr；它读取独立 opaqueBase，因此没有同一 dispatch 的 sampled/storage feedback。

这是 split-sum 风格的近似：VNDF 方向采样、邻域复用和同一个接收面 W 并不构成完整的逐样本 BRDF/PDF 无偏积分。高粗糙度主要依赖环境 fallback；首版优先观察追踪与历史稳定性。

## 统一 Prepass 与相同深度

单采样且 AO 或 reflections 开启时，Prepass 写 scene depth，比较为 LEQUAL；Forward opaque/mask 使用 EQUAL、LOAD、只读 depth。两者共享 draw bucket/提交顺序、位置计算函数和 invariant gl_Position。相同量化深度下两次遍历都以最后一个覆盖 draw 为最终可见归属，避免旧实现 Prepass LESS 首次归属与 Forward EQUAL 最后归属不一致。该规则仍需在旧问题 FBX/重叠面场景做运行回归。

normalRoughness 为世界空间 shading normal 的 oct RG、perceptual roughness B、validity A，CLEAR 为 0。包含 normal map、双面材质朝向与材质 UV 变换；不按 N·V 自动翻面。Forward 单采样 opaque/mask 直接读缓存；AO 将 normal 乘 view 旋转矩阵后使用，bilateral 的世界空间 normal 点积保持旋转不变。

MSAA + AO 保留单独的单采样 AO depth/cache，Forward 自行写多采样 depth。AO 与 reflections 都关闭时不录制 Prepass，Forward 恢复 LESS + depth write。

## Hi-Z 与追踪

- Regular Z：near=0、far=1，Hi-Z 每级取 min，R32_SFLOAT，完整 mip 链（最多 16 级），每级独立 2D view/set。奇数尺寸按目标 texel 的 UV 覆盖范围向外取整，允许保守重叠，不能丢右/下边缘。
- mip 0 从 D32 depth 拷贝；后续 compute dispatch 写下一 mip，逐级 storage-write -> sampled-read barrier。Prepass rendering scope 已结束才开始这些 dispatch。
- AO 的 weighted positive linear-depth mips 有不同数学语义，继续保留 R16F 独立资源。
- Trace 在 view space 构造 ray、normal bias、max distance/near-plane 截断，再映射成屏幕空间线段。Linear 模式固定步进；Hi-Z/SSSR 遍历 mip cell，可能相交时下降，空区跳到 cell 边界并上升。
- 命中用 mip 0 深度、世界单位 thickness、命中面朝向、自相交像素距离和 screen-edge fade 验证。输出 confidence-premultiplied RGB/A 与 R32F ray length。

## 历史与 jitter

Reflection history 与 TAA history 独立。当前实现支持静态几何与移动相机：从当帧实际 raster inverse projection 重建世界位置，用上一帧实际 raster VP 投影。因此 TAA projection 的 jitter 已包含在矩阵中，不再叠加手写 jitter delta，也不更改现有 unjittered motion。

重投影验证上一帧 depth、normal、roughness 和 world position/plane distance；平滑表面额外尝试 reflected-distance virtual point，以局部 radiance 相近程度选择候选。随后 3x3 neighborhood clamp、depth/normal/roughness-aware 5x5 filter、log-luminance moments/variance 和有限 history weight 控制残影。镜面和 deterministic SSR 跳过空间滤波。

Resize、camera cut/mode switch、资源或反射设置变更使 history 失效。没有 previous model/skin motion，不能将本路径用于动态物体时域验证。全局两版 reflection/moments 按 reflection serial 交替，previous depth/normal 记录实际 frame slot；同 graphics queue 的 barrier 覆盖跨 submission 读取和下一次 slot 覆写。

## 文件、资源与接口

- `DepthNormalPrepass`：图形深度/缓存阶段与 Hi-Z compute 阶段；只拥有 pipeline、UBO、sampler、descriptor。
- `ForwardRenderer`：唯一拥有 frame images、Hi-Z mip views、两版 history/moments 与 layout。Prepass 与 AO 编排在 `forward_renderer_prepass_ao.cpp`，反射编排在 `forward_renderer_reflections.cpp`。
- `SssrPass`：Trace / Reproject / Prefilter / Resolve 四个 pipeline；每个 frame 每个阶段独立 set，CPU 不覆写前面 dispatch 的 descriptor。
- `ReflectionCompositePass`：prepare/composite 两组逐帧 sets。借用 IBL，使用 4-byte phase PC，实现位于 `reflection_composite_pass.cpp`。
- 具体 binding、std140 offset、format 和同步职责见 [GPU 接口](../architecture/gpu-interface-registry.md)、[资源所有权](../architecture/resource-ownership.md) 和 [Pass 表](../architecture/render-pass-catalog.md)。

## Chess 与操作

当前 `App::init()` 调用 `app_test_scenes.cpp` 的 `setupTestSceneReflections()`，提供 Helmet、程序化几何与五档粗糙度接收面的专用测试场景，详见 [Reflection 测试场景](../validation/reflection-test-scene.md)。`setupTestSceneChess()` 保留，其他测试场景仍通过修改该调用选择。`--scene` / `--reflections` CLI 已移除；AA/AO 初始设置在 `initRenderer()` 填写，反射设置由 `App::initialReflectionSettings` 传入；专用场景默认 SSSR，其余场景沿用原先 None / 4 / 0.015 / 0.0015 的初始值。

运行时使用 [Render Debug 面板](render-debug-panel.md) 的 Reflections 控件选择 None / Linear / Hi-Z / SSSR、Composite / Radiance / Confidence / Ray Length / Normal / Roughness 及 temporal denoising。F5/F6/F7 与其他渲染设置热键已移除，Camera 的 C 和 RDC 构建 F11 保留。UI 在 Tone Mapping/FXAA 后叠加，不进入 reflection source 或 history。

Chess 场景加载现有 `assets/Chess/scene.gltf`，保留原始 transforms/materials。场景函数当前仍手工填写初始相机和文件中三盏灯的数据，通用 glTF camera/light 数据读取尚未接入。使用项目原有 studio IBL。该资产缺少 TANGENT，normal map 使用片元位置/UV 导数建立 basis；其 required KHR_texture_transform 已接入五种材质贴图，使用 offset + rotation * scale * uv。CPU/GLSL 材质 stride 从 96 改为 256，Forward/Prepass/masked Shadow 共用采样规则；目前只支持 TEXCOORD_0，非零有效 texCoord 明确拒绝。

初始相机对齐 [AMD SSSR v1.3 配置](https://github.com/GPUOpen-Effects/FidelityFX-SSSR/blob/34dcacd1feefcfab2855b82e76c7d711f2020a75/sample/src/Common/SSSRSample.json) 的默认 WASD 视角：position=(1, 0.23, 0.23)、target=(0, 0, 0)、Y-up、无 roll，垂直 FOV=45°；Forward Camera 的默认 near/far 为 0.1/1000，启动窗口为 1920×1080，使初始投影宽高比与 sample 的 16:9 一致。FOV/裁剪面来源见 [官方相机初始化](https://github.com/GPUOpen-Effects/FidelityFX-SSSR/blob/34dcacd1feefcfab2855b82e76c7d711f2020a75/sample/src/VK/Sources/SssrSample.cpp)。此处对应 sample 默认相机，官网宣传截图没有公开独立的精确机位数据。2026-11-02 本次仅做相机初始化修改与静态检查，尚未构建或运行验证。

场景采用原始小尺寸世界单位，反射 max distance=4、thickness=0.015、normal bias=0.0015，GTAO radius=0.1；初始 Camera 保持 Renderer 的 Free mode。资产本体未改写，也未复制进 Git。

2026-10-30：Render Debug / 场景整理本轮尚未构建运行，不能用前次 SSSR 编译结果代替 UI 验证。用户报告的某些视角下 SSSR 比 SSR 反射减弱仍在诊断，尚未应用新的追踪/降噪修正。

## 验收与后续

Shader 编译与 Debug 增量构建检查已通过。GPU 验收至少覆盖：Chess 镜面棋盘与金属棋子、IBL-only 对照；None/FXAA/TAA；MSAA 禁用/恢复；AO 三模式；Sorted/WBOIT/PPLL；静止/移动/切相机、resize；旧重叠深度案例。RenderDoc 检查每级 Hi-Z、valid cache、Q/C/ray length、双 history/moments、composite 输入与逐阶段 barrier。确认没有新增 Validation 错误后，再测全分辨率成本并决定 tile/ray lists 优化。

## 外部参考

- [AMD FidelityFX SSSR](https://github.com/GPUOpen-Effects/FidelityFX-SSSR)：Hi-Z traversal、VNDF、hit validation 与 IBL fallback 思路。
- [FidelityFX DNSR](https://github.com/GPUOpen-Effects/FidelityFX-Denoiser)：surface/virtual reprojection 和 reflection temporal filtering 思路；当前使用项目自己的简化 GLSL 版本，没有接入 SDK。
- [Heitz, Sampling the GGX Distribution of Visible Normals](https://jcgt.org/published/0007/04/01/)：isotropic VNDF。
- [Godot 4.6 forward renderer](https://github.com/godotengine/godot/tree/4.6-stable/servers/rendering/renderer_rd)：共享 prepass 的深度比较/只读重放约定；本项目使用 regular-Z 对应的 LEQUAL/EQUAL。
- [Khronos KHR_texture_transform](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_texture_transform)：每纹理 UV 仿射变换顺序和 texCoord override。
