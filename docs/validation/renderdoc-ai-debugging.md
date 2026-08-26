# RenderDoc AI 调试工作流

本文定义 rmRenderer 中“人提供上下文与采集材料，AI 用受控工具分析，再通过最小实验迭代”的 RenderDoc 调试规范。它是初版流程契约；在实际案例中稳定后，再实现项目侧自动采集工具。

## 目标与边界

- 单次调查的 `.rdc`、截图、导出资源、执行日志和临时报告默认不提交 Git。
- 单次调查材料统一放在已被 `.gitignore` 忽略的 `renderdoc/debug/<case-id>/` 下。
- `docs/` 只保存值得长期保留且已经验证的结论、实验方法和回归标准。
- AI 先诊断并提出最小实验；只有用户明确请求时，才将已解决案例转为长期知识。
- 初版工具以官方 RenderDoc Python API 和 `renderdoccmd` 为基础，外部 AI/MCP 项目仅作为可替换的适配层参考。

## 人与 AI 的职责

人负责固定复现条件、说明异常区域和预期、提供 captures 与上下文，并执行需要重新运行程序的实验。AI 负责验证 captures 是否可比、沿 pass/resource 链定位首次差异、区分证据与推测、提出最小区分实验，以及按统一格式反馈下一轮所需材料。

AI 不应把“一句话加一个 RDC”当作充分输入，也不应在证据不足时连续修改多个变量。

## 单次调查目录

推荐结构：

```text
renderdoc/debug/<case-id>/
├── case.json
├── captures/
│   ├── baseline.rdc
│   └── failing.rdc
├── images/
│   ├── baseline.png
│   ├── failing.png
│   └── roi.png
├── logs/
│   ├── application.log
│   └── validation.log
└── exports/
```

该目录是工作区，不是案例档案。调查结束后可以保留在本地或自行清理，但不应为了“完整记录”而提交。

## 人工输入契约

最低输入：

- 一个能表达问题的 `.rdc`；最好提供正常/异常成对 capture；
- 对应截图及异常区域坐标或裁剪图；
- 预期结果与实际结果；
- 可重复的操作步骤；
- 本轮唯一的有意变量。

推荐补充：commit/dirty 状态、构建配置、GPU/驱动、RenderDoc 版本、分辨率、场景、camera、时间/随机种子、渲染开关、Validation Layer 输出、相关日志和最近改动。

`case.json` 初版示例：

```json
{
  "schemaVersion": 1,
  "caseId": "sponza-gtao-dark-lines-001",
  "symptom": "GTAO 开启后墙面接缝出现显著黑线",
  "expected": "接缝附近亮度连续，不出现窄黑线",
  "region": { "image": "images/failing.png", "x": 550, "y": 30, "width": 225, "height": 380 },
  "reproduction": ["加载 Sponza", "固定 camera", "将 AO 从 None 切换到 GTAO", "捕获一帧"],
  "intentionalDifference": "ambientOcclusionMode: None -> GTAO",
  "captures": [
    { "role": "baseline", "path": "captures/baseline.rdc" },
    { "role": "failing", "path": "captures/failing.rdc" }
  ],
  "environment": {
    "revision": "<git-revision>",
    "dirty": false,
    "gpu": "<gpu>",
    "driver": "<driver>",
    "renderdoc": "<version>",
    "resolution": [816, 637]
  }
}
```

缺失字段不应阻止首轮分析，但 AI 必须指出它如何降低可比性或结论置信度。

## AI 分析流程

1. **接收与校验**：读取 manifest、截图、日志和 captures，确认文件可打开、帧对应且对照条件足够稳定。
2. **锚定异常**：用截图坐标/裁剪锁定目标区域，确认最终输出中差异真实存在。
3. **逆向追踪**：从最终输出沿 pass 和资源生产链回溯，找到第一个产生差异的 pass，而不是停在 present/composite。
4. **资源与状态检查**：检查 attachment/storage image、format、尺寸、mip/layer、descriptor、pipeline、常量、draw/dispatch、layout 和 producer-consumer contract。
5. **成对比较**：通过 debug label、shader、资源角色和 dispatch/draw 特征匹配事件；不要假设两个 capture 的 Event ID/ResourceId 相同。
6. **形成假设**：每项标记为 `Verified`、`Likely`、`Possible`、`Rejected` 或 `Blocked`，并列出支持/反对证据。
7. **最小实验**：提出一次只改变一个变量、能区分前两项假设的实验；必要时给出窄范围的诊断代码修改建议。
8. **进入下一轮**：人重新运行并采集，保持其余条件不变；AI 更新证据状态，不重复无效检查。

详细检查顺序见 `diagnose-rendering-frame` Skill 的 `references/renderdoc-capture-workflow.md`。

## 每轮反馈格式

```text
Case / Round:
可比性结论:
症状与 ROI:
当前首次差异 pass/resource:

证据:
- [Verified|Likely|Possible|Rejected|Blocked] 结论 — 依据 — 反证/缺口

候选根因（按优先级）:
1. ...

下一步最小实验:
- 改动或采集动作:
- 假设 A 预期结果:
- 假设 B 预期结果:
- 下一轮需要提交的文件:

修复方案（仅在证据足够时）:
- 最小修复:
- 备选方案与代价:

尚未验证:
```

如果工具无法读取 capture、某类资源不支持 Pixel History、缺少 shader debug 信息或成对 capture 不可比，应明确标记为 `Blocked`，并给出最小补充材料，不得包装成根因结论。

## 长期经验与回归

单次报告不进入 `docs/`。案例被解决后，仅当用户明确要求沉淀，才使用 `$curate-rendering-debug-knowledge`，并按 `docs/validation/rendering-debugging-lessons.md` 的准入标准提炼：稳定的症状指纹、已验证根因、决定性实验、修复规则和可执行回归标准。

从已解决案例转为回归时，不提交原始调查包，也不把整次 RenderDoc 操作脚本化。先从根因提取必须长期成立的 contract，再选择离根因最近、成本最低的检查层：CPU/布局断言、shader interface 检查、固定输入离屏测试、ROI/结构化截图判定，或只有前述层次无法覆盖时才采用定点 RenderDoc 检查。回归项必须经历 `Proposed -> Implemented -> Passing`，只有真实执行通过才能进入 `Passing`；具体模板和准入门槛见 [`rendering-debugging-lessons.md`](rendering-debugging-lessons.md)。

## 工具演进顺序

1. **当前**：保留人工提供 `.rdc`、截图、manifest 和日志的入口；AI 使用统一规范分析。
2. **当前 MVP**：[`renderdoc/tools/rdc_tool.py`](../../renderdoc/tools/rdc_tool.py) 是 AI 唯一依赖的稳定入口；它只通过项目 fork 的 rdc-cli local daemon 调用 RenderDoc 1.45 Replay API，提供 `doctor`、`inspect`、selected-event evidence 和 summary `compare`。第三方原始 JSON 会先转换为项目 schema，AI 不直接依赖 rdc-cli 内部格式，也不选择或替换 backend。详细命令、ABI 要求与限制见 [`renderdoc/tools/README.md`](../../renderdoc/tools/README.md)。
3. **环境隔离**：wrapper 源码与 rdc-cli 子仓库分别位于 `renderdoc/tools/` 和 `renderdoc/rdc-cli/`；venv、RenderDoc replay runtime、session data、build tree、capture 和调查输出位于同一 `renderdoc/` 工作区的已忽略子目录。官方 RenderDoc 与 Vulkan capture layer 保持不变。构建和子仓库维护见 [`renderdoc/SETUP.md`](../../renderdoc/SETUP.md)。
4. **稳定后**：评估 MCP/其他开源方案作为传输或工具适配层，不让其定义项目的证据模型。

## TODO：项目 `rdc-debug` 运行模式

在本工作流经过若干真实案例并稳定之前，只记录设计要求，不实现运行时代码。

目标数据流：

```text
rdc-debug launcher
    -> 无 UI 注入/加载 RenderDoc module
    -> rmRenderer 记录环境、配置和用户操作
    -> render thread 在确定性帧边界执行 in-application capture
    -> .rdc + screenshot + logs + case.json
    -> renderdoc/tools/rdc_tool.py 离线结构化导出
    -> AI 诊断
```

### TODO：程序内 capture producer

使用官方 `renderdoc_app.h` 增加一个可选的 `RdcDebugCaptureController`。它只负责生成 capture 和关联元数据，不负责 replay 或 AI 分析。

- `renderdoc_app.h` 是已加载 RenderDoc module 的控制接口，不包含 capture 实现；程序仍必须在 Vulkan 初始化前获得 `renderdoc.dll`。优先方案是由项目 launcher 调用 `renderdoccmd capture` 完成无 UI 注入，再由程序内 API 精确控制 capture 边界。
- 不静态链接 RenderDoc。启动时被动查询已加载的 `renderdoc.dll`，取得 `RENDERDOC_GetAPI`，请求一个项目明确支持的 API 版本，并记录实际 `GetAPIVersion` 结果；module/API 不可用时安全降级。
- `SetCaptureFilePathTemplate` 指向当前 `renderdoc/debug/<case-id>/captures/<case-id>`，不依赖 UI 默认临时目录。
- capture 请求从输入/UI 线程写入队列，由 render thread 在稳定 frame boundary 消费。建议状态机为 `Disabled -> Idle -> Armed -> Capturing -> Finalizing -> Idle/Error`，禁止重入和并发 capture。
- 对确定范围的单帧诊断使用 `StartFrameCapture` / `EndFrameCapture`，开始点必须早于目标帧 command recording，结束点在该帧 submit/present 完成后。`EndFrameCapture` 返回失败时不能把 capture 标记为成功。
- Vulkan 多 device/window 情况必须显式提供正确对象。设备参数按 `renderdoc_app.h` 的 `RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE` 规则生成，window 使用当前平台 handle；只有已证明单 API/单窗口时才允许传 `NULL`。
- 使用 `GetNumCaptures` / `GetCapture` 取得 RenderDoc 实际生成的 `.rdc` 路径与时间戳，再原子更新 `case.json`；不要根据模板猜最终文件名。
- 可选使用 `SetCaptureTitle` 和 `SetCaptureFileComments` 写入 `caseId`、revision、scene 和 intentional difference，但 manifest 仍是完整元数据的唯一事实来源。
- module 不存在、API 版本不兼容或 capture 失败时，程序保持正常运行，并继续导出 manifest/log/screenshot；`case.json.capture.status` 标记为 `unavailable` 或 `failed`，附带明确原因。
- 该功能只进入显式 debug/development 配置，不成为发布构建依赖。capture 会引入显著 CPU/GPU 开销，不得用于性能基线。

首版建议入口：

```text
rdc_tool capture-run --case <case-id> -- <rmRenderer args... --rdc-debug>
```

launcher 负责注入和会话目录；程序负责确定性帧选择与全部辅助 artifact。后续如果验证“程序主动加载 RenderDoc DLL”可靠，再考虑去除 launcher，但不能只因为 include 了 header 就假定 capture 能力存在。

未来模式应在用户显式开启后，自动生成本流程需要的输入包：

- revision、dirty 状态、构建类型、平台、GPU/驱动、RenderDoc/程序版本；
- scene、camera、分辨率、frame index、时间、随机种子和关键渲染配置；
- 用户操作与渲染开关变化的有序记录；
- frame/pass 的稳定 debug labels，以及可关联代码与 capture 的 pass/resource 名称；
- application/Validation 日志、可选截图和 ROI 标记；
- in-application capture 的请求帧、开始/结束帧、返回状态、实际 `.rdc` 路径、RenderDoc API 版本和会话 ID；
- 符合版本化 schema 的 `case.json`，并对敏感路径和机器信息做显式控制。

开始实现前必须先确定：哪些字段在真实调查中确实有用、launcher 与 DLL 加载策略、支持的 in-application API 版本、VkInstance/window 选择、跨平台/无 RenderDoc 时的行为、日志容量与生命周期、线程安全、capture 触发边界、文件最终确认方式，以及 debug 功能不进入发布构建的策略。
