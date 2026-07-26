---
name: validate-rendering-build
description: Compile rmRenderer GLSL shaders and run requested xmake build checks, then classify failures without changing source code. Use when the user explicitly asks to compile shaders, run `xmake build`, verify that a rendering change compiles, or investigate shader/C++ build errors. Do not trigger for ordinary implementation, design, review, Validation Layer, RenderDoc, or runtime requests that do not explicitly request compilation.
---

# Validate Rendering Build

Run the smallest requested compilation checks and report exactly what they prove.

## Load Context

1. Read `.codex/instructions.md` and applicable `AGENTS.md` files.
2. Inspect `git status --short` and preserve unrelated user changes.
3. Identify the requested files, target, build mode, and whether the user asked for shader compilation, `xmake build`, or both.
4. Do not edit source code unless the user also asks to fix a failure.

## Compile Shaders

1. Prefer `glslc` from the active Vulkan SDK because rmRenderer uses shaderc at runtime. Fall back to `glslangValidator` when `glslc` is unavailable.
2. Compile explicit shader entry files requested by the user. If the request is change-scoped but does not name files:
   - compile changed `.vert`, `.frag`, and `.comp` entry files;
   - when a changed `.glsl` include is shared, use `rg` to find and compile its dependent entry shaders;
   - if dependency resolution is ambiguous, compile all files under `shaders/` that declare `#pragma shader_stage`.
3. Add `shaders/` as an include directory so project-relative includes resolve.
4. Write SPIR-V only to a unique temporary directory. If a Windows `.exe` compiler is used from WSL, create the temporary directory on the same mounted filesystem as the repository because the tool may not understand WSL `/tmp`.
5. Delete only that exact temporary directory after recording results.
6. Stop before `xmake build` when shader compilation fails, unless the user explicitly asks to collect all build failures.

Shader compilation validates GLSL syntax, includes, entry points, and SPIR-V generation. It does not validate descriptor compatibility, pipeline creation, or runtime rendering.

## Run xmake Build

Run `xmake build rmRenderer` only when the current user request explicitly authorizes an xmake build. Preserve the existing configured mode and toolchain unless the user asks to reconfigure them.

- Do not run package installation, `xmake f`, clean, rebuild, or another target unless required by the request.
- If the build fails because dependencies, network access, compiler environment, or permissions are unavailable, classify that separately from source compilation errors.
- Capture the first actionable diagnostic and enough surrounding context to identify the file, line, target, and build stage.
- Do not run the renderer after a successful build unless explicitly requested.

## Report

Report each check separately:

1. shader compiler, files, and pass/fail;
2. xmake target/mode and compile/link pass/fail;
3. first actionable failure and its classification;
4. whether temporary artifacts were removed;
5. checks not run: application launch, Validation Layer, RenderDoc, visual correctness, and performance.

Never claim a build, shader compilation, runtime check, or cleanup that was not actually completed.
