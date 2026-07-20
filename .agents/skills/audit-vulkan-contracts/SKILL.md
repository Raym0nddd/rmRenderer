---
name: audit-vulkan-contracts
description: Audit Vulkan correctness contracts in rmRenderer code or a proposed change. Use for reviews involving resource ownership and lifetime, synchronization2 barriers, image layouts, queue ownership, descriptors, pipeline layouts, push constants, sampled images, swapchain recreation, per-frame data, and C++/GLSL std140 or std430 interfaces. Use for evidence-backed review and risk reporting; do not implement fixes unless the user also asks for changes.
---

# Audit Vulkan Contracts

Trace concrete producers, consumers, owners, and interfaces. Report findings by severity and evidence; do not rely on generic Vulkan checklists alone.

## Load Project Context

1. Read `.codex/instructions.md` and applicable `AGENTS.md` files.
2. Read the requested code and its callers, writers, readers, initialization, rebuild, and cleanup paths.
3. Read `docs/architecture/frame-lifecycle.md`, `resource-ownership.md`, `render-pass-catalog.md`, and `gpu-interface-registry.md` as relevant.
4. Read the matching C++ structures and GLSL blocks together.
5. Use [references/vulkan-contract-checklist.md](references/vulkan-contract-checklist.md).

## Scope the Audit

- Identify whether the request is a review, a post-change audit, a design audit, or a Validation Layer investigation.
- Establish the target Vulkan version/features and actual queue topology.
- Limit findings to the requested change and directly affected contracts.
- Distinguish a confirmed defect, a likely risk, an unverified assumption, and an optional improvement.

## Trace Resource Contracts

For every affected image, buffer, view, sampler, descriptor, pipeline, command object, semaphore, fence, or query:

1. Find the unique owner and creation point.
2. Find CPU and GPU writes, reads, and update frequency.
3. Find every pass/queue/subresource use.
4. Reconstruct layout, stage/access, and queue ownership transitions.
5. Check in-flight reuse, deferred destruction, rebuild, resize, and cleanup.
6. Check whether stored handles, spans, references, views, and descriptors become stale after replacement.

## Trace Interface Contracts

- Compare Shader set/binding/type/count/stage with C++ descriptor set layout, pool, allocation, and writes.
- Compare pipeline layout order and push constant offset/size/stages with every Shader declaration.
- Compare vertex locations/formats/offsets with C++ `Vertex` and Shader inputs.
- Compare C++ and GLSL field order, alignment, offsets, array capacity, and std140/std430 stride.
- Check specialization constants and fixed capacities across C++ and Shader.
- For sampled images, check format, sRGB/linear meaning, sampler, mip range, view type, subresource, and expected layout.

## Trace Synchronization

- Name the concrete producer operation and consumer operation.
- Check whether execution and memory dependencies cover their actual stages and accesses.
- Check old/new layout and affected aspect/mip/layer range.
- Check acquire/present and queue-family rules when queues differ.
- Check host writes, mapped memory visibility, transfer completion, and frame fence protection.
- Avoid recommending broader stages/accesses without explaining the tradeoff and why the narrower contract is insufficient.

## Report

Lead with findings ordered by severity. For each finding provide:

- concrete failure mode;
- evidence with file and location;
- producer/consumer or CPU/Shader contract that is violated;
- conditions required to trigger it;
- narrow remediation direction;
- verification that would confirm the fix.

If no defects are found, say so and list remaining unverified runtime assumptions. Do not claim runtime safety from static inspection alone.

## Mutation Boundary

An audit or review request authorizes read-only analysis. Only edit code when the user explicitly asks to fix or implement; broad fixes must follow `design-rendering-feature` and repository confirmation rules.
