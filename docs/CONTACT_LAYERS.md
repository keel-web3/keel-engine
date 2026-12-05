# Contact layers: keep things on the right side of each other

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
