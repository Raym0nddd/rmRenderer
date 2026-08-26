# AI-Assisted Vulkan 开发基础设施设计

## 状态

- 当前状态：In Progress（RenderDoc structured exporter MVP 已实现）
- 定位：横向开发/验证基础设施，不是 renderer runtime 功能。
- 必须参考：[Khronos Vulkan Tutorial 总参考](../references/khronos-vulkan-tutorial.md) 中的 “AI-Assisted Vulkan Development”，特别是 “AI + RenderDoc Integration”、“Vulkan Registry & GPUInfo MCP”、“Agentic Automation & Performance Audits”。

## 目标与非目标

### 目标

- 把 Validation Layer、RenderDoc、GFXReconstruct、shader/build log 和设备能力转换为可追溯的结构化诊断输入。
- 让 AI/MCP 能从 vk.xml、当前项目源码和明确的 GPU capability snapshot 查证事实，而不是依赖模型记忆猜测。
- 为 capture audit、VUID 定位、shader/interface 对照、冗余 state/barrier 初筛和 CI 失败归因建立可重复流程。
- 所有结论保留来源、工具版本、capture/build revision 与人工复核状态。

### 非目标

- AI 不进入游戏/renderer runtime，不参与每帧决策，也不成为运行时依赖。
- 首版不允许 agent 自动修改代码、自动提交、自动合并或操作远端 CI。
- 不把模型输出当作 Vulkan 正确性证据；VUID、Specification、capture state、源码和可复现实验才是证据。
- 不把未经验证的 GPUInfo 社区数据当作项目 capability baseline。

## 数据流与职责

~~~text
rmRenderer revision + deterministic scene
    -> Validation / shader compiler / build logs
    -> RenderDoc capture or GFXReconstruct trace
    -> StructuredArtifactExporter
        -> draw/pass/resource/pipeline state
        -> VUID and source-location index
        -> GPU capability snapshot
    -> read-only MCP / AI analysis
    -> AnalysisReport (claims + evidence + confidence)
    -> human review
    -> normal design / diagnose / code-review workflow
~~~

| 模块 | 职责 | 约束 |
|---|---|---|
| CaptureManifest | 记录 git revision、scene、camera、resolution、GPU/driver、tool version、feature flags | capture 与 manifest 必须同版本 |
| InApplicationCaptureProducer | 通过 `renderdoc_app.h` 在 render thread 的确定性帧边界生成 `.rdc` 并回填实际路径 | 可选 debug 组件；依赖已注入/加载的 RenderDoc module，不进入发布构建 |
| StructuredArtifactExporter | 将 capture/log 转为 JSON/Markdown 等可 diff 数据 | 保留 event/resource ID；不只导出截图 |
| VulkanRegistryProvider | 查询固定版本 vk.xml、VUID、struct/enum/extension 关系 | 返回来源版本和原始定位 |
| DeviceCapabilityProvider | 保存实际 vkGetPhysicalDevice* 结果；可辅以 GPUInfo 调研 | 运行设备快照优先于网页聚合值 |
| ReadOnlyAnalysisTools | 精确查询 pass/draw、descriptor、pipeline、barrier 与资源状态 | 默认只读、参数有 schema、限制路径范围 |
| AnalysisReport | 把诊断假设与证据绑定 | 每条结论标注 verified/inference/unverified |

## AI + RenderDoc 契约

- capture 先由确定性测试场景和明确 revision 产生；AI 不从一张最终截图推断完整 GPU 状态。
- 优先导出 pass/event tree、pipeline state、descriptor binding、resource history、image format/layout、buffer offset/range 和 shader reflection。
- 查询必须具体，例如“某 pass 的某 draw 为何采样为黑”，并返回 event ID、binding、资源和源码位置。
- AI 可以提出 sampler LOD、descriptor、depth/cull state、重复 bind 或过宽 barrier 等候选原因；最终由 RenderDoc 状态、Validation、代码和复现共同确认。
- .rdc、trace、shader 与资产可能含敏感内容；上传到外部模型前必须由用户明确授权。默认只使用本地工具和文本化的最小必要片段。
- 教程中出现的 renderdoccmd/rdc-cli 命令和输出能力必须按安装版本实测，不能假设所有 RenderDoc 发行版都提供相同 CLI。

## Advanced MCP 契约

- 工具应窄而可组合，例如 lookup_registry_symbol、lookup_vuid、get_device_limit、list_capture_events、get_pipeline_state；不暴露任意 shell。
- 每个返回值包含 provider、source revision/date、query 参数和错误状态，避免把缓存或模拟结果误当实时事实。
- Vulkan Registry 使用项目固定的 vk.xml snapshot，并允许显式查询在线最新版本；两者不一致时报告差异。
- capability 设计先读取项目实际设备快照；GPUInfo 只用于规划目标硬件范围，并记录具体 report，而不是用设备系列名称猜上限。
- 任何写代码、跑昂贵测试、上传 capture、创建分支或发外部消息的动作仍经过正常授权；MCP 本身不扩大权限。

## 分阶段实现与验证

1. 定义 CaptureManifest 与 AnalysisReport schema，保存一份 Validation 日志和一份 RenderDoc capture 的人工基线。
2. 建立只读的 capture/log exporter；用已知 descriptor、depth state 和 shader-interface 故障验证能定位到准确 event/binding。
3. 建立固定 vk.xml/VUID 查询与本机 capability snapshot；为 extension、limit 和 feature chain 写可重复查询。
4. 接入只读 MCP 工具，验证无网络、数据缺失、版本冲突和工具失败时能显式降级。
5. 在 CI 中只生成诊断报告和 artifact，不自动修复；人工统计 false positive、漏报与诊断耗时后再决定是否扩展。
6. 最后评估 barrier/state 性能 audit；所有优化建议必须由 timestamp、RenderDoc 或厂商 profiler 复测。

### 当前实现

- [`renderdoc/tools/rdc_tool.py`](../../renderdoc/tools/rdc_tool.py)：AI 使用的稳定只读 CLI，提供环境诊断、capture summary、selected-event evidence 和成对 summary 比较。
- [`renderdoc/tools/rdc_cli_backend.py`](../../renderdoc/tools/rdc_cli_backend.py)：在隔离环境中管理 rdc-cli named local session，把第三方查询结果转换为项目 schema。
- [`renderdoc/rdc-cli`](../../renderdoc/rdc-cli)：独立维护的 fork，固定 RenderDoc 1.45 Replay runtime，封装 action/resource/pipeline/descriptor/texture 等查询；父仓库只保存 submodule gitlink。
- [`renderdoc/tools/capture-summary.schema.json`](../../renderdoc/tools/capture-summary.schema.json)：v1 输出的最低结构契约。
- 已记录 `renderdoc_app.h` 程序内 capture producer 与无 UI launcher 的设计 TODO，详见 [`docs/validation/renderdoc-ai-debugging.md`](../validation/renderdoc-ai-debugging.md)；尚未修改 renderer runtime。
- 当前尚未实现 in-application capture producer、Vulkan Registry/VUID provider、device capability snapshot、MCP server、纹理/缓冲区原始导出、Pixel History 和自动回归集成。

## 验收与风险

- 同一 capture 和同一查询产生结构稳定、可追溯的结果。
- 报告中的事实可以回到 VUID、registry 节点、capture event 或源码行；推断与事实分开。
- 工具无权读取项目范围外的文件或上传 artifact；secret 不写入日志。
- AI 缺席、服务离线或结论错误时，现有手工 Validation/RenderDoc 工作流仍完整可用。
- 最大风险是 hallucination、过度授权、capture 数据泄露、工具版本漂移和把性能启发式误当正确性规则。

## 外部依据

- [AI-Assisted Vulkan Development](https://docs.vulkan.org/tutorial/latest/AI_Assisted_Vulkan/introduction.html)。
- [AI + RenderDoc Integration](https://docs.vulkan.org/tutorial/latest/AI_Assisted_Vulkan/06_debugging/03_renderdoc_ai_integration.html)。
- [Vulkan Registry & GPUInfo MCP](https://docs.vulkan.org/tutorial/latest/AI_Assisted_Vulkan/07_advanced_mcp/02_vulkan_registry_mcp.html)。
- [Agentic Automation & Performance Audits](https://docs.vulkan.org/tutorial/latest/AI_Assisted_Vulkan/07_advanced_mcp/03_agentic_automation_qa.html)。
- [固定版本教程源码](https://github.com/KhronosGroup/Vulkan-Tutorial/tree/e8c3ba2ec309219a61f39a0eb5d32fc565eb233e/en/AI_Assisted_Vulkan)，访问于 2026-08-10。该课程没有与 Simple Engine/Advanced glTF 等价的完整附件实现，示例命令与代码需独立验证。
