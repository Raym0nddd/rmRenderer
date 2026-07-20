---
name: design-rendering-feature
description: Research and design broad rmRenderer rendering features or architectural refactors before implementation. Use for render-pass or render-graph architecture, GPU-driven rendering, clustered lighting, temporal systems, ray tracing, multi-queue work, or major changes to resource ownership, synchronization, descriptors, pipeline layouts, and frame orchestration. Do not use for small local fixes that preserve existing data flow and interfaces.
---

# Design Rendering Feature

Design a small, explicit Vulkan solution that teaches the industrial pattern without copying the surrounding complexity of a large engine.

## Load Project Context

1. Read `.codex/instructions.md` and applicable `AGENTS.md` files.
2. Read `docs/architecture/overview.md`, `frame-lifecycle.md`, `render-pass-catalog.md`, `resource-ownership.md`, and `gpu-interface-registry.md` as relevant.
3. Read the target page under `docs/features/` and `docs/templates/rendering-feature-design.md`.
4. Read `docs/references/engine-pattern-map.md` and then the concrete upstream sources required by the task.
5. Read [references/research-workflow.md](references/research-workflow.md). Before finalizing a plan, use [references/design-review-checklist.md](references/design-review-checklist.md).

## Workflow

### 1. Establish Current State

- Trace the current entry points, callers, data producers, consumers, owners, update frequency, synchronization, and cleanup.
- Separate current code facts from roadmap statements and assumptions.
- Identify the learning goal in addition to the engineering goal.
- State the target Vulkan version, required features/extensions, and platform assumptions.

### 2. Define Scope

- Write goals, non-goals, observable success criteria, and prerequisites.
- Identify the smallest baseline that can be validated independently.
- Avoid speculative extension points and engine-wide abstractions without a current consumer.

### 3. Research External Implementations

- Select normally two to four directly relevant sources.
- Include one Vulkan authority or focused sample and one established renderer/framework/engine when practical.
- Inspect concrete documentation, source modules, functions, shaders, and resource declarations; do not infer design from repository summaries alone.
- Record source version or commit when available, exact locations, useful ideas, incompatible assumptions, and the rmRenderer adaptation.

### 4. Design the Local Data Flow

- Define modules and responsibility boundaries.
- Define public interfaces with explicit inputs and outputs.
- Define resource creation, ownership, use, synchronization, rebuild, and destruction.
- Define pass inputs/outputs, formats, subresources, layouts, stages/accesses, queues, load/store operations, and descriptor contracts.
- Define C++/GLSL structs, std140/std430 alignment, push constants, specialization constants, and binding points.
- Explain why this design fits a small native Vulkan learning renderer.

### 5. Produce a Confirmable Plan

Before editing broad or structural code, provide:

1. Files and exact regions to change.
2. New or changed classes, structures, modules, variables, resource handles, and ownership.
3. New or changed functions, pass interfaces, descriptors, pipeline layouts, buffers, push constants, and shaders.
4. Frame data flow before and after the change.
5. Lifecycle and synchronization effects.
6. External references and local adaptations.
7. Milestones, validation for each milestone, risks, and choices needing confirmation.

Wait for explicit user confirmation before implementing.

### 6. Implement in Verifiable Milestones

- Preserve user changes and avoid unrelated formatting.
- Establish a behavior-preserving structural baseline before adding algorithmic complexity.
- Keep intermediate output observable with debug labels, views, counters, or captures.
- Update architecture, feature, interface, ownership, decision, and validation documents affected by the implementation.

### 7. Validate and Teach Back

- Run only the checks authorized by repository instructions.
- Report build, Validation Layer, RenderDoc, visual, and performance checks separately.
- Explain the final purpose, data, execution, result, and industrial tradeoffs.
- Offer `review-rendering-change` only when the user explicitly requests an understanding check.

## Output Contract

Lead with the proposed local architecture, then show external comparison and implementation steps. Clearly label verified facts, proposed design, and unverified assumptions. Never claim to have inspected an external implementation that was not actually read.
