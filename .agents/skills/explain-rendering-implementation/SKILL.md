---
name: explain-rendering-implementation
description: Deeply research and teach the concrete external implementations behind rendering algorithms and renderer systems, including exact repositories, versions, source files, call paths, resources, shaders, synchronization, lifecycle, quality, and performance tradeoffs. Use only when the user explicitly asks for a detailed explanation of mainstream designs or implementations, an open-source engine/library source walkthrough, implementation details, or a thorough account of which external references informed an rmRenderer design and how those references work. Do not use for ordinary feature design, implementation, review, or a brief reference list.
---

# Explain Rendering Implementation

Turn external references into a source-backed technical walkthrough, not merely a list of links or a short justification for a local design. Keep the workflow read-only unless the user also requests design or implementation changes.

## Coordinate With Other Rendering Skills

- Combine with `study-rendering-algorithm` when the request also asks for algorithm theory, local integration planning, or implementation.
- Combine with `design-rendering-feature` when the request also asks for a local architectural proposal or implementation.
- For a read-only external source walkthrough, use this Skill alone and read only the local context needed for an accurate comparison.
- Perform the external implementation walkthrough before compressing findings into an rmRenderer proposal.
- Preserve the other Skill's planning and confirmation requirements when the request also asks for code changes.

## Load Context

1. Read `.codex/instructions.md`, applicable `AGENTS.md` files, and `docs/references/engine-pattern-map.md`.
2. Read the relevant rmRenderer architecture and feature documents so comparisons use the project's actual constraints.
3. Read the complete companion rendering Skill only when the request includes that companion workflow.

## Select And Verify Sources

1. Derive the exact topic and requested depth from the user's wording. Ask only when a missing boundary would materially change the source set.
2. Normally select two to four directly relevant sources:
   - an original paper, author talk, or algorithm specification;
   - a Vulkan authority or focused sample when API behavior matters;
   - one or two established renderers, frameworks, engines, or SDKs.
3. Prefer upstream documentation and source repositories. For technical web research, use primary sources.
4. Record the inspected branch, tag, commit, release, or access date. Explain when upstream code has changed across versions.
5. Inspect concrete source files, declarations, functions, shaders, and call sites. Do not infer an implementation from a README, repository summary, or presentation slide alone.
6. If a source cannot be accessed, state what was unavailable and do not present remembered details as verified facts.

## Trace Each Implementation

For every selected implementation, explain the following where relevant:

1. **Role and constraints**: the problem it solves, target hardware/API, surrounding renderer assumptions, and non-goals.
2. **Architecture placement**: module boundaries, frame entry point, pass order, CPU call chain, and GPU producer/consumer chain.
3. **Data contracts**: inputs, outputs, formats, coordinate and color spaces, descriptors, buffers, push constants, history, and update frequency.
4. **CPU lifecycle**: setup, resource creation, per-frame update, resize/rebuild, invalidation, and destruction.
5. **GPU execution**: draw/dispatch organization, Shader stages, workgroup or fullscreen strategy, intermediate resources, layouts, barriers, queues, and synchronization.
6. **Algorithm details**: formulas, sample patterns, filters, rejection or clamp rules, pseudocode, constants, and important Shader branches.
7. **Quality and performance**: dominant ALU, texture, bandwidth, memory, latency, scalability controls, debug views, known artifacts, and mitigations.
8. **Engine-specific assumptions**: abstractions, editor/platform glue, caches, threading, multiple backends, or content rules that should not be copied into rmRenderer.

Follow referenced symbols far enough to reconstruct the end-to-end data flow. Explain why each important step exists rather than translating code line by line.

## Compare Implementations

- Compare equivalent stages and contracts directly; do not compare only feature names.
- Identify common invariants, meaningful design differences, version-dependent choices, and content/platform assumptions.
- Explain the quality, cost, complexity, and maintainability consequences of each difference.
- Separate algorithmic requirements from one engine's policy or parameter defaults.
- Use a compact comparison table when three or more repeated fields need exact mapping.

## Map Findings To rmRenderer

Only after explaining the external sources:

1. Identify which ideas transfer directly, which require adaptation, and which should be excluded.
2. Map upstream modules and resources to exact rmRenderer files, passes, owners, interfaces, and Vulkan contracts.
3. Explain how the smaller native Vulkan architecture changes the implementation.
4. Label current rmRenderer facts, verified upstream facts, local proposals, and remaining assumptions separately.

Do not turn the external walkthrough into an implementation plan unless the user asked for one.

## Evidence And Output Contract

- Lead with the selected sources and why each was chosen.
- Give each implementation its own source walkthrough before the cross-source comparison.
- Cite documentation, repository files, symbols, papers, and talks near the claims they support.
- Include exact paths and symbol names; include short compliant excerpts only when wording matters.
- Prefer a call-flow or resource-flow diagram when it materially clarifies three or more stages.
- Be detailed enough that the user can locate the upstream code and explain its data flow, implementation mechanics, and tradeoffs afterward.
- End with rmRenderer relevance, unresolved questions, and the limits of what was actually verified.
