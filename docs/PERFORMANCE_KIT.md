# Performance kit: packs, actions on sockets, and the residual

Characters in KEEL act on objects without any per-object code. A scene says which content it needs. A body acts on an object through that object's sockets. After every pose the engine reports whether the object needs an override.

Almost all of this already existed; this note shows where each piece lives. The one new piece is `@keel-engine/entity/affordance-actions`.

## 1. Packs: a scene declares what it needs and gets exactly that

Packs and modules are manifests: `defineManifest` in `@keel-engine/runtime` with `needs` and `provides` (kind `pack` for content). To build a scene:

1. `closureOf(sceneId, workspace)` walks `needs`, including every provider of a `contract:` it needs.
2. `resolveModules` orders that closure.
3. `bundleModule` bundles each module once and links the others by id (`ctx.use`).

A module two packs share is therefore carried once. A scene that doesn't need a pack carries none of its code.

`packages/keel/test/pack-union.test.ts` measures this on the engine's own packs:

| scene declares | modules | bytes |
|---|---|---|
| `packs/humans` (people; walk-only scene) | runtime, core, scene, entity, humans | 188,254 |
| `packs/vehicles` | … + bake, vehicle, vehicles | 1,005,083 |
| both (Bay 07) | the union | 1,009,867 = 188,254 + 1,005,083 − 183,470 (runtime, core, scene, entity, once) |

The walk-only scene's closure contains no `packs/vehicles`, `keel/vehicle` or `keel/bake`. Each pack bundled on its own starts on a page. Packs extend packs the same way: a pack lists the other in `needs`.

## 2. Actions on sockets

| piece | where it lives |
|---|---|
| object sockets | `@keel-engine/object`: `grab`, `seat`, `top`, `anchor`, … (pos, normal, extent) |
| body sockets | the humanoid contract (`entity/bodies.ts`): `hand.L/R` (palm centre, palm out −y, a held grip along x), `foot.L/R` |
| actions | `entity/affordance-actions.ts`. An action is the verb that joins one body socket to one object socket |

| action | body | takes sockets | contact rules (contact-layers grammar) |
|---|---|---|---|
| `grip` / `release` | hand | grab | `hand.* NOT_INSIDE obj`, `obj MUST_TOUCH hand.palm` |
| `brace`, `push` | hand | grab, anchor, top | as grip |
| `sit` | hips | seat | `obj BELOW hips.*`, `obj MUST_TOUCH hips.pelvis` |
| `step-on` | foot | top, anchor | `obj BELOW foot.sole`, `obj NO_SLIDE foot.sole` |
| `look-at` | head | any | none |

Behaviour:
- `trigger(name, { side, socket, override })` returns `at(t, socketNow)`, giving the phase (reach, hold, release), the IK weight, the target frame and the finger curl.
- The socket can move. `socketOnPart(localSocket, partMatrix)` carries a socket declared on a moving part (a steering wheel's rim) with that part.
- The same `grip` works on a wheel, a door handle, a rod or a gun's grip. Only the socket differs.

**Overrides.**
- An object (or its type, or a generated seed) may adjust an action at one of its sockets: `offset` and `approach` in the socket frame, `roll` about the bar, `curl`, and `timing`.
- `layer(type, object, seed)` stacks them. Offsets add; everything else replaces.
- Overrides live with the object's declaration, in the project that makes the object.

**Residual: when an override is needed.** `actionResidual(action, socket, override, posed, surface?)` measures the posed palm or sole against the target frame. It reports position, turn, the deepest fingertip into the object, and the largest fingertip gap. It answers with one line:

- `default OK fixture.rod grip grip: 0 mm, tips 0 mm in / 2 mm off`
- `NEEDS OVERRIDE fixture.handle grip grip: fingers 7 mm into handle; suggest curl -0.08`: layer the suggestion over the object and the same check passes (`override OK`).
- `NEEDS OVERRIDE …: hand 3.0 cm off frame; suggest offset [-0.030, 0.000, 0.000]`: the object's declared frame is off where hands really hold it.
- `NEEDS POSITION …: out of reach: hand 25.5 cm short; move the body [..]`: no override of the object can fix this, so the body has to come closer.

Tolerances per action: frame 15 mm, turn 0.35 rad, fingertips 4 mm in and 12 mm off. Tests: `packages/entity/test/affordance-actions.test.ts` (rod, thick handle, out of reach, a misdeclared frame, a turning wheel, override layering, every rule parsing).

## 2b. Toss: hold a prop, then let it go with a throw

`@keel-engine/entity/prop-toss`. One generic action for anything a hand lets go of: a cigarette butt, a dropped weapon, a
thrown can. Only the preset and the release differ.

- `tossProp({ p, dir, carry?, floor }, { preset, prop, body, objects })` returns `at(t)`: held until `preset.release`
  (the wrist flick), then the free prop's position, velocity, spin, phase (`air`, `bounce`, `skid`, `rest`) and ember glow.
  It lands on the floor (a height or a heightfield), bounces once, skids and stays at `restP`.
- The motion model is the SKYWAY film's flick (`flick.ts butt()`), generalised. With the `flick` preset it reproduces the
  film's butt to 2e-13 m (SKYWAY `skyway/src/prop-toss.test.ts`), so the website's toss is the film's motion.
- Ember: `max(min, e^(-hit/tau))` on the floor, optionally out over a few seconds (`outAfter`, `outTau`).
- Gate: `rules` = `floor BELOW prop.<prop>`, `prop.<prop> NOT_INSIDE <body>`, `prop.<prop> NOT_INSIDE <object>`; and
  `tossClearance(toss, { car, body })` sweeps the path against signed distances and reports the first pass-through.
- Tests: `packages/entity/test/prop-toss.test.ts` (short arc, never under the floor, stays put, the ember goes out, a
  heightfield, a throw into the car fails and the throw away passes, rules parse).
- SKYWAY's first user: `skyway/src/cig-toss.ts`, Her and Him toss the cigarette before boarding.

## 3. A new car or scene in ten lines

```ts
// the scene (a manifest): people + vehicles; nothing else is bundled
export const manifest = defineManifest({ id: "scenes/bay07", version: "1.0.0", kind: "game", needs: ["packs/humans@^1", "packs/vehicles@^1"] });
// the car's wheel exposes two grab sockets, declared in the car's frame and carried by the wheel node
const grips = liveWheelGrips(car, cockpit.wheel);                       // SKYWAY: skyway/src/cars/wheel-affordances.ts
const override = layer(TYPE_DEFAULT, CAR_OVERRIDES[model]?.[who]?.["grip.right"]);
const grip = trigger("grip", { side: "right", socket: grips.at("grip.right"), override });
const { frame, weight, curl } = grip.at(t, grips.at("grip.right"));    // drive the hand's IK to frame
const r = actionResidual("grip", grips.at("grip.right"), override, { palm, tipDistances });
if (!r.ok) console.log(r.line);                                         // NEEDS OVERRIDE … suggest offset [...]
for (const rule of grip.rules) gate.add(parseContactRule(rule));        // the journey gate checks the same contacts
```

## 4. SKYWAY: the first users

- **Seated drive.**
  - The Bay 07 drive-off now runs the film's own driver (`skyway/src/film-drive.ts`). The game's drive second d is film second 9.6 + d on the same route, posed by the film's `car.pose`.
  - Its right hand rides the wheel: 0 mm drift in the wheel's frame over 1.2 rad of steer, finger pads within 7.4 mm of the rim. The old path drifted 10 cm.
  - The wheel's `grip.right`/`grip.left` are KEEL grab sockets (`skyway/src/cars/wheel-affordances.ts`). `wheel-affordances.test.ts` runs `actionResidual` on the film's posed hand on Nightwing and Wedge.
  - For now driver.ts's own grip solver places the hand. Moving that solver into KEEL is the last step of `KEEL_DATA_MIGRATION.md`, with its owner and behind the zero-change gate. Until then the grab socket and the residual are the shared contract, and the solver is the film's single implementation.
- **Boarding, walking, sitting.** The boarding artist and the gait animator own these, and they use the same sockets: `door.handle` (grab), `door.edge` (anchor, push), `seat` (sit), `sill`/`footwell` (step-on).

## 5. Cost of a new car, before and after (measured on this run, not estimated)

**Before** (Nightwing → Wedge retarget, `pairing/NOTES.md`, the animation artist's log):
- 12 per-car numbers plus 9 shared keys were set by eye.
- That took 6 study builds, 3 rounds of 4-combo films and about 9 still batches, at about 4–6 min per adjustment.
- One brace was 10.8 cm off any surface and was only found by a separate measurement.

**After:**
- The car declares its sockets and its overrides start empty.
- The residual prints the per-socket verdict and the override to paste, from one test run (about 1–2 min per body × car on this Mac under load, mostly the driver build).
- The seated drive needs nothing per car: it is the film's driver on that car's cockpit.
