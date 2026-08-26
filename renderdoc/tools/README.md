# rmRenderer RenderDoc Wrapper

该目录是 AI rendering debugging 使用的稳定 RenderDoc 工具入口，把 `.rdc` 转换为适合 AI 和人工 diff 的结构化 JSON。它不修改 capture、不上传文件，也不依赖 renderer runtime。唯一 Replay backend 是项目维护的 rdc-cli fork。

未来的程序内 capture producer 仍与本 wrapper 分离：`renderdoc_app.h` 负责在 rmRenderer 内生成 `.rdc`，本目录负责离线 replay 与结构化导出。相关 TODO 见 [`docs/validation/renderdoc-ai-debugging.md`](../../docs/validation/renderdoc-ai-debugging.md)。

## 架构

```text
AI / diagnose-rendering-frame
    -> rdc_tool.py（项目稳定接口与 schema）
    -> rdc_cli_backend.py
    -> project rdc-cli fork / named local daemon session
    -> pinned RenderDoc 1.45 pyd + matching DLL
    -> capture summary / selected-event evidence JSON
```

rdc-cli 子仓库、隔离构建、更新顺序和完整命令见 [`renderdoc/SETUP.md`](../SETUP.md)。

## 环境要求

- 项目支持目标为 CPython 3.13 x64；Python major.minor 和架构必须与 `renderdoc.pyd` 完全一致。
- Replay runtime 固定为 RenderDoc `v1.45 / 2fc0bc04...`，`renderdoc.pyd` 与 `renderdoc.dll` 必须来自同一次构建。
- `rdc_tool.py` 只使用标准库；rdc-cli 的 click/Pillow/numpy 安装在隔离 venv。
- 官方 RenderDoc 安装和 Vulkan capture layer 保持不变；项目 runtime 只用于 replay。
- 首次 replay 某些 capture 时可能需要与 capture API 匹配的本机 GPU/驱动和 Vulkan runtime。

路径固定为 `renderdoc/.venv`、`renderdoc/runtime-v1.45-cp<ABI>-x<bits>` 与 `renderdoc/rdc-data`。AI-facing CLI 不提供 executable、runtime、data directory 或 backend override。

所有 capture、summary 输入和 JSON 输出在解析符号链接后都必须位于项目 `renderdoc/` 工作区。需要人工试验其他 rdc executable 或 runtime 时，开发者直接调用对应的 `rdc` 命令并自行验证环境；这种 human-only 操作不属于 `rdc_tool.py` 的稳定接口。

项目根目录存在用于保存 capture 的 `renderdoc/` 文件夹。Python 会把它识别为 namespace package，因此 backend 必须通过 manifest 指定的 runtime 目录优先加载并验证 native module API；不能用裸 `import renderdoc` 是否成功来判定 Replay API 已安装。

## 命令

环境检查：

```powershell
python renderdoc/tools/rdc_tool.py doctor
python renderdoc/tools/rdc_tool.py doctor --json
```

doctor 会校验 rdc executable、runtime manifest、RenderDoc commit、Python ABI，并调用 `rdc doctor --profile replay`；不会打开 capture 或修改 Vulkan layer。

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

比较通过 pass/marker、action name、flags 和 draw shape 生成 `stableKey`；不会假设成对 capture 的 Event ID 相同。

## 退出码

- `0`：成功。
- `3`：doctor 判定环境尚未 ready。
- `4`：module import、ABI、replay、schema 或文件错误。

错误不会被转换为分析结论。CLI 只向最终 artifact 写入成功报告。

## 当前限制

- `inspect` 尚未自动导出全部 texture/buffer 原始内容、Pixel History 或 shader debug trace；需要时由 AI 在同一 rdc session 工作流中提出窄查询。
- `compare` 只比较 action identity，不比较纹理内容或 descriptor 值。
- 跨 capture 的 `stableKey` 是启发式匹配；pass load-op、marker 层级或资源角色变化可能使同源 action 落入 baseline-only/candidate-only。AI 必须回到相邻 pass、shader 和资源证据复核，不能把数量差直接当成根因。
- `inspect --event` 需要重新打开并 replay capture；批量事件查询将在真实案例证明必要后再增加。
- 当前 schema 为 v1；消费者必须检查 `schemaVersion`。
