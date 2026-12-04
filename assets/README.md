# rmRenderer 资源下载与本地目录

本文件用于在新设备上恢复项目资源。`assets/` 下仅本文件 `README.md` 纳入 Git 追踪；子目录及其中的 Markdown、许可文件、模型、贴图、环境图、压缩包等均保留在本地。下载时也应保留资源自带的许可和署名文件。

盘点日期：2026-10-23。以下大小是当前设备上的文件体积，不代表解码后的内存或显存占用；上游更新后下载包可能不同。MiB = 1024² 字节，GiB = 1024³ 字节。

## 先下载哪些

当前默认入口调用 `App::setupTestSceneReflections()`，需要 **Damaged Helmet 的 glTF、BIN、引用贴图，以及 Studio Small 09 的 4K EXR**；其余测试几何程序化生成。具体场景设置见 [Reflection 测试场景](../docs/validation/reflection-test-scene.md)。Intel Sponza 2022 / Main 仍供 `setupTestSceneSponzaHighDetail()` 使用。

其他模型按所选测试场景下载即可。Chess 保留为 SSSR 真实场景对照；窗帘、Bistro 和 Breakfast Room 是本地储备资源，当前尚未接入场景入口。下载完成不等于加载器已支持其格式。

运行时以仓库根目录为工作目录，代码中的 `assets/...` 才能正确解析。解压时检查层级，避免出现 `assets/main_sponza/main_sponza/...` 等重复目录。

## 下载索引

| 资源 | 当前用途 | 下载入口 | 放置位置 | 当前参考体积 |
|---|---|---|---|---:|
| Studio Small 09 | 默认 IBL 必需 | [Poly Haven](https://polyhaven.com/a/studio_small_09) | `assets/studio_small_09_4k.exr` | 17.68 MiB |
| AlphaBlendModeTest | `setupTestSceneAlphaBlendMode()` | [Khronos 固定版本](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/90d7ede14c7e280af263824604b427a1ca02cb66/Models/AlphaBlendModeTest) | `assets/AlphaBlendModeTest/` | GLB 2.84 MiB |
| Sponza Atrium 3 | `setupTestSceneSponzaAtrium()` | [候选原始下载页：Sketchfab](https://sketchfab.com/3d-models/sponza-atrium-3-4a6a731e6b444395b169bda7ce3e24d3)；见来源说明 | `assets/sponza-atrium-3/` | 完整目录约 137.18 MiB；运行所需约 50.28 MiB |
| Damaged Helmet Source glb | 默认 Reflection 场景及 `setupTestSceneSimpleHelmet()` | [Sketchfab / cjsliuj](https://sketchfab.com/3d-models/damaged-helmet-source-glb-fc8449ca5f3f490d83ba6a7ae087ff55) | `assets/damaged_helmet_source_glb/` | 9.38 MiB |
| Chess | `setupTestSceneChess()`，SSSR 真实场景对照 | [AMD FidelityFX SSSR v1.3](https://github.com/GPUOpen-Effects/FidelityFX-SSSR/tree/34dcacd1feefcfab2855b82e76c7d711f2020a75/sample/media/Chess) | `assets/Chess/` | 原始资源 92.19 MiB |
| Intel Sponza 2022 / Main | `setupTestSceneSponzaHighDetail()` | [Intel 场景页](https://www.intel.com/content/www/us/en/developer/topic-technology/graphics-research/samples.html) / [Base Scene 下载](https://cdrdv2.intel.com/v1/dl/getContent/830833) | `assets/main_sponza/` | 完整目录约 6.25 GiB；glTF 子集约 2.02 GiB |
| Intel Sponza / Curtains | Main 的可选窗帘扩展，尚未解压或接入 | [Intel 场景页](https://www.intel.com/content/www/us/en/developer/topic-technology/graphics-research/samples.html) / [Colorful Curtains 下载](https://cdrdv2.intel.com/v1/dl/getContent/726650) | `assets/pkg_a_curtains.zip` | ZIP 750.45 MiB；全部解压约 1.47 GiB |
| Amazon Lumberyard Bistro v5.2 | 大场景储备，尚未接入 | [NVIDIA ORCA 场景页](https://developer.nvidia.com/orca/amazon-lumberyard-bistro) / [下载入口](https://developer.nvidia.com/bistro) | `assets/Bistro_v5_2/` | 完整目录约 1.60 GiB |
| Breakfast Room | OBJ 场景储备，尚未接入 | [McGuire Computer Graphics Archive](https://casual-effects.com/data/) 中的 Breakfast Room | `assets/breakfast_room/` | 22.39 MiB |

Intel 和 NVIDIA 的下载入口可能重定向到有时效的签名地址。应保存上表中的稳定入口；如果入口失效，从对应场景页重新下载。

## 各资源的版本与放置方法

### Studio Small 09

- 作者：Sergej Majboroda；Poly Haven 标注 CC0。
- 选择 **4K、EXR**，不要替换为 JPG 预览图或 HDR 格式后只修改扩展名。
- [4K EXR 直链](https://dl.polyhaven.org/file/ph-assets/HDRIs/exr/4k/studio_small_09_4k.exr)。当前文件为 **18,542,321 字节**。
- 最终路径必须是 `assets/studio_small_09_4k.exr`，由 `src/renderer/forward_renderer.cpp` 加载。

在仓库根目录运行以下 PowerShell 命令即可下载这一项：

```powershell
New-Item -ItemType Directory -Force assets | Out-Null
curl.exe -fL "https://dl.polyhaven.org/file/ph-assets/HDRIs/exr/4k/studio_small_09_4k.exr" -o "assets/studio_small_09_4k.exr"
```

### AlphaBlendModeTest

- 来源：Khronos `glTF-Sample-Assets`，固定 revision 为 `90d7ede14c7e280af263824604b427a1ca02cb66`。
- 下载 [AlphaBlendModeTest.glb](https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/90d7ede14c7e280af263824604b427a1ca02cb66/Models/AlphaBlendModeTest/glTF-Binary/AlphaBlendModeTest.glb)，放到 `assets/AlphaBlendModeTest/AlphaBlendModeTest.glb`。
- GLB 包含模型和贴图，无需另外下载外置纹理；当前文件为 **2,978,812 字节**。
- 署名与许可：CC BY 4.0，下载时保留上游模型目录附带的许可文件。本地 `AlphaBlendModeTest/LICENSE.md` 和 `AlphaBlendModeTest/README.rmRenderer.md` 不纳入 Git。

### Sponza Atrium 3：当前较小的 Sponza

当前代码需要以下结构，所有 glTF 引用都应保留：

```text
assets/sponza-atrium-3/
└── source/
    ├── Sponza.gltf
    ├── Sponza.bin
    └── ... 69 张由 glTF 引用的图像
```

- 这份模型约 26.2 万三角形，以 1K 贴图为主，与下文 Intel Sponza 2022 是不同版本。
- 找到的同名下载页是 [Sponza Atrium 3 / Kevin.Yudi.Utama](https://sketchfab.com/3d-models/sponza-atrium-3-4a6a731e6b444395b169bda7ce3e24d3)，页面名称和三角形规模与本地吻合；**本地没有足够的原始来源记录，尚未确认该页面的下载包与本地逐字节一致**。
- 从页面下载时优先核对原始格式，检查是否包含 `source/Sponza.gltf`。自动转换成 `scene.gltf` 的包或新版 Khronos Sponza 不能直接视为当前资产的同一版本。
- 当前 glTF 的 generator 为 `Granite glTF 2.0 exporter`。`Sponza.gltf` 为 **212,504 字节**，`Sponza.bin` 为 **9,529,440 字节**。
- 可用 `git hash-object <文件路径>` 核对 Git blob SHA-1：glTF 为 `fa0650d66729f1684b209108d26f6add06f0c9e2`，BIN 为 `971accb0bd811a26767045becf021b95ced51dbf`。
- 本地外层还有一套 `textures/`，当前 `source/Sponza.gltf` 不引用它。精简运行资源时仍应以 glTF 的实际 URI 为准。
- 恢复这份旧版时，若下载包结构或校验值不符，需要进一步核对来源；本说明不保证它已能按相同字节完整重建。

### Damaged Helmet Source glb

- 来源由本地 `license.txt` 和 glTF metadata 确认：[cjsliuj 的 Sketchfab 模型](https://sketchfab.com/3d-models/damaged-helmet-source-glb-fc8449ca5f3f490d83ba6a7ae087ff55)，CC BY 4.0，保留作者署名。
- 下载 glTF 包，保留 `scene.gltf`、`scene.bin` 和 `textures/`，不要因标题中包含 glb 就替换为另一份单文件 GLB。
- 目标入口：`assets/damaged_helmet_source_glb/scene.gltf`；当前 `scene.bin` 为 **1,448,752 字节**，四张贴图位于 `textures/`。
- 当前共 7 个文件、**9,838,755 字节**。Sketchfab 的下载可能需要登录；本说明使用模型页面作为稳定入口。

### Chess：SSSR showcase

- 来源：AMD `GPUOpen-Effects/FidelityFX-SSSR` v1.3，固定 revision 为 `34dcacd1feefcfab2855b82e76c7d711f2020a75`。
- 复制上游 `sample/media/Chess/` 的内容到 `assets/Chess/`，使入口为 `assets/Chess/scene.gltf`。
- 原始资产共 **45 个文件、96,672,540 字节**：`scene.gltf`、`scene.bin`、43 张 JPG/PNG 贴图。
- **44 个文件由 Git LFS 管理**。不要把几百字节的 LFS 指针文件当成模型或贴图；普通源码 ZIP 也不保证包含实际 LFS 内容。

已安装 Git LFS 时，可在仓库根目录使用以下流程取得固定版本。临时克隆放在已忽略的 `.tmp/`；若该目录已存在，换一个新的临时目录名。

```powershell
git lfs install
git clone --no-checkout --filter=blob:none https://github.com/GPUOpen-Effects/FidelityFX-SSSR.git .tmp/FidelityFX-SSSR-assets
git -C .tmp/FidelityFX-SSSR-assets sparse-checkout init --cone
git -C .tmp/FidelityFX-SSSR-assets sparse-checkout set sample/media/Chess
git -C .tmp/FidelityFX-SSSR-assets checkout 34dcacd1feefcfab2855b82e76c7d711f2020a75
git -C .tmp/FidelityFX-SSSR-assets lfs pull --include="sample/media/Chess/**" --exclude=""
New-Item -ItemType Directory -Force assets/Chess | Out-Null
Get-ChildItem -LiteralPath .tmp/FidelityFX-SSSR-assets/sample/media/Chess -File | Copy-Item -Destination assets/Chess
```

本地 `Chess/README.rmRenderer.md` 记录详细构成和逐文件大小，`Chess/ASSET_MANIFEST.json` 保存文件来源和内容校验值；两者均不纳入 Git，新设备按本文件中的上游地址和固定版本恢复资源。

上游仓库根目录的 MIT 许可不能自动视为 Chess 模型的独立资产许可；Chess 的独立许可尚未确认。保留上游许可及媒体说明。

### Intel Sponza 2022 / Main

- 在 [Intel 场景页](https://www.intel.com/content/www/us/en/developer/topic-technology/graphics-research/samples.html) 选择 **Base Scene**，或使用 [稳定下载入口](https://cdrdv2.intel.com/v1/dl/getContent/830833)。
- 本地版本为 **003**，入口是 `NewSponza_Main_glTF_003.gltf`。解压到 `assets/main_sponza/`，保持下列相对结构：

```text
assets/main_sponza/
├── NewSponza_Main_glTF_003.gltf
├── NewSponza_Main_glTF_003.bin
├── textures/
├── credits_license.txt
└── ... MAX、FBX、USD、预览图等原始附带文件
```

- 当前完整包展开后为 **6,714,394,828 字节**；单独保留 glTF、BIN 和被引用的 72 张贴图时为 **2,171,830,243 字节**。其他格式不是 glTF 加载依赖。
- glTF 为 **691,352 字节**，BIN 为 **139,973,456 字节**；模型约 375 万三角形，主要使用 4K 贴图。
- `textures/kloppenheim_05_4k.hdr` 是本地完整包中的附带文件，不是默认 IBL 所需的 Studio Small 09。
- Base Scene 不含下文独立窗帘扩展。若上游更新，不要直接覆盖成本地 003 的文件名；先核对版本及资源引用。
- 保留包内 `credits_license.txt`，按上游条款和署名要求使用。

### Intel Sponza / Colorful Curtains

- 在 Intel 同一场景页选择 **Colorful Curtains**，或使用 [稳定下载入口](https://cdrdv2.intel.com/v1/dl/getContent/726650)。
- 当前本地仅保留 `assets/pkg_a_curtains.zip`，为 **786,898,766 字节**；无需为了默认场景下载或解压它。
- ZIP 自带顶层目录 `pkg_a_curtains/`。需要该扩展时，解压到 `assets/` 后应得到 `assets/pkg_a_curtains/NewSponza_Curtains_glTF.gltf`、对应 BIN 和 `textures/`。
- 全包解压为 **1,581,115,070 字节**；其中 glTF、BIN 与 8 张引用贴图合计 **263,238,869 字节**。
- 它是独立模型，需要后续显式接入场景，不会因为与 Main 放在同一目录树下而自动加载。保留附带许可。

### Amazon Lumberyard Bistro v5.2

- 来源：[NVIDIA ORCA](https://developer.nvidia.com/orca/amazon-lumberyard-bistro)，[稳定下载入口](https://developer.nvidia.com/bistro)，本地包版本为 **Bistro_v5_2**。
- 解压后让 `BistroInterior.fbx`、`BistroExterior.fbx`、`BistroInterior_Wine.fbx` 和贴图目录直接位于 `assets/Bistro_v5_2/` 下，并保留相对结构。
- 当前为 642 个文件、**1,719,121,581 字节**，包含 FBX、DDS 贴图、场景描述、HDRI、README 和 LICENSE；许可为 CC BY 4.0，保留原始署名说明。
- 包内 `san_giuseppe_bridge_4k.hdr` 无需另下。贴图命名含 `Specular` 的通道实际按包内 README 表示 AO / Roughness / Metalness；法线使用 DirectX 约定。
- 当前模型导入路径是 glTF；这份 FBX / DDS 包尚未接入，后续需单独规划转换或格式支持。

### Breakfast Room

- 从 [McGuire Computer Graphics Archive](https://casual-effects.com/data/) 打开 **Breakfast Room** 并下载 OBJ 包。若页面由脚本加载列表，可使用 [完整模型列表页](https://casual-effects.com/g3d/data10/index.html)。
- 原作者 Wig42；[原始 Blend Swap 页面](https://www.blendswap.com/blends/view/75431)。本地是 Morgan McGuire 导出并修正的 OBJ 版本，不是原始 Blender 工程；本地 `license.txt` 标注 CC BY 3.0。
- 放到 `assets/breakfast_room/`，保留 `breakfast_room.obj`、`breakfast_room.mtl`、`marble.jpg`、`picture3.jpg`、`tiles.png` 和 `license.txt`。
- 当前 6 个文件合计 **23,472,999 字节**，其中 OBJ 为 **21,674,108 字节**。该 OBJ 版本尚未接入当前 glTF 导入路径。

## 新设备恢复检查

1. 默认启动需恢复 `assets/studio_small_09_4k.exr` 和 Damaged Helmet 的 glTF、BIN、引用贴图；其他模型按需要下载。
2. glTF 场景同时保留其外置 BIN 和全部被引用贴图，不要只复制 `.gltf`。
3. 检查解压层级、文件名大小写和上述入口；资源 URI 在其他平台上可能区分大小写。
4. Chess 使用 Git LFS 获取真实文件；不要使用指针代替资源。
5. 本文记录了来源、当前目录和部分大小/版本校验信息；本次没有在空目录重新下载全部资源或验证所有场景运行。

需要更新资源说明时仅提交 `assets/README.md`；其他文件及所有子目录继续保持忽略，包括子目录中的 Markdown 和许可文件。不要使用 `git add -f` 将这些本地文件强制入库。
