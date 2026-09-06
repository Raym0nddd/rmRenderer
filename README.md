# rmRenderer-Vulkan

rmRenderer is a small Vulkan renderer for learning real-time rendering, explicit GPU resource management, and modern rendering architecture through AI pair programming.

The project favors visible data flow and verifiable milestones over production-scale abstraction. Industrial samples and engines are used to study responsibility boundaries and algorithms, while the local implementation remains appropriate for a native Vulkan learning renderer.

## Current Status

- Vulkan 1.3 renderer framework with a `ForwardRenderer` entry point, dynamic rendering, and Synchronization2.
- glTF mesh, material, image, and sampler loading through an application-owned `RenderScene`.
- PBR forward shading with bindless-style material texture and sampler tables.
- IBL preprocessing and runtime sampling:
  - environment cubemap
  - irradiance map
  - prefiltered environment map
  - BRDF LUT
- Directional, point, and spot light data paths.
- Shadow support through `ShadowResources`:
  - CSM for directional lights
  - cubemap shadows for point lights
  - 2D shadow maps for spot lights
- Compute-based cubemap mipmaps and transfer-blit Image2D mipmaps.
- `VK_EXT_debug_utils` object naming and command-buffer labels for frame, shadow, forward, skybox, post-process, IBL, and mipmap work.
- Procedural box, cube, plane, and UV-sphere generation through `GeometryFactory`.
- Pass/Pipeline responsibility baseline: `ForwardRenderer` schedules pass objects, while each pass owns its pipeline state and recording details.
- Per-in-flight-frame floating-point HDR color targets and an independent fullscreen `ToneMappingPass` with fixed exposure, Reinhard, and sRGB output handling.
- SSAO/GTAO baselines with a shared depth/normal prepass, full-resolution SSAO hemisphere sampling, GTAO weighted linear-depth mips, bilateral filtering, and a white disabled-path fallback.
- App-owned frame input state with Free/Orbit Camera controls, runtime-selectable None/MSAA/FXAA/TAA, and None/SSAO/GTAO modes.

## Current Focus

The initial Pass/Pipeline abstraction is complete and is no longer a near-term roadmap milestone. The current sequence is:

```text
App input baseline and selectable AA validation
    -> SSAO/GTAO calibration and validation
    -> HDR post-process quality stack
    -> Clustered Forward+ lighting
    -> transparency / Weighted Blended OIT
    -> Hi-Z / SSR / SSSR
    -> shadow quality
    -> EnTT World + JSON scenes
    -> ImGui transform editor
    -> reference-render validation
    -> CPU/GPU profiling foundation
```

Render Graph metadata and automatic barriers remain a deferred direction that should be driven by real pass/resource complexity. The complete milestone order and dependencies are in the [learning and implementation roadmap](docs/learning/roadmap.md).

## Learning Workflow

Each substantial feature follows this loop:

```text
learn the goal and theory
    -> trace current rmRenderer data flow
    -> compare concrete industrial implementations
    -> design the smallest local baseline
    -> implement in observable milestones
    -> validate Vulkan, data, image quality, and performance
    -> explain the final code through an understanding check
```

Repository-scoped Codex Skills under `.agents/skills/` support this workflow:

- `$design-rendering-feature`: research and plan broad rendering systems and architecture.
- `$study-rendering-algorithm`: learn formulas, assumptions, industrial variants, and local integration.
- `$explain-rendering-implementation`: trace concrete external implementations when explicitly requested; combine it with a local design/algorithm Skill only when the request also includes planning or implementation.
- `$audit-vulkan-contracts`: review resource lifetime, synchronization, descriptors, and CPU/GPU interfaces.
- `$diagnose-rendering-frame`: diagnose Validation Layer errors, visual failures, GPU hangs, and regressions.
- `$curate-rendering-debug-knowledge`: preserve an explicitly requested resolved rendering investigation as reusable project knowledge.
- `$validate-rendering-build`: run explicitly requested Shader and xmake build checks without changing source.
- `$review-rendering-change`: explicitly requested teaching-oriented understanding checks.
- `$trim-project-code`: audit project code/document drift and implement only the findings approved by the user.

## Documentation

### Usage

- [Input and interaction controls](docs/features/input-system.md)

### Architecture

- [Architecture overview](docs/architecture/overview.md)
- [Frame lifecycle](docs/architecture/frame-lifecycle.md)
- [Render pass catalog](docs/architecture/render-pass-catalog.md)
- [GPU resource ownership](docs/architecture/resource-ownership.md)
- [CPU/GPU interface registry](docs/architecture/gpu-interface-registry.md)

### Learning and References

- [Learning roadmap](docs/learning/roadmap.md)
- [Concept-to-code map](docs/learning/concept-map.md)
- [Project glossary](docs/learning/glossary.md)
- [Industrial renderer pattern map](docs/references/engine-pattern-map.md)
- [Rendering algorithm index](docs/references/algorithm-index.md)

### Implemented Baselines Pending Validation

- [HDR and Post Process](docs/features/post-process.md)
- [Fast Approximate Anti-Aliasing](docs/features/fxaa.md)
- [Temporal Anti-Aliasing](docs/features/taa.md)
- [Multisample Anti-Aliasing](docs/features/msaa.md)
- [SSAO and GTAO baselines](docs/features/gtao.md)
- [Input and Interaction](docs/features/input-system.md)

### Proposed Features

- [Clustered / Forward+ Lighting](docs/features/clustered-lighting.md)
- [Transparency and Weighted Blended OIT](docs/features/transparency.md)
- [Hi-Z and Screen-Space Reflections](docs/features/screen-space-reflections.md)
- [Shadow Quality](docs/features/shadow-quality.md)
- [EnTT Game World and Scene](docs/features/world-scene.md)
- [ImGui Editor](docs/features/editor.md)
- [CPU/GPU Profiling](docs/features/profiling.md)
- [Deferred Render Graph](docs/features/render-graph.md)

### Engineering Practice

- [Rendering validation](docs/validation/rendering-validation.md)
- [Reference rendering validation](docs/validation/reference-rendering.md)
- [Visual debugging](docs/validation/visual-debugging.md)
- [Architecture decisions](docs/decisions/README.md)
- [Design and investigation templates](docs/templates/)

## Documentation Maintenance

- Keep README focused on project status and navigation.
- Record current architecture facts under `docs/architecture/`.
- Record proposed or in-progress systems under `docs/features/`.
- Record meaningful architecture tradeoffs under `docs/decisions/`.
- Update ownership, pass, and GPU interface registries together with affected C++ and GLSL changes.
