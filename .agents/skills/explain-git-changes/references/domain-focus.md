# Domain Focus for Change Walkthroughs

Read the sections matching the actual changes. These are prompts for reconstructing the implementation, not a requirement to print a checklist or assume the named systems already exist.

## Rendering Algorithms

Explain:

- the observable problem and the final output in the frame;
- inputs, intermediate resources, pass order, and the CPU/Shader division of work;
- essential equations or pseudocode and where the code implements them;
- coordinate spaces, color encoding/HDR, depth convention, sampling frequency, and units that matter to the result;
- quality/performance choices, approximations, finite capacities, and diagnostic/fallback behavior;
- interaction with existing depth, blending, MSAA, temporal history, motion, or post-processing only where affected.

Show the native algorithm result separately from later filtering or presentation when that distinction matters. Distinguish source-code support for a mode from evidence that the mode has run correctly.

## Vulkan and Rendering Framework

Trace changes through capability query -> feature/extension enablement -> object creation -> command recording -> submission -> completion/reuse -> destruction.

- Identify where responsibility moved between modules, and which callers now establish the new contract.
- For pipeline or Shader Object work, explain bound Shader stages, descriptor/push constant compatibility, fixed versus dynamic state, and who supplies required state before draws. Do not assume a VkPipeline still owns state after a Shader Object migration.
- For synchronization changes, name the real producer and consumer, execution/memory dependencies, queue topology, and completion condition. Explain timeline value allocation, wait/signal ownership, and how values govern reuse when timelines are actually involved.
- Follow per-frame data, command objects, descriptors, and deferred destruction across in-flight work. Include swapchain acquire/present or resize only where the change affects them.
- Separate pipeline layout, image layout, and C++/GLSL memory layout; connect their declarations to actual uses.
- Explain unsupported-device behavior and partial initialization failure where the feature adds such paths.

## ImGui and Editor

Trace input/focus -> UI state -> user action -> model/command mutation -> viewport/render update.

- Identify panel/application ownership, persistent versus transient UI state, and selection identifiers.
- Explain keyboard/mouse routing and how UI capture affects camera or world input when changed.
- Show whether widgets edit authoritative data directly, stage a copy, or enqueue a command, and when the change becomes observable.
- Explain selected-object deletion, object lifetime, undo/redo, and serialization only if the modification implements or changes those relationships; do not assume they exist.
- If GPU UI resources change, trace texture handles/descriptors, frame completion, resize, and cleanup through the renderer integration.

## EnTT and World/ECS

Trace entity/component creation -> system/update order -> render extraction -> renderer input. For an editor integration, connect this with the UI mutation path.

- Identify registry/world ownership and component/system responsibilities; distinguish authoritative state from derived caches and render snapshots.
- Explain how entity identifiers and component references remain valid across the operations performed by the changed code. Check the actual storage and operations rather than asserting a universal pointer-stability rule.
- Follow creation/deletion and structural changes during iteration; explain deferred commands only if used.
- Describe hierarchy/transform propagation, dirty flags, events/observers, and serialization mappings where modified.
- Make borrowed spans/pointers, extraction frequency, CPU/GPU frame versions, and handoff/lifetime boundaries visible.

## Mixed or Primarily Structural Changes

Group by purpose and show the boundaries connecting the groups. Explain API migrations and the callers that changed together. Distinguish preserved behavior from changed behavior with evidence. For refactoring, identify which algorithm or lifecycle body was moved unchanged and where responsibility actually changed. Report unrelated edits as separate themes without inventing a common rationale.
