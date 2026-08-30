# RenderDoc AI Debug Tool 构建与维护

本文是 rmRenderer AI RDC debugging tool 的新机器接入、native build、验证与 rdc-cli 子仓库维护入口。默认 renderer 构建不含该能力；只有显式执行 `renderdoc/tools/rdc_tool.py`，或使用 `--rdc_debug=y` 配置 renderer 时才启用。

rdc-cli 需要本地补丁和独立上游同步，因此保留为 Git submodule。子仓库维护自己的 branch、commit、issue 和发布节奏；父仓库只保存 URL、跟踪分支提示和已验证的 gitlink。

## rdc-cli

| 项目 | 值 |
|---|---|
| 父仓库路径 | `renderdoc/rdc-cli/` |
| 当前源码 remote | `https://github.com/Raym0nddd/rdc-cli.git` |
| 项目分支 | `rmrenderer-v1.45-replay` |
| 用途 | 为 AI rendering debugging 提供 RenderDoc Replay API 的 CLI/daemon 封装 |
| RenderDoc | `v1.45`，commit `2fc0bc04cb95499635f63986a55bc6f67849dd9f` |
| 运行模式 | local replay；capture 使用同一项目 runtime 的进程级 Vulkan layer，不注册全局 layer |

首次拉取父仓库后执行：

```powershell
git submodule update --init --recursive
```

父仓库的 gitlink 必须指向一个已推送、可从 `.gitmodules` URL 获取的子仓库 commit。若项目分支只存在本地，应先把 rdc-cli 推送到项目可维护的 fork，再把 `.gitmodules` URL 改为该 fork；禁止先提交一个其他开发者无法初始化的 gitlink。

本机若 `git submodule` 包装脚本损坏，应先修复 Git for Windows；不要把子仓库源码复制进父仓库来规避 submodule。

## 新机器快速接入

前置条件：父项目已经能正常构建和渲染，并安装了 CPython 3.13 x64、Git、Visual Studio 2022 C++ v143 toolset 与 Windows SDK。以下命令从父仓库根目录执行：

```powershell
git submodule sync --recursive
git submodule update --init --recursive

renderdoc\setup.cmd
```

`setup.cmd` 调用项目级 `setup.ps1`，依次准备 replay toolchain 并安装/更新 qrenderdoc extension。它会验证 CPython 3.13 x64、创建隔离 venv、安装项目 rdc-cli fork、构建/复用固定的 RenderDoc 1.45 native runtime，并运行项目 doctor；不会传 `--register-vulkan-layer`。Windows runtime 会始终包含未注册的 `renderdoc.json`，`capture-run` 仅对子进程设置 `ENABLE_VULKAN_RENDERDOC_CAPTURE` 与 `VK_IMPLICIT_LAYER_PATH`，保证注入、App API 和 Vulkan capture layer 使用同一份 runtime DLL。如需逐步执行或定位环境错误，等价命令如下：

```powershell

python --version  # 必须确认是 Python 3.13 x64
python -m venv renderdoc/.venv

& renderdoc/.venv/Scripts/python.exe `
    -m pip install -e ".\renderdoc\rdc-cli[dev]"

& renderdoc/.venv/Scripts/rdc.exe setup-renderdoc `
    renderdoc/runtime-v1.45-cp313-x64 `
    --build-dir renderdoc/build-v1.45-cp313-x64 `
    --version v1.45

& renderdoc/.venv/Scripts/python.exe `
    renderdoc/tools/rdc_tool.py doctor

powershell -NoProfile -ExecutionPolicy Bypass `
    -File renderdoc/qrenderdoc-extension/install.ps1 `
    -Force
```

最后一条应报告 `ready: true`、RenderDoc `1.45`、manifest 匹配 Python `3.13 x64`。无需设置全局 `PYTHONPATH`、替换官方 RenderDoc 安装或注册新的 Vulkan layer；项目 runtime 中的 `renderdoc.json` 只通过目标进程环境生效。用项目 capture 做一次真实 smoke test：

```powershell
& renderdoc/.venv/Scripts/python.exe `
    renderdoc/tools/rdc_tool.py inspect `
    renderdoc/captures/<capture>.rdc `
    --output renderdoc/debug/smoke/summary.json `
    --pretty
```

若父仓库已经存在子模块但 gitlink 发生更新，仍然只需重新执行 `git submodule sync --recursive` 和 `git submodule update --init --recursive`。不要在父仓库中直接覆盖 `renderdoc/rdc-cli` 文件。

## 构建目录

所有 RenderDoc 调试工具和本地 artifact 统一位于根目录 `renderdoc/`。`README.md`、`SETUP.md`、`tools/` 与 `rdc-cli` gitlink 提交 Git；禁止提交 venv、RenderDoc 源码/build tree、`renderdoc.pyd`、`renderdoc.dll`、session token、临时截图和 `.rdc`。

推荐布局：

```text
renderdoc/.venv/
renderdoc/rdc-cli/
renderdoc/build-v1.45-cp313-x64/
renderdoc/runtime-v1.45-cp313-x64/
renderdoc/rdc-data/
renderdoc/captures/
renderdoc/debug/
```

上面的快速接入命令也是标准构建命令。若使用其他 Python minor 版本，runtime 目录名必须使用对应 ABI，例如 Python 3.12 使用 `cp312`；只有 `rdc setup-renderdoc` 接受该 ABI 且 native build、API sync 与真实 replay 均通过后，才能登记为项目支持环境。目前项目已验证的目标只有 CPython 3.13 x64。

重建环境时可以删除 `.venv/`、`build-v1.45-*/`、`runtime-v1.45-*/` 和 `rdc-data/` 后重新执行快速接入流程。不要移动现成的 Windows venv：`rdc.exe` 等 entry point 会记录创建时的 Python 绝对路径。

分步构建命令：

```powershell
python --version  # 必须确认是 Python 3.13 x64
python -m venv renderdoc/.venv

& renderdoc/.venv/Scripts/python.exe `
    -m pip install -e ".\renderdoc\rdc-cli[dev]"

& renderdoc/.venv/Scripts/rdc.exe setup-renderdoc `
    renderdoc/runtime-v1.45-cp313-x64 `
    --build-dir renderdoc/build-v1.45-cp313-x64 `
    --version v1.45
```

正常项目构建不得传 `--register-vulkan-layer`。Replay runtime 通过进程级 `RENDERDOC_PYTHON_PATH` 使用；capture-run 额外用进程级 `VK_IMPLICIT_LAYER_PATH` 选择同目录 capture layer。两者都不替换 `C:\Program Files\RenderDoc` 中的官方 DLL，也不修改系统 Vulkan layer registry。

程序内 capture controller 使用官方安装目录中的 `renderdoc_app.h`，但不链接 RenderDoc import library。Windows 默认查找 `C:\Program Files\RenderDoc`；安装在其他位置时先设置 `RENDERDOC_DIR`，再显式配置：

默认安装路径可以直接使用便捷入口：

```powershell
renderdoc\build-rdc-debug.cmd
```

它等价于：

```powershell
$env:RENDERDOC_DIR = "D:\Tools\RenderDoc"
xmake f -m debug --rdc_debug=y
xmake build
```

宏关闭时不 include `renderdoc_app.h`，App 不包含 controller、参数解析或 frame hook。宏开启也只调用已被 launcher 注入的 `renderdoc.dll`；模块不存在时写出 `runtime.json.status = unavailable` 并继续正常渲染。

Windows 构建要求：与目标 Python ABI/架构一致的 CPython、Git、Visual Studio 2022 C++ v143 toolset 和 Windows SDK。构建脚本把 Python headers/import library/DLL 复制到 build-local staging，不修改 Python 安装目录；生成的 runtime manifest 用于拒绝 RenderDoc commit、Python ABI 或架构不匹配的缓存。

验证：

```powershell
$env:RENDERDOC_PYTHON_PATH = (Resolve-Path renderdoc/runtime-v1.45-cp313-x64)
$env:RDC_DATA_DIR = (Resolve-Path renderdoc/rdc-data)
& renderdoc/.venv/Scripts/rdc.exe doctor --profile replay
& renderdoc/.venv/Scripts/python.exe renderdoc/tools/rdc_tool.py doctor
```

当前工作站已验证 CPython 3.13 x64 + RenderDoc 1.45：native build、`doctor --profile replay`、官方 fixture replay、rmRenderer GTAO on/off capture replay 均成功，且构建前后没有新增 Vulkan implicit-layer registry 项。这个结论只说明 replay toolchain 可用，不替代目标机器自己的 `doctor` 与真实 capture smoke test。

## 数据与缓存边界

rmRenderer checkout 中的 rdc-cli 数据默认集中在 `renderdoc/rdc-data/`。父项目 `rdc_tool.py` 会显式设置 `RDC_DATA_DIR`；直接运行 editable venv 中的 `renderdoc/.venv/Scripts/rdc.exe` 时，downstream rdc-cli 也会识别所属 `renderdoc/` workspace，并使用相同目录：

```text
renderdoc/rdc-data/
├── sessions/  # named replay session JSON；包含本地 daemon token
├── remote/    # remote/Android replay connection state
├── target/    # capture target-control state
└── tmp/       # daemon stderr、VFS 导出和 remote replay 临时 capture
```

显式 `RDC_DATA_DIR` 始终优先，因此开发者仍可有意选择其他位置。rdc-cli 被安装到 rmRenderer 之外时保留 upstream 行为：Windows 使用 `%LOCALAPPDATA%\rdc`，Unix 使用 `~/.rdc`。

以下项目外状态仍然存在，它们不属于 rdc-cli replay session：

| 来源 | Windows 默认位置 | 内容与当前策略 |
|---|---|---|
| qrenderdoc UI | `%APPDATA%\qrenderdoc` | UI layout/config、analytics、recent capture 信息；由 qrenderdoc 自身管理。项目 extension 默认安装到其 `extensions/`，可用 `-ExtensionDestinationRoot` 覆盖，但 qrenderdoc 必须能发现该目录。每次强制更新产生的 timestamped backup 也位于这里。 |
| RenderDoc core | `%APPDATA%\renderdoc` | `renderdoc.conf`、`vkshaders.cache`、`d3dshaders.cache` 和 `remoteserver.conf`。`rdc serve` 也按 RenderDoc 约定写这里，当前不重定向，否则 renderdoccmd 可能无法发现配置。 |
| RenderDoc/qrenderdoc temporary data | `%TEMP%\RenderDoc*` | 临时 capture、更新或 crash/runtime 中间数据，由官方 RenderDoc 进程管理；项目 launcher 已把有意保留的 `.rdc` 输出到 case 目录。 |
| rdc-cli setup downloads | `%TEMP%` | Android/ARM 安装包下载使用临时 archive，并在正常或异常退出的 `finally` 中删除；普通 Windows replay setup 不走该路径。 |
| `rdc setup-renderdoc` 裸调用 | `%LOCALAPPDATA%\rdc\renderdoc` | 省略 `install_dir` 时的 standalone 默认值。rmRenderer 的 `setup.cmd` 始终显式传入 `renderdoc/runtime-v1.45-*`，因此标准流程不会写这里。 |
| `rdc install-skill` | `%USERPROFILE%\.claude\skills\rdc-cli` | 这是可选的全局 Claude Code skill 安装命令，rmRenderer setup 不调用。 |
| Python/pip | 通常为 `%LOCALAPPDATA%\pip\Cache` | `pip install -e` 的包下载缓存；venv 本体在 `renderdoc/.venv`，但 pip cache 尚未由项目 wrapper 重定向。 |
| Python bytecode | extension 安装目录内的 `__pycache__` | qrenderdoc 加载已安装 extension 后生成，因此默认随 extension 位于 `%APPDATA%\qrenderdoc\extensions`。项目源码侧 `__pycache__` 已被忽略。 |
| Vulkan registry | `HKCU\SOFTWARE\Khronos\Vulkan\ImplicitLayers` | 不是文件缓存。只有显式执行 `rdc setup-renderdoc --register-vulkan-layer` 才会写入；rmRenderer 的标准 setup 不传该参数。 |
| xmake/编译器 | 用户级 xmake/工具链缓存及项目 `.xmake/`、`build/` | `build-rdc-debug` 会调用现有 xmake；项目不接管 xmake、MSVC 或 Windows SDK 的全局缓存。 |

rdc-cli 异常终止可能在 `renderdoc/rdc-data/tmp` 留下诊断文件或临时目录；它们保持 untracked，可在确认没有 replay daemon 运行时人工清理。迁移前已经存在的 `%TEMP%\rdc-*` 不会被脚本自动删除，避免误删其他 checkout 或仍在运行的 session。

## 更新顺序

1. 在 `renderdoc/rdc-cli` 独立仓库中合并上游并维护 downstream patch。
2. 阅读目标 RenderDoc release 的 Python breaking changes，同时更新 tag 与完整 commit。
3. 完成子仓库 unit/API sync/真实 replay 测试。
4. 提交并推送子仓库 commit，确认该 commit 能从 `.gitmodules` URL 获取。
5. 在父仓库更新 gitlink、文档和项目 wrapper 测试；父仓库不提交子仓库源码 diff 或 build artifact。

downstream 补丁清单见子仓库 `RMRENDERER_PATCHES.md`。

## qrenderdoc UI extension

target-binding POC 使用官方 RenderDoc 1.45 自带的 qrenderdoc Python 3.6 runtime，与项目 rdc-cli 的 CPython 3.13 replay venv 相互隔离。安装源码副本：

日常推荐直接运行总入口；它默认同时准备 toolchain，并以可恢复 backup 方式更新 extension：

```powershell
renderdoc\setup.cmd
```

只安装 extension 的底层命令为：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass `
    -File renderdoc/qrenderdoc-extension/install.ps1
```

已有安装不会被静默覆盖。需要更新时显式增加 `-Force`，脚本会先把旧目录移动为 timestamped backup。安装后在 `Tools -> Manage Extensions` 中加载扩展，再从 `Tools -> rmRenderer RDC Debug -> Set active case...` 选择由 launcher 创建的 case。extension 不导入 rdc-cli，也不在 qrenderdoc callback 中执行 replay；它使用公开 UI API/`SaveCaptureTo` 原子维护 `captures.json` 和 `targets.json`。

## 便捷入口参数汇总

三个 `.cmd` 都可以双击零参数运行，也可以在终端传递对应 PowerShell 参数。`.cmd` 只是转发层；参数定义和路径校验位于同名 `.ps1`。

### `renderdoc\setup.cmd`

| 参数 | 必填 | 默认值 | 用途 |
|---|---|---|---|
| `-PythonExecutable` | 否 | `python` | 用于创建 CPython 3.13 x64 venv。 |
| `-ExtensionDestinationRoot` | 否 | `%APPDATA%\qrenderdoc\extensions` | qrenderdoc extensions 根目录。 |
| `-SkipToolchain` | 否 | 关闭 | 只安装 UI extension。 |
| `-SkipExtension` | 否 | 关闭 | 只准备 replay toolchain。 |
| `-NoForceExtension` | 否 | 关闭 | 默认会备份并更新已有 extension；启用后保留底层“已存在即报错”行为。 |

没有脚本参数是必填项，但 Git submodule、CPython 3.13 x64、Visual Studio toolset 和 Windows SDK 是外部前置条件。脚本不会自动执行 `git submodule update`，避免覆盖正在开发的子模块工作区。

### `renderdoc\build-rdc-debug.cmd`

| 参数 | 必填 | 默认值 | 用途 |
|---|---|---|---|
| `-Mode` | 否 | `debug` | xmake 模式；支持 `debug`、`release`。 |
| `-RenderDocDirectory` | 否 | `C:\Program Files\RenderDoc` | 包含 `renderdoc_app.h` 的官方安装目录。 |
| `-Target` | 否 | `rmRenderer` | xmake build target。 |
| `-ConfigureOnly` | 否 | 关闭 | 只执行 `xmake f ... --rdc_debug=y`，不编译。 |

### `renderdoc\capture-run.cmd`

| 参数 | 必填 | 默认值 | 用途 |
|---|---|---|---|
| 第一个位置参数 / `-CaseId` | 否 | `capture-<UTC时间戳-毫秒>` | case ID；自动值避免与已有非空 case 冲突。 |
| `-MaxCaptures` | 否 | `1` | 本次进程最多允许的 capture 数。 |
| `-CapturesOnStart` | 否 | `0` | 启动后自动 capture 数；`0` 表示用 F11。 |
| `-Executable` | 否 | `build\windows\x64\debug\rmRenderer.exe` | 被注入的程序。 |
| `-WorkingDirectory` | 否 | 项目根目录 | 目标进程 cwd；保证 `assets/...` 可读。 |
| `-Timeout` | 否 | `60` 秒 | 等待 injection launcher 返回的上限。 |
| `ApplicationArguments` | 否 | 空 | 继续传给 rmRenderer 的参数。 |

常用形式：

```powershell
# 零参数：自动 case、F11、最多一帧
renderdoc\capture-run.cmd

# 只指定 case
renderdoc\capture-run.cmd black-pixel-001

# 启动后自动采一帧
renderdoc\capture-run.cmd black-pixel-001 -CapturesOnStart 1

# 最多采三帧，覆盖 executable/workdir
renderdoc\capture-run.cmd black-pixel-001 `
    -MaxCaptures 3 `
    -Executable build\windows\x64\debug\rmRenderer.exe `
    -WorkingDirectory C:\playground\rmRenderer
```

底层 `rdc_tool.py capture-run` 仍要求显式 `--case` 和 executable，供自动化和精确复现使用；日常人工操作优先使用上述便捷入口。
