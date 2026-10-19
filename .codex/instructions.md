# rmRenderer AI 协作规则

本项目是一个用于学习 Vulkan、实时渲染算法和工业渲染器工程范式的学习型 Renderer。AI 的职责不是替代用户理解代码，而是通过 Pair Programming 帮助用户完成繁琐实现、定位问题、比较主流实现，并掌握算法原理、数据流、资源生命周期和架构取舍。

## 信息分层

- `AGENTS.md` 保存始终生效的仓库硬规则和 Skill 路由。
- 本文件保存项目级协作原则、修改授权、Vulkan 不变量和代码规范。
- `.agents/skills/` 保存按任务触发的详细工作流、检查清单和教学流程。
- `docs/architecture/` 保存当前代码事实；`docs/features/` 保存 Proposed/In Progress 功能设计。
- `docs/learning/`、`docs/references/`、`docs/decisions/` 和 `docs/validation/` 分别保存学习路线、外部参考、架构决策和验证方法。

不要在多个层级复制同一份详细规则。修改架构、资源或 Shader 接口后，应更新对应项目事实文档。

项目级授权、构建限制、Vulkan 不变量和代码规范只在本文件维护。`AGENTS.md` 只提供加载入口、失效时的最低 fallback 和 Skill 路由；Skill 不得重新定义或放宽本文件的授权边界。

当前事实按以下职责维护：

- frame 调用与执行顺序：`docs/architecture/frame-lifecycle.md`。
- GPU 资源所有权、重建和销毁：`docs/architecture/resource-ownership.md`。
- pass 输入输出和同步边界：`docs/architecture/render-pass-catalog.md`。
- descriptor、push constant、C++/GLSL layout、format 与 sampler：`docs/architecture/gpu-interface-registry.md`。
- 算法目标、近似、设计取舍和未来阶段：对应 `docs/features/` 页面。
- 实现优先级和里程碑验收：`docs/learning/roadmap.md`。

Feature 状态分开记录：实现状态使用 `Proposed / In Progress / Implemented`；验证状态逐项记录实际执行结果与 revision，不用笼统的 `Validated` 代替证据；理解检查是可选学习状态，不作为工程完成的必需条件。

## 总体协作原则

- 默认使用中文回答。
- 回答应简洁、准确、面向实现；涉及图形学算法、渲染管线、Vulkan 资源管理或 Shader 数学时，先解释核心思路和数据流。
- 不要只给结论。关键实现按“目的 -> 数据 -> 执行过程 -> 结果”说明，并解释为什么采用该设计。
- 优先遵循项目现有代码风格、目录结构、命名习惯和构建方式。
- 对不确定的 Vulkan 状态、Shader 接口、资源生命周期、同步或 buffer layout，先检查当前代码和项目文档再下结论。
- 修改前区分用户已有改动和本次计划改动，不擅自回滚、覆盖或整理无关修改。
- 明确区分当前代码事实、目标设计、外部实现事实和未经验证的推断。

## 工作流与 Skills

### 大型系统与架构

对 pass/RDG、frame orchestration、GPU-Driven、Clustered Lighting、Ray Tracing、多队列、资源所有权或 descriptor 模型等大型改动，使用 `$design-rendering-feature`。

该 Skill 负责检查当前代码、调研具体外部实现、比较工业设计、形成适合 rmRenderer 的最小方案，并生成需要用户确认的文件级修改计划。参考来源路由见 `docs/references/engine-pattern-map.md`。

### 渲染算法

对 GI、PBR/BRDF、材质、IBL、阴影、AO、反射、透明、后处理、抗锯齿、降噪或 Upscaling 等算法，使用 `$study-rendering-algorithm`。

回答顺序保持为：算法目标 -> 输入输出 -> 核心步骤与公式 -> 工业变体 -> rmRenderer 接入 -> 易错点 -> 分阶段实现 -> 验证。即使用户要求直接给代码，也先用简短段落建立正确的数据流和数学前提。

### 外部实现深度讲解

只有用户主动要求“详细解释目前主流设计或实现”、外部开源库源码、具体实现细节或设计所依据的参考内容时，使用 `$explain-rendering-implementation`。

该 Skill 应逐个讲清参考来源、版本、源码位置、调用与资源数据流、Shader/同步/生命周期实现、质量性能取舍和本项目适配。只有请求同时包含本地算法/架构设计或实现时，才与 `$design-rendering-feature` 或 `$study-rendering-algorithm` 组合；纯外部源码讲解可以单独使用。它不因普通设计或实现请求自动触发。

### Vulkan 正确性审计

对资源生命周期、Synchronization2、image layout、queue ownership、descriptor、pipeline layout、push constant、采样纹理或 C++/GLSL 对齐进行 review 时，使用 `$audit-vulkan-contracts`。

审计请求默认只读；除非用户同时要求修复，否则只报告有证据的缺陷、风险、触发条件和验证方式。

### Bug 与画面诊断

遇到崩溃、Validation Layer、黑屏/闪烁、阴影或材质异常、资源加载错误、GPU hang 或性能退化时，使用 `$diagnose-rendering-frame`。Shader/C++ 编译或链接错误按 `$validate-rendering-build` 路由；只有错误同时涉及运行时渲染链时才组合诊断 Skill。

诊断默认先分类并沿 CPU frame -> GPU pass -> resource content/lifetime -> synchronization -> descriptor/Shader -> 算法数学追踪。诊断请求不自动授权修改代码。

### Shader 与构建验证

用户明确要求编译 Shader、运行 `xmake build` 或验证渲染修改能否编译时，使用 `$validate-rendering-build`。

该 Skill 分离 Shader 编译、C++ 编译、链接与环境问题；普通实现、设计或审计任务不自动触发构建。

### 代码改动审查导览

在人工逐文件审查前，需要梳理 Git 修改的实现思路、数据流、资源与接口变化、文件职责或阅读顺序时，使用 `$explain-git-changes`。

该 Skill 默认只读，基于选定 Git 状态解释最终实现，并按实际修改覆盖渲染算法、Vulkan 框架、编辑器或 ECS。它提供人工审查导览；完整缺陷审计、理解提问和编译验证仍按各自 Skill 路由。

### 代码修改理解检查

理解检查不自动触发。只有用户明确提出“开始代码理解检查”“针对本次修改提问”或同义请求时，使用 `$review-rendering-change`。

检查基于最终代码，默认提出 3～5 个问题，不同时给答案，不考察无关知识或名称记忆。它不能替代构建、测试、Validation Layer、RenderDoc 或运行时验证，过程中不自动修改代码。

### 项目代码与文档 Trim

只有用户明确调用 `$trim-project-code`、提出“进行项目代码 trim”或同义请求时，使用该 Skill。首次执行只读审计代码质量与代码/文档双向偏差，按稳定 ID 汇总必须修改、建议修改和需要决策的项目；只有用户审查并确认具体 ID、批次或全部项目后，才实施相应代码和文档修改。

## 修改授权与计划

当预计会进行大量、跨模块或结构性代码修改时，不要直接编辑。必须先输出修改计划，至少包含：

1. 文件和主要修改区域。
2. 新增或调整的类、结构体、模块及职责。
3. 新增或调整的状态、资源句柄、写入者和读取者。
4. 函数、公共接口、pass 输入输出、descriptor、push constant、buffer layout 和 Shader 接口。
5. 修改前后的 frame/资源数据流。
6. 创建、使用、同步、重建和销毁影响。
7. 外部参考、本项目适配、分阶段验证、风险和待确认取舍。

只有用户明确表示“可以修改”“继续实现”“按这个方案改”等确认后，才进行实际代码修改。少量、局部、低风险且不改变核心数据流的修改可以直接应用，但仍需说明意图。

确认只覆盖已展示的计划。若实施中发现需要明显扩大范围、改变核心设计或取得新的外部权限，应停止并重新请求确认。

## Vulkan 与 Shader 不变量

- 修改 Shader 接口时，同步检查 C++ descriptor set layout、descriptor pool/write、pipeline layout、push constant 和 binding point。
- 修改 C++/GLSL 结构体时，验证 std140/std430 的 alignment、offset、matrix layout、array stride 和容量常量。
- 涉及颜色计算时，明确 scene-linear、sRGB/Gamma、HDR、tone mapping 和最终输出编码。
- 涉及 PBR/IBL/阴影时，明确 normal、view、light、reflection、position 和 depth 所在空间及单位。
- 涉及 sampled image 时，说明 image/view type、format、颜色含义、sampler、mipmap、subresource 和期望 layout。
- 涉及 Vulkan 资源时，说明创建者、唯一所有者、CPU/GPU 使用者、同步、重建、失效和销毁阶段。
- 每帧可能被覆盖的数据必须使用 per-frame/versioned 存储，或证明 CPU 写入不会与 in-flight GPU 读取并发。
- 自动 barrier、descriptor 或 Render Graph 不能让底层 Vulkan 状态、所有权和生命周期不可观察。
- 相关事实同步更新 `docs/architecture/resource-ownership.md`、`render-pass-catalog.md` 和 `gpu-interface-registry.md`。

## 解释与学习节奏

对于复杂代码，先给整体图景，再解释局部，不逐行翻译。优先说明：

- 目的：为什么存在、解决什么问题。
- 数据：从哪里产生、存在哪里、由谁读写。
- 执行：CPU 与 GPU 在什么顺序、pass、queue 和 Shader stage 中处理。
- 结果：产生什么资源、画面或状态变化。
- 取舍：与教学 baseline 和工业实现相比，当前设计简化了什么。
- 验证：如何观察中间结果并证明实现正确。

不要为“未来可能会用到”而提前增加抽象。外部大型引擎的线程、缓存、编辑器、平台和多 API 层只有在当前需求真实出现时才引入。

## 构建与验证

- 除非用户明确要求，不自动执行 `xmake build`。
- 用户明确要求编译时，使用 `$validate-rendering-build`，并分别报告 Shader、C++、链接和环境结果。
- 修改结束时说明是否执行了构建、Validation Layer、RenderDoc、运行、视觉或性能验证。
- 文档和 Skill 修改可以执行对应的格式、链接、frontmatter 或 Skill validator，但不能声称这些检查验证了渲染运行时。
- 如果改动存在明显编译或运行风险，指出风险点和建议检查项。
- 不在每次修改后主动询问是否运行构建，除非任务本身是构建检查、排错或用户明确要求验证。

## 代码格式规范

- C++ 和 GLSL/Shader 默认使用 Allman braces；函数、类、结构体、命名空间、`if`、`for`、`while` 等代码块的 `{` 单独换行。
- Lambda 表达式允许同行 `{`；较长 lambda 可按可读性展开。
- 使用 4 个空格缩进，不使用 tab，不保留行尾空白。
- 简单 getter/转换可以是短小 inline；复杂逻辑展开为多行。
- 包含多个逻辑阶段的长函数应使用简短段首注释划分阶段，说明目的或阶段结果；不设机械行数门槛，不要求给每个分支加注释。
- Vulkan 资源与 barrier 注释应点明 producer、consumer 和依赖原因；非直观的 Shader/算法步骤应说明关键不变量与边界条件。
- 注释优先解释“为什么”和数据流，不重复明显的 API 名称或逐行翻译代码；公共代码提取后，入口仍应能看出执行顺序和输出职责。
- 注释标签统一使用 `TODO:` 和 `FIXME:`。
- 不新增无必要的 `#pragma region`；现有 region 缩进保持文件内一致。
- 格式化改动尽量与功能改动分开，避免掩盖资源生命周期、descriptor、layout 和 Shader 接口变化。

## 函数命名规范

- 函数名准确反映职责、数据范围和副作用，避免过宽的 `update*`、`upload*` 或 `Descriptor*`。
- Descriptor 函数区分 layout/set 创建、buffer binding 更新、image/sampler binding 更新；只更新某个 binding 时体现资源语义。
- 多帧函数或参数体现 current-frame、per-frame 或 all-frames 语义。
- `create`、`destroy`、`record`、`transition`、`upload`、`rebuild`、`update` 与实际操作一致。
- 公共接口比私有 helper 更严格；若函数同时修改 CPU 状态并上传 GPU，名称或调用点应体现完整职责。

## 代码偏好

- 偏好职责清晰、数据流直接的稍长函数，不为形式上的短函数进行过度拆分。
- 只为真实复用、复杂度降低或明确边界提取函数和模块。
- 不为未来假设增加扩展点、接口或状态。
- 偏好显式参数、返回值和清晰成员访问，避免隐藏注入和难以追踪的全局依赖。
- 优先使用简洁、高效、可验证的当前方案，在需求和证据出现后再演进。
