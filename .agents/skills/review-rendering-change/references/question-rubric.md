# Understanding Check Rubric

## Strong Question Properties

A strong question asks the learner to reconstruct a relationship, for example:

- Trace data from CPU authoring through upload, descriptor binding, and Shader consumption.
- Explain why a resource is per-frame rather than global.
- Identify the producer and consumer protected by a barrier.
- Explain why a pass owns pipeline state while another module owns the render target.
- Predict what changes after resize, camera cut, slot release, or resource rebuild.
- Compare the chosen baseline with a more complete industrial design.

Avoid questions that only ask:

- What is this function/class called?
- Which exact line contains a binding?
- What does each line do?
- Theory not used by the selected change.

## Evaluation Depth

Check whether the answer includes, when relevant:

- purpose and success condition;
- producer -> resource -> consumer data flow;
- owner, update frequency, synchronization, and destruction;
- descriptor/pipeline/Shader contract;
- coordinate, color, depth, and sampling conventions;
- design tradeoff and rejected complexity;
- validation evidence and remaining uncertainty.

## Follow-up Strategy

- One missing detail: ask a focused follow-up or mark partially correct and explain.
- Wrong mental model: show the actual call/data chain before discussing terminology.
- Confusion caused by code quality: distinguish learner gap from an unclear implementation and recommend documentation/refactor separately.
- Unverified runtime behavior: do not score speculation as fact; state what experiment is needed.
