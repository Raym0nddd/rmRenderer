# Intel Sponza 2022 高精度场景

## 入口与数据流

- 默认入口：`App::setupTestSceneSponzaHighDetail()`，位于 `src/app_test_scenes.cpp`；旧版 `setupTestSceneSponzaAtrium()` 保留。
- 资产入口：`assets/main_sponza/NewSponza_Main_glTF_003.gltf`。下载与目录恢复见 [资源说明](../../assets/README.md)。
- 数据流：`GltfLoader` 读取 glTF、BIN 与贴图 → `RenderAssetData` → `RenderScene::addRenderAsset()` → `uploadPendingResources()` → `ForwardRenderer` 通过原有 draw lists、CSM、GTAO、Forward、透明与 tone mapping 路径渲染。
- 不修改资产内容，不降采样贴图，不额外加载窗帘 ZIP。glTF 中的 mesh 节点保留原始 world transform。

## 场景设置

- 初始相机位置：`(-8.80743, 1.59221947, -0.85825783)`；目标：`(-3.00422025, 2.762083, 0.237373278)`，来自资产的 `PhysCamera001` 及其 target。
- 透视仍使用 renderer 的 60° 垂直 FOV、0.1 / 80 近远裁剪面；没有自动导入 glTF camera。`setCameraView()` 在首次绘制前同步 previous VP 并使 TAA history 失效。
- 一盏暖色方向光：强度 4、2048 分辨率 CSM；两盏强度 100、范围 14 的点光源补光，位于 `(-8, 3.5, 0)` 与 `(8, 3.5, 0)`。补光不投影，避免额外的点光源六面阴影开销。
- glTF 的 `KHR_lights_punctual` 不由当前 loader 导入，本入口显式配置灯光。
- 环境图仍使用 `assets/studio_small_09_4k.exr`；默认 AA 为 None、AO 为 GTAO，沿用当前 renderer 设置。
- 保留 27 个 OPAQUE 材质和 1 个 BLEND `dirt_decal` 材质，贴花沿用既有透明路径。

## 已完成的资产静态检查

2026-10-23 检查本地 003 版本：

- 115 个 mesh、115 个 mesh renderable、405 个 primitive，约 375 万三角形。
- 28 个材质、72 张图像、1 个 sampler；加默认资源后为 29 / 73 / 2，低于现有 64 / 128 / 32 表容量。
- 全部 primitive 为 triangle list，POSITION / NORMAL / TANGENT / TEXCOORD_0 都是紧密排列的 float 属性；没有材质使用非零 texCoord 或纹理变换扩展。
- 72 张贴图均为 4096×4096、8-bit PNG；tinygltf 默认扩展为 RGBA8，符合当前上传格式要求。
- glTF 引用的 BIN 和图像文件全部存在。

贴图展开为 RGBA8 后基础层合计约 4.5 GiB，完整 mip 链约 6 GiB；这是尺寸推算，未包含几何、IBL、阴影及帧资源，也不是实测显存占用。当前 loader 在复制解码图像时还会暂时持有多份 CPU 像素数据。

## 验证边界

2026-10-23 执行 `xmake build rmRenderer`，沿用现有 Windows x64 / MSVC 2022 / Debug 配置，C++ 编译与 `rmRenderer.exe` 链接通过（构建报告 12.469 秒）。本次没有修改 Shader，未单独执行 GLSL 编译；未生成额外的临时 SPIR-V。

资产静态检查与编译检查不能证明运行时资源分配成功或画面正确。运行后应检查首次视角、材质与污渍贴花、CSM 阴影、GTAO、相机移动及 resize；本次未自动启动应用、运行 Validation Layer 或采集 RenderDoc。
