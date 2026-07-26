# 渲染功能验证手册

## 验证层级

1. **接口正确性**：Shader 编译、descriptor/pipeline layout、CPU/GPU struct 对齐。
2. **Vulkan 正确性**：Validation Layer、resource lifetime、layout、barrier、queue ownership。
3. **数据正确性**：RenderDoc 中 buffer、texture、attachment 和 push constant 内容。
4. **算法正确性**：中间量、参考图、极端参数和可解析场景。
5. **稳定性**：resize、minimize、camera cut、资源重建和多帧运行。
6. **性能**：CPU frame、GPU pass time、显存、带宽和 draw/dispatch 数量。

## 每次功能修改的最低检查

- [ ] 目标、输入输出和成功标准明确。
- [ ] C++/GLSL descriptor、push constant 和 struct 同步。
- [ ] 每个 image/buffer 的生产者、消费者和所有者明确。
- [ ] 新增 sampled image 的 format、sampler、mipmap、layout 和颜色空间明确。
- [ ] Validation Layer 无新增相关错误。
- [ ] 至少一个正常场景和一个边界场景。
- [ ] 可以观察关键中间结果。
- [ ] 记录未执行的构建、运行或 GPU capture 检查。

## 视觉回归

在自动截图基础设施建立前，手工记录：

- 场景、camera transform、分辨率和关键参数。
- GPU/driver 和构建配置。
- 预期图像与允许差异。
- 发生变化的 pass/资源。

不要只依赖最终彩色输出。优先提供 normal、roughness、depth、motion、AO、shadow factor、cluster id 等 debug view。

计划中的确定性 capture、外部参考 renderer、差异图与误差指标见 `docs/validation/reference-rendering.md`。跨 renderer 比较必须先对齐线性颜色、camera、geometry、材质、灯光和采样契约。

## 性能验证

- 优化前先建立 CPU/GPU baseline。
- 以 pass timestamp 而不是总 FPS 解释 GPU 变化。
- 检查工作量是否相等，例如 draw/dispatch 数、分辨率、采样数和 light count。
- 记录 warm-up、测量帧数和同步读取是否引入 stall。
