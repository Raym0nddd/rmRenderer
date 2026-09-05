---
name: study-rendering-algorithm
description: Teach, compare, and plan rendering algorithms for rmRenderer from theory through industrial implementation and Vulkan integration. Use for global illumination, BRDF and materials, IBL, shadow algorithms, ambient occlusion, reflections, post-processing, anti-aliasing, transparency, denoising, upscaling, and related graphics techniques. Use this before broad algorithm implementation or replacement; do not use for a purely local syntax fix.
---

# Study Rendering Algorithm

Build a mental model first, map it to current rmRenderer data flow second, and only then design code.

## Select the Requested Mode

- **Concept explanation**: explain theory, inputs/outputs, assumptions, variants, and failure modes. Read only the local context needed to keep the explanation accurate; do not create or update project documents unless requested.
- **Implementation planning**: research concrete sources, map the algorithm to rmRenderer, and produce the staged design and validation plan below.
- **Implementation**: first provide the mental model and follow the repository-wide planning and confirmation rules in `.codex/instructions.md`; this Skill never creates an exception to those rules.

## Load Project Context

1. Read `.codex/instructions.md` and applicable `AGENTS.md` files.
2. For planning or implementation, read `docs/learning/roadmap.md`, `concept-map.md`, and `docs/references/algorithm-index.md`. For a concept explanation, read only the relevant index and current feature context.
3. Read the relevant architecture documents, Shader files, C++ resource definitions, and feature page.
4. Read `docs/templates/algorithm-study.md`.
5. Use [references/algorithm-analysis-checklist.md](references/algorithm-analysis-checklist.md) for theory and [references/algorithm-validation.md](references/algorithm-validation.md) for experiments.

## Workflow

### 1. State the Problem

- Explain what artifact, limitation, or lighting phenomenon the algorithm addresses.
- Place it in the frame and identify the baseline it improves or replaces.
- State prerequisites and cases where it is not appropriate.

### 2. Define Inputs and Outputs

- List textures, buffers, uniforms, vertex attributes, push constants, descriptors, and history.
- State producer and consumer passes.
- State coordinate spaces, units, color space, depth convention, format, range, and update frequency.
- State image sampler, filtering, wrap, mipmap, and layout assumptions.

### 3. Explain the Mathematics

- Introduce symbols before using equations.
- Explain physical, geometric, probabilistic, or signal-processing meaning.
- Separate exact formulation from real-time approximations.
- Explain sampling distribution, reconstruction/filtering, bias, variance, failure modes, and tunable parameters.
- Prefer pseudocode or a small numerical example before full C++/GLSL.

### 4. Compare Implementations

- Read an original paper or author material when available.
- Read a Vulkan authority/focused sample for API behavior when relevant.
- For implementation planning, normally read one or two concrete industrial renderer implementations. For a concept explanation, use external implementation research only when it materially supports the question.
- Compare quality, GPU cost, memory, bandwidth, latency, stability, content assumptions, and integration complexity.
- Identify the educational baseline and the later industrial-quality improvements.

### 5. Map to rmRenderer

- Identify exact C++ and Shader integration points.
- Define new passes, resources, descriptors, layouts, synchronization, lifetime, resize, and history invalidation.
- Define debug views and smallest test scene.
- Write or update the relevant `docs/features/<feature>.md` only when the user requests a durable design/record or the task includes implementation that changes the documented design.

### 6. Plan Before Broad Implementation

- Divide work into baseline, correctness visualization, quality improvements, and optimization.
- Give each stage an observable expected result and rollback boundary.
- Follow `design-rendering-feature` as well when the algorithm changes pass architecture or resource ownership broadly.
- Follow the broad-change confirmation boundary in `.codex/instructions.md`; a request for code does not bypass a required confirmed plan.

### 7. Verify Learning

- Distinguish mathematical correctness, GPU data correctness, Vulkan correctness, visual quality, and performance.
- Summarize what the user should now be able to explain.
- Use `review-rendering-change` only after an explicit request for questions or an understanding check.

## Output Contract

Use the order: goal -> inputs/outputs -> core steps and formulas -> industrial variants -> rmRenderer integration -> failure modes -> staged implementation -> validation. Avoid presenting one renderer's parameter choices as universal theory.
