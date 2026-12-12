# `@keel-engine/core`

The foundation: seeded streams, the frame convention, math, SDF primitives,
OKLCH palettes, looks (what each role of a thing wears), dither screens, the
quantizer, and (optional) the GIF encoder.
No dependencies. Module `keel/core@0.1.0` (`kind: "runtime"`, needs nothing).

```ts
import { createRoll, stream, makePalette, buildPalette } from "@keel-engine/core";
import type { Stream, Palette, LayerScreen } from "@keel-engine/core";
```

A TypeScript port of the proof of concept's `src/core` (`../keel-pixel-engine`),
names unchanged. Most of it is a copy of a NOCTURNES module
(`../keel-nocturnes/src/`); the frame, the **Resolution** helpers and the
wide GIF tables are the engine's own. Both are proven identical, bit for bit:

- `test/poc-equality.test.ts` — every export against the proof of concept's JS
  (streams, rolls, the frame, noise, SDFs, 480 harmonies and builds, every
  threshold cell, screens for targets, quantized buffers, GIF bytes at 1..255 colours);
- `test/nocturnes-equality.test.ts` — the copied exports against NOCTURNES
  itself, including its quantize step on REAL NOCTURNES shade buffers and the
  GIF bytes of real rendered loops.

A reference that isn't on the machine skips its test (`KEEL_POC=path`,
`NOCTURNES=path` point elsewhere). Do not "improve" a copied function: change
it with NOCTURNES and the proof of concept, or not at all.

| Module | From | What |
| --- | --- | --- |
| `rng.ts` | NOCTURNES `rng.js` + `genome.js` (`stream`, `deriveSeed`) | seeds, fixed-slot rolls, float streams |
| `frame.ts` | engine | +z front, +x right, +y up; yaws, local/world, camera basis |
| `math.ts` | NOCTURNES `math.js` | scalars, hashes, loop-safe noise, vec3 |
| `sdf.ts` | NOCTURNES `sdf.js` | signed distance primitives |
| `palette.ts` | NOCTURNES `palette.js` + `genome.js` (harmonies) | OKLCH, palettes, harmony schemes; **engine:** `rampForTarget` |
| `dither.ts` | NOCTURNES `dither.js` + `genome.js` (`screenPair`) | 13 screens (threshold maps), `screenIndex`; **engine:** `screenForTarget` |
| `quantize.ts` | NOCTURNES `render.js` (the quantize step) | shade buffer -> palette indices |
| `gif.ts` | NOCTURNES `gif.js`; **engine:** tables past 32 | GIF89a encoder, delta frames (optional export) |
| `look.ts` | engine | looks: per-role ramps, patterns and finishes through colour profiles; perceptual distance; a pool that keeps a population apart |

## Concepts

**Determinism.** A seed is `bytes32` (`0x` + 64 hex). A generator never calls
`Math.random`: it reads fixed **slots** of the seed (`roll.at(slot)`) or a
private **stream** hanging off one slot (`stream(roll, slot)`). Adding a new
decision means a NEW slot, so existing seeds never reshuffle.

**Palette.** Colours are never chosen: a **harmony** (scheme + base hue) makes
up to four **ramps** (`key`, `accent`, and `outside` or `accent2`), each a run
of tones from dark to light built in OKLCH, laid into a 32-entry table (31 is
kept free: the transparent index when a piece is exported as a GIF).

| Layout | Ramps (base, len) |
| --- | --- |
| one room | key 0..21 (22), accent 22..30 (9) |
| two worlds | outside 0..9 (10), key 10..21 (12), accent 22..30 (9) |
| two inks | key 0..17 (18), accent 18..24 (7), accent2 25..30 (6) |

**Screen.** Light is continuous; it is only ever SHOWN through a screen: a
threshold map `at(x, y) -> 0..1` plus a few tone **steps** on a ramp. A
*layer screen* is `LayerScreen { id, steps, bias }`. Maps depend only on pixel
position, so a still pixel never changes index.

**Resolution.** Assets are resolution-free; the target size decides how they
are shown: `screenForTarget(w, h, pref)` picks a screen that reads at that
size (and fewer tone steps on small targets); `rampForTarget(ramp, shortSide)`
shortens ramps for tiny targets (foot and top kept, even walk between).

## Types

| Type | What |
| --- | --- |
| `Seed` | `"0x" + 64 hex` |
| `Roll` | `seed`, `at(slot)`, `pick`, `index`, `range`, `chance`, `weighted`, `sub(slot): SubStream` |
| `SubStream` | integer stream: `next`, `index`, `pick`, `range`, `chance`, `weighted` |
| `Stream` | float stream: `f`, `between`, `int`, `pick`, `chance`, `weighted` (what every generator draws from) |
| `Weighted<T>` | `[[value, weight], ...]` |
| `Vec3` / `Vec3Like` | `[x, y, z]` / its readonly form (inputs) |
| `CameraBasis` | `{ forward, right, up }` |
| `Profile` | a lathe outline: `{ xs, ys, rmax, ymin, ymax }` |
| `RGB` | `[r, g, b]` bytes |
| `RampSpec` | `{ hues, chroma, lift, top, gamma, shift, coolTop? }` |
| `PaletteRamps` / `PaletteSpec` | `{ key, accent, outside?, accent2? }` / `{ ramps }` (what `buildPalette` reads) |
| `Harmony` | `makePalette`'s spec: `{ scheme, hue, ramps, hues, name, accentName }` |
| `Palette` | `{ colours: RGB[], ramps: PaletteSlots }`; `RampSlot` = `{ base, len }` |
| `Scheme` / `SchemeName` | `[name, weight, (S, hue) => PaletteRamps]` / the nine names |
| `ScreenId` / `ScreenFamily` / `Band` | the 13 screens / ordered, dot, line, noise, pattern / tiny, small, large |
| `ScreenDef` / `ThresholdMap` | `{ name, at }` / `(x, y) => 0..1` |
| `LayerScreen` / `TargetScreen` | `{ id, steps, bias }` / plus `{ family, band }` |
| `ScreenMeasure` / `ScreenGeometry` | what `measureScreen` finds / its period, angle, r, lines |
| `ShadeBuf` / `QuantizeInput` | the full shade buffer / the fields quantize reads (`L`, `accent`, `layer`, `halo`, `cyc`) |
| `QuantizeRamps` / `QuantizerSpec` / `Quantize` / `Region` | the quantizer's ramps, spec, function and `[x0, y0, x1, y1]` |
| `GifSpec` / `GifFrame` | `{ width, height, palette, frames, loop?, once? }` / `{ pixels, delay }` |

## rng.ts

| Export | Signature | Returns |
| --- | --- | --- |
| `normalizeSeed` | `(value: unknown)` | `Seed`; throws `TypeError` on non-hex / too long |
| `seedFromToken` | `(tokenId: number \| bigint \| string, collection = "nocturnes-v0")` | a local gallery seed (FNV-1a) |
| `createRoll` | `(seed)` | `Roll` |
| `stream` | `(roll, slot)` | `Stream` |
| `deriveSeed` | `(seed, label)` | a child seed named by `label` |

```ts
const seed = seedFromToken(7, "wallrun");
const roll = createRoll(seed);
roll.at(0);                                        // 0..65535, same forever
roll.weighted(3, [["cat", 2], ["fox", 1]]);        // "cat" | "fox"
const S = stream(roll, 1);                         // generators draw from S
S.between(0.2, 0.8); S.int(1, 6); S.pick(["a", "b"]);
const hatSeed = deriveSeed(seed, "hat");           // an independent asset seed
```

## stable-seed.ts (`@keel-engine/core/stable-seed`)

The stable seed scheme ("v2"), the default for new seeded code: every draw is
keyed by a stream and a field path, and every pick is weighted rendezvous over
option keys. Adding a field, adding an option or reordering a list never moves
an existing seed. The same bytes on-chain: `contracts/src/StableSeed.sol`
(fields, ints, chances, picks) and `contracts/src/StableSeedRerolls.sol`
(per-token, range and per-field rerolls). `test/fixtures/stable-seed-vectors.json`
is checked by `test/stable-seed.test.ts` and by `forge test` in `contracts/`.

```ts
import { seedStream, createRerollBook, tokenSeedStream } from "@keel-engine/core/stable-seed";
seedStream(seed, "my-game.hero").at("hair").weighted([["short", 4], ["long", 2]]);
```

The algorithm, the rules and the gas figures are in the entity README, under
"Stable seeds: adding attributes without changing existing characters".
`keccak.ts` is Ethereum's keccak256 in 32-bit halves, with no BigInt.

## frame.ts

`FRONT` `[0,0,1]`, `RIGHT` `[1,0,0]`, `UP` `[0,1,0]`; `frontOf(yaw) = [sin, 0, cos]`,
`rightOf(yaw) = [cos, 0, -sin]`, `yaw = atan2(dx, dz)`.

| Export | Signature | Returns |
| --- | --- | --- |
| `wrapAngle` | `(a)` | a in (-PI, PI] |
| `frontOf` / `rightOf` | `(yaw)` | `Vec3` |
| `yawOf` / `yawTo` | `(dir)` / `(from, to)` | a yaw |
| `localToWorld` / `worldToLocal` | `(pos, yaw, p)` | `Vec3` |
| `cameraBasis` | `(eye, target)` | `CameraBasis` (right = up x forward) |
| `moveFromView` | `(viewYaw, forward, strafe)` | `[x, z]`, length <= 1 |
| `fromNocturnesYaw` / `toNocturnesYaw` | `(y)` | `-y` (NOCTURNES turns the other way) |

## math.ts

`TAU`, `clamp`, `sat`, `mix`, `fract`, `smooth` (smoothstep), `tri` (triangle
wave, peak at 0.5), `hash2(x, y, s = 0)` / `hash3(x, y, z, s = 0)` (in [0,1)),
`vnoise2`, `wrapNoise2(x, y, period, s)`, `fbm2(x, y, s = 0, octaves = 3)`,
`loopFbm2(x, y, dx, dy, t, s, octaves)` (drifts and closes over a loop), and
vec3 helpers `v3 add sub scale dot cross len norm` (allocate: keep out of hot loops).

## sdf.ts

All take scalars (no allocation) and return a signed distance (negative inside):
`sdSphere(x,y,z,r)`, `sdBox(x,y,z,bx,by,bz,round=0)`, `sdTorus(x,y,z,R,r)`,
`sdCylinder(x,y,z,r,h,round=0)`, `sdCapsule(x,y,z,ax,ay,az,bx,by,bz,r)`,
`sdHexPrism(x,y,z,r,h)`, `sdEllipsoid(x,y,z,rx,ry,rz)` (a bound),
`smin(a,b,k)`, `sdPolygon(px,py,xs,ys)`, `profile([[r,y],...]): Profile`,
`sdLathe(x,y,z,prof,round=0)`, `sdPlanes(x,y,z,planes)` (stride 4 `[nx,ny,nz,d]`).

## palette.ts

| Export | Signature | Returns |
| --- | --- | --- |
| `TABLE` / `TRANSPARENT` | | `32` / `31` |
| `oklch` | `(L, C, hueDeg)` | `RGB`, chroma pulled into gamut |
| `cmax` | `(L, hueDeg)` | the most chroma sRGB holds there (cached) |
| `wrap` / `hueName` | `(h)` / `(deg)` | hue in [0,360) / "Cobalt", "Amber", ... |
| `buildPalette` | `(spec: PaletteSpec)` | `Palette` |
| `hueCount` | `(spec)` | distinct 30° hue families present |
| `makePalette` | `(S: Stream, force: PaletteForce = {})` | `Harmony`; `force.scheme` / `force.hue` pin them |
| `SCHEMES` / `SCHEME_NAMES` | | the nine harmonies |
| `baseHue` / `ramp` / `accentRamp` | `(S)` / `(S, hues, extra)` / `(S, hue, extra)` | a hue / a room ramp / an accent ramp |
| `rampBudget` / `rampIndicesForTarget` / `rampForTarget` | `(side)` / `(len, side)` / `(ramp, side)` | see Resolution; `rampForTarget` takes a colour array, a length, or `{ len }` (overloaded) |
| `RAMP_BUDGET` | | `[[24,4],[32,5],[48,6],[64,8],[96,11],[128,14]]` |

```ts
const spec = makePalette(stream(createRoll(seed), 0), { scheme: "Duotone" });
const pal = buildPalette(spec);
const key = pal.colours.slice(pal.ramps.key.base, pal.ramps.key.base + pal.ramps.key.len);
const tiny = rampForTarget(key, 32);                    // 5 colours: darkest, 3 between, brightest
```

## look.ts (engine)

What a thing's ROLES wear when it's drawn -- never geometry. A look gives each
role a ramp (hue, chroma, middle lightness, lightness span in OKLCH), a finish
and a pattern, drawn from a seed through a colour PROFILE. Why here, not a
package of its own: it's palette maths (OKLCH, gamut, ramps) like the rest of
this file's neighbours, and everything that needs it (bake, packs' roles)
already reads core. The bake paints baked shapes with looks at draw time
(`@keel-engine/bake`'s look table and layer renderer).

```ts
const look = lookOf(seed, { primary: { stuff: "knit" }, secondary: { stuff: "knit", like: "primary" }, trim: { stuff: "paint" } });
look.roles.primary   // { hue: 205, chroma: 0.14, light: 0.52, span: 0.44, finish: "cloth", pattern: { kind: "bands", freq: 3, angle: 0, width: 4, shift: 0, ink: "trim" } }
rampColours(look.roles.primary!, 5)   // five sRGB entries, dark to light, the finish showing
lookOf(seed, roles, { profile: "neon", pins: { "primary.hue": 120, "trim.pattern": "none" } })
const pool = createLookPool({ threshold: 0.08 });
pool.draw(unitSeed, roles, {}, "anthro-fox|top=tee")   // at least 0.08 from every look already in that group
```

| Export | What |
| --- | --- |
| `LOOK_ROLES` | the 16 roles: `skin fur furAlt hair cloth clothAlt accent dark blush eye primary secondary trim detail glow metal` |
| `PROFILES` | `analogous complementary triad team earthy neon pastel metallic` (`PROFILE_WEIGHTS`: how often each is drawn) |
| `PATTERNS` / `FINISHES` | `none stripes bands spots checks camo gradient trim` / `matte cloth leather metal glow` |
| `lookOf(seed, roles, { profile, team, pins })` | a `Look`: `{ profile, hue, roles, order, signature }` |
| `lookDistance(a, b)` | OKLab ΔE over the leading three roles (weighted 1, 0.8, 0.5), + `PATTERN_STEP` (0.06) for another pattern on the first |
| `createLookPool({ threshold, tries })` | `draw(seed, roles, options, group)`: the seed's look, or a re-roll, clear of its group; `rerolls`, `failures` |
| `rampColours(roleLook, len)` / `rampKey` | a role's ramp / the key ramps are shared by |
| `roleLab`, `finishIndex`, `patternIndex`, `roleIndex` | a role's middle colour in OKLab; the shader's codes |

- **Roles by stuff.** A role says what it's made of (runtime's `RoleSpec.stuff`: cloth, knit, leather, metal, wood,
  bone, skin, fur, hair, dark, glow, paint...), which picks where its colour comes from (skin tones, natural furs
  most of the time, metals, woods; the profile's harmony for cloth and paint), its finishes and its patterns (both
  overridable per role). The first role in the order leads the harmony; `like` wears another role's colour a shade off.
- **Deterministic, pins local.** Every role draws sixteen numbers from its own stream (FNV-1a over `seed:look/role/<r>`
  into mulberry32 -- core's slot streams hash the whole seed per draw, too dear for tens of thousands of looks),
  so pinning one field of one role moves nothing else.
- **Quantised** (hue 5°, chroma 0.01, lightness 0.02, span 0.02): a look's `signature` is stable and ramps are shared.
- **Distinct.** The pool hashes each look's leading colour into OKLab cells a threshold wide, so a draw compares
  against its neighbours only (10,000 looks in ~1 s).

## dither.ts

| Export | Signature | Returns |
| --- | --- | --- |
| `SCREENS` / `SCREEN_IDS` | | `Record<ScreenId, ScreenDef>` / the 13 ids |
| `screenIndex` | `(light, x, y, screen: LayerScreen, rampLen, lums = null)` | ramp index in [0, rampLen); `lums` mixes two tones in light |
| `measureScreen` / `SCREEN_GEOM` | `(at, T = 24)` | `ScreenMeasure` / every screen's geometry |
| `SCREEN_KIND` / `SCREEN_PAIRS` / `KIND_PAIRS` / `screenPair` | `(a, b)` | 0 (never together) .. 4 |
| `bandOf` | `(width, height = width)` | `Band` |
| `screenForTarget` | `(width, height = width, preference = "ordered")` | `TargetScreen` (a family or an id; anything else is a `RangeError`) |
| `TARGET_BANDS` / `TARGET_SCREENS` / `TARGET_STEPS` / `SCREEN_MIN_BAND` | | the tables below |

| band | short side | ordered | dot | line | noise | pattern | steps |
| --- | --- | --- | --- | --- | --- | --- | --- |
| tiny | <= 48 | bayer2 | bayer2 | bayer2 | ign | checker | 3 |
| small | <= 128 | bayer4 | halftone | lines | stipple | bayer4 | 5 |
| large | > 128 | bayer8 | halftone | hatch | stipple | weave | 7 |

## quantize.ts

| Export | Signature | Returns |
| --- | --- | --- |
| `makeBuf` | `(width, height)` | `ShadeBuf` |
| `createQuantizer` | `(spec: QuantizerSpec)` | `quantize(buf, region = null, out = new Uint8Array(w*h), t = 0) -> out` |
| `quantizerFor` | `(paletteSpec, screens, width, height)` | `{ pal, quantize }` |
| `rampsOf` / `lumsOf` | `(pal)` / `(colours)` | `QuantizeRamps` (missing ones fall back) / OKLab L per entry |
| `accentCode` | `({ accent, share })` | the ink code for `buf.accent` |
| `BAYER4Q` / `HALO_SCREEN` / `LAYER_KEYS` | | partial-ink thresholds / `{ id: "bayer4", steps: 3, bias: 0 }` / NOCTURNES' layer order |

Buffer fields read: `L` (light, may exceed 1), `accent` (0 none, 1/2 an accent
ramp; bits 2..5 a partial share), `layer` (index into `screens`; layer 0 reads
the `outside` ramp), `halo` (wear `HALO_SCREEN`), `cyc` (colour-cycle with `t`).

## depth-dither.ts (optional, `@keel-engine/core/depth-dither`)

Depth-and-material dithering: rather than one screen per layer, each pixel
uses a **role's** screen. A role is a depth band, a material family and a
light side, plus an object or a part when an override names one. The plan
picks every role's screen from rules, varies the pick by the scene's seed and
then applies the overrides. Opt-in: the module isn't in `index.ts`, and a game
that never imports it renders exactly as before.

| Export | Signature | Returns |
| --- | --- | --- |
| `planDepthDither` | `(spec: DepthDitherSpec)` | `DepthDitherPlan`: `index(key) -> role`, `table`, `keyOf(role)`, `describe()` |
| `createDepthQuantizer` | `({ width, height, ramps, lums, plan, halo? })` | `quantize(buf, region, out, t, role: Uint8Array, phx?, phy?) -> out` |
| `familyOfMaterial` | `(mat, { glass?, liquid?, glow? })` | a `MaterialFamily` (an unknown material is `organic`) |
| `solidIndex` | `(light, screen, rampLen)` | the nearest step, with no pattern |
| `DEPTH_RULES` / `SHADE_GAMMA` / `SHADE_SCREENS` / `DEPTH_STYLES` | | the rule tables / the shade side's density / its screens under `shade: "hatch"` / one line per screen on what it is for |
| `DEPTH_BANDS` / `MATERIAL_FAMILIES` | | `near mid far` / `glass metal wood stone cloth organic smooth glow sky fog` |

**Spec.** `seed` and the optional fields:
- `steps` per band: near 7, mid 6, far one fewer than mid, fx 4.
- `bias` per band.
- `variety`: 0 makes every role take its first rule; 1, the default, allows the full weighted spread.
- `shade`, `edge`, `aerial`: set any of them to `false` to turn that rule off; `shade: "hatch"` asks for hatched shade sides.
- `overrides`.

**Rules.**
- **Near:** the screen is chosen by material:
  - wood takes lines or diagonals;
  - stone takes bayer4 or bayer8, sometimes a halftone;
  - cloth takes stipple, sometimes ign or bayer8;
  - organic (pumpkins, wax, leather, rubber) takes bayer8 or bayer4;
  - smooth (plastic, ceramic, porcelain) takes only bayer8 or bayer4 and never a grain (no stipple, ign or halftone), and its shade side keeps the lit side's density;
  - metal takes ordered dither, one step more and a little more contrast;
  - glass takes a fine ordered dither.
- **Mid:** the same families, held back. Stone there is the wall, the room's biggest surface: ordered only, bayer4 or bayer8. In halftone a big surface read as a zigzag wallpaper, and in blue noise a near-black wall's few dots read as an even dot grid.
- **Far:** bayer8 or stipple in flat fills (`flat` 2; the sky 1, so a moon's disc keeps its gradient; fog none: even a gentle snap posterized a foggy view into blotches): light snaps to the nearest step, so the pattern shows only in a thin band between tones and distance reads as calm, flat shapes. A light's ink (the moon, a lit window) keeps its gradient.
- **Shade side:** its lit screen, denser (`SHADE_GAMMA` 1.15): the terminator is a change of tone, never a seam where one pattern meets another. `shade: "hatch"` gives it a directional screen of its own (`SHADE_SCREENS`: diagonal or hatch). Glow, glass, metal, smooth, sky and fog keep their lit side's screen and density.
- **Edge:** a near thing's silhouette pixel is a solid run, with no pattern.

The sky is picked first, and no other role takes a screen that `screenPair` marks as clashing with it (score 0).

**Variety.** Each role draws from `mulberry32(fnv1a32(seed|band/family))`, so a
role's pick never depends on which roles were asked for first.

**Overrides** apply in this order: `all`, `bands[band]`, `families[family]`,
`sides[side]`, `objects[key]`, `parts["key/part"]`. Each can set any of `id`,
`steps`, `bias`, `scale`, `contrast`, `pivot`, `gamma`, `phase`, `solid` and
`flat`. An object or a part becomes part of a role's key only when an override
names it, so the table stays small (at most 255 roles).

**Quantizer.** It works like `createQuantizer`. Each pixel reads its role's
screen at `(x - phx, y - phy + phase) / scale`, through the role's contrast,
gamma and flat. `phx`/`phy` are a moving part's whole-pixel shift, so its
pattern rides with it. A halo still uses `HALO_SCREEN`. When a role has
`contrast 1`, `gamma 1`, `flat 0` and `phase [0,0]`, the quantizer gives
exactly the core quantizer's output; a test checks this.

```ts
import { planDepthDither, createDepthQuantizer } from "@keel-engine/core/depth-dither";
const plan = planDepthDither({ seed: "scene-7", overrides: { families: { glass: { id: "bayer8" } }, parts: { "3/lid": { id: "checker", steps: 3 } } } });
role[k] = plan.index({ band: "near", family: "wood", side: "shade" });
const quantize = createDepthQuantizer({ width, height, ramps, lums, plan });
quantize(buf, null, out, t, role);
```

## gif.ts (optional)

| Export | Signature | Returns |
| --- | --- | --- |
| `PALETTE_SIZE` | | `32` (the GIF's `TRANSPARENT` is the palette's 31, exported once) |
| `encodeGif` | `(spec: GifSpec)` | `Uint8Array` GIF89a |
| `encodeGifSteps` | `(spec)` | `Generator<number, Uint8Array>`: yields after each written frame, returns the same bytes |

One global table: 32 colours (5-bit codes, 31 transparent) as NOCTURNES has
always written; a palette of 33..255 colours gets the next power-of-two table
with its last slot kept free as the transparent index (256 colours is a
`RangeError`: no slot left). Frames after the first are delta frames;
identical neighbours merge into one longer frame; `delay` in centiseconds (min 2).
