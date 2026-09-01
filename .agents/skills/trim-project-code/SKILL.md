---
name: trim-project-code
description: Audit and, only after explicit approval, trim rmRenderer code and synchronize project documentation. Use only when the user explicitly invokes $trim-project-code, asks to perform a project code trim, or asks to implement an already reviewed trim report. Covers unnecessary defensive code, stale compatibility paths, naming, hardcoding, excessive indirection, dead or redundant code, and bidirectional code/document drift. Do not use for ordinary feature work, bug diagnosis, a narrow code review, or automatic post-change cleanup.
---

# Trim Project Code

Perform an evidence-backed cleanup in two strictly separated phases: first produce a read-only audit, then implement only the findings the user approves.

## Preserve the Human Gate

- Treat `进行项目代码 trim`, `进行项目代码trim`, `trim 项目代码`, and an explicit `$trim-project-code` invocation as requests for the audit phase unless the user clearly names an already reviewed set of findings to implement.
- The initial audit must not edit code, documentation, configuration, generated files, or formatting.
- End the audit with stable finding IDs. Wait for the user to approve named IDs, a named batch, or all reported findings before editing.
- Approval covers only the reported scope. If implementation reveals a new finding, material scope expansion, or a different architectural choice, report it and obtain new approval.

## Load the Project Contract

1. Read `.codex/instructions.md` as UTF-8 and all applicable `AGENTS.md` files.
2. Inspect `git status` before analysis or edits so user-owned changes are not mistaken for trim candidates.
3. Map the requested code and documentation with `rg --files`; for a whole-project audit, include maintained source, headers, shaders, build definitions, README, and `docs/`.
4. Normally exclude `.git/`, caches, `build/`, `.xmake/`, third-party or submodule contents, binary assets, and RenderDoc captures. Still inspect maintained integration code and references to excluded content. State every material exclusion.
5. Read [references/trim-audit-checklist.md](references/trim-audit-checklist.md) before auditing or implementing.

## Resolve Code and Documentation by Role

Do not assume code always overrides documentation or documentation always overrides code.

- `AGENTS.md` and `.codex/instructions.md` are normative project rules. Confirmed violations are code or workflow findings.
- `docs/architecture/` describes current code facts. When it differs from verified behavior, normally propose a documentation correction unless a hard rule, accepted decision, or clear regression shows that the code is wrong.
- `docs/features/` may describe Proposed, In Progress, or implemented behavior. Respect the document's status; missing proposed behavior is not drift.
- `docs/decisions/` records accepted decisions and their rationale. A conflict with current code requires explicit resolution; do not silently rewrite history. Supersede a decision when appropriate.
- `docs/learning/`, `docs/references/`, and validation documents may describe concepts, sources, or procedures rather than current architecture. Check claims according to their stated purpose.
- README, comments, examples, and public names must match observable current behavior unless clearly labeled as plans or historical context.

## Audit Before Recommending

- Trace definitions through callers, readers, writers, initialization, failure paths, rebuild paths, and cleanup before labeling code unused or excessive.
- Evaluate defensive code against a concrete contract. Preserve checks required at external-input, file/API, Vulkan-result, resource-lifetime, synchronization, capacity, or debug-validation boundaries.
- Identify the supported caller, platform, asset, or migration requirement before calling compatibility logic obsolete.
- Treat hardcoded values according to ownership. A local literal with one obvious meaning can be simpler than a new abstraction; duplicated cross-language, interface, capacity, binding, format, or policy values need stronger scrutiny.
- Prefer the project's direct data flow and present requirements. Do not propose abstractions, extension points, or compatibility layers for hypothetical future use.
- Group equivalent mechanical occurrences under one finding, but list every verified location so the review remains complete within the stated scope.
- Use specialized Skills when a candidate becomes a Vulkan contract audit, rendering diagnosis, algorithm redesign, or broad renderer architecture change. The trim report may identify such work, but must not disguise it as a simple cleanup.

## Classify Findings

Assign each item a stable `TRIM-NNN` ID and exactly one disposition:

- **必须修改**: confirmed violation of a hard project rule, confirmed current-fact documentation mismatch, demonstrably dead or contradictory code, or a defect-prone duplicated contract with evidence.
- **建议修改**: supported simplification, naming improvement, hardcoding reduction, compatibility removal, or readability/maintainability improvement whose tradeoff is not mandatory.
- **需要决策**: code and documents express competing plausible intent, compatibility requirements are unknown, an accepted decision conflicts with implementation, or the change would alter architecture or behavior.
- **核查后保留**: suspicious-looking code that is justified by a verified boundary or contract. Report this only when it prevents a likely unsafe cleanup or explains a reviewed hotspot.

Do not inflate severity. Style preference alone is normally a recommendation, not a mandatory change.

## Produce the Audit Report

Lead with scope and coverage, then report findings by disposition and impact. For every actionable finding include:

1. ID and concise title;
2. exact code and document evidence;
3. current behavior and why it conflicts with a rule, fact, or preference;
4. proposed direction, including whether code, documentation, or both should change;
5. affected callers, resources, shaders, interfaces, or documents;
6. risk, dependencies, and the validation needed after implementation.

Finish with a dependency-ordered batch plan and list unverified areas or exclusions. Say “all findings” only relative to the explicitly reported coverage; never imply that static inspection proved the entire runtime correct.

## Implement Only the Approved Scope

1. Resolve the approved IDs or batches unambiguously and re-check current files and `git status`.
2. Apply changes in dependency order while preserving unrelated user edits. Keep mechanical formatting separate from semantic changes when practical.
3. Remove a defensive or compatibility path only after its verified contract or callers have been removed, migrated, or made explicit.
4. Update documentation in the same batch when observable current facts, interfaces, ownership, lifecycle, or validation procedures change.
5. If an approved item requires a broad structural rendering change, use `$design-rendering-feature` and obtain the confirmation required by repository rules before that part is edited.
6. If implementation invalidates an audit premise or expands the blast radius, stop that item and return it as a new decision rather than improvising.

## Validate and Report Completion

- Run focused static, format, link, or Skill validation appropriate to the changed files.
- Do not run `xmake build` unless the user explicitly requests compilation; then use `$validate-rendering-build`.
- For Vulkan, Shader, or rendering behavior changes, state the required build, Validation Layer, RenderDoc, runtime, visual, or performance checks even when they were not requested.
- Map every approved ID to completed, partially completed, deferred, or blocked. List changed files, code/document reconciliation decisions, checks run, checks not run, and remaining risks.
