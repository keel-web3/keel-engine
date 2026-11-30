# packs/vehicles

Cars, generated. A seed becomes a body (archetype, proportions, parts), a
stance, lights, bumpers, a plate, a drivetrain and a set of physics — and, the
part this README is about, a LOOK: what every panel wears.

This pack is the engine's fullest worked example of the colour contract in
`docs/CONVENTIONS.md` ("Colour is a slot, never a texture coordinate") and
`@keel-engine/bake`'s README ("Shapes, looks and layers"). If you are writing a
generator and want to see the whole chain in one place, read it here.

```ts
// (the SDK: @keel/game-engine/vehicles)
import { generateCar, bodyPaint, wheelPaint, carDecals } from "@keel-engine/vehicles";
import { createLookTable } from "@keel-engine/bake";

const car = generateCar("0x1234");
const table = createLookTable();
const decals = carDecals(car, { pitch, texelsPerMetre: 72 });   // where each decal lands, in panel coordinates
const body = table.add(bodyPaint(car, { decals }));             // the instance's look index
const wheel = table.add(wheelPaint(car));
```

## The chain, end to end

1. **Name the part.** `slots.ts` `BODY_SLOT` gives every panel and material its
   slot — `paint`, `alt`, `glass`, `trim`, `carbon`, `grille`, `neon`, then the
   panels themselves: `hood`, `trunk`, `doorL`, `doorR`, `fenderFL`, `quarterR`,
   `bumperF`, `wing`, `plate`… `WHEEL_SLOT` does the same for a wheel (`tyre`,
   `tread`, `rim`, `hub`, `caliper`, `barrel`, `wall`, `spinner`).
2. **Build solids with that slot as `mat`** (`solids.ts`, `shapes.ts`). This is
   the only place colour is decided. Nothing downstream sees an RGB.
3. **Paint the slots** (`paint.ts`). `bodyPaint`/`wheelPaint` return a
   `LayerPaint`: per slot a ramp (OKLCH hue, chroma, lightness, span), a finish
   that bends the shade onto it, a livery pattern, its own dither screen, a clear
   coat's sheen and a decal. **Every panel is painted on its own** — which is how
   a door off another car, a bonnet in primer, quarters rusting through and a
   sun-faded roof all come out of one look.
4. **Place decals in panel coordinates** (`decals.ts`). A decal is inks and tones
   with its alpha already dithered, stamped at a rect of a panel's own surface
   coordinate (`panelFace`), so it rides the door through every direction and
   every zoom, lit by the door's shade. Where it goes is SCORED — how much of the
   panel the camera sees, how the ink stands off the paint under it, how calm the
   panel is — and the best free panel (or left-right pair) wins.
5. **Draw.** The same look table feeds the live mesh path (`lookMesh` →
   `drawMeshes`) and every baked rung (`planBake` → `drawLayers`). One shape, any
   number of looks.

## Why it is worth the discipline

- A new livery is a row of texels, not a bake. Ten thousand cars in ten thousand
  paint jobs bake the same handful of shapes.
- Stripes and sponsor marks stay put on a panel through a whole animation and a
  deep zoom, because the coordinate is the panel's, not the sprite's.
- No atlas, no mip chain, no filtering — the pixels are exact at any scale, and a
  car can be inspected up close without a second asset.
- Lights are slots too (`lights.ts`), so `uSlotGlow` turns a brake lamp on
  without touching geometry or a texture.

## Anchors: a body as a parameter set

`anchors.ts` is for bodies made by hand rather than rolled from the dials. A body
is a `CarParams` set: length, wheelbase, axle split, wheel sizes, the tyre face's
flush against the flank, ride, roof, steering lock, spring travel, a stow retract,
the tyre-to-arch gap, and global or per-axis scales. `deriveAnchors` turns it
into axles, a track per axle (optionally measured on the shell's real flank
through a `BodyProbe`), arches, contacts, a liner and the body's own named
hardpoints.

- `archFor` sizes each arch for the tyre's whole swept envelope: every steer
  angle to the lock, every lift between droop and bump or the retract. It is the
  smallest arch that keeps the gap.
- A body declares its hardpoints as rules over the derived anchors. When a
  parameter changes, every hardpoint moves with it. `attachAt` places a part on
  a hardpoint by name, mirrored if asked.
- `ANCHOR_TAGS` puts BODY_SLOT's and WHEEL_SLOT's names first, so a part is found
  by what it is.
- `paramsOf(car)` reads a generated car as a parameter set. `wellReport(car)`
  measures `wellsOf` against the swept tyre.

## The rest of the pack

`car.ts` the generated car and its panels · `traits.ts` what a seed rolls ·
`stance.ts` ride height and camber · `bumpers.ts`, `semi.ts`, `service.ts`, `plate.ts` parts ·
`drive.ts`, `physics.ts` how it moves · `metadata.ts` the token's attributes.

**BODY_STYLES and ARCHETYPES are consensus-coupled** — they are read by proving
code, so they are not to be reordered or edited. Non-mintable bodies belong in
`SPECIAL_STYLES`.

## Service vehicles

`service.ts` builds the city's working vehicles as special styles, asked for by name:
`generateCar(seed, { style })` with `"City Bus"`, `"Fire Engine"`, `"Ambulance"`,
`"Police Cruiser"` or `"Dump Truck"` (`SERVICE_STYLES` has them by kind). Seeds vary
the details: a bus's livery and power, a pumper or an aerial ladder, an ambulance's
stripe, a tipper's bed height. Each wears its fleet's paint unless the game pins
another (`traits: { Paint: "Signal Yellow" }`).

- `car.parts.service` holds the kind, its form, its axles and where each beacon sits.
- `car.parts.beacons` is `true` on every one that flashes (all but the bus). Slots 30
  and 31 are the two halves; `carLights(car, { ..., beacon: seconds * 1.5 })` flashes
  them, and they stay dark without a phase. `beaconLamps(car)` gives the spots and
  colours for light on the ground.
- A dump truck's `car.parts.bed` is its bed's inside volume (a pickup's is still
  `true`); `dumpTipPose(car, tip)` poses its `dumpBed` and `dumpRam` components.
