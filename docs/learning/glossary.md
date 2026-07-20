# 项目术语表

- **Frame index**：当前 in-flight frame 槽位，索引 command buffer、fence 和 per-frame buffer。
- **Swapchain image index**：本次 acquire 获得的呈现图像索引，不等于 frame index。
- **Pass**：具有明确 GPU 输入、输出和同步边界的一段工作，可为 graphics、compute 或 transfer。
- **Resource owner**：对资源的创建与最终销毁负唯一责任的模块。
- **Producer/Consumer**：写入资源的 pass/操作与随后读取或覆盖它的 pass/操作。
- **Image layout**：Vulkan image subresource 的访问组织状态，必须与使用方式和同步匹配。
- **Stage/Access**：同步中限定执行阶段和内存访问类型的范围。
- **Descriptor contract**：C++ layout/write、pipeline layout 与 Shader set/binding 的共同接口。
- **std140/std430**：GLSL buffer layout 规则；必须与 C++ alignment、offset 和 array stride 一致。
- **Scene-referred HDR**：以场景光照强度表达的线性颜色，尚未 tone map 到显示设备范围。
- **IBL**：Image-Based Lighting，从环境纹理近似计算 diffuse 与 specular lighting。
- **BRDF**：描述入射光如何按视角和材质反射的函数。
- **CSM**：Cascaded Shadow Maps，将 camera frustum 分段以改善 directional shadow 分辨率。
- **Temporal history**：前一帧或更早帧保存的颜色、深度等数据，需要 reprojection 和有效性管理。
- **Render Graph/RDG**：用 pass 的资源读写声明推导顺序、barrier、lifetime 和可能的 aliasing。
- **RHI**：跨图形 API 的抽象层；本项目保持原生 Vulkan，不默认引入完整 RHI。
- **GPU-Driven**：由 GPU 生成、筛选或组织 draw work，减少 CPU submission 和状态切换。
