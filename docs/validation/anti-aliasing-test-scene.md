# Anti-Aliasing Test Scene

## 状态

- 当前状态：Implemented
- 代码入口：`App::setupTestSceneAntiAliasing`
- 默认相机：位置 `(0, 5, 18)`，目标 `(0, 4, 0)`，垂直 FOV `60°`
- 当前范围：静态几何、相机运动、轮廓/深度/高光 aliasing；不包含透明或运动物体

## 目标与数据流

该场景用于在相同输入下切换 `None / FXAA / TAA / MSAA / SSAA`，分别检查覆盖率多采样、全场景超采样、单帧空间边缘滤波与时间累积。它提供可定位的极端输入，不替代 Sponza 等真实内容展示场景。baseline 一次只启用一种 AA，避免叠加结果无法归因。

场景不新增 Renderer 或 Shader 接口。测试物体由 `GeometryFactory` 在 CPU 侧生成，通过现有的 `RenderAssetData -> RenderScene -> Forward/Skybox HDR -> AA/Post-process -> swapchain` 路径渲染。

## 测试区域

| 区域 | 场景内容 | 主要观察项 |
|---|---|---|
| 斜边阵列 | `5° / 15° / 30° / 45° / 60° / 75°` 高对比细杆 | FXAA edge direction、MSAA coverage、SSAA spatial resolve、TAA jitter 收敛 |
| 径向辐条 | 12 条不同方向的窄杆 | 多方向 sub-pixel coverage、静止 shimmer |
| 透视栅栏 | 沿视线远离相机的 23 根细柱与水平轨道 | 一像素以下几何、相机移动时的 crawling/moire |
| 前景遮挡柱 | 位于近景中央的红色立柱 | 横移时的 depth discontinuity、disocclusion、history trailing |
| 金属球列 | `0.025 / 0.12 / 0.42` 三档 roughness | MSAA 几何内部限制、SSAA spatial specular、TAA history clamp 与过度模糊 |
| 硬阴影 | 栅栏和遮挡柱投射的 directional shadow | tone mapping 后的阴影边缘稳定性 |

高对比斜杆和径向辐条关闭投影，避免几何轮廓与紧贴背景的 shadow aliasing 混在一起；栅栏和前景柱保留投影，用作独立的阴影边缘压力输入。

## 验证流程

1. 在固定 output resolution、camera、曝光和场景下，依次采集 `None / FXAA / TAA / MSAA / SSAA`；记录 MSAA 实际 sample count 与 SSAA 实际 render extent。
2. 固定相机静止数秒，比较轮廓、细节保持、MSAA coverage、SSAA downsample 和 TAA 收敛。
3. 缓慢水平平移，观察 crawling；同时区分 TAA 的 disocclusion/ghosting 与 MSAA/SSAA 仅提供空间采样的边界。
4. 缓慢向前移动，观察栅栏柱宽从亚像素变为多像素时是否稳定。
5. 快速旋转后停止，检查 TAA 错误 history/恢复速度，并比较其他模式的 temporal shimmer。
6. 同时保存静止截图与固定相机路径视频；TAA 不能只用单帧截图评价。
7. 记录总 GPU frame、各独立 AA pass、Forward pass、render pixel count 和 AA attachments 估算容量。
8. resize、camera cut、场景重载和任意 AA mode 切换应验证资源重建；切入/切出 TAA 应额外验证 history invalidation。

## 当前限制

- 当前没有 previous object transform 与 motion-vector 输出，因此径向目标保持静止。运动物体阶段应复用该目标并加入可重复的固定角速度。
- 当前材质没有 alpha-tested foliage；透明、粒子和 reactive mask 不属于首版验收范围。
- 高频纹理 aliasing 主要由 mipmap 与 anisotropic filtering 负责，本场景暂不混入纹理棋盘，避免将纹理过滤问题错误归因于某一种 AA。金属球只用于说明 MSAA 对三角形内部 Shader aliasing 的限制，以及 SSAA/TAA 的不同收益。
- 相机路径目前依靠手动输入。Render Validation 阶段应改为按 frame index 驱动的确定性路径。

参考入口：

- [NVIDIA FXAA White Paper](https://developer.download.nvidia.com/assets/gamedev/files/sdk/11/FXAA_WhitePaper.pdf)
- [Temporal Reprojection Anti-Aliasing in INSIDE](https://www.gdcvault.com/play/1022970/Temporal-Reprojection-Anti-Aliasing-in)
- [Unreal Engine Temporal Super Resolution](https://dev.epicgames.com/documentation/en-us/unreal-engine/temporal-super-resolution-in-unreal-engine)
- [Khronos Vulkan MSAA sample](https://docs.vulkan.org/samples/latest/samples/performance/msaa/README.html)
- [NVIDIA GPU Gems 2 supersampling chapter](https://developer.nvidia.com/gpugems/gpugems2/part-iii-high-quality-rendering/chapter-21-high-quality-antialiased-rasterization)
