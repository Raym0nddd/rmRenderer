# RenderDoc 与画面问题检查顺序

## Capture 前

- 确保问题可稳定复现。
- 固定 camera、分辨率、场景和算法参数。
- 开启 Validation Layer 和 Vulkan debug names/labels。
- 记录正常版本或正常 pass 的对照结果。

## Event 检查

1. 找到第一个输出开始异常的 pass，而不是只看最终 present。
2. 检查 attachment format、尺寸、mip、layer 和 load/store/clear。
3. 检查 pipeline、Shader module、dynamic state、depth/cull/blend。
4. 检查 descriptor set/binding、array element 和实际资源 view。
5. 检查 vertex/index buffer、push constant 和 draw arguments。
6. 检查输入 texture/buffer 内容是否在 pass 前已经异常。
7. 对照 barrier history，确认 layout、stage/access 和 subresource。

## Shader 数据调试

- 将复杂输出拆成单个中间量，例如 world normal、NdotL、roughness、shadow UV/depth。
- 用稳定的 false-color 范围显示负值、NaN、越界和无效 history。
- 分别关闭 direct light、IBL、normal map、shadow 和 tone mapping，缩小影响范围。
- 对坐标问题显示轴向颜色或重建 position。

## 常见症状

| 症状 | 优先检查 |
|---|---|
| 全黑 | attachment、descriptor、Shader early return、exposure/gamma |
| 闪烁 | in-flight overwrite、未初始化数据、history invalidation、race |
| 阴影漂移/断层 | light matrices、cascade split、bias、坐标空间 |
| 纹理颜色错误 | sRGB/linear format、sampler、UV、material index |
| 边缘 halo | depth/normal discontinuity、blur/upsample、reprojection |
| resize 后崩溃 | swapchain callback、旧 view/descriptor、extent-dependent resource |

复杂诊断流程使用 `diagnose-rendering-frame` Skill。

涉及 `.rdc` 成对分析、输入清单和人机迭代时，使用 [RenderDoc AI 调试工作流](renderdoc-ai-debugging.md)。已解决案例的长期沉淀遵循 [渲染调试经验沉淀](rendering-debugging-lessons.md)。
