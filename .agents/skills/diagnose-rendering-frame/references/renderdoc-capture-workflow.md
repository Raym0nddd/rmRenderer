# RenderDoc Capture Workflow

Use this procedure when one or more `.rdc` files are primary evidence. The project-level contract, input manifest, and report format are defined in `docs/validation/renderdoc-ai-debugging.md`.

## Investigation Boundary

- Treat one symptom, one fixed scene/camera, and its paired or repeated captures as one case.
- Store working artifacts under the ignored `renderdoc/debug/<case-id>/` directory.
- Do not commit raw captures, bulk exports, AI transcripts, or event-by-event notes.
- A report from one round remains provisional until a discriminating experiment confirms it.

## Establish the Case

1. Read the manifest, screenshot annotations, reproduction steps, and logs before opening the capture.
2. Verify that comparison captures share scene, camera, resolution, frame timing, content revision, graphics settings, and GPU path unless a difference is intentional.
3. Record the intentional variable, such as `GTAO=None` versus `GTAO=GTAO`.
4. Identify the exact target region using image coordinates or a crop, not only a prose description.

## Trace Evidence in Order

1. Find the final image and the event that writes the target pixel or region.
2. Walk backwards to the first pass where the two captures diverge materially.
3. Inspect that pass's inputs, output, dimensions, format, mip/layer, pipeline, descriptors, constants, draw/dispatch dimensions, and debug label.
4. For geometry, inspect mesh input, depth, primitive ownership, interpolation, culling, and normal/tangent data.
5. For screen-space effects, inspect depth reconstruction, normal encoding, sample radius, thickness/bias, edge handling, temporal inputs, denoise/upsample, and composite math.
6. Check producer-consumer synchronization and image layouts only after identifying the relevant resource chain.

Do not assume Pixel History supports every target. Compute storage images often require texture inspection, shader debug, resource export, or a temporary diagnostic output instead.

## Compare Paired Captures

Event IDs and resource IDs can shift between captures. Match work by stable evidence:

- debug marker/pass name;
- shader hash or entry point;
- attachment role, format, dimensions, and binding;
- draw/dispatch dimensions and nearby marker hierarchy;
- selected pipeline and descriptor signature.

Record both capture-local IDs only after establishing the stable match.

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
