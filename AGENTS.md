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

## Change Planning

- For broad or structural code changes, do not edit files immediately.
- First provide a modification plan covering files, responsibilities, data flow, resource ownership, public interfaces, descriptor/layout/shader impacts, lifecycle impacts, and risk points.
- Proceed with edits only after explicit confirmation.
- Small, local, low-risk changes may be applied directly with a brief explanation.

## Build Checks

- Do not run `xmake build` unless explicitly requested.
- At the end of code changes, state that build was not run.
- If a change has obvious compile or runtime risk, point out the risk and the suggested check.

## Code Understanding Check

- Do not start a post-change code understanding check automatically.
- Start it only when the user explicitly requests a code understanding check or asks to be questioned about a code change.
- Follow the detailed “代码修改理解检查” rules in `.codex/instructions.md`.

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
