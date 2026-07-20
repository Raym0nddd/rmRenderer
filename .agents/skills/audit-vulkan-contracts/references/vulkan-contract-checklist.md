# Vulkan Contract Checklist

## Resource and Lifetime

- [ ] Unique owner and destroy path are identifiable.
- [ ] Child views/descriptors/pipelines are destroyed or invalidated before their dependencies.
- [ ] In-flight GPU work is complete before overwrite or destruction.
- [ ] Swapchain/device recreation updates all dependent resources and unregisters callbacks safely.
- [ ] Non-owning handles, references, spans, and descriptors do not outlive or miss rebuilt resources.

## Buffers and Host Writes

- [ ] Usage flags and VMA allocation/mapping policy match actual use.
- [ ] Host writes satisfy coherence/flush requirements.
- [ ] Per-frame or versioned storage prevents write-after-read overlap.
- [ ] Offset/range and dynamic alignment satisfy device limits.

## Images and Sampling

- [ ] Format supports required attachment/storage/sample/blit operations.
- [ ] View type, aspect, mip, layer, and cube compatibility match Shader access.
- [ ] Sampler filter, wrap, compare, LOD, anisotropy, and mip availability are intentional.
- [ ] Linear/sRGB, HDR, depth range, and channel meaning are explicit.
- [ ] Layout transitions cover the exact subresources and real producer/consumer.

## Synchronization2

- [ ] Source stage/access describes the producer.
- [ ] Destination stage/access describes the consumer.
- [ ] Barrier placement is between those operations.
- [ ] Queue family ownership is handled when required.
- [ ] Acquire, submit wait stage, render-finished signal, and present form a complete chain.
- [ ] Initialization and first-use transitions do not preserve undefined content accidentally.

## Descriptor and Pipeline

- [ ] Set order, binding, type, count, flags, and stage match Shader declarations.
- [ ] Descriptor pool capacity covers all allocated descriptors and sets.
- [ ] Partially-bound/update-after-bind/variable-count features and flags are enabled consistently.
- [ ] Descriptor image layout matches actual use.
- [ ] Pipeline rendering formats, samples, depth/stencil state, blend, cull, and dynamic state match attachments and commands.

## CPU/GPU Layout

- [ ] Field order and scalar/vector/matrix types match.
- [ ] std140/std430 base alignment, padding, matrix layout, struct alignment, and array stride match.
- [ ] `sizeof`, offsets, push constant size, and device limits are checked.
- [ ] Capacity constants and specialization constants agree across C++ and Shader.

## Evidence Boundaries

- Static inspection cannot prove actual descriptor contents, image contents, driver behavior, performance, or absence of race conditions outside visible code. Request Validation Layer output, RenderDoc capture, GPU-assisted validation, or a minimal reproduction when those are material.
