# Contact layers: keep things on the right side of each other

> **Agents: the one command.** From the SKYWAY worktree root:
>
> ```sh
> bun skyway/tools/inspect/journey-gate.ts --rev <commit> --out DIR \
>     [--rule head-into-seat,seated-inside-seat,arm-into-body,leg-into-body,hair-into-body,leg-into-leg,thigh-into-bolster,foot-through-seat,planted-foot-slide,hand-through-prop,car,lounge,unsupported-crouch,gait] \
>     [--actor her|him] [--car wedge|nightwing] [--take board,bay-return,shop-arrival,shop-return]
> ```
>
> Exit 1 on any NEW violation (not in the KNOWN baseline, or more than 1 cm deeper). `DIR/summary.json` is the
> machine-readable list (rule, part, object, depth, tick ranges, worst tick, images). `DIR/REPORT.md` is the same,
> ranked by severity, with a red worst frame (game lens + diagnostic lens) and a contact strip per violation.
> The same named rules run as KEEL unit tests on synthetic fixtures: `node --test packages/entity/test/body-contact.test.ts`.

`@keel-engine/entity/contact-layers` states which object must stay on which side of which body part, and flags every
rendered vertex that goes through, in red. Garment layers (`layers.ts`) keep clothes in order on the body. Contact layers
do the same between a posed actor and the things it touches: seats, floors, doors, car bodies and chairs.

## 1. Tag the objects

A bound lives in the local space of the node it follows (`follow`), so it rides the animated object (door swing, car on a
lift). Generated objects differ per seed and chassis, so derive the bound from the generated triangles. Use a primitive
or an override only where the mesh cannot give you one.

| You have | Use | Relation it serves |
|---|---|---|
| something a body rests on (cushion, floor, footwell, deck) | `topSurfaceFromMesh(tris, { up, minFacing, cell, depth })`: the highest up-facing triangle per grid cell. `depth` is how far under the top still counts as *in* it (the cushion's thickness). | `BELOW`, `MUST_TOUCH`, `NO_SLIDE` |
| something overhead (roof, door edge) | `bottomSurfaceFromMesh(tris)` | `ABOVE` |
| a panel or leaf (car body, door, chair frame) | `shellFromMesh(tris, { thickness, outward })`: a skin `thickness` deep behind each face. Pass the renderer's normals as `outward` when the winding is unreliable. | `NOT_INSIDE` / `OUTSIDE` |
| a rough solid | `boxFromPoints`, `hullFromPoints` (26-DOP, convex), `capsuleFromPoints` | `NOT_INSIDE`, `except` |
| a flat floor or a hand-placed patch | `planeBound(origin, normal, { tangent, halfExtent, depth })` | `BELOW`, `MUST_TOUCH`, `NO_SLIDE` |

Get triangles in the bound's space with `meshTriangles(position, index, matrix, keep?)`, where `matrix` is
`invertAffine(followed.matrixWorld) * node.matrixWorld` (`multiplyAffine`). `keep(cx, cy, cz)` selects triangles by
centroid, for example "the upholstery around the driver's seat". Drop transparent glows, shadows and glass: they are not
solid.

```ts
const objects = [
  { id: "seat.cushion", follow: "car.cabin", bound: topSurfaceFromMesh(seatTris, { cell: .01, depth: .12 }) },
  { id: "door.leaf",    follow: "car.door",  bound: shellFromMesh(doorTris, { thickness: .03, outward: doorNormals }) },
  { id: "car.shell",    follow: "car.cabin", bound: shellFromMesh(bodyTris, { thickness: .03, outward: bodyNormals }) },
  { id: "ground",       bound: planeBound([0, 0, 0], [0, 1, 0], { depth: .5 }) },   // follows "world"
];
```

## 2. State the relations

Write one rule per line. `BELOW`, `ABOVE`, `OUTSIDE`, `MUST_TOUCH` and `NO_SLIDE` read *object REL parts*. `NOT_INSIDE`
reads *parts NOT_INSIDE object*. Body parts accept globs.

```
seat.cushion BELOW driver.* except-parts driver.hand.* during descent|seated tol 12mm
seat.cushion MUST_TOUCH driver.pelvis,driver.thigh.* during seated tol 12mm
ground BELOW driver.sole.* tol 4mm
ground NO_SLIDE driver.sole.* tol 12mm contact 4mm
door.leaf OUTSIDE driver.* except-parts driver.hand.* while door<1 tol 5mm
driver.* NOT_INSIDE car.shell except car.cabin tol 1cm
```

- `BELOW` and `ABOVE` measure along the surface's own normal, not world Y, so a pitched cushion is measured correctly.
- `during a|b` makes the rule active only when the tick's `phases` include one of the listed tags. `while sig<1` gates it
  on a signal.
- `except obj` excuses vertices inside another volume. `except-parts` excuses body parts, for example a hand that pulls
  the door.
- `tol` is the allowed penetration (or gap, for `MUST_TOUCH`). Calibrate it against the sculpt and the material: seat
  foam compresses about 1 cm, a boot sole about 4 mm, and a garment guard is a few mm. Never calibrate it against the
  take you are judging. `near` sets the amber band (default: half the tolerance).
- `NO_SLIDE` anchors each vertex where it landed (in the surface's space) and reports how far it skates while it stays
  within `contact` of the surface. A rolling heel or a step lifts the vertex and releases its anchor.

## 3. Check every tick

Pass the actor's rendered vertices: CPU-posed garments, GPU skin read back with the same bone matrices, in world space.
Give each vertex a body part. `labelBySegments(positions, segments)` names vertices by the nearest posed bone.

```ts
const layers = createContactLayers({ objects, rules });
const report = layers.check({ tick, seconds, clip: "transfer@0.62", phases: ["transfer", "descent"], signals: { door },
  transforms: { "car.cabin": cabin.matrixWorld.elements, "car.door": hinge.matrixWorld.elements }, body });
const log = createContactLog(); log.add(report);           // worst tick per rule x part over the take
```

For the seat inspector, `createFrameEvaluator(layers, { label, context })` adapts this to its `--contacts` hook (the
`ContactFrameInput` → `ContactFrameResult` shape): marks per mesh id and vertex, 0/1/2.

The detector is a grid. Body vertices are hashed into 1 cm cells. Each object's world box selects candidate cells. For
volumes, one representative per cell is tested and only cells that could reach the threshold are refined. Signed distance
is 1-Lipschitz, so the result is exact for every vertex (a test proves it against brute force). A full SKYWAY body of
about 200k vertices against a car takes about 50 ms per tick.

## 4. Read a red flag

```
FAIL seat.cushion BELOW driver.* ...: driver.calf.right 4.0cm below the top of seat.cushion (tol 1.2cm)
     worst tick 199 3.317s transfer@0.62 at [0.531, 0.376, 0.185] (6/278 ticks red, first 196, last 201)
```

Each line gives the rule, the body part, how far it went through, the worst tick with its clip address, the world point,
and how many ticks were red. On the images, red dots are vertices beyond tolerance and amber dots are near misses. They
are drawn x-ray (not depth-tested) over the real frame. The heat panel is an orthographic x-ray of the body, with
flagged 1 cm cells shaded by depth.

What to do with it:

| red says | likely fix |
|---|---|
| pelvis/thigh BELOW the cushion | the seat pin (H-point) or the drop is too low, or the rig loads against a plane that is not the mesh |
| calf/boot BELOW the cushion during the transfer | the swing-in path cuts the bolster or cushion front: lift that foot's key or route it wider |
| `NOT_INSIDE car.shell` at the sill | the leg crosses the sill below its top: raise the sill clearance key |
| `door.leaf OUTSIDE` | the door moves while a limb is in its arc: retime the door against the body, or move the limb |
| `NO_SLIDE` | a planted foot is moved by the solver (a stance change, an IK target): plant it, then step |
| `MUST_TOUCH` | the pose claims to be seated but nothing touches the cushion |

Depths in a thin slab are capped at its half-thickness. Depths in a shell are capped at its skin (3 cm by default), so
`3.0cm` means *at least* 3 cm. Check how many vertices and ticks are red to judge the extent.

## 5. Prove a check before you trust it

Break the fixture (lower the seat anchor, swing the door through the leg, push a sole under the floor). Show that the
check reports the part, tick, clip and depth with a red image. Then restore it and show that it passes. If the shipped
take already fails, do not loosen the tolerance. Keep the test as an expected failure (`test.failing`) and hand the
report to the artist. See `packages/entity/test/contact-layers.test.ts` (synthetic) and SKYWAY's
`skyway/tools/inspect/contact-layers.test.ts` (the real seat transfer and lounge chair).

## Named body rules (`@keel-engine/entity/body-contact`)

Reusable presets on the same grid. `contactPresetRules(names, { body, seatPhases, seatedPhases, footPhases, floors, props })`
returns parsed rules; rule ids are the preset name, or `name:sub` when a preset expands (`arm-into-body:left-torso`).

| preset | what it catches | objects it needs |
|---|---|---|
| `head-into-seat` | head, hair, neck, shoulders inside the seat back or headrest beyond 12 mm foam, every seat phase | `seat.back` |
| `seated-inside-seat` | torso, shoulders, head, neck, hair inside the seat back while seated | `seat.back` |
| `arm-into-body` | upper arm, forearm, hand inside the own torso (incl. hips) or a thigh; shoulder root and armpit excused (9-10 cm sphere, the film checker's rule) | `self.torso`, `self.leg.*`, `self.shoulder.*`, `self.crotch` |
| `leg-into-body` | thigh, calf, boot inside the own chest (a knee hauled into the chest) | `self.chest`, `self.crotch` |
| `hair-into-body` | hair inside the own chest or arms | `self.chest`, `self.arm.*` |
| `leg-into-leg` | one leg inside the other (thighs crossing in the walk), crotch excused | `self.leg.*`, `self.crotch` |
| `thigh-into-bolster` | pelvis, thighs, calves below the upholstery top (cushion and both bolsters) beyond 12 mm | `seat.upholstery` |
| `foot-through-seat` | soles and boots below the upholstery top (the boot travelling to the pedal through the bolster front) | `seat.upholstery` |
| `planted-foot-slide` | a planted sole sliding more than 12 mm on any floor | `ground`, `footwell`, ... |
| `hand-through-prop` | hands below any prop or affordance top (armrest, rail) beyond 6 mm | `prop.*` |

- `seatFromTriangles(cabinTriangles, { seatX, cushionZ })` is the one seat helper: `seat.upholstery` (top-facing faces
  in the bucket, highest wins; `height(x, z)` is the surface the rig loads the legs on, same selection as
  `seatSurfaceFromCar`) and `seat.back` (seat back and headrest as a 4 cm foam skin).
- `selfContactObjects()` + `selfContactBounds({ torso, chest, legs, arms, shoulders, hips })` give the self skins per
  tick from the posed triangles (`ContactTick.bounds`): dynamic objects have no static bound.

## Gait (`@keel-engine/entity/gait-review`)

`gaitReview(samples)` over one walking span (one sample per fixed tick: pelvis, hips, shoulders, heel/toe and ground per
foot, knee flexion, ankles, wrists) returns metrics with a nominal band and ok/amber/red: cadence, stance %, heel-first
strikes, toe-offs, knee flexion at loading and in swing, pelvis bob and rotation, shoulder counter-rotation, arm swing
against the same-side leg, step width and midline crossing (against the stride-averaged travel line, so lateral sway
does not shrink them), and stance skate. The journey gate reports every walking span with these numbers.

## Enforce the layers at runtime (`@keel-engine/entity/layer-solver`)

Contact layers and the journey gate **detect** overlap after the fact. The layer solver **enforces** the layer graph while
the scene runs, every frame, and logs what it had to fix.

- **Boundary set, one per object type.** A car type (cushion, back, headrest, bolsters, sill, wheel, floor) or a person.
  It holds signed-distance primitives in object space (plane, sphere, capsule, oriented rounded box) and anchors
  (H-point, heel points, grips, handle). Derive it once from the mesh or author it, then `freezeBoundarySet` it.
  The result is versioned and hashed. Scenes only place it, with `placeBoundarySet(set, object.matrixWorld)`: a scene
  cannot define or offset a boundary. `sameBoundary(objectSet, sceneSet)` fails with the differing path.
- **Layer graph.** `DEFAULT_LAYER_RULES` says seat NOT_INSIDE body, with 10 mm foam that counts as touching. It also
  covers floor/feet, door/sill/wheel, the body's own torso vs its arms and thighs (`self:`), and hair vs torso and
  seat back.
- **Body.** Joint positions, capsule proxies per bone, the spine (pelvis to head), and limb chains (root, mid, end,
  attach, planted). Hair guides and garment hems are point strands.
- **Resolve.** A spine proxy bends the spine with a ramp; the pelvis moves only when the pelvis itself is in. A limb
  proxy pushes the knee or elbow and re-solves two-bone IK, keeping a planted foot or a grip where it is. If the limb
  cannot clear with its end held, the push escalates to the root (pelvis or chest). Strands are pushed point by point.
  Corrections blend at a bounded speed (default 6 mm/frame), so nothing pops, and relax back when the overlap ends.
- **Report.** Every correction is logged with frame, part, layer, raw depth, resolved depth, the correction and how it
  was made. `report()` returns judged spans. RED means the authored pose is more than 2 cm inside, the correction is
  held 30+ frames, or it is still inside after the solve: an authoring defect for the gate. The solver backs the
  animation up; it never hides one.

```ts
const wedge = freezeBoundarySet(deriveOrLoad("wedge"));        // once per car type
const solver = createLayerSolver();                            // DEFAULT_LAYER_RULES
// every frame:
const { joints, strands, corrections } = solver.step(frame, body, placeBoundarySet(wedge, car.cabin.matrixWorld.elements));
```

Proof: `packages/entity/test/layer-solver.test.ts`. It breaks head into headrest, back into seat back, arm into ribs,
thigh into bolster (pelvis low) and foot through floor. Each resolves to within the skin, with the correction logged,
joint speed bounded and the planted end kept. Clean poses are untouched, foam within the allowance is no violation,
and a scene override is caught. Cost is about 1.7 ms per frame for two bodies that are both in violation plus a car,
on a loaded M4 Max.
