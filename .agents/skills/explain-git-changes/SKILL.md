---
name: explain-git-changes
description: Prepare a read-only implementation walkthrough of Git changes before a manual file-by-file review. Explain goals, algorithms, execution and data flow, changed resource/interface contracts, file responsibilities, and a reading order across renderer, Vulkan framework, editor, or ECS changes. Use for change overviews and review preparation; full defect audits, understanding quizzes, and fixes are separate tasks.
---

# Explain Git Changes

Give the human enough context to explain the implementation and start reviewing files in a useful order. Ground the walkthrough in the selected Git state and actual code.

## Establish the Comparison

1. Read `.codex/instructions.md` and applicable `AGENTS.md` files; inherit their authorization and validation rules.
2. Honor a requested commit, range, branch comparison, or path scope. Otherwise cover the current working tree against HEAD, including staged, unstaged, and untracked changes.
3. Inspect `git status --short`, the base revision, staged and unstaged name/status and statistics, and the final tracked diff against the base. An empty `git diff` does not mean there are no changes: inspect `git diff --cached` too. Read relevant untracked text files explicitly.
4. State which snapshot is being explained. Working-tree content may differ from the index; use base/index content when needed to explain that distinction. Do not change staging, switch branches, stash, or create a review snapshot on disk.
5. Include additions, deletions, and renames. Inspect the previous implementation for removals and replacements. Separate code moves or formatting from behavior changes; do not infer authorship or task membership from Git status.
6. Group independent changes by purpose. State exclusions such as generated files, binary assets, third-party internals, or inaccessible content. If the selected scope is too large for complete coverage, identify what was actually read rather than silently presenting partial analysis as complete.

## Reconstruct the Implementation

- Read changed code and the unchanged callers, producers, consumers, and lifecycle paths needed to understand it. Summaries and hunk headers are an inventory, not sufficient implementation evidence.
- Use architecture, feature, and decision documents to understand intent. Distinguish implemented behavior, accepted constraints, proposed work, and documentation drift. Prior conversation is context, not proof of the current checkout.
- Start with the problem, resulting behavior, module responsibilities, and the important design choice. Trace entry point -> inputs -> processing -> intermediate state/resources -> consumers -> result.
- Explain the relevant before/after flow, including initialization and per-frame/update behavior. Add a compact diagram when it makes relationships clearer.
- Explain equations, ordering, conventions, approximations, and failure behavior only to the depth needed for this implementation. Avoid a generic algorithm tutorial or line-by-line paraphrase.
- Read the relevant sections of [references/domain-focus.md](references/domain-focus.md) for rendering algorithms, Vulkan framework, editor, or ECS changes. Combine sections for changes that cross domains; omit unrelated sections from the report.
- Explain rationale supported by code, decisions, or provided design context. Mark inferred rationale and unresolved intent explicitly. Do not invent rejected alternatives or external references. External research is optional when needed to resolve a concrete uncertainty, not a default prerequisite.

## Map Changed Contracts

Describe changed or directly affected contracts, pairing declarations with actual consumers:

- public CPU interfaces, responsibility boundaries, ownership and borrowed views;
- CPU/GPU fields, offsets, alignment, array stride, capacity, and specialization constants;
- descriptor set/binding/type/count/stage, pipeline layout, push constants, and Shader I/O;
- resource format, dimensions, samples, usage, view/subresource, image layout, and attachment operations;
- producer -> resource -> consumer dependencies, stages/accesses, queues, waits/signals, and host visibility;
- creation, update frequency, in-flight reuse, rebuild/invalidation, partial failure, and destruction.

Keep pipeline layout, image layout, and memory layout distinct. Use before/after tables or short chains where helpful. An unaffected category needs no boilerplate subsection. State where a detail is not established instead of guessing a layout, limit, owner, or guarantee.

## Build the Manual Reading Map

- Cover every changed source, header, Shader, and maintained configuration file in scope. Group documentation by role while still identifying each changed document. A grouped row can link multiple closely paired files.
- For each file or tightly related pair, identify the semantic change, its relationship to the implementation, and what the reviewer should inspect there. Mention pure extraction, rename, or generated content accurately.
- Provide a dependency-based reading order. Pair CPU/Shader interfaces and producer/consumer boundaries; do not simply reuse alphabetical Git order.
- Link the actual files and useful current entry symbols/lines. Label unchanged context files and base/index locations explicitly; do not attach old-version line numbers to current files.
- For large changes, lead with a short conceptual overview, then provide the complete file map without repeating the same implementation explanation in every row.

## Report Focus and Evidence

Adapt the length and structure to the change, retaining these outcomes:

1. comparison scope and themes;
2. purpose, resulting behavior, core logic, and before/after data flow;
3. changed interfaces, resources, lifecycle, and tradeoffs relevant to the change;
4. file map and recommended manual reading order;
5. a small set of concrete review priorities and verification status.

Distinguish a confirmed issue from a relationship worth inspecting and an unverified runtime assumption. Explain concrete consequences with code evidence when reporting an issue; do not manufacture findings to fill a quota. This walkthrough is not an exhaustive audit or an approval to merge.

Only claim build, runtime, Validation Layer, capture, visual, or performance results with evidence tied to the reviewed revision/state. Historical results may be reported as historical; identify mismatched or unknown revisions. Static inspection and syntax checks do not prove rendering correctness.

## Keep the Task Read-Only

Explain and report in the conversation by default. Do not edit code or documentation, write a report into the repository, modify Git state, compile, launch the application, or capture frames unless separately requested. If another task explicitly authorizes creating this Skill, complete that creation before applying the read-only walkthrough to the requested changes.

Use `audit-vulkan-contracts` for a requested full Vulkan correctness audit, `review-rendering-change` for a requested understanding quiz, and `validate-rendering-build` for explicitly requested compilation. Explaining a contract does not by itself require starting those workflows. Leave proposed fixes for a separate authorized action.
