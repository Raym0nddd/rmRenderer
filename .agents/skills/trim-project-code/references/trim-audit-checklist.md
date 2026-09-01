# Trim Audit Checklist

Use this checklist to find evidence, not to manufacture findings. Skip categories that do not apply, and state coverage gaps.

## Repository and Change Context

- Record the requested scope, current branch or revision when useful, dirty files, exclusions, and whether generated or third-party content is present.
- Identify module entry points, public interfaces, ownership boundaries, frame/pass call paths, and code-to-Shader contracts before reviewing local details.
- Distinguish user work in progress from stale project code. Do not recommend reverting or normalizing unrelated edits.

## Code Trim Candidates

### Redundant or Dead Logic

- Unreachable branches, unused members/functions/includes, duplicate state, duplicate computations, obsolete comments, and stale TODO/FIXME items.
- Wrapper functions that only obscure direct data flow without enforcing a real contract.
- Repeated initialization, upload, transition, descriptor update, or cleanup paths that can diverge.

Verify reachability across callbacks, registration, build options, platform branches, shaders, assets, and indirect dispatch before reporting dead code.

### Defensive Code

- Repeated null/state checks inside an already established invariant.
- Catch-all fallbacks that hide invalid state, partial initialization, or violated ownership.
- Silent returns that suppress actionable Vulkan, resource-loading, or lifecycle failures.
- Redundant bounds/capacity checks after a single validated boundary.

Preserve or strengthen checks at untrusted input, file parsing, public API, Vulkan result, swapchain/rebuild, in-flight lifetime, Shader capacity, and debug/validation boundaries. Prefer making the invariant explicit over merely deleting a check.

### Compatibility and Framework Complexity

- Compatibility branches with no remaining caller, platform, asset version, or migration window.
- Adapters that preserve an obsolete interface instead of migrating maintained callers.
- Abstract factories, interfaces, registries, configuration states, or extension points with only one current behavior and no present requirement.
- Excessively fragmented helpers or layers that make producer/consumer, ownership, or synchronization harder to trace.

Record the compatibility obligation and removal/migration evidence. A single implementation alone is not sufficient proof that an interface is unnecessary.

### Naming and Responsibility

- Names that overstate or understate side effects, scope, frame multiplicity, upload behavior, resource type, or lifecycle action.
- Broad `update*`, `upload*`, or `Descriptor*` names that hide which state or bindings change.
- Functions/classes that combine unrelated ownership or mutation, or helpers split so finely that the main data flow disappears.
- Terms that disagree between C++, GLSL, documentation, and UI/debug labels.

Prefer names that reflect current behavior. Do not rename solely for personal taste when the existing term is accurate and consistent.

### Hardcoding and Duplicated Contracts

- Duplicated descriptor sets/bindings/counts, push-constant sizes, buffer capacities, array limits, formats, mip assumptions, frames-in-flight, pass order, file paths, and Shader/C++ constants.
- Magic values whose unit, coordinate/color/depth space, sentinel meaning, or quality policy is unclear.
- Configuration values scattered across call sites or copied into documentation as independent truth.

Differentiate a harmless local literal from a value that crosses modules, languages, resources, or lifecycle stages. Prefer one clear owner and explicit propagation over a global constants bucket.

### Vulkan and Shader Risk Escalation

- Resource ownership/lifetime, barriers, layouts, descriptors, pipeline layouts, push constants, sampled images, swapchain recreation, and C++/GLSL layout concerns should be verified with `$audit-vulkan-contracts` when they require focused correctness review.
- Visual artifacts, crashes, Validation Layer messages, GPU hangs, or performance regressions belong to `$diagnose-rendering-frame`.
- Algorithm replacement or broad pass/resource orchestration changes belong to the applicable study/design Skill.

Do not recommend deletion merely because Vulkan code looks repetitive; explicit state and lifecycle may be intentional and educational.

## Documentation Reconciliation

### Document-to-Code

- Verify current-fact claims about module responsibilities, frame order, pass inputs/outputs, owners, creation/destruction, rebuild, synchronization, descriptor sets, bindings, formats, layouts, capacities, and Shader structures.
- Verify README setup, controls, feature status, build/run steps, file paths, and examples.
- Check comments and diagrams for stale names, removed stages, obsolete fallbacks, and outdated assumptions.

### Code-to-Document

- Identify public or architectural behavior present in code but absent from the appropriate current-fact document.
- Check whether changes to ownership, lifecycle, pass catalog, or GPU interfaces belong in `resource-ownership.md`, `frame-lifecycle.md`, `render-pass-catalog.md`, or `gpu-interface-registry.md`.
- Check that implemented feature documents have accurate status, limitations, defaults, and validation evidence.

### Conflict Resolution

- Hard rule versus code: propose code/workflow correction.
- Current architecture fact versus code: propose a document correction unless stronger evidence identifies a regression.
- Proposed feature versus code: report only incorrect status or claims of existing behavior, not unimplemented plans.
- Accepted decision versus code: classify as `需要决策` unless the resolution is already documented.
- External/reference material versus local code: preserve the external fact and clarify the local adaptation instead of rewriting the source claim.

## Evidence and Report Quality

- Cite exact maintained files and tight locations; include all occurrences represented by a grouped finding.
- Describe the observed call/data/resource flow and the failure or maintenance cost, not just a pattern match.
- Separate confirmed fact, inference, and unverified assumption.
- Give the narrowest viable correction and its affected interfaces/lifecycle.
- State validation proportional to the change: static inspection, formatter/linter, Shader compile, C++ build/link, tests, Validation Layer, RenderDoc, runtime, visual, or performance.
- Include a dependency-ordered implementation batch so the user can approve individual IDs or the full set.
