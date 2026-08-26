---
name: curate-rendering-debug-knowledge
description: Preserve a completed rmRenderer rendering investigation as concise, evidence-backed project knowledge and regression guidance. Use only when the user explicitly asks to document a resolved case, retain a reusable debugging lesson, or convert a verified fix into a regression check. Do not use for active RenderDoc diagnosis, raw case archiving, speculative findings, or automatic post-debug documentation.
---

# Curate Rendering Debug Knowledge

Convert a resolved investigation into durable knowledge without committing its noisy working set.

## Admission Gate

Read `docs/validation/rendering-debugging-lessons.md`. Create or update a durable case only when all are true:

1. the symptom and reproduction fingerprint are specific;
2. the root cause is `Verified`, not merely likely;
3. evidence or a discriminating experiment ties the cause to the symptom;
4. the fix or protective rule is known;
5. a regression check can be stated precisely.

If any item is missing, explain the gap and leave the investigation in the ignored working area.

## Curate the Case

1. Read the final investigation report, relevant source diff, and executed verification results.
2. Remove capture-local noise: raw `.rdc` files, screenshots unless uniquely necessary, event IDs, resource IDs, bulk exports, transcripts, and abandoned hypotheses.
3. Preserve only the reusable symptom fingerprint, violated contract, root cause, decisive evidence, fix rule, and regression guard.
4. Write one focused case under `docs/validation/debugging-cases/<slug>.md` using the template in `docs/validation/rendering-debugging-lessons.md`.
5. Mark each regression step as `Proposed`, `Implemented`, or `Passing`; never imply an unexecuted check passed.
6. Add a short index entry to `docs/validation/rendering-debugging-lessons.md`.

## Mutation Boundary

This Skill updates durable documentation only. It does not diagnose an active case, edit rendering code, run builds, launch RenderDoc, or implement the future `rdc-debug` runtime mode. If source or test changes are requested, hand them back to the applicable implementation or validation workflow.
