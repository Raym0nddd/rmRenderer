# NVIDIA Vulkan Dos and Don'ts

本文将 NVIDIA Technical Blog 的 [Tips and Tricks: Vulkan Dos and Don’ts](https://developer.nvidia.com/blog/vulkan-dos-donts/) 纳入 rmRenderer 的性能参考体系。它适合提出优化假设和组织 profiling 检查项，不是 Vulkan API 正确性、跨厂商行为或算法质量的权威来源。

## 来源与定位

- 作者：Nuno Subtil、Matthew Rusch、Ivan Fedorov。
- 首次发布：2019-06-06；页面注明于 2025-01-14 更新。
- 本次核对日期：2026-08-10。
- 范围：NVIDIA GPU/driver 上的 Vulkan engine architecture、work submission、pipeline、descriptor、command pool、memory、resource、barrier 和 profiling 建议。
- 版本限制：网页没有 commit 或可固定版本。每次据此开展性能优化前，应重新检查页面更新时间并记录 GPU、driver、系统和 workload。

## 建议路由

| 领域 | 可用于 rmRenderer 的检查方向 | 使用边界 |
|---|---|---|
| CPU 与提交 | 分析 command recording 是否 CPU-bound；评估并行录制、大小适中的 command buffer 和较少的 queue submit | 不能为了套用建议提前引入 task graph；提交批量与 input latency 需要同时测量 |
| Pipeline | 异步创建、pipeline cache、specialization constant、按 pipeline/state 排序 draw | 先记录创建时间、bind 次数和 shader/pipeline 数量；pipeline derivative 不作为默认优化 |
| Pipeline layout | 控制 descriptor set 与 descriptor 数量；比较 push constant、dynamic UBO/SSBO 的 per-draw 更新成本 | 必须先满足 pipeline layout compatibility、alignment、range 和 in-flight 生命周期 |
| Command pool | 按 frame-in-flight 与 recording thread 独立拥有并复用 pool/buffer | 只有多线程 recording 成为实际里程碑时才引入；pool 不能跨线程无同步共享 |
| GPU memory | 保持 suballocation，观察 memory budget，按 requirements 决定 dedicated allocation | rmRenderer 保留 VMA；不重新实现上游 allocator。BAR、memory priority 和 heap 行为按设备能力处理 |
| Image/resource | 优先 optimal tiling 与 staging upload；把 depth format 作为 capability 与性能选择 | NVIDIA 的具体 depth-format 偏好不是跨厂商规则；还需满足 format feature、采样、resolve 和 stencil 需求 |
| Barrier | 使用 Synchronization2、精确 stage/access、resource barrier，合并同一点的 barrier，并删除无意义的 read-to-read 依赖 | “更少 barrier”不能凌驾于 hazard 正确性；先证明 producer/consumer、layout、queue ownership 和 subresource 范围 |
| Debug/profiling | 保留 debug name/label；把 Validation Layer 检查与正式性能测试分开，并确认测试不是 CPU-limited | 性能结论必须来自稳定 workload、GPU timing 和明确的 CPU/GPU bottleneck，不能只比较平均 FPS |

## rmRenderer 中的使用顺序

1. Vulkan 正确性先由 Specification、Validation Layer 和 Khronos sample 建立。
2. 用固定场景记录 CPU frame、queue submit、GPU pass、pipeline creation/bind、barrier 和 memory budget baseline。
3. 从本文选择一个与已观测瓶颈直接相关的假设，每次只改变一个主要变量。
4. 在相同 GPU/driver/分辨率/场景下复测，并检查 latency、frame-time percentile、显存和画面正确性。
5. 对 NVIDIA 专属结论明确标注适用 GPU 世代；涉及跨平台设计时补充 AMD、Intel 或移动 GPU 的权威资料。

## 不应直接泛化的内容

- VkSharingMode 在 NVIDIA driver 上的成本描述不能证明其他实现也会忽略它；rmRenderer 仍应优先保持可解释的 exclusive ownership，并显式处理 queue-family transfer。
- pre-Ampere graphics/async-compute overlap 建议带有 GPU 世代前提，不能作为通用 queue orchestration 规则。
- depth format、dedicated allocation、host-visible device-local memory 和 pageable device-local memory 的收益依赖架构、驱动、OS 与资源用途。
- “减少 submit、pipeline bind 或 barrier”都是 profiling 目标，不是越少越正确；合并后仍需保证并行度、延迟和同步 contract。

后续进行 Render Graph、multi-threaded recording、async compute、pipeline cache、GPU memory budget 或基础性能工具设计时，可将本文与 [Khronos Vulkan-Samples](https://github.com/KhronosGroup/Vulkan-Samples) 的跨厂商/API 证据一起使用。
