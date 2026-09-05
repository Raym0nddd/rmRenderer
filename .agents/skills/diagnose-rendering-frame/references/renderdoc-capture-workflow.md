# RenderDoc Capture Workflow

Use this procedure when one or more `.rdc` files are primary evidence. The project-level contract, input manifest, and report format are defined in `docs/validation/renderdoc-ai-debugging.md`.

## Investigation Boundary

- Treat one symptom and one fixed scene/camera as one case. Start from one capture; add comparison captures only when a hypothesis requires them.
- Store working artifacts under the ignored `renderdoc/debug/<case-id>/` directory.
- Do not commit raw captures, bulk exports, AI transcripts, or event-by-event notes.
- A report from one round remains provisional until a discriminating experiment confirms it.

## Establish the Case

1. Read the manifest, screenshot annotations, reproduction steps, and logs before opening the capture.
2. Select the target recorded in `targets.json`; when there is one target, use it automatically.
3. If comparison captures exist, verify that they share scene, camera, resolution, frame timing, content revision, graphics settings, and GPU path unless a difference is intentional, and record that intentional variable.
4. Identify the exact target region using its capture-bound pixel/ROI metadata, not only a prose description.

## Trace Evidence in Order

1. Find the final image and the event that writes the target pixel or region.
2. Walk backwards through the target resource's producers to the first pass where its value or contract becomes wrong. If a comparison capture is needed, find the first material divergence between the stable-matched passes.
3. Inspect that pass's inputs, output, dimensions, format, mip/layer, pipeline, descriptors, constants, draw/dispatch dimensions, and debug label.
4. For geometry, inspect mesh input, depth, primitive ownership, interpolation, culling, and normal/tangent data.
5. For screen-space effects, inspect depth reconstruction, normal encoding, sample radius, thickness/bias, edge handling, temporal inputs, denoise/upsample, and composite math.
6. Check producer-consumer synchronization and image layouts only after identifying the relevant resource chain.

Do not assume Pixel History supports every target. Compute storage images often require texture inspection, shader debug, resource export, or a temporary diagnostic output instead.

## Compare Captures When Needed

Event IDs and resource IDs can shift between captures. Match work by stable evidence:

- debug marker/pass name;
- shader hash or entry point;
- attachment role, format, dimensions, and binding;
- draw/dispatch dimensions and nearby marker hierarchy;
- selected pipeline and descriptor signature.

Record capture-local IDs only after establishing the stable match. Do not require a second capture when the first capture already exposes the broken value or contract.

## Test Hypotheses

For each hypothesis, record:

- status: `Verified`, `Likely`, `Possible`, `Rejected`, or `Blocked`;
- supporting and contradicting evidence;
- smallest experiment whose outcomes distinguish it from alternatives;
- expected observation for each outcome.

Prefer one-variable experiments: export one intermediate, visualize one scalar/vector, replace one input with a constant, bypass one pass, or adjust one parameter at a time. Do not bundle speculative fixes.

## End Each Round

Return a short report with:

1. confirmed comparison baseline;
2. first divergent pass/resource currently known;
3. evidence table with confidence states;
4. ranked hypotheses;
5. next minimal experiment or narrow fix options;
6. exact material needed from the human for the next loop;
7. what remains unverified.

Do not turn the round report into durable documentation. If the case is later resolved and the user asks to preserve it, route to `$curate-rendering-debug-knowledge`.
