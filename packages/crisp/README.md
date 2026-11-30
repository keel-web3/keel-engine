# `@keel-engine/crisp`

Importance and crisp layers. Module `keel/crisp@0.1.0` (`kind: "runtime"`, needs
`keel/lit`, `keel/lod`). Recipes mark the parts that carry meaning (text, faces,
detail) by **importance**. The renderer then keeps those parts legible while the rest
is stylized or drawn at a lower resolution. It either exempts them from the
stylization in the scene pass, or draws them again on a **crisp layer** at output
resolution and composites that layer back over the stylized frame, depth-tested and
under glass and smoke. Ported from SKYWAY · REDLINE (`skyway/src/crisp.ts`,
`src/post.ts`). The scene-alpha code is the film's, so its passes read it unchanged.

```ts
import { applyImportance, createCrispUniforms, createCrispLayer, createCrispComposite, planCrisp, crispRungAt } from "@keel-engine/crisp";

const u = createCrispUniforms();                       // shared by every importance material
applyImportance(root, { "sign.text": "text", "car.plate": "text", "bust.face": "face", far: "background" }, u,
  { featureM: (node, c) => (c === "face" ? 0.09 : 0) }); // what the recipe's parts mean
const crisp = createCrispLayer(renderer, { uniforms: u });
const composite = createCrispComposite(renderer, crisp);

// each frame
const plan = planCrisp(width, height, crispRungAt(quality.scale), { pixel: 2 }); // the look's pixel; the ladder's rung
crisp.setPlan(plan);
renderer.setRenderTarget(scene); renderer.render(stage, camera); // scene pass at plan.scene
crisp.render(stage, camera);                                      // crisp pass at plan.crisp
stylizeInto(styled);                // the piece's own pass: multiply its amounts by 1 - crispExempt(alpha)
composite.render(styled.texture, scene, camera, null);
```

`tools/signs-demo.ts` is the worked example: a seeded street of signs, a car with
modelled plate lettering, and a bust. `tools/crisp-sheet.mjs` renders it at several
rungs, with and without importance (see "Evidence" below).

## Classes and rules

| class | default route | minPx | dissolvePx | meaning |
| --- | --- | --- | --- | --- |
| `text` | crisp | 7 | 3 | lettering, numbers, logos |
| `face` | protect | 6 | 0 | eyes, mouths, expressions |
| `detail` | protect | 3 | 0 | a needle, a key's teeth |
| `normal` | stylize | – | – | everything untagged |
| `background` | stylize | – | – | what may degrade first |

Sizes are **output pixels**: a feature's size on the canvas, such as a glyph's cap height or an eye.

- **stylize**: the scene pass draws it like everything else.
- **protect**: it stays in the scene pass, but exempt from cel bands, the palette snap, the
  dither screen and ink. When the scene's pixels get too coarse to hold it (feature in scene
  pixels < `minPx`), it moves onto the crisp layer.
- **crisp**: it is drawn again on the crisp layer whenever there is one.
- Below `dissolvePx` the feature cannot be read at any resolution, so it joins the stylized
  world. This is SKYWAY's readable range, a per-pixel dissolve that stays stable from frame
  to frame. Set `dissolvePx: 0` to keep text crisp at any size, as SKYWAY's hybrid look does.

`importanceRules(overrides)` sets a look's own taste.

`routeFor(rule, outPx, { scenePx, crispPx })` is the **legibility guard**, the same decision
the GPU makes per fragment. Its `enlarge` hint says how much bigger a feature must be drawn
to reach `minPx`. A generator with a size ladder (bigger, fewer glyphs; a simpler face)
picks its rung from it.

## Marking importance from a recipe

- **Parts by name.** `importanceOfPart("plate.text.l2", table)` takes the longest dotted
  prefix the table names. `{ hints: true }` adds `IMPORTANCE_HINTS` (`text`, `label`,
  `logo`, `eye`, `mouth`, …). `applyImportance(root, table, u)` applies a table to built
  nodes by their `name`.
- **Nodes and materials.** `markImportance(node, c, u, { featureM })` puts a node's meshes
  on the crisp camera layer. It turns their keel/lit materials (`LitMaterial`,
  `ToonMaterial`, …) into importance surfaces through `crispMaterial`. That is an
  `onCompile` patch, and one program serves every class.
- **Vertices.** For lettering merged into a body, the `crisp` attribute
  (`crispAttribute(classes, featureM)`, `partImportance(parts, names, table)`) carries a
  class per vertex. Use `markCrispParts(root)` to set the layer. The material uses
  `CRISP_VERTEX_GLSL` and `crispDepth`.
- **CustomMaterials** written by the piece paste `CRISP_GLSL` (both stages) and
  `CRISP_FRAGMENT_GLSL`. They spread `crispUniformsFor(u, class)` into their uniforms, and
  end the fragment shader with one of these:
  - `crispMasked(col, cls, crispTexelPx(glyphTexels))`: screens and signs. Sample the atlas
    with `crispTexture`, which gives exact texels in the scene pass and a sharp
    footprint-aware filter on the layer.
  - `crispDepth(col, cls, crispMetrePx(worldPos, metres), 1.0)`: modelled lettering. One
    pass draws it and the other discards it.
- **The sprite path** (keel/bake look tables): `importancePaint(paint, c)` gives a
  protected slot `screen: "none"`, so its colours stay its ramp's own entries.

## The scene pass, the crisp pass, the composite

The scene target's **alpha** carries the code. Opaque surfaces write 1, and a piece may use
integers ≥ 1 for its own style classes. An importance surface writes `CRISP_CODE` (0.3).
Veils ride on the code:

- glass (`GLASS_VEIL` blend) adds 0.2 × its coverage;
- smoke (`SMOKE_VEIL`) takes 0.08 × its coverage;
- every other translucent material keeps the code with `guardCrispAlpha(root)`, which sets a
  MAX alpha blend.

The piece's stylize pass reads `crispExempt(alpha)` from `CRISP_DECODE_GLSL`.

`createCrispLayer(renderer).render(stage, camera)` draws only `CRISP_LAYER` (5) into a
half-float colour and depth target of `plan.crisp`'s size, with `uCrispPass = 1`. It then
restores the camera's layers, the background, the clear colour, autoClear and the bound
target.

`crispComposite(col, uv)` (`CRISP_COMPOSITE_GLSL`, or `createCrispComposite`):

- Masked surfaces show where the scene's pixel carries the code. Under a veil they keep their
  crisp lettering, and the veil takes at most half of the pixel.
- A code that a denser layer lifted out of the band is found by depth.
- Additive light in front (a glow, sparks) rides on the crisp colour.
- Modelled lettering is depth-tested against the scene, within one scene pixel's depth slope, under the veil on the
  code of the surface behind it (1 or a piece's own integer style class).

The crisp layer is linear HDR. `CRISP_TONE(c)` maps it to the display (default:
hue-preserving ACES); define it and `CRISP_LIGHT` to match the piece's grade.

## The quality ladder

`planCrisp(w, h, rung, { pixel, rules, grid })` gives the frame's sizes and each class's
rule on a rung. `CRISP_LADDER` uses SKYWAY's scales, 1 down to 0.5. As the scale drops:

| rung | scale | crisp layer takes | exempt | crisp rows (4K) |
| --- | --- | --- | --- | --- |
| 0, 1 | 1, 0.85 | detail, face, text | detail+ | 2160 |
| 2, 3 | 0.75, 0.66 | face, text | detail+ | 2160 |
| 4 | 0.58 | text | face+ | 1836 |
| 5 | 0.5 | text | face+ | 1620 |

Unimportant content degrades first. The scene's pixels go first, which affects normal and
background content. Then detail loses the crisp layer, then its exemption, and faces follow.
Text keeps both to the last rung.

The crisp layer never drops under `min(output rows, 1440)`, so lettering is set at the
pixels it is seen at on every rung. `grid: "semi"` sets it on `round(pixel / 2)` output
pixels for a pixel-art look, shown nearest, matching SKYWAY's pixel look.

A piece with its own ladder maps its scale knob with `crispRungAt(scale)`.

`lodTau(plan, class)` gives keel/lod's pixel tolerance for a class, measured in the pixels
it is drawn at:

- a stylized class gets a scene pixel (background two);
- a class the layer may take gets a crisp pixel.

So LOD coarsens far scenery first and never the lettering.

## Evidence

```sh
uptime   # a GPU render: offload when the 1-minute load is over ~40
node packages/crisp/tools/crisp-sheet.mjs --out=/absolute/dir [--w=1280 --h=720 --seed=7]
```

It writes `reference.png`, `rung{0,2,4,5}-{before,after}.png`, `sheet.png` (a row per rung:
before, after, and 2× close-ups) and `report.json` (sizes, routes and crisp bytes per shot).
The committed sheet is `evidence/crisp-sheet-1280x720-seed7.png`.

Tests: `test/crisp.test.ts` covers:

- classes and recipe tables;
- routes;
- ladder order;
- LOD tolerances;
- CPU/GPU decision parity;
- material patching;
- the layer's frame with a renderer spy.

Vectors: `test/vectors.mjs`.

## Limits

- Additive holograms (no depth, no code) are not covered, as in SKYWAY.
- `crispMaterial` reads `position` for the feature size. Skinned and morphed meshes measure
  their rest pose (fine for a face's size, not exact).
- The composite's depth test assumes a standard (not reversed or logarithmic) depth buffer.
