# Verify 渲染器

## 本地 rmRenderer

使用现有 Debug 构建 `build/windows/x64/debug/rmRenderer.exe`。从项目根目录运行，默认交互预览，加 `--mode headless` 输出 PNG。

```powershell
python .\verify\verify.py open --renderer rmrenderer --scene .\verify\cases\camera-and-light\scene.glb
python .\verify\verify.py open --renderer rmrenderer --case .\verify\cases\reflections-static\case.json --mode headless
```

`--scene` 优先使用活动场景的首个透视相机，否则按包围盒取景，使用默认 Studio IBL 和场景灯。`--case` 由适配器生成 `render_settings.json`，指定相机、环境、分辨率、捕获参数，关闭屏幕空间 AO，使用 Profile 解析的 AA 和反射模式。未指定 IBL 时仅保留直接光和材质自发光。灯光强度原样导入，亮度可能与其他后端有明显差异。暂不支持非零环境旋转。

仅 Case Headless 导出 `effective-settings.json`，按实际 AA 和反射模式核对 `render-settings.json`，通过尺寸和设置检查后发布 PNG。交互模式允许修改机位与参数，报告的 effective 保持 null。

### 独立使用渲染设置

可直接运行 `build/windows/x64/debug/rmRenderer.exe --scene model.glb --settings render_settings.json --headless --output color.png`。去掉 `--scene model.glb` 则使用内置 Reflections。交互模式省略 `--headless --output color.png`。

```json
{
    "dimensions": {"width": 960, "height": 540},
    "camera": {"eye": [0, 0, 4], "target": [0, 0, 0], "up": [0, 1, 0], "verticalFovDegrees": 38, "near": 0.1, "far": 20},
    "environment": {"backgroundSrgb": [0, 0, 0], "showSkybox": false},
    "antiAliasing": {"mode": "taa", "taa": {"historyWeight": 0.9, "reactiveStrength": 1.0}},
    "ambientOcclusion": {"mode": "none"},
    "reflections": {"mode": "off"},
    "capture": {"frames": 4, "fixedTimestepSeconds": 0.016666666666666666}
}
```

顶层字段可省略，缺省时沿用场景配置。显式提供的功能使用其原生默认参数补齐。`environment: {}` 表示无 IBL，`environment.ibl` 相对于设置文件解析。AA 模式支持 none、msaa、fxaa、taa，AO 支持 none、ssao、gtao，反射支持 off、linear-ssr、hierarchical-ssr、sssr。尺寸与帧数可分别通过 `--size`、`--frames` 指定，禁止与文件重复。静态场景按帧数渲染，时间步长暂不驱动动画。

## 第三方参考渲染器

本目录为 Verify 准备 Windows x64 下的 Blender EEVEE、Falcor 和 Filament。版本由 [renderers.lock.json](renderers.lock.json) 固定。Blender 和 Filament 使用官方发布包，Falcor 使用 NVIDIA 上游源码。

## 安装

从 rmRenderer 根目录在 PowerShell 执行。

```powershell
.\verify\setup.ps1
```

也可以单独准备一个依赖。

```powershell
.\verify\setup.ps1 -Renderer Blender
.\verify\setup.ps1 -Renderer Falcor
.\verify\setup.ps1 -Renderer Filament
```

Blender 和 Filament 的发布包会先校验 SHA-256 再解压。安装检查包括 `blender.exe --version` 和 Filament 包内的 `bin/gltf_viewer.exe`。Falcor 固定到锁定文件里的完整 commit。缓存位于 `verify/.cache/`，下载中断后可以重新执行安装以续传。

## 构建 Mogwai

需要 CMake、带 C++ 桌面工具的 Visual Studio 2022、Windows SDK，以及访问 Falcor 上游子模块和 Packman 依赖的网络。CMake 使用 `windows-vs2022` preset 和 `Release` 配置，由 Visual Studio 选择已安装的 Windows SDK。Packman 下载也进入 `verify/.cache/`。

```powershell
.\verify\setup.ps1 -Renderer Falcor -BuildFalcor
```

Mogwai 是后续 Falcor 光栅适配器的执行入口。

项目 Git 跟踪安装脚本和版本锁。可执行文件、Falcor checkout、构建结果和 `verify/runs/` 下的运行产物保存在本地。

## 初次验证

2026-12-07 在 Windows x64 上检查了以下路径。

- Blender 4.5.17 LTS 通过发布包校验、版本检查和 32×32 EEVEE 无窗口试跑。
- Filament v1.81.1 通过发布包校验，在 RTX 3060 上用 `gltf_viewer --headless --api vulkan` 导出了样例 TIFF。`--window-size 640x480` 时实际截图为 200×480，Verify 适配器会按实际截图尺寸校正窗口。
- Falcor 9.0 已核对 checkout 的完整 commit。Mogwai 构建在获取上游子模块时中断，运行检查待补。

## 打开场景和出图

在安装对应渲染器后，从项目根目录用 Python 3 执行。`--mode interactive` 是默认模式。命令会打开渲染器窗口，并在关闭窗口后返回。

```powershell
python .\verify\verify.py open --renderer eevee --scene .\verify\cases\camera-and-light\scene.glb
python .\verify\verify.py open --renderer filament --case .\verify\cases\camera-and-light\case.json
```

`--scene` 接受 `.glb` 或 `.gltf`，使用 viewer 的预览路径。EEVEE 优先使用导入的相机，否则自动取景。Filament 可以用鼠标环绕查看并在面板里选择导入相机。`--case` 从指定相机打开。Filament v1.81.1 会每帧应用 case 相机，从自由相机查看场景可走 `--scene`。[Filament v1.81.1 viewer](https://github.com/google/filament/blob/v1.81.1/samples/gltf_viewer.cpp#L1071-L1101)

`headless` 无窗口出图并退出。默认输出位于每次运行自己的 `verify/runs/` 目录。可通过 `--output` 指定新文件，EEVEE 使用 `.png`，Filament 使用 `.tif` 或 `.tiff`。

```powershell
python .\verify\verify.py open --renderer eevee --case .\verify\cases\camera-and-light\case.json --mode headless
python .\verify\verify.py open --renderer filament --case .\verify\cases\camera-and-light\case.json --mode headless
```

`--size WIDTHxHEIGHT` 可调整 `--scene` 的尺寸。有窗口时尺寸用于启动窗口或相机画幅，无窗口时 CLI 校验实际图片像素尺寸。Filament 的窗口含侧栏，适配器通过 TIFF 的实际尺寸计算所需窗口大小并重试。

## Case v1

[`case.schema.json`](case.schema.json) 描述字段。[`camera-and-light`](cases/camera-and-light/case.json) 是可重复运行的静态样例。其 GLB 带命名相机和 `KHR_lights_punctual` 方向光，两种颜色的矩形便于检查方向、FOV 和裁切。[glTF 相机规范](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#cameras) [KHR_lights_punctual](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_lights_punctual)

Case 参考 Khronos 的 scenario 配置，将模型、机位、环境和出图尺寸作为共享输入。rmRenderer 的 case v1 直接记录笛卡尔坐标机位和投影参数。[Khronos glTF Render Fidelity Generator 配置](https://github.com/KhronosGroup/glTF-Render-Fidelity-Generator/blob/main/test/config.json)

- `scene` 是相对 `case.json` 的场景路径。模型、材质和标准灯光随 glTF 场景走。
- `camera` 必填，使用 glTF 世界坐标描述 `eye`、`target`、`up`，以及透视投影的垂直 FOV（度）、`near`、`far`（米）。三个渲染器都优先使用 case 相机，画幅比例由 `dimensions` 决定。
- `environment.backgroundSrgb` 是归一化 sRGB 背景色，默认黑色。Case 模式使用场景灯，关闭预览补光和阴影。
- `environment.ibl` 可选，填写相对 `case.json` 的 2:1 等距柱状 HDR 图像路径，支持 `.exr` 和 `.hdr`。它用于环境照明和材质反射。省略时使用场景中的直接光。
- `environment.iblRotationDegrees` 默认为 `0`，使用 rmRenderer 的全景图采样朝向。该值绕 glTF 世界 `+Y` 按右手定则旋转环境图，同时影响照明、反射和可见天空盒。
- `environment.showSkybox` 设为 `true` 时将 `ibl` 图像显示为天空盒。默认使用 `backgroundSrgb`。
- `capture` 默认 4 帧、固定步长 1/60 秒，Filament 按固定步长截图，rmRenderer 按帧数推进静态场景历史，EEVEE 使用单次静帧渲染。v1 的确定性 case 使用单场景静态 glTF。

最终颜色用于检查取景和场景内容。参考图审批与像素误差阈值留待后续阶段。

### 渲染设置

`renderSettings` 可省略。case 的显式值优先，其次是所选预设的后端默认值，最后是共享默认值。case v1 默认使用 [`verify-v1`](render-profiles/verify-v1.json)，也可用 `renderSettings.profile` 选择已提交的预设。若以后改变录档默认值，新增版本供 case 显式选择。

- `reflections` 支持 `off`（默认）和 `screen-space`。`screen-space` 在 EEVEE 使用 Screen Trace，在 Filament 使用 SSR。rmRenderer 使用 SSSR。`off` 关闭屏幕空间反射，材质仍可使用 `environment.ibl`。
- `antiAliasing: "none"` 显式关闭 AA。EEVEE 使用单样本并关闭视口重投影。Filament 关闭 FXAA、MSAA 和 TAA。省略此字段时，EEVEE 使用 64 个出图样本、16 个视口样本并启用视口重投影，Filament 和 rmRenderer 默认关闭 AA。
- `--case` 会写入 `verify/runs/<run>/render-settings.json`，记录渲染器版本、请求值、解析值和确认值。EEVEE 在启动时读回设置，Filament 无窗口出图时读取 viewer 随截图导出的设置。rmRenderer 在无窗口渲染末帧后导出设置。Filament 和 rmRenderer 在交互模式下没有这份导出，运行记录中的 `effective` 为 `null`。

[`reflections-static`](cases/reflections-static/case.json) 显式开启屏幕空间反射并关闭 AA，引用 rmRenderer 默认的 `assets/studio_small_09_4k.exr`。EEVEE 把原图加载为 World 环境，Filament 通过 `--ibl` 读取同一份 HDR 文件并在运行时处理环境贴图。[EEVEE World](https://docs.blender.org/manual/en/4.5/render/eevee/world_settings.html) · [Filament 原生 IBL 加载](https://github.com/google/filament/blob/v1.81.1/libs/filamentapp/src/FilamentApp2.cpp#L743-L762)

EEVEE 使用 Standard 视图变换，Filament 使用自己的色调映射，case 曝光固定为 f/4、1/125 秒、ISO 100。两张图可先对照构图和可见性，后续建立像素阈值时需要考虑曝光和色调映射差异。
