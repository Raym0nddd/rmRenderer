# Rendering Diagnosis Checklist

## Reproduction

- Exact message/screenshot/capture and first bad frame.
- Stable scene, camera, resolution, settings, GPU, driver, and build.
- Last known good state and recent relevant diff.

## CPU and Lifetime

- Initialization order and partial-failure cleanup.
- Frame index versus swapchain image index.
- Dirty rebuild and stale span/reference/descriptor/handle.
- Per-frame overwrite, mapped memory visibility, and resource destruction.
- Resize/minimize/restore callbacks and extent-dependent resources.

## Pass and Pipeline

- First incorrect event and preceding producer.
- Attachment format, extent, sample count, layer/mip, load/store/clear.
- Pipeline render formats, vertex layout, depth, cull, blend, viewport/scissor.
- Draw/dispatch count, index/vertex offsets, push constants, and specialization constants.

## Descriptor and Content

- Set/binding/type/count/stage and actual bound descriptor.
- Buffer offset/range and C++/GLSL layout.
- Image view type, subresource, sampler, mip availability, format, sRGB/linear, and layout.
- Material/light/shadow indices and bounds.

## Synchronization

- Producer and consumer operations.
- Barrier stage/access/layout/subresource and placement.
- Transfer/compute/graphics/present queue dependencies.
- Acquire wait stage, submit signal, present wait, and frame fence.

## Math and Visuals

- Coordinate spaces and transforms.
- Vulkan clip/depth/Y conventions.
- Normal/tangent handedness and normalization.
- Linear/Gamma, HDR exposure, and tone mapping.
- Shadow projection, split, comparison, bias, and sampler type.
- Temporal motion direction, jitter, rejection, and history validity.

## Performance

- CPU or GPU bound evidence.
- Pass timestamps, draw/dispatch count, resolution, samples, lights, and bandwidth.
- Accidental `waitIdle`, fence wait, query wait, synchronous upload, or pipeline creation.
- Equal workload and warm-up when comparing before/after.
