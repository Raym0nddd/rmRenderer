# rmRenderer-Vulkan

rmRenderer is a small Vulkan renderer project for learning real-time rendering, Vulkan resource management, and modern graphics pipeline design.

The project is currently centered on a forward renderer with glTF loading, PBR material data, IBL resources, multiple light types, and shadow map support. The roadmap below records the current direction so feature work can be advanced in smaller, verifiable milestones.

## Current Status

- Vulkan renderer framework with a `ForwardRenderer` entry point.
- glTF mesh, material, image, and sampler loading path.
- PBR forward shading with bindless-style material texture tables.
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
- Runtime mipmap generation utilities.
- `RenderScene` ownership for imported mesh/material/image/sampler data and reusable GPU render inputs.
- Procedural box, cube, plane, and UV-sphere generation through `GeometryFactory`.

## Near-Term Milestones

### 1. Renderer Mesh Input Flow

Goal: make mesh input easier to reuse across future render passes and scene management.

The mesh input flow now uses an application-owned render scene:

```text
glTF loader / GeometryFactory
    -> RenderAssetData / MeshData
    -> App-owned RenderScene
    -> shared GPU vertex/index buffers and material/image/sampler resources
    -> RenderSceneInput
    -> ForwardRenderer forward and shadow recording
```

Target direction:

- Separate loaded scene data from forward-renderer-specific draw data.
- Keep CPU mesh/material ownership clear before upload.
- Build reusable draw records that can be consumed by forward, shadow, post-dependent, and later GPU-driven passes.
- Avoid making `ForwardRenderer` responsible for scene import, mesh flattening, draw metadata generation, and pass recording at the same time.

Expected checkpoints:

- [x] Define a clearer CPU-side scene/renderable input boundary.
- [x] Move primitive draw-info generation out of `forward_renderer.cpp`.
- [x] Make mesh upload output reusable by multiple passes.
- [x] Keep shadow caster recording on the same renderable/mesh metadata instead of duplicating assumptions.

### 2. Material Table And Image Handling Cleanup

Goal: move the accumulated material table, image upload, sampler upload, and default texture logic out of `forward_renderer.cpp`.

The important resource flow should stay explicit:

```text
loaded materials + loaded images + loaded samplers
    -> default texture fallback resolution
    -> GPU images and GPU samplers
    -> global material table buffer
    -> descriptor sets
    -> PBR forward shader
```

Target direction:

- Extract default texture creation and fallback resolution from `ForwardRenderer`.
- Centralize material table construction so texture index, sampler index, and material flags are generated in one place.
- Keep image format, sampler, mipmap, and image layout assumptions visible near upload/material binding code.
- Prefer a small resource/material helper or manager first; only use a singleton if shared lifetime and access ownership are clearly justified.

Expected checkpoints:

- [x] Move default white texture creation into `RenderScene`'s resource ownership path.
- [x] Move material table item construction out of renderer setup.
- [x] Document fallback rules for missing base color, metallic-roughness, normal, and emissive textures.
- [x] Verify C++ material table layout still matches GLSL `std430` layout.

### 3. Renderer drawFrame Flow And Pipeline Encapsulation

Goal: refactor the renderer `drawFrame` flow so frame orchestration, pass recording, and pipeline state ownership are separated enough for future multi-pass rendering.

The desired frame-level data flow should become clearer:

```text
frame begin / acquire swapchain image
    -> update per-frame resources
    -> record pass commands with pass-owned pipeline state
    -> handle resource transitions and synchronization boundaries
    -> submit and present
```

Target direction:

- Keep `drawFrame` focused on frame lifecycle, synchronization, command buffer submission, and presentation.
- Encapsulate pipeline creation, pipeline layout, descriptor set layout, and bind-time state behind pass or pipeline-level modules.
- Make each pass responsible for its own command recording inputs, render targets, descriptors, and cleanup points.
- Preserve explicit Vulkan ownership for image layouts, barriers, descriptor usage, and resource lifetime at pass boundaries.
- Leave a path toward a lightweight RDG later by making pass inputs, outputs, and dependencies easier to describe.

Expected checkpoints:

- [ ] Extract pipeline state descriptions from renderer-level setup where practical.
- [ ] Define a minimal pass/pipeline wrapper for forward, skybox, shadow, and future post-process passes.
- [ ] Make `drawFrame` call pass recording through explicit pass interfaces instead of embedding all pass details directly.
- [ ] Document render target ownership and image layout transitions between passes.
- [ ] Prepare simple pass dependency metadata as a stepping stone toward a small RDG.

### 4. Debug Naming And Vulkan Query Infrastructure

Goal: make GPU resources and render passes easier to identify in validation output and graphics debuggers, while establishing a small, lifecycle-aware foundation for Vulkan queries and GPU timing.

The intended debug and query flow is:

```text
resource / view / pass creation
    -> assign a stable semantic debug name
    -> emit pass-level command buffer debug labels
    -> reset and record per-frame query ranges
    -> resolve available query results without stalling the frame
    -> expose readable diagnostics and GPU timing data
```

Target direction:

- Centralize `VK_EXT_debug_utils` object naming behind a small helper that becomes a no-op when debug utilities are unavailable.
- Assign names to owned `vk::Image` objects and every relevant `vk::ImageView`, including swapchain, depth, shadow, IBL, mip-level, and layer/face views; use names that preserve resource purpose and subresource identity.
- Give each render pass a stable debug name and use it to delimit command recording with debug labels, so forward, skybox, shadow, mipmap, IBL, and later post-process work is recognizable in GPU captures.
- Define the first query abstraction around explicit query-pool ownership, per-frame allocation/reset, command-buffer recording, result availability, and destruction. Prefer a small manager only where shared pool lifetime and range allocation justify it; otherwise keep focused utility functions.
- Start with timestamp queries for pass-level GPU timing, then leave clear extension points for occlusion and pipeline-statistics queries without forcing all query types through one oversized interface.
- Keep query result collection asynchronous or availability-aware so diagnostics do not introduce an unconditional CPU/GPU stall.

Expected checkpoints:

- [x] Add a common helper for assigning Vulkan object debug names.
- [x] Name images and image views consistently at their creation sites, including derived subresource views.
- [x] Add stable pass debug names and command-buffer debug label scopes.
- [ ] Define query-pool ownership, per-frame reset/reuse, range allocation, and non-blocking readback responsibilities.
- [ ] Implement an initial timestamp-query path for measuring pass-level GPU duration.
- [ ] Document required device features/capabilities and lifecycle rules before adding occlusion or pipeline-statistics queries.

## Mid-Term Rendering Features

### Post Process Pass

- [ ] Move tone mapping out of the PBR forward fragment shader.
- [ ] Add a dedicated post-process pass inputting the HDR color target.
- [ ] Implement tone mapping as a fullscreen pass.
- [ ] Implement gamma correction in the final output path.

Core data flow:

```text
forward HDR color target
    -> post-process descriptor input
    -> fullscreen tone mapping / gamma shader
    -> swapchain image
```

### Anti-Aliasing

- [ ] FXAA as a low-cost screen-space pass.
- [ ] TAA after camera jitter, motion vector, history buffer, and resolve policy are available.

### Ambient Occlusion

- [ ] SSAO as the first screen-space AO implementation.
- [ ] GTAO as a higher-quality follow-up after depth/normal inputs are stable.

### Transparent Object Rendering

- [ ] Add a transparent render queue.
- [ ] Implement baseline sorted alpha blending.
- [ ] Investigate OIT after color/depth pass ownership is clearer.

## Long-Term Roadmap

These items depend on a cleaner scene, resource, and pass structure first:

- [ ] GPU-Driven rendering pipeline.
- [ ] Clustered-based rendering.
- [ ] SSSR.
- [ ] Multi-threaded rendering.
- [ ] Ray tracing pipeline.

## Notes

- Keep Vulkan resource lifetime explicit: creation, upload/use, synchronization, and destruction should be visible at module boundaries.
- When changing shader interfaces, update C++ descriptor set layouts, pipeline layouts, push constants, and buffer layouts together.
- When changing CPU/GPU structs, verify `std140`/`std430` alignment and matching GLSL definitions.
- Prefer small, verifiable refactors before adding major rendering features.
