# 基础性能工具设计

## 状态

- 当前状态：Proposed
- 关联里程碑：近期目标 6
- 当前代码事实：已有稳定的 frame/pass debug labels，尚无 CPU event aggregation 或 Vulkan timestamp query。

## 目标与非目标

### 目标

- 统一记录 CPU scope 和 GPU pass duration。
- 不阻塞当前帧地读取已完成 frame 的 GPU 结果。
- 为后续优化、render validation 与 ImGui 统计面板提供可复现实验数据。

### 非目标

- 首版不实现完整 tracing、线程上下文切换、pipeline statistics、显存预算分析或 CPU/GPU calibrated timeline。
- 不用 FPS 代替 pass 级测量，不为获取结果调用 `device.waitIdle()`。

## 模块与数据

| 模块 | 职责 | 生命周期 |
|---|---|---|
| `CpuProfiler` | `steady_clock` scoped events、frame aggregation | application |
| `GpuProfiler` | query pool、timestamp slot、resolve 和 tick 转换 | Renderer/device |
| `FrameProfile` | frame number、CPU/GPU event samples、availability | ring buffer |
| `ProfileStatistics` | sliding-window mean/min/max/P95 | application/editor |

事件名复用稳定 pass debug label，例如 `Shadow.All`、`Forward.Main`、`AA.TAA`、`AA.SSAA.Downsample`、`PostProcess.ToneMapping` 和 `UI`。MSAA resolve 位于 Forward dynamic rendering 内，baseline 将其成本计入 `Forward.Main`，并在实验参数中记录实际 sample count。事件注册发生在 setup，而不是每帧动态分配字符串和 query slot。

## GPU 数据流

```text
wait current-frame fence
    -> read that frame slot's previous query results if available
    -> reset current-frame query range
    -> writeTimestamp2(pass begin/end)
    -> submit
    -> later fence completion
    -> ticks * timestampPeriod -> milliseconds
```

- 每个 in-flight frame 独立 query range 或 query pool，避免 CPU reset 仍在使用的 query。
- 使用 64-bit result 和 availability；unsupported/unavailable 是显式状态，不写成 `0 ms`。
- graphics queue 先检查 `timestampValidBits` 与 device `timestampPeriod`。
- pass duration baseline 在能够覆盖完整工作的 stage 边界写 timestamp；记录它是近似 GPU 执行区间，不解释为 Shader 单独耗时。
- query capacity 固定并在 setup 验证，溢出时跳过事件并报告一次错误。

Khronos 的 [Timestamp Queries sample](https://docs.vulkan.org/samples/latest/samples/api/timestamp_queries/README.html)（访问于 2026-07-26）说明了 `timestampPeriod`、queue support、64-bit/availability result 和延迟读取；rmRenderer 采用相同 API 契约，但绑定到现有 per-frame fence 与 pass label。

## CPU 数据流

- `ScopedCpuEvent` 构造时记录 `steady_clock::now()`，析构时提交 duration。
- 每个 thread 写自己的 frame-local event buffer；首版只有 main/render thread 时不预先设计跨线程合并。
- frame time 至少拆为 input/update、world sync、command recording、submit/present CPU cost。
- present 等待、fence 等待和资产加载需要单独命名，避免把阻塞时间误判为 renderer work。

## 输出与实验契约

每次性能记录至少保存：

- scene、output/render resolution、AA mode、MSAA sample count 或 SSAA scale、light/draw count、build type。
- GPU/driver、present mode、warm-up frame、sample frame count。
- CPU frame 与各 GPU pass 的 current/mean/min/max/P95。
- query unavailable 数量、resize/scene reload 等被排除的 frame。

## 分阶段实现与验证

1. CPU scoped timer + frame ring buffer，使用人工 sleep/debug workload 验证统计。
2. 整帧 GPU timestamp，确认单位换算与非阻塞读取。
3. pass 级固定 query slots，并与 RenderDoc event 顺序核对。
4. ImGui table/plot 和 JSON/CSV 导出。
5. 仅在确有分析需求时评估 Tracy、pipeline statistics 或 calibrated timestamps。
