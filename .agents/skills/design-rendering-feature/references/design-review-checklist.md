# Rendering Feature Design Review

Before presenting the plan, verify:

- [ ] Current implementation and target design are clearly separated.
- [ ] Engineering and learning goals are both stated.
- [ ] Goals, non-goals, prerequisites, and success criteria are explicit.
- [ ] External research uses concrete source locations.
- [ ] Local design explains why upstream abstractions were simplified or rejected.
- [ ] Every module has a clear responsibility and dependency direction.
- [ ] Every GPU resource has an owner, producer, consumer, update frequency, synchronization, and destruction point.
- [ ] Every image states format, sampler, mipmap, subresource, layout, and color/depth convention.
- [ ] Every pass states queue, attachments, load/store, inputs/outputs, descriptor, and push constants.
- [ ] CPU/GPU layout and Shader interfaces are included.
- [ ] Swapchain resize, camera cut, history invalidation, and in-flight behavior are addressed when relevant.
- [ ] Baseline, visualization, quality, and optimization milestones are separated.
- [ ] Validation includes API, data, algorithm, stability, and performance evidence as appropriate.
- [ ] Risky choices are surfaced for user confirmation before code changes.
