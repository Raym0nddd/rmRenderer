# RenderDoc AI Debug Tool 构建与维护

本文是 rmRenderer AI RDC debugging tool 的新机器接入、native build、验证与 rdc-cli 子仓库维护入口。该子系统不参与 renderer 构建或运行；只有显式执行 `renderdoc/tools/rdc_tool.py` 或未来的 `rdc-debug` 模式时才使用。

rdc-cli 需要本地补丁和独立上游同步，因此保留为 Git submodule。子仓库维护自己的 branch、commit、issue 和发布节奏；父仓库只保存 URL、跟踪分支提示和已验证的 gitlink。

## rdc-cli

| 项目 | 值 |
|---|---|
| 父仓库路径 | `renderdoc/rdc-cli/` |
| 当前源码 remote | `https://github.com/Raym0nddd/rdc-cli.git` |
| 项目分支 | `rmrenderer-v1.45-replay` |
| 用途 | 为 AI rendering debugging 提供 RenderDoc Replay API 的 CLI/daemon 封装 |
| RenderDoc | `v1.45`，commit `2fc0bc04cb95499635f63986a55bc6f67849dd9f` |
| 运行模式 | local replay；capture 继续使用官方 RenderDoc 安装 |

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

powershell -NoProfile -ExecutionPolicy Bypass `
    -File renderdoc/tools/setup.ps1
```

`setup.ps1` 会验证 CPython 3.13 x64、创建隔离 venv、安装项目 rdc-cli fork、构建/复用固定的 RenderDoc 1.45 native runtime，并运行项目 doctor。它不会传 `--register-vulkan-layer`。如需逐步执行或定位环境错误，等价命令如下：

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
```

最后一条应报告 `ready: true`、RenderDoc `1.45`、manifest 匹配 Python `3.13 x64`。无需设置全局 `PYTHONPATH`、替换官方 RenderDoc 安装或注册新的 Vulkan layer。用项目 capture 做一次真实 smoke test：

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

正常项目构建不得传 `--register-vulkan-layer`。Replay runtime 通过进程级 `RENDERDOC_PYTHON_PATH` 使用，不替换 `C:\Program Files\RenderDoc` 中的官方 DLL。

Windows 构建要求：与目标 Python ABI/架构一致的 CPython、Git、Visual Studio 2022 C++ v143 toolset 和 Windows SDK。构建脚本把 Python headers/import library/DLL 复制到 build-local staging，不修改 Python 安装目录；生成的 runtime manifest 用于拒绝 RenderDoc commit、Python ABI 或架构不匹配的缓存。

验证：

```powershell
$env:RENDERDOC_PYTHON_PATH = (Resolve-Path renderdoc/runtime-v1.45-cp313-x64)
$env:RDC_DATA_DIR = (Resolve-Path renderdoc/rdc-data)
& renderdoc/.venv/Scripts/rdc.exe doctor --profile replay
& renderdoc/.venv/Scripts/python.exe renderdoc/tools/rdc_tool.py doctor
```

当前工作站已验证 CPython 3.13 x64 + RenderDoc 1.45：native build、`doctor --profile replay`、官方 fixture replay、rmRenderer GTAO on/off capture replay 均成功，且构建前后没有新增 Vulkan implicit-layer registry 项。这个结论只说明 replay toolchain 可用，不替代目标机器自己的 `doctor` 与真实 capture smoke test。

## 更新顺序

1. 在 `renderdoc/rdc-cli` 独立仓库中合并上游并维护 downstream patch。
2. 阅读目标 RenderDoc release 的 Python breaking changes，同时更新 tag 与完整 commit。
3. 完成子仓库 unit/API sync/真实 replay 测试。
4. 提交并推送子仓库 commit，确认该 commit 能从 `.gitmodules` URL 获取。
5. 在父仓库更新 gitlink、文档和项目 wrapper 测试；父仓库不提交子仓库源码 diff 或 build artifact。

downstream 补丁清单见子仓库 `RMRENDERER_PATCHES.md`。
