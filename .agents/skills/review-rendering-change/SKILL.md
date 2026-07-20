---
name: review-rendering-change
description: Run an explicit teaching-oriented understanding check for a completed rmRenderer code change or selected rendering module. Use only when the user asks to start a code understanding check, be questioned, review their understanding, get a quiz, request hints, or assess their answers. Do not trigger automatically after implementation and do not modify code during the check.
---

# Review Rendering Change

Test whether the user can review and explain the final code, not whether they remember names or line numbers.

## Establish the Review Basis

1. Read `.codex/instructions.md` and applicable `AGENTS.md` files.
2. Confirm the requested change/module and inspect the current final code, related shaders, interfaces, ownership, and call chain.
3. State build, runtime, Validation Layer, and capture status. Unbuilt code can still be reviewed, but label it unverified.
4. Read affected architecture/feature/decision documents.
5. Use [references/question-rubric.md](references/question-rubric.md).

## Select a Mode

Use the user's requested mode, or combine modes when unspecified:

- **Concept mode**: goal, equations, approximations, inputs/outputs, coordinate/color/depth conventions.
- **Code review mode**: module responsibilities, data flow, ownership, lifetime, descriptors, synchronization, and design tradeoffs.
- **Failure simulation mode**: predict symptoms if a barrier, binding, invalidation, alignment, or lifecycle rule is broken.

## Ask Questions

- Ask normally three to five short questions, unless the user specifies a count.
- Present all questions at once and do not include answers in the same message.
- Cover the modification goal and main data flow first.
- Prefer questions about responsibility boundaries, ownership, producer/consumer relationships, interfaces, synchronization, design choices, limitations, and validation.
- Do not test unrelated theory, exact line numbers, or pure identifier recall.
- Accept equivalent terminology and the user's own explanation.

## Evaluate Answers

Classify each answer as:

- Correct: core logic and important conditions are complete.
- Partially correct: direction is right but an important condition, dependency, or risk is missing.
- Incorrect: explanation conflicts with current final code.
- Unanswered: no answer or explicit uncertainty.

For each question provide:

1. classification;
2. what was correct;
3. what was missing or wrong;
4. the correct explanation grounded in current code;
5. relevant file locations when useful.

Optional scores may use 0 to 2 per question, but do not penalize wording differences.

## Support Hints and Follow-ups

- If the user asks for a hint, reveal the next relationship to inspect, not the full answer unless requested.
- If an answer exposes a prerequisite gap, explain that prerequisite briefly and return to the code.
- End with concepts mastered, code areas to revisit, and one practical experiment that would strengthen understanding.

## Boundaries

- Do not start automatically after changes.
- Do not edit code, run destructive actions, or treat the check as build/runtime verification.
- Base questions on final code, not discarded plans or intermediate implementations.
