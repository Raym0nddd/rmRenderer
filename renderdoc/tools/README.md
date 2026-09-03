# rmRenderer RenderDoc Wrapper

该目录是 AI rendering debugging 使用的稳定 RenderDoc 工具入口：`capture-run` 启动可控采集会话，`inspect` 把 `.rdc` 转换为结构化 JSON。工具不上传文件；唯一 capture/replay backend 是项目维护的 rdc-cli fork。

程序内 `RdcDebugCaptureController` 仍与 replay wrapper 分离：前者只在显式宏开启时通过 `renderdoc_app.h` 控制帧边界并写 metadata，后者负责注入启动、离线 replay 与结构化导出。完整流程见 [`docs/validation/renderdoc-ai-debugging.md`](../../docs/validation/renderdoc-ai-debugging.md)。

## 架构

```text
AI / diagnose-rendering-frame
    -> rdc_tool.py capture-run
    -> rdc-cli capture --trigger
    -> macro-enabled rmRenderer / RdcDebugCaptureController
    -> .rdc + runtime/frame JSON
    -> rdc_tool.py inspect（项目稳定 replay 接口与 schema）
    -> rdc_cli_backend.py
    -> project rdc-cli fork / named local daemon session
    -> pinned RenderDoc 1.45 pyd + matching DLL
    -> capture summary / selected-event evidence JSON

qrenderdoc Texture Viewer
    -> Set active case
    -> OnCaptureLoaded / Archive current capture
    -> SaveCaptureTo captures/capture-NNN.rdc
    -> captures.json (hash + capture index + native metadata status)
    -> Bind picked pixel
    -> capture/EID/resource/subresource/pixel snapshot
    -> targets.json
```

rdc-cli 子仓库、隔离构建、更新顺序和完整命令见 [`renderdoc/SETUP.md`](../SETUP.md)。

## 环境要求

- 项目支持目标为 CPython 3.13 x64；Python major.minor 和架构必须与 `renderdoc.pyd` 完全一致。
- Replay runtime 固定为 RenderDoc `v1.45 / 2fc0bc04...`，`renderdoc.pyd` 与 `renderdoc.dll` 必须来自同一次构建。
- `rdc_tool.py` 只使用标准库；rdc-cli 的 click/Pillow/numpy 安装在隔离 venv。
- 官方 RenderDoc 安装和 Vulkan capture layer 保持不变；项目 runtime 只用于 replay。
- 首次 replay 某些 capture 时可能需要与 capture API 匹配的本机 GPU/驱动和 Vulkan runtime。

路径固定为 `renderdoc/.venv`、`renderdoc/runtime-v1.45-cp<ABI>-x<bits>` 与 `renderdoc/rdc-data`。`rdc-data` 包含 replay sessions、remote/target state 和 daemon 临时数据；父 wrapper 显式设置该路径，项目 editable venv 中的直接 `rdc` 调用也默认解析到这里。AI-facing CLI 不提供 executable、runtime、data directory 或 backend override；开发者显式设置的 `RDC_DATA_DIR` 仍然优先。项目外存储审计见 [`renderdoc/SETUP.md`](../SETUP.md#数据与缓存边界)。

所有 capture、summary 输入和 JSON 输出在解析符号链接后都必须位于项目 `renderdoc/` 工作区。需要人工试验其他 rdc executable 或 runtime 时，开发者直接调用对应的 `rdc` 命令并自行验证环境；这种 human-only 操作不属于 `rdc_tool.py` 的稳定接口。

项目根目录存在用于保存 capture 的 `renderdoc/` 文件夹。Python 会把它识别为 namespace package，因此 backend 必须通过 manifest 指定的 runtime 目录优先加载并验证 native module API；不能用裸 `import renderdoc` 是否成功来判定 Replay API 已安装。

## 命令

日常人工 capture 优先使用零/少参数入口：

```powershell
renderdoc\capture-run.cmd
renderdoc\capture-run.cmd black-pixel-001
renderdoc\capture-run.cmd black-pixel-001 -CapturesOnStart 1
```

默认值为：自动生成唯一 case、`MaxCaptures=1`、`CapturesOnStart=0`、项目根目录作为 working directory，以及 `build/windows/x64/debug/rmRenderer.exe`。完整参数表见 [`renderdoc/SETUP.md`](../SETUP.md)。

构建可采集的 debug executable（正常构建不启用该能力）：

```powershell
$env:RENDERDOC_DIR = "C:\Program Files\RenderDoc" # 可省略，Windows 默认值即此路径
xmake f -m debug --rdc_debug=y
xmake build
```

手动用 F11 采集，最多三帧。RDC debug 构建会禁用 RenderDoc 注入层默认的 F12 capture key，避免绕过项目 controller 或产生重复 capture：

```powershell
python renderdoc/tools/rdc_tool.py capture-run `
    --case black-pixel-001 `
    --max-captures 3 `
    --workdir . `
    -- build/windows/x64/debug/rmRenderer.exe
```

无需按键、启动后自动采一帧：

```powershell
python renderdoc/tools/rdc_tool.py capture-run `
    --case black-pixel-001 `
    --captures-on-start 1 `
    -- build/windows/x64/debug/rmRenderer.exe
```

launcher 会创建 `renderdoc/debug/<case-id>/session.json` 并通过 RenderDoc 注入启动程序。working directory 默认固定为项目根目录，也可用 `--workdir` 覆盖；该路径会传入 rdc-cli 和 RenderDoc `ExecuteAndInject`，而不只作为 wrapper 自身的 cwd。Windows launcher 会验证项目 runtime 的 `renderdoc.json` 必须指向同目录 `renderdoc.dll`，并仅对子进程设置 Vulkan implicit-layer 环境，防止 App API 与 Vulkan frame capturer 分属两份 DLL。controller 写入 `runtime.json`、`captures/capture-*_frame*.rdc` 和 `frames/capture-*.json`；实际 `.rdc` 文件名来自 `GetCapture`，不能按模板猜测。case id 只允许 1～64 个 ASCII 字母、数字、`.`、`_`、`-`，已有非空 session 不会被覆盖。

launcher 与目标程序继承的 stdout/stderr 使用普通日志文件而不是 JSON pipe，分别保存为 `logs/launcher.stdout.log` 和 `logs/launcher.stderr.log`；机器结果独立写入 `logs/launcher.result.json`。因此应用日志不会污染 capture launch 结果，也不会让长时间运行的 GUI 因持有 stdout pipe 而阻塞 launcher 返回。

pixel/ROI 不属于运行级 session 参数。capture 生成并在 RenderDoc 中打开后，extension 先把 `.rdc` 归档并通过 `capture-registry.schema.json` 原子维护 `captures.json`，再把 `capture path + SHA-256 + capture index + EID + resource id/name + mip/slice/sample + pixel/ROI + type cast + expectation` 追加到同一 case 的 `targets.json`。目标文件遵循 `capture-target.schema.json`；坐标空间固定为 `renderdoc-texture-pixel`。

当前 qrenderdoc POC 已提供 capture 归档和 picked pixel 入口。先用 `Tools -> rmRenderer RDC Debug -> Set active case...` 选择已有 case；此后的 `OnCaptureLoaded` 会自动保存/登记 capture，也可对已经加载的 capture 执行 `Archive current capture`。native frame metadata 无唯一精确匹配时会显式标记为 `unmatched`，但已登记 capture 仍可绑定 target。RenderDoc 1.45 没有公开当前 display type cast getter，因此绑定对话框要求显式确认该字段。详见 [`qrenderdoc-extension/README.md`](../qrenderdoc-extension/README.md)。

完成 capture 归档和 target 绑定后，启动 AI 调查无需粘贴固定排查流程，最短写法是：

```text
调试 renderdoc/debug/<case-id>
```

`diagnose-rendering-frame` 会自动读取 case manifests，并在只有一个 target 时直接开始只读、单 capture 调查。多个 target 时只需额外指定 `目标 pixel-002`；详细默认行为见 [`docs/validation/renderdoc-ai-debugging.md`](../../docs/validation/renderdoc-ai-debugging.md)。

`capture-run` 不等待 GUI 程序退出。`runtime.json` 的 `ready/capturing/failed/unavailable/stopped` 状态才是程序内 API 是否真的可用的证据；仅有 `session.json.status = launched` 只说明注入启动成功。

环境检查：

```powershell
python renderdoc/tools/rdc_tool.py doctor
python renderdoc/tools/rdc_tool.py doctor --json
```

doctor 会校验 rdc executable、runtime manifest、RenderDoc commit、Python ABI，并调用 `rdc doctor --profile replay`；不会打开 capture 或修改 Vulkan layer。

底层 rdc-cli 的 pixel 查询既可沿用当前 event 的 color target，也可明确指定任意 texture subresource：

```powershell
rdc pixel 550 30 120 --resource-id 43 --mip 0 --slice 0 --sample 0 --type-cast UNorm --json
rdc pick-pixel 550 30 120 --resource-id 43 --mip 0 --slice 0 --sample 0 --type-cast UNorm --json
```

`--target` 与 `--resource-id` 互斥；省略两者时兼容旧行为，读取 color target 0。资源 ID、EID 和坐标都是 capture-local 数据，必须来自同一份 `.rdc`，不能跨 capture 复用。

导出 capture 总览：

```powershell
python renderdoc/tools/rdc_tool.py inspect renderdoc/captures/gtao_off.rdc `
    --output renderdoc/debug/sponza-gtao/exports/gtao_off.summary.json `
    --pretty
```

总览包含：API properties、frame info、扁平 action tree、debug messages，以及带 texture/buffer 尺寸、格式和大小元数据的 resource rows。Event ID/ResourceId 被明确视为 capture-local 证据。

在已知 event 上补充 pipeline 证据：

```powershell
python renderdoc/tools/rdc_tool.py inspect renderdoc/captures/gtao_on.rdc `
    --event 1234 `
    --output renderdoc/debug/sponza-gtao/exports/gtao_on.e1234.json `
    --pretty
```

selected event 聚合 event、pipeline、bindings、实际使用 descriptors 和 shader stage 信息。可选查询失败会写入 `queryErrors`，不会伪造成分析结论。

比较两个已导出的总览：

```powershell
python renderdoc/tools/rdc_tool.py compare `
    renderdoc/debug/sponza-gtao/exports/gtao_off.summary.json `
    renderdoc/debug/sponza-gtao/exports/gtao_on.summary.json `
    --output renderdoc/debug/sponza-gtao/exports/comparison.json `
    --pretty
```

比较通过 logical marker、action name/type 和结构化 draw shape/offsets 生成 `stableKey`；render-pass load/store label 和 capture-local Event ID 不参与匹配。

## 退出码

- `0`：成功。
- `3`：doctor 判定环境尚未 ready。
- `4`：module import、ABI、replay、schema 或文件错误。

错误不会被转换为分析结论。CLI 只向最终 artifact 写入成功报告。

## 当前限制

- `RdcDebugCaptureController` 当前只支持 Windows/GLFW/Vulkan 单窗口路径；不主动加载 DLL，必须由 `capture-run` 注入。
- 当前 producer 输出 camera、矩阵、swapchain、AA/AO 和按需 temporal metadata；截图、Validation/application 日志汇集和 ROI manifest 仍由后续里程碑补充。
- qrenderdoc POC 已支持 active case、temporary/外部 capture 自动或手动归档以及 picked pixel 绑定；ROI 两点选择、截图、后台 evidence job 和状态面板尚未实现。
- 非 TAA 调查默认保持 `AntiAliasingMode::None`。只有问题本身涉及 TAA 时，才把 jitter/history/temporal phase 当作控制变量。
- `inspect` 尚未自动导出全部 texture/buffer 原始内容、Pixel History 或 shader debug trace；需要时由 AI 在同一 rdc session 工作流中提出窄查询。
- `compare` 只比较 action identity，不比较纹理内容或 descriptor 值。
- 跨 capture 的 `stableKey` 是启发式匹配；logical marker、action name/type、draw shape/offsets 或资源角色变化仍可能使同源 action 落入 baseline-only/candidate-only。AI 必须回到相邻 pass、shader 和资源证据复核，不能把数量差直接当成根因。
- `inspect --event` 需要重新打开并 replay capture；批量事件查询将在真实案例证明必要后再增加。
- 当前 schema 为 v1；消费者必须检查 `schemaVersion`。
