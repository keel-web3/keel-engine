# Reviewing animated art in KEEL

## Agents: troubleshoot motion from text first (timeline -> at -> explain)

Agents read numbers, not video. Each game wires one CLI over the KEEL pieces (contact layers and the named body rules in
`@keel-engine/entity/body-contact`, gait review in `.../gait-review`, the event log and cause classifier in
`.../motion-trace`). In SKYWAY:

```sh
bun skyway/tools/inspect/motion.ts timeline --rev <commit> --actor her --car wedge --take board   # beats, supports on/off, slides, violation spans
bun skyway/tools/inspect/motion.ts at       --rev <commit> --actor her --car wedge --tick 252     # one tick: pose, supports, hits, ring widths, bone lengths
bun skyway/tools/inspect/motion.ts explain  "her-wedge|board|head-into-seat|driver.head@252" --rev <commit>
bun skyway/tools/inspect/motion.ts diff     --rev <before> --rev <after> --actor her --car wedge  # NEW / GONE / WORSE / BETTER per rule and part
bun skyway/tools/inspect/motion.ts sheet    --rev <commit> --actor her --car wedge                # contact strip, red overlays
bun skyway/tools/inspect/motion.ts gate     --rev <commit> --out DIR                              # = journey-gate.ts, exit 1 on NEW
```

`explain` traces clip -> anchor space -> world -> solved pose -> rendered vertices and names one cause (timing, anchor,
solve, pose, deformation, geometry, camera) with the owning file and function. Fix the owner it names, then rerun the
same `explain` id and `diff` against the previous commit. Output is short by default; add `--verbose`. Then watch the
take as below: the CLI finds and localizes defects, the picture review still judges the art.

Start with the authored film, model and scene. Record which shot supplies the lens, silhouette, material response, scale and performance. If an action is new, identify the closest reference for each element. Preserve the artist's proportions and lighting in the ordinary player view.

## Artist and independent critic

1. Record the whole player journey through normal controls. Keep the start, anticipation, contact, weight transfer, hold, release and next shot. Include the return trip, alternate actors and assets, portrait and desktop. Record audio when timing matters. Record the source and build identities, body, costume, object, lens, viewport, input, capture rate, and whether this is normal gameplay or an inspection fixture.
2. Watch the full take at normal speed. Compare matched shots with the original. Step through **every recorded frame** of each changed action and both adjoining cuts. Mark anything unreadable or hidden. Use additional front, side, rear and three-quarter inspection views to resolve depth and silhouette while retaining the normal camera as its own review. Slow host captures can miss poses. Use the fixed-step capture path to cover those intervals.
3. In the picture, check the outline and internal form, material and illumination, weight shifts and joint flexion, foot and hand plants, contact with the actual surfaces, occlusion, lens movement, screen hierarchy and sound sync. For a staged cut inspect the final outgoing and first incoming frames for a flash, duplicate actor or equipment popping through.
4. Record each defect with its clip, frame span, camera, expected reference detail and visible difference. The artist changes the source, then supplies the same take from the new build. A second reviewer watches the full revised take and its neighbors, records which findings persist and lists all uncovered shots. Leave an occluded joint, missing driver, unrecorded input or untested device open. The owner makes the art-direction call.

## Evidence tools

Use the ordinary renderer for the beauty take. The capture package also exposes fixed-step film and still export. For one complete take:

```sh
python3 tools/review_frames.py boarding.webm original-cockpit.png review/boarding --revision COMMIT
ffmpeg -i boarding.webm -vf "select=eq(n\,135)" -frames:v 1 frame-135.png
```

The first command requires Python 3.11+, Pillow, ffprobe and ffmpeg. Each numbered sheet contains the reference and up to eight consecutive source frames. The index records source timestamps, hashes and frame count. Zoom the full-resolution source frame for detail. The sheet shows what the recording captured. Logged simulation steps and browser paints can have different rates.

For a matched pose and lens, render a separate binary mask of the visible object or body part, white on black, including the same depth occluders. Compare against the accepted art mask. Treat side, front and rear views independently. A threshold belongs to a specific shot and expected change. A mask of a whole scene can hide a missing calf.

```sh
python3 tools/compare_silhouettes.py original-side-leg.png candidate-side-leg.png --min-iou 0.9
```

The output gives excess and missing pixels, the bounding boxes and intersection over union. A deliberate pose or camera change requires a new matched reference. Check photometric details in the beauty take because binary masks discard shading and material.

Import `measureSpanRatios` and `jointFlexionDegrees` from `@keel-engine/entity/motion-review` in pose tests. Pass rest and posed XYZ buffers for the **rendered clothing or object** in the same units, with corresponding vertex pairs across width, depth and length. Evaluate every authored timestep, both sides and the poses between keys. Track the worst frame, body part and view. Calibrate ranges against the original sculpt and intended movement. For seating, additionally evaluate contact against the finite surface of the real cushion, the sill and the floor during entry, hold and exit. A passing joint solve alone says nothing about the surrounding skin or how the shot reads.

Named attachment checks measure actual rendered equipment or clothing landmarks against the solved rig. See the
[attachment audit](ATTACHMENT_AUDIT.md) for portable declarations and machine-readable first and worst frame reports.

Run the tool regressions with `python3 tools/test/test_visual_review.py` and the entity package's `test/motion-review.test.ts`.

## Fixed-step inspection on the shipped meshes

`@keel-engine/entity/motion-inspect` is the generic half of an anchor/contact inspector.
The host keeps its own sequencer, sampler and rig and hands over posed world-space
vertices per tick; the module never plays a clip, so the inspector cannot drift from
what ships. It provides tick addressing (`fixedTicks`, `firstTick`, `tickWindow`,
`segmentClock` for `stage@fraction`), a CPU copy of 4-bone linear-blend GPU skinning
(`skinLinearBlend`) so stills show the skin the shader draws, a deterministic
depth-tested flat rasterizer with anchor axes, markers and labels (`rasterize`,
`drawAxes`, `drawText`, `composeSheet`; PNG via `motion-inspect-png`), and rendered-surface
measurements: caliper widths of a sculpt-selected ring across many bearings
(`selectRing`, `ringWidths`), knee direction along a forward (`kneeLead`), vertical
surface height from the real triangles (`surfaceHeight`), planted-contact drift
(`plantTracker`), and a check log that keeps the worst tick per check and body part
(`createCheckLog`, `formatCheck`). Keep chassis- or scene-specific anchors, beats and
cameras in the project. Prove each check by breaking a fixture and watching it fail at
the broken tick before trusting a pass.

In `frames.json`, `capture_cadence` locates the longest gap between recorded frames and summarizes the median and 95th percentile. `identical_thumbnail_runs` lists consecutive frame ranges whose decoded review-sized pixels match exactly. Inspect those times in the take. An intentional hold can yield identical frames, and a recorder can drop frames independently of the renderer. For performance findings, retain the browser frame timings alongside the clip.

For rendered anchor continuity, signed bend limits, and an offline skeleton view, see [Attachment review](ATTACHMENT_AUDIT.md).
