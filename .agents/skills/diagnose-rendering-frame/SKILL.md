---
name: diagnose-rendering-frame
description: Diagnose rmRenderer Vulkan errors, crashes, GPU hangs, visual artifacts, resource-loading failures, Shader-interface problems, and performance regressions by tracing the frame and GPU resources. Use when the user reports Validation Layer messages, black or incorrect frames, flicker, broken shadows or materials, resize failures, RenderDoc evidence, or unexplained pass timing. Diagnose and explain first; implement a fix only when explicitly requested.
---

# Diagnose Rendering Frame

Find the first broken contract or resource, not merely the final visible symptom.

## Gather Evidence

1. Read `.codex/instructions.md` and applicable `AGENTS.md` files.
2. Collect the exact error, visual symptom, reproduction steps, GPU/driver/build, recent changes, and whether the issue is deterministic.
3. Inspect related files, call chain, initialization, command recording, Shader, and cleanup.
4. Read `docs/validation/visual-debugging.md`, affected architecture documents, and [references/diagnostic-checklist.md](references/diagnostic-checklist.md).
5. For `.rdc` captures or RenderDoc evidence, also read `docs/validation/renderdoc-ai-debugging.md` and [references/renderdoc-capture-workflow.md](references/renderdoc-capture-workflow.md).
6. Request Validation Layer output, RenderDoc capture details, screenshots, or logs only when local evidence is insufficient.

## Classify the Failure

- Compile/link or Shader compilation.
- CPU crash or invalid host lifetime.
- Validation Layer or Vulkan API misuse.
- GPU hang/device lost/synchronization.
- Visual data or algorithm error.
- Resource loading, format, sampler, mipmap, or descriptor error.
- Performance regression or unintended synchronization stall.

## Trace in Order

### 1. CPU Frame Flow

- Identify frame index, swapchain image index, update order, resource rebuild, and submission path.
- Check whether CPU data is current, initialized, and safe from in-flight overwrite.

### 2. GPU Pass Order

- Find the first pass whose output is wrong.
- Check pass inputs, outputs, attachments, load/store/clear, dynamic state, draw/dispatch arguments, and debug labels.

### 3. Resource Content and Lifetime

- Inspect buffer/image contents before and after the suspected producer.
- Check owner, view/subresource, descriptor, layout, rebuild, and destruction.

### 4. Synchronization

- Name the producer and consumer.
- Check barrier placement, stage/access, old/new layout, queue ownership, acquire/submit/present, and host visibility.

### 5. Shader and Algorithm

- Check descriptor binding, CPU/GPU layout, vertex inputs, push constants, specialization constants, and array bounds.
- Check coordinate space, handedness, depth range, Linear/Gamma, normal/tangent transforms, light/view direction, and sampling assumptions.
- Reduce complex output to a single debug value.

## Test Hypotheses

- Rank hypotheses by likelihood and evidence.
- For each hypothesis state supporting evidence, contradicting evidence, and the smallest discriminating experiment.
- Prefer disabling one feature, replacing one input with a constant, visualizing one intermediate, or capturing one pass over broad speculative edits.
- Stop when evidence identifies a root cause; do not stack unrelated fixes.

## Report

Provide:

1. symptom classification;
2. most likely root cause and evidence;
3. exact broken data/resource/contract chain;
4. minimal verification experiment;
5. narrow fix direction, only as a proposal unless implementation was requested;
6. remaining uncertainty.

Label every important finding as `Verified`, `Likely`, `Possible`, `Rejected`, or `Blocked`. A capture-local event ID or resource ID is evidence for the current investigation, not a durable project identifier.

Keep per-investigation captures, exports, transcripts, and working notes outside committed `docs/` content. Do not invoke the knowledge-curation workflow automatically; only curate a completed case when the user explicitly requests it.

## Mutation Boundary

Diagnosis is read-only by default. If the user asks to fix, explain the change first; broad structural fixes require a confirmed plan. Do not claim compilation, runtime, Validation Layer, capture, visual, or performance verification that was not executed.
