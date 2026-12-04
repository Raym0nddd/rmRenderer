# Reflection Test Scene

## 状态与入口

- 实现状态：Implemented（2026-11-04 场景接入）。
- 代码入口：`App::setupTestSceneReflections()`，直接位于 `src/app_test_scenes.cpp`。
- 当前默认入口：`App::init()` 调用该函数；Chess 与其他场景函数保留。
- 验证状态：2026-11-04，Vulkan SDK 1.4.341.1 的 `glslc -O -I shaders` 编译全部 35 个带 `#pragma shader_stage` 的入口通过，临时 SPIR-V 已清理；现有 Debug/x64/MSVC 2022、rdc_debug=false 配置下，`xmake build rmRenderer` 编译 `app.cpp`、`app_test_scenes.cpp`、`main.cpp` 并链接通过。15 条目标顶部的理想镜面射线落点及 Helmet 顶部倒影范围的解析布局检查通过；这些不代替 GPU 验证。程序运行、Validation Layer、RenderDoc、视觉与性能检查 Pending。
- 资产依赖：已有 `assets/damaged_helmet_source_glb/scene.gltf`、其 BIN/贴图及默认 Studio Small 09 IBL；没有新增外部资产。

## 目标与数据流

场景提供可编辑的常量材质和静态几何，用于对照 None / Linear SSR / Hi-Z SSR / SSSR。正常案例用于检查命中、粗糙反射和收敛；遮挡、屏幕边界与薄几何案例用于观察限制和 fallback。

程序化几何由 `GeometryFactory` 生成，Helmet 通过现有 glTF loader 读取。两份 `RenderAssetData` 在启动时合并并上传到 `RenderScene`，之后沿已有 Prepass / Hi-Z / Forward / reflection / post-process 路径渲染。没有新增 pass、Shader 接口、descriptor 或 GPU 资源管理路径。

程序化物体各自拥有显式材质索引；颜色、metallic、roughness 与几何参数集中在场景函数中，启动时修改并重新生成。Helmet 保留原始纹理和材质，按变换后的包围盒等比缩放到高度 2.2，最低顶点放到接收面 y=0.05。

## 默认设置

| 项目 | 值 |
|---|---|
| Camera position / target | `(0, 4.8, 16)` / `(0, 0.8, 0)` |
| Vertical FOV | 55° |
| Reflection mode | SSSR |
| Max distance / thickness / normal bias | 24 / 0.04 / 0.003，世界单位 |
| Max steps | 256 |
| Roughness threshold / history weight | 0.7 / 0.9 |
| Temporal denoising | 开启 |
| AA / AO | 沿用 App 的 None / GTAO，GTAO radius=0.1 |
| Lighting | 中性白色 directional + point fill；均不投影 |

初始反射设置由场景写入 `App::initialReflectionSettings`，在 Renderer setup 前应用。其他场景保持既有默认值。运行时反射参数和调试视图仍通过 Render Debug 面板操作。

## 测试区域

| 区域 | 内容 | 观察目标 |
|---|---|---|
| 左侧主接收面 | metallic=1、roughness=0.08；Helmet、r=0.04 的旋转金属块 | 可读的真实内容倒影、平面与曲面、自反射限制 |
| 球体对照 | 相同灰色与 r=0.16，两球 metallic 分别 0 / 1 | 区分材质响应与追踪覆盖率；位置不同，不作为逐像素定量参考 |
| 右侧五档接收面 | 从左到右 r=0.04 / 0.08 / 0.16 / 0.32 / 0.60；相同红块、蓝球、白杆 | 镜面 baseline、随机采样噪声、展宽和滤波细节 |
| 细杆 | 宽度 0.02 / 0.04 / 0.08 / 0.16 | 步长、薄几何漏交、反射轮廓稳定性 |
| 接触与悬空块 | 两个相同红块，底部间隙 0 / 0.04 | bias、thickness、接触位置与错误命中 |
| 阶梯与墙角 | 高度 0.15 / 0.30 / 0.45 的台阶、侧墙/后墙 | 深度和法线不连续、跨边缘泄漏与滤波 |
| 前景与外围目标 | 黄色近景细柱、右侧外围红块 | 相机运动时 disocclusion、屏幕边缘淡出和 IBL 回退 |

五档接收面的边界沿默认相机在地面的投影位置向远处展开，目标位置与该展开一致，使默认视角下目标及其镜面倒影尽量留在同一档材质中。世界空间高度和目标尺寸保持相同；透视、视角与照明仍不同，跨区域只比较趋势，逐像素回归应固定同一区域切换算法。

当前 Shader 将粗糙度下限限制为 0.04，且低于 0.06 时 SSSR 绕过随机射线与空间滤波。0.04 档用于镜面对照；0.08～0.32 档用于观察随机反射与降噪。0.60 档用于高粗糙度与有效样本不足的压力测试。

## 验证顺序

1. 固定相机、分辨率与曝光，在同一区域依次切换 None / Linear SSR / Hi-Z SSR / SSSR。
2. 先检查 Normal / Roughness，再检查 Radiance / Confidence / Ray length。面板的 Radiance / Confidence 是降噪后的结果，Raw / Reprojected / Filtered / History 的逐阶段对照需要 RenderDoc。
3. 静止至少 128 个反射帧，观察 0.08 / 0.16 / 0.32 的噪声收敛与倒影细节；切换算法或参数后重新等待历史积累。
4. 将 max steps 从 256 分别调为 128 / 512，区分追踪预算不足与降噪退化。
5. 缓慢横移、靠近地面、旋转后停止，检查近景柱后的历史恢复，以及外围目标离屏后的回退。
6. 关闭 temporal denoising 时仍有 SSSR 空间滤波；应结合中间资源定位问题。

首版仅支持静态物体和移动相机。屏幕外、遮挡背后和递归反射没有完整场景数据，缺失并回退 IBL 属于预期限制。程序化物体没有 normal map，Helmet 用于补充复杂材质输入。运行时逐物体材质编辑、相机路径和物体动画均未接入。
