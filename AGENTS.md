# rmRenderer Instructions

## Always Load

Before working in this repository, read and follow:

- `.codex/instructions.md`

Read `.codex/instructions.md` explicitly as UTF-8. On Windows PowerShell 5.1, use `Get-Content -Encoding UTF8`; otherwise UTF-8 without BOM may be decoded with the local ANSI/GBK code page and appear garbled.

If that file is unavailable or unreadable, continue with the rules in this file and mention the issue briefly.

## Communication

- Use Chinese by default.
- Keep answers concise and implementation-oriented.
- For Vulkan, shader, PBR, IBL, shadow, descriptor, pipeline layout, resource lifetime, synchronization, or buffer layout topics, explain the core data flow and why the design is appropriate before giving code.

## Skill Routing

- Use `$design-rendering-feature` for broad renderer systems, pass/RDG architecture, GPU-driven work, clustered lighting, ray tracing, or structural resource/synchronization changes.
- Use `$study-rendering-algorithm` for global illumination, materials/BRDF, shadows, post-processing, anti-aliasing, AO, reflections, transparency, denoising, and related algorithm study or implementation planning.
- Use `$explain-rendering-implementation` only when the user explicitly requests a detailed explanation of mainstream designs, external open-source implementations, source-level implementation details, or the references behind a rendering design; combine it with the applicable design or algorithm Skill.
- Use `$audit-vulkan-contracts` for focused review of resource lifetime, synchronization, descriptors, pipeline layouts, sampled images, and C++/GLSL interfaces.
- Use `$diagnose-rendering-frame` for Validation Layer errors, crashes, visual artifacts, RenderDoc investigations, and rendering performance regressions. In a RenderDoc-debugging context, `调试 renderdoc/debug/<case-id>` is a complete invocation: treat the case directory as the input manifest and follow `docs/validation/renderdoc-ai-debugging.md` without asking the user to repeat the standard workflow.
- Use `$curate-rendering-debug-knowledge` only when the user explicitly asks to preserve a completed rendering investigation as reusable project knowledge or a regression guard. Do not use it for active diagnosis or automatically after every investigation.
- Use `$validate-rendering-build` when the user explicitly asks to compile shaders, run `xmake build`, or verify that a rendering change compiles.
- Use `$review-rendering-change` only when the user explicitly asks for a code understanding check or questions about a completed change.
- Use `$trim-project-code` only when the user explicitly invokes it or requests a project code trim. Its first pass is a read-only code/document audit; edit only the reported findings the user later approves.
- Read the selected Skill completely and follow its referenced project documents. Keep durable project facts in `docs/`, not duplicated in `AGENTS.md`.

## Change Planning

- For broad or structural code changes, do not edit files immediately.
- First use `$design-rendering-feature` and provide a modification plan covering files, responsibilities, data flow, resource ownership, public interfaces, descriptor/layout/shader impacts, lifecycle impacts, validation, and risk points.
- Proceed with edits only after explicit confirmation.
- Small, local, low-risk changes may be applied directly with a brief explanation.

## External Reference Research

- Broad renderer refactors and new rendering systems or algorithms require concrete external research through `$design-rendering-feature` or `$study-rendering-algorithm`.
- Use directly relevant documentation, source modules, shaders, or samples. When practical, compare one Vulkan authority/focused sample with one established renderer, framework, or engine.
- Follow `docs/references/engine-pattern-map.md`; explain local adaptations and keep native Vulkan ownership and synchronization explicit.
- If the required sources cannot be accessed, disclose that limitation and clearly distinguish verified findings from assumptions.

## Build Checks

- Do not run `xmake build` unless explicitly requested.
- When compilation is requested, use `$validate-rendering-build` and report shader, C++ compile, link, and environment results separately.
- At the end of code changes, state that build was not run.
- If a change has obvious compile or runtime risk, point out the risk and the suggested check.

## Code Understanding Check

- Do not start a post-change code understanding check automatically.
- Start it only when the user explicitly requests a code understanding check or asks to be questioned about a code change.
- Use `$review-rendering-change`; the check is read-only and does not replace build, Validation Layer, RenderDoc, or runtime verification.

## Code Style

- C++ and GLSL/Shader code use Allman braces by default.
- Lambda expressions may keep `{` on the same line.
- Use 4 spaces for indentation; do not use tabs.
- Do not leave trailing whitespace.
- Use `TODO:` and `FIXME:` consistently.
- Avoid adding new `#pragma region` blocks.
- Keep formatting-only changes separate from functional changes when possible.
- Function names should align with the function logic while remaining reasonably concise.

## Code Preferences

- Prefer a slightly longer function with clear responsibility and direct data flow over many tiny functions that force frequent jumping.
- Do not add abstractions, extension points, or state only because they may be useful in the future.
- Prefer simple, efficient, verifiable logic for the current requirement.
- Prefer explicit parameters over hidden injection so dependencies are visible at call sites.

## Vulkan And Shader Rules

- When changing shader interfaces, also consider the C++ descriptor set layout, pipeline layout, buffer layout, push constants, and binding points.
- When changing C++/GLSL structs, verify std140/std430 alignment and C++ alignment.
- When touching sampled images, state sampler, format, mipmap, and image layout assumptions.
- When touching Vulkan resources, state creation, use, synchronization, and destruction responsibilities.
