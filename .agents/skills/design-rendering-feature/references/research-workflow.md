# External Implementation Research

## Source Selection

Choose sources by responsibility rather than popularity:

- Vulkan API correctness: Vulkan Specification, Vulkan Guide, Khronos Vulkan-Samples.
- Focused feature implementation: SaschaWillems/Vulkan or Vulkan Guide examples.
- Native Vulkan render graph and backend: Granite.
- Mature engine boundaries: Godot.
- PBR, clustered lighting, HDR, materials, post-processing: Filament.
- Resource state, descriptor, command list, multi-queue abstraction: NVRHI.
- Reusable rendering passes and glTF scene integration: Donut.
- GPU-driven, visibility buffer, multithreaded recording: The Forge.

Use `docs/references/engine-pattern-map.md` for routing. Select other original papers, author presentations, or implementations when they are more direct.

## Evidence to Record

For each source record:

- Repository/document and version, tag, or commit when available.
- Exact file, class, function, shader, or sample.
- Problem addressed and core input/output flow.
- Resource ownership and lifecycle.
- Pass ordering, synchronization, state tracking, and queue model.
- Descriptor, buffer, push constant, and Shader interfaces.
- Required Vulkan version, feature, extension, format, and sampling assumptions.
- Useful responsibility boundary or algorithm step.
- Assumptions that do not fit rmRenderer.
- Smallest local adaptation.

## Comparison Questions

1. Is the reference native Vulkan or hidden behind a multi-API RHI?
2. Which behavior is algorithmically necessary, and which exists for editor, platform, threading, or product scale?
3. Is state tracking explicit, inferred, or automatic?
4. How does it prevent in-flight overwrite and premature destruction?
5. How are pass inputs, outputs, history, resize, and invalidation represented?
6. What can be implemented and validated as an independent baseline?

If a source cannot be accessed, disclose the limitation and distinguish experience-based inference from verified facts.
