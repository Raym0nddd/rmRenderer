# rmRenderer Instructions

## Always Load

Before working in this repository, read `.codex/instructions.md` explicitly as UTF-8 and follow it as the single source of project-wide collaboration, authorization, Vulkan, validation, and code-style rules. On Windows PowerShell 5.1, use `Get-Content -Encoding UTF8`.

If `.codex/instructions.md` is unavailable or unreadable, continue with the rules below and mention the issue briefly.

## Fallback Rules

- Use Chinese by default and keep answers concise and implementation-oriented.
- Explain the core data flow and design reason before Vulkan, Shader, rendering-algorithm, ownership, synchronization, descriptor, pipeline-layout, or buffer-layout code.
- Do not edit broad or structural changes before presenting a file-level design and receiving explicit confirmation. Small, local, low-risk changes may be applied directly.
- Do not run `xmake build` unless the user explicitly requests compilation.
- Preserve user changes and keep native Vulkan ownership, synchronization, layouts, and CPU/GPU interfaces observable.
- Use Allman braces and four-space indentation for C++ and GLSL; avoid speculative abstractions and unrelated formatting.

## Skill Routing

- Broad renderer architecture: `$design-rendering-feature`.
- Rendering algorithms: `$study-rendering-algorithm`.
- Explicit request for external source-level implementation details: `$explain-rendering-implementation`; add the applicable design or algorithm Skill only when the request also includes local planning or implementation.
- Vulkan contract review: `$audit-vulkan-contracts`.
- Validation, runtime, visual, RenderDoc, or performance diagnosis: `$diagnose-rendering-frame`.
- Explicit Shader/C++ compilation request: `$validate-rendering-build`.
- Change overview before manual file review: `$explain-git-changes`; explain implementation and reading order without modifying the reviewed changes.
- Explicit understanding check: `$review-rendering-change`.
- Explicit resolved-case knowledge curation: `$curate-rendering-debug-knowledge`.
- Explicit project trim: `$trim-project-code`; its first pass is read-only and only approved findings may be edited.

`调试 renderdoc/debug/<case-id>` is a complete RenderDoc diagnosis invocation. Treat the case directory as the input manifest and follow `docs/validation/renderdoc-ai-debugging.md` without asking the user to repeat the standard workflow.

Read the selected Skill completely and follow its routed references. Keep durable project facts in `docs/`, not in this file.
