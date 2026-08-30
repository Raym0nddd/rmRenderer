# RenderDoc AI 调试工作流

本文定义 rmRenderer 中“人提供上下文与采集材料，AI 用受控工具分析，再通过最小实验迭代”的 RenderDoc 调试规范。它是初版流程契约；在实际案例中稳定后，再实现项目侧自动采集工具。

## 目标与边界

- 单次调查的 `.rdc`、截图、导出资源、执行日志和临时报告默认不提交 Git。
- 单次调查材料统一放在已被 `.gitignore` 忽略的 `renderdoc/debug/<case-id>/` 下。
- `docs/` 只保存值得长期保留且已经验证的结论、实验方法和回归标准。
- AI 先诊断并提出最小实验；只有用户明确请求时，才将已解决案例转为长期知识。
- 初版工具以官方 RenderDoc Python API 和 `renderdoccmd` 为基础，外部 AI/MCP 项目仅作为可替换的适配层参考。

## 人与 AI 的职责

人负责固定复现条件、说明异常像素/区域和预期、提供 capture 与上下文，并执行需要重新运行程序的实验。AI 优先在单个 capture 内从目标像素逆向追踪写入事件、pass、resource、pipeline、descriptor、shader 输入和常量；只有问题确实需要对照时，才增加第二个 capture。

完整 case 目录和 capture-bound target 可以作为充分的首轮输入；一个没有 target、坐标和上下文的裸 `.rdc` 通常不够。AI 不应在证据不足时连续修改多个变量。

## 最短启动方式

当 qrenderdoc extension 已经归档 capture 并写入 `targets.json` 后，启动提示词只需要 case 目录：

```text
调试 renderdoc/debug/capture-20260830-100927-719
```

也可以显式点名 Skill，但不是必需的：

```text
$diagnose-rendering-frame renderdoc/debug/capture-20260830-100927-719
```

这两种写法默认表示：只读、单 capture 优先、自动校验 session/runtime/frame/capture/target 身份、从目标像素最后有效写入开始逆向追踪，并先返回证据、置信度和下一步最小实验。用户不需要在每次提示词中重复固定流程。

- `targets.json` 只有一个目标时自动使用；也可追加 `目标 pixel-002` 显式选择。
- 存在多个目标但未指定时，AI 只列出候选及其 expectation 并询问目标，不猜测 capture-local EID/ResourceId。
- `targets.json` 的 `expectation`、本地截图和日志作为初始问题描述；缺少额外症状文字不会阻止首轮证据收集，只有视觉意图会改变判断时才询问。
- `captures.json` 缺失时属于完整性缺口；若 target 内路径、SHA-256、capture index 与实际 `.rdc` 一致，仍可继续 capture-local 调查，但不能把未可靠匹配的 frame/camera metadata 标记为 `Verified`。
- 只有需要偏离默认行为时才补充一句，例如 `只检查 descriptor`、`目标 roi-002`、`这是 TAA 问题` 或 `继续上一轮实验`。

### Case 目录解析规则

收到上述短入口后，AI 按以下规则自行展开，不再要求用户粘贴流程：

1. 枚举 `session.json`、`runtime.json`、可选的 `captures.json`、`targets.json`、`frames/*.json`、`captures/*.rdc`、截图和日志。
2. 优先使用提示词点名的 target；否则在只有一个 target 时自动选择。多个 target 且未点名时，先询问 target ID。
3. 从 target 取得 capture 相对路径、SHA-256、capture index、EID、resource、mip/slice/sample、坐标空间、pixel/ROI 和 type cast，并与实际文件及可用 registry 交叉校验。
4. 只有通过 registry 或无歧义的 capture index/frame token 才把 frame manifest 与 `.rdc` 视为已匹配；匹配不可靠时仍可做 capture-local 分析，但 camera/runtime 配置只能标为未验证。
5. 确认 `.rdc` 可 replay，且目标 resource 和坐标在目标 EID 有效；launcher 返回成功本身不等于 capture 有效。
6. 从目标像素的 Pixel History 定位最后有效写入，排除 clear、discard、depth/stencil rejection、blend 和后续覆盖；不支持 Pixel History 时使用相邻 event 的资源状态或 subresource 导出缩小范围。
7. 检查写入事件的 pass、attachment/storage binding、pipeline、shader、draw/dispatch、viewport/scissor、depth/stencil 和 blend，再沿 shader 输入、常量、descriptor、采样/存储资源及其 producer 逆向追踪首次异常值或 broken contract。
8. 只沿已定位的资源链检查 format、mip/layer、sampler、layout、barrier、生命周期及 producer-consumer contract。单 capture 证据耗尽或某个假设明确需要对照后，才建议第二份 capture。
9. 首轮输出 case/target/capture 身份、完整性缺口、最后有效写入、当前最早异常 pass/resource、分级证据和一个最小区分实验；默认不修改代码。

## 单次调查目录

推荐结构：

```text
renderdoc/debug/<case-id>/
├── session.json
├── runtime.json
├── captures.json
├── targets.json
├── captures/
│   └── capture-0_frame*.rdc
├── frames/
│   └── capture-0.json
├── images/
│   ├── failing.png
│   └── roi.png
├── logs/
│   ├── application.log
│   └── validation.log
└── exports/
```

该目录是工作区，不是案例档案。调查结束后可以保留在本地或自行清理，但不应为了“完整记录”而提交。

`session.json` 只描述一次 launcher/runtime 会话，不保存当前 pixel/ROI。`captures.json` 是 case 内 `.rdc` 的归档索引，记录相对路径、SHA-256、capture index、加载 EID、来源，以及是否与唯一 native frame manifest 建立关联。目标必须在 capture 已登记后追加到 `targets.json`，并绑定 capture 相对路径与 SHA-256、capture index、EID、resource id/name、mip/slice/sample、显示 type cast、pixel/ROI、预期和来源。这样同一 case 可包含多个独立目标，也不会把一份 capture 的 EventId/ResourceId 误用于另一份 capture。

## 人工输入契约

最低输入：

- 一个能表达问题的 `.rdc`；不要求先制作正常/异常成对 capture；
- 对应截图及一个像素坐标，或矩形 ROI/裁剪图；两个 capture 的对照像素可以不是相同坐标；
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
  "intentionalDifference": null,
  "captures": [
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

1. **接收与校验**：读取 session/runtime/frame metadata、截图、日志和 capture，确认文件可打开，坐标使用左上角还是左下角原点，并记录最终输出尺寸。
2. **锚定像素/ROI**：在最终输出选定一个代表性像素；ROI 用于寻找稳定样本和观察邻域，不直接把整块区域都送入昂贵 shader debug。
3. **定位最后写入**：用目标像素的 Pixel History 找出有效写入事件，排除 clear、discard、depth/stencil test、blend 和后续覆盖；若格式/MSAA/RenderDoc 限制不支持 Pixel History，则改用资源快照和相邻 event 二分。
4. **逆向追踪计算链**：从最后有效写入事件读取 pipeline、attachment、descriptor、constant buffer 和 shader；必要时对该像素执行 pixel debug，沿 shader 输入、中间值、纹理采样与输出定位第一个不符合预期的值。
5. **资源与状态检查**：继续检查 producer resource 的 format、尺寸、mip/layer、layout、采样器、barrier 和 producer-consumer contract，直到找到首次异常的数据来源。
6. **可选对照**：只有单 capture 证据不足时才引入第二个 capture。人工可分别指定两个目标像素，不要求坐标相同；通过 debug label、shader、资源角色和 draw/dispatch 特征匹配事件，绝不直接匹配 Event ID/ResourceId。
7. **形成假设与最小实验**：每项标记为 `Verified`、`Likely`、`Possible`、`Rejected` 或 `Blocked`，一次只改变一个变量来区分最高优先级假设。
8. **进入下一轮**：重新运行并采集，保持 camera、scene、分辨率和其余开关稳定；AI 更新证据状态，不重复无效检查。

一般非 TAA 问题应使用 `AntiAliasingMode::None` 采集，以排除 jitter、history 和 temporal phase。只有症状本身涉及 TAA 时，才记录并控制 temporal frame index、history validity、previous matrices 和 warm-up 条件；这些字段在其他模式的 frame metadata 中明确标记为 `relevant: false`。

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
2. **当前 MVP**：[`renderdoc/tools/rdc_tool.py`](../../renderdoc/tools/rdc_tool.py) 是稳定入口；它提供 `capture-run`、`doctor`、`inspect`、selected-event evidence 和次要的 summary `compare`。`capture-registry.schema.json`、`capture-target.schema.json` 与 Python 3.6-compatible stores 保存 case 内 capture 及 capture-bound pixel/ROI；qrenderdoc POC 已支持 active case、capture load 自动归档、手动归档和 Texture Viewer picked pixel 绑定；底层 rdc-cli 的 `pixel`/`pick-pixel` 可查询任意 texture mip/slice/sample。第三方原始 JSON 会先转换为项目 schema，AI 不选择或替换 backend。详细命令、ABI 要求与限制见 [`renderdoc/tools/README.md`](../../renderdoc/tools/README.md)。
3. **环境隔离**：wrapper 源码与 rdc-cli 子仓库分别位于 `renderdoc/tools/` 和 `renderdoc/rdc-cli/`；venv、RenderDoc replay runtime、session data、build tree、capture 和调查输出位于同一 `renderdoc/` 工作区的已忽略子目录。官方 RenderDoc 与 Vulkan capture layer 保持不变。构建和子仓库维护见 [`renderdoc/SETUP.md`](../../renderdoc/SETUP.md)。
4. **稳定后**：评估 MCP/其他开源方案作为传输或工具适配层，不让其定义项目的证据模型。

## 已实现：项目 `rdc-debug` capture MVP

在本工作流经过若干真实案例并稳定之前，只记录设计要求，不实现运行时代码。

目标数据流：

```text
rdc_tool capture-run
    -> 无 UI 注入/加载 RenderDoc module
    -> rmRenderer 记录环境、配置和用户操作
    -> render thread 在确定性帧边界执行 in-application capture
    -> .rdc + session/runtime/frame JSON
    -> renderdoc/tools/rdc_tool.py 离线结构化导出
    -> AI 诊断
```

### 程序内 capture producer

`RdcDebugCaptureController` 使用官方 `renderdoc_app.h`，只负责生成 capture 和关联 metadata，不负责 replay 或 AI 分析。实现由 `RMRENDERER_ENABLE_RDC_DEBUG` 完整隔离；默认构建不 include RenderDoc header，也没有 App 参数、成员或 frame hook。

- `renderdoc_app.h` 是已加载 RenderDoc module 的控制接口，不包含 capture 实现；程序仍必须在 Vulkan 初始化前获得 `renderdoc.dll`。优先方案是由项目 launcher 调用 `renderdoccmd capture` 完成无 UI 注入，再由程序内 API 精确控制 capture 边界。
- 不静态链接 RenderDoc。启动时被动查询已加载的 `renderdoc.dll`，取得 `RENDERDOC_GetAPI`，请求一个项目明确支持的 API 版本，并记录实际 `GetAPIVersion` 结果；module/API 不可用时安全降级。
- `SetCaptureFilePathTemplate` 指向当前 `renderdoc/debug/<case-id>/captures/<case-id>`，不依赖 UI 默认临时目录。
- capture 请求来自 F11 或 `--rdc-debug-captures-on-start`，由当前单线程 App/render loop 在稳定 frame boundary 消费。controller 初始化后调用 `SetCaptureKeys(nullptr, 0)` 禁用 RenderDoc 注入层默认的 F12 capture key，避免同一程序存在绕过项目状态机的第二套键盘入口；不要把原生 capture key 重映射为 F11，否则一次按键可能触发两次 capture。状态机为 `Disabled -> Idle -> Armed -> Capturing -> Finalizing -> Idle/Error`，禁止重入和并发 capture。
- 对确定范围的单帧诊断使用 `StartFrameCapture` / `EndFrameCapture`，开始点必须早于目标帧 command recording，结束点在该帧 submit/present 完成后。`EndFrameCapture` 返回失败时不能把 capture 标记为成功。
- 当前 MVP 已固定为单 Vulkan API/单 GLFW window，因此 `StartFrameCapture`、`EndFrameCapture` 和 `DiscardFrameCapture` 使用 RenderDoc 官方支持的 `NULL, NULL` wildcard 匹配；初始化仍记录 VkInstance dispatch pointer/native HWND 并用于 `SetActiveWindow` 和诊断。未来扩展到多 device/window 时必须恢复显式且经过验证的匹配对象。
- Windows capture 子进程必须通过项目 runtime 同目录的未注册 `renderdoc.json` 设置 `ENABLE_VULKAN_RENDERDOC_CAPTURE=1` 和 `VK_IMPLICIT_LAYER_PATH`，确保 ExecuteAndInject、App API 与 Vulkan frame capturer 来自同一 `renderdoc.dll`。缺少或错误指向 manifest 时 launcher 必须直接失败，不能静默回退到系统 implicit layer。
- 使用 `GetNumCaptures` / `GetCapture` 取得 RenderDoc 实际生成的 `.rdc` 路径与时间戳，再原子更新 `case.json`；不要根据模板猜最终文件名。
- 可选使用 `SetCaptureTitle` 和 `SetCaptureFileComments` 写入 `caseId`、revision、scene 和 intentional difference，但 manifest 仍是完整元数据的唯一事实来源。
- module 不存在、API 版本不兼容或 capture 失败时，程序保持正常运行；`runtime.json` 或 frame JSON 标记为 `unavailable`/`failed` 并附带原因。
- 该功能只进入显式 debug/development 配置，不成为发布构建依赖。capture 会引入显著 CPU/GPU 开销，不得用于性能基线。

首版建议入口：

```text
rdc_tool capture-run --case <case-id> --max-captures 3 -- <rmRenderer executable and args>
```

launcher 负责注入和会话目录；程序负责确定性帧选择与 capture/frame metadata。当前不主动加载 RenderDoc DLL，也不把“成功 include header”当成 capture 能力存在。capture registry、capture-bound target registry，以及 qrenderdoc active case/自动归档/手动归档/picked-pixel POC 已实现；没有 native frameToken 关联的 capture 会显式降级为 `nativeMetadata.status = unmatched`。自动截图、ROI、日志汇集、后台 evidence job 和进程退出后的 session 收尾仍是下一阶段。

未来模式应在用户显式开启后，自动生成本流程需要的输入包：

- revision、dirty 状态、构建类型、平台、GPU/驱动、RenderDoc/程序版本；
- scene、camera、分辨率、frame index、时间、随机种子和关键渲染配置；
- 用户操作与渲染开关变化的有序记录；
- frame/pass 的稳定 debug labels，以及可关联代码与 capture 的 pass/resource 名称；
- application/Validation 日志、可选截图和 ROI 标记；
- in-application capture 的请求帧、开始/结束帧、返回状态、实际 `.rdc` 路径、RenderDoc API 版本和会话 ID；
- 符合版本化 schema 的 `case.json`，并对敏感路径和机器信息做显式控制。

当前 MVP 固定为 Windows + GLFW + Vulkan 单窗口、RenderDoc App API 1.6.0、显式 VkInstance/native HWND、不开启宏即零运行时接入。capture 期间检测到 swapchain generation 变化时会丢弃该 capture 并重新 arm，避免把重建帧当成有效诊断输入。后续需要通过真实黑像素案例验证 metadata 字段、capture 边界和多次 capture 行为，再决定是否加入截图/ROI、日志归档和跨平台支持。
