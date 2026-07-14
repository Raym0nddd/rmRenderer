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
- Shadow support through `ShadowManager`:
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

- [ ] Move default white texture creation into a resource/material utility module.
- [ ] Move material table item construction out of renderer setup.
- [ ] Document fallback rules for missing base color, metallic-roughness, normal, and emissive textures.
- [ ] Verify C++ material table layout still matches GLSL `std430` layout.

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

## Suggested Milestone Order

1. Clean mesh input and draw metadata ownership.
2. Extract material table and default texture/image handling.
3. Refactor `drawFrame` and encapsulate pipeline/pass ownership.
4. Introduce explicit scene/resource boundaries.
5. Add HDR color target and post-process pass.
6. Add FXAA, then prepare TAA prerequisites.
7. Add SSAO/GTAO after depth and normal inputs are stable.
8. Add transparent rendering and evaluate OIT.
9. Start GPU-driven and clustered rendering work.
10. Explore SSSR, multi-threaded rendering, and ray tracing.

## Notes

- Keep Vulkan resource lifetime explicit: creation, upload/use, synchronization, and destruction should be visible at module boundaries.
- When changing shader interfaces, update C++ descriptor set layouts, pipeline layouts, push constants, and buffer layouts together.
- When changing CPU/GPU structs, verify `std140`/`std430` alignment and matching GLSL definitions.
- Prefer small, verifiable refactors before adding major rendering features.
