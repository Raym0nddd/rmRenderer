# rmRenderer qrenderdoc Extension

这是 AI RDC debug 工作流的 RenderDoc 1.45 UI POC。它维护当前会话的 active case，在 capture 加载时把 `.rdc` 归档到 case 并更新 `captures.json`；Texture Viewer 的 `rmRenderer RDC Debug -> Bind picked pixel` 会把当前 capture、EID、resource、mip/slice/sample 和 picked pixel 追加到 `targets.json`。

## 安装

推荐使用项目总入口，它会同时检查/准备 replay toolchain，并更新 extension：

```powershell
renderdoc\setup.cmd
```

只安装 extension 时使用底层脚本：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass `
    -File renderdoc/qrenderdoc-extension/install.ps1
```

如果目标目录已有同名扩展，使用 `-Force`；旧目录会被移动到带 UTC 时间戳的 backup，而不是删除。然后在 RenderDoc 的 `Tools -> Manage Extensions` 中加载 `rmRenderer RDC Debug`。

## 使用

1. 使用 `rdc_tool.py capture-run` 创建 case；extension 当前不负责创建 case。
2. 在 RenderDoc 的 `Tools -> rmRenderer RDC Debug -> Set active case...` 中选择该 case 目录。active case 仅保存在本次 qrenderdoc 会话。
3. 打开或从 Live Capture 接收 `.rdc`。`OnCaptureLoaded` 会将其保存为 `captures/capture-NNN.rdc`，并原子登记到 `captures.json`；如果 capture 已经加载，再选择 `Archive current capture` 手动归档。
4. 在 Texture Viewer 选中 texture、mip/slice/sample，并点击目标像素。
5. 从 Texture Viewer 扩展菜单选择 `Bind picked pixel`，填写预期结果并显式选择 component interpretation。

成功后 extension 通过 `capture.path + SHA-256 + captureIndex` 固化 capture 与 target。归档使用 qrenderdoc 的 `SaveCaptureTo`，不会修改源 `.rdc`；同一路径和 hash 的重复加载是幂等操作。

若归档后的 capture 能与唯一 `frames/capture-*.json` 精确匹配，`captures.json.nativeMetadata.status` 为 `matched`，并保留 frame manifest 路径。外部或 temporary capture 没有可靠的 frameToken 关联时仍可用于像素调试，但会记录为 `unmatched`；此时不能宣称 camera、配置或 native frame metadata 与该 capture 已建立关联。

## POC 边界

- RenderDoc 1.45 的公开 `TextureViewer` API 可以读取 current resource、selected subresource 和 picked location，但没有公开当前显示 type cast 的 getter，因此对话框默认 `Typeless`，需要用户确认。
- active case 必须已经包含有效 `session.json`；当前没有 case 创建/launcher UI。
- 自动归档只在已经选择 active case 后发生。未选择时，加载 capture 不产生项目文件；用户可以随后选择 case 并手动归档。
- native metadata 只接受唯一、路径精确匹配的 frame manifest；不会根据文件名、时间戳或目录顺序猜测关联。
- 当前不负责自动截图、ROI、evidence worker、AI job 或持久化 active case。
- extension 只依赖 qrenderdoc、Python 标准库和 MiniQtHelper，源码保持兼容官方 RenderDoc 1.45 Windows 包内置的 Python 3.6。
