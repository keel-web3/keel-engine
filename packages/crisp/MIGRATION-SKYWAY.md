# Moving SKYWAY onto `keel/crisp`

This plan is for after the owner approves merging `claude/crisp-layers`. Nothing in
`nocturnes-genesis/skyway` has been changed yet.

The engine module is a generalisation of `skyway/src/crisp.ts` and the crisp parts of
`src/post.ts`. Its scene-alpha codec is the film's:

- `CRISP_CODE` 0.3, band [0.15, 0.62];
- glass veil +0.2 × coverage, smoke veil −0.08 × coverage;
- crisp layer alpha 1 for masked surfaces, 0.5 for depth-tested ones.

So `look.ts` (`STYLE`, `GLASS_VEIL`, `SMOKE_VEIL`, `guardStyleAlpha`) and the film's style
classes keep working unchanged during the move. The move can be done file by file, with a
frame comparison after each step.

## 1. Names

| SKYWAY (`src/crisp.ts`, `src/post.ts`) | `@keel-engine/crisp` |
| --- | --- |
| `CRISP_LAYER` (5) | `CRISP_LAYER` (5) |
| `CRISP_ALPHA`, `CRISP_BAND`, `TYPE_ALPHA` | `CRISP_CODE`, `CRISP_BAND`, `LAYER_DEPTH` |
| `uCrispPass` | `createCrispUniforms().uCrispPass`; `createCrispLayer().render` sets it |
| `uCrispRatio` (crisp px per scene px), `uCrispNorm` | `uCrispPassPx` / `uCrispScenePx` (output pixels per pixel of the pass and of the scene), from `planCrisp` |
| `uCrispText` (the hybrid sets all text crisp) | the look's rules: `importanceRules({ text: { dissolvePx: 0 } })` for the hybrid |
| `CRISP_GLSL` `screenTex(tex, size, uv, rect)` | `CRISP_FRAGMENT_GLSL` `crispTexture(tex, size, uv, rect)` (same filter) |
| `crispFw`, `crispFoot(fw)` (LOD rows by footprint) | `crispFw`, `crispTexelPx(texels)` (the same choice, measured in output pixels in both passes) |
| `ledMask(uv, size)` | stays in SKYWAY: it is the film's LED look, not an engine rule |
| `CRISP_OUT` (readable-range dissolve, `CRISP_NEAR`/`CRISP_FAR`) | `gl_FragColor = crispMasked(col, uCrispClass, crispTexelPx(headlineTexels))` with the text rule's `dissolvePx` |
| `CRISP_OUT_ALWAYS` (cockpit screens) | `crispMasked(col, uCrispClass, 1e4)`: always legible, always on the layer |
| `markCrisp(o)` | `markImportance(o, "text", u)`, or `o.layers.enable(CRISP_LAYER)` for a CustomMaterial that already has the uniforms |
| `TYPE_SURF` (surface.w −2), `markType(root)` | the `crisp` vertex attribute (`crispAttribute`), `markCrispParts(root)`, `CRISP_VERTEX_GLSL` + `crispDepth` |
| `crispW(a)` (STYLE_DECODE) | `CRISP_DECODE_GLSL` `crispExempt(a)` (same expression) |
| `veilCov`, `linZ` and the `[hybridtext]` block in COMPOSITE | `CRISP_COMPOSITE_GLSL` `crispComposite(col, uv)` |
| `post.crispSize(px)`, `crispDiv` | `planCrisp(W, H, rung, { pixel, grid: "semi" }).crisp` / `.crispPx` |
| `LOOKS.*.text` | per-look rules handed to `planCrisp({ rules })` |

## 2. Steps

1. **Dependency.** Add `@keel-engine/crisp` to `tools/link-engine.mjs`'s paths and re-export it
   from `src/engine.ts`, beside `@keel-engine/lit`.

2. **`src/crisp.ts` becomes a thin shim.** Re-export the engine's names under the old ones, so
   callers move one at a time:
   - `CRISP_ALPHA = CRISP_CODE`;
   - `uCrispPass = u.uCrispPass`, where `u` is one `createCrispUniforms()` owned by this file;
   - `markCrisp = (o) => o.layers.enable(CRISP_LAYER)`.

   Keep `ledMask` and `CRISP_NEAR`/`CRISP_FAR` locally until the callers have moved.

3. **Screens and signs.** These are `signs.ts`, `garage.ts`, `nostalgia.ts`, `city.ts` (ad panels)
   and `skywalks.ts`. For each one:
   - spread `crispUniformsFor(u, "text")` into its uniforms;
   - paste `CRISP_GLSL` + `CRISP_FRAGMENT_GLSL` in place of the old `CRISP_GLSL`;
   - rename `screenTex` to `crispTexture`;
   - end the shader with `crispMasked(col, uCrispClass, crispTexelPx(H))`, where `H` is the
     sign's headline cap height in atlas texels.

   The readable range was `CRISP_NEAR`..`CRISP_FAR` (3..5.5 atlas texels per normalised scene
   pixel). For a headline of `H` texels, that is `dissolvePx ≈ H / 5.5 × scenePx` in output
   pixels: about 4 px for a 20-texel headline at pixel 2. Set the clean and pixel looks'
   `text.dissolvePx` from the signs' common headline height and compare frames.
   - City ads: their `uCrispText` gate in `AD_VS` (crisp pass only in the hybrid) becomes
     the rule's `layer`. Clean and pixel get a rung with `text.layer` off, or a text rule
     with route `protect`.

4. **Cockpit screens.** These are `dash-oled.ts`, `rear-lcd.ts`, `hud-screen.ts` and `coldopen.ts`.
   - Replace `CRISP_OUT_ALWAYS` with `crispMasked(col, uCrispClass, 1e4)`.
   - Their LOD picks use `crispFoot(max(fp.x, fp.y)) > LOD_FW`. Change these to
     `crispTexelPx(1.0) < 1.0 / LOD_FW`. That is the same threshold in output pixels per
     texel, and it agrees in both passes.

5. **Modelled type.** These are `vehicle-material.ts`, plus `car.ts pixelText`, `bags.ts`,
   `cig-caddy.ts`, `his-seat.ts` and `purse.ts`.
   - The generators already flag type with `glass: TYPE_SURF`. When the merged geometry is
     built, also write the `crisp` attribute: class `text` with the glyph's height in metres
     (`pixelText`'s `hgt`) for type vertices, and `normal` for everything else.
   - In the vehicle material, swap the `surface.w < -1.5` tests for `CRISP_VERTEX_GLSL`
     (`crispVertex()` after `gl_Position`).
   - End the fragment shader with
     `crispDepth(col, vCrisp.x, crispMetrePx(vWorld, vCrisp.y), <its style code>)`.
   - Replace `markType(stage)` with `markCrispParts(stage)`.
   - Today the clean and pixel looks keep type in the scene, because `uCrispText` is 0 there.
     To keep exactly that, give modelled type the `detail` class and set `detail.route` to
     `"stylize"` in those looks' rules. With the default rules, type would also be crisp in
     clean and pixel. That is a visible change, and it is the owner's call.

6. **`src/post.ts`.**
   - `frame()` builds `planCrisp(W, H, rung, { pixel: p.pixel, grid: "semi", rules: lookRules[look] })`
     from a rung made from `src/perf/quality.ts`'s live quality:
     `{ scale: Q.scale, crisp: Q.scale, promote: "text", protect: "face" }`.
     Setting `crisp: scale` keeps the film's crisp-field rows (H ≤ 1440 ? H : clamp(H × scale, 1440, 2160)).
   - Replace `crispRT` and `crispKey` with `createCrispLayer(renderer, { uniforms: u })`:
     call `setPlan(plan)` then `render(stage, cam)`. This replaces the `drawCrisp` callback in
     `skyway.ts`, which did the same thing by hand.
   - In STYLE_DECODE, `crispW` becomes `crispExempt`, and `styleOf` keeps its thresholds.
   - In COMPOSITE:
     - paste `CRISP_DECODE_GLSL` + `CRISP_COMPOSITE_GLSL` with
       `#define CRISP_LIGHT (uFlashColor * uFlash * 1.2)`, and replace the
       `if (uCrispOn > 0.5) { … }` block with `col = crispComposite(col, uv);`;
     - call `layer.bind(comp.uniforms, scene, cam, { veils: p.text > 0.5, exposure: p.exposure })`,
       so clean and pixel keep the mask-only composite;
     - add the composite uniforms with `crispCompositeUniforms()`.
   - `LOOKS.*.text` becomes the per-look rules. The hybrid's are
     `importanceRules({ text: { dissolvePx: 0 } })`.

7. **Delete.** Remove what is left of the shim once nothing imports it. `ledMask` moves next to
   the screens that use it.

## 3. Checks per step

- **Frame compares.** After each step, render the film's fixed frames with `EXPORT` quality
  pinned and compare them against the commit before. Cover:
  - the hybrid look at adaptive levels 0, 3 and 5;
  - the clean and pixel looks;
  - OUTATIME, the garage signs, the far tunnel signs, the skywalk signs behind glass, and
    the cockpit screens.

  Steps 2 to 4 should match pixel for pixel, apart from the dissolve band's exact edge
  (output pixels now, normalised footprint before). Step 5's default-rules option changes
  clean and pixel on purpose.
- **Cost.** The film measured +0.5 ms per frame on average and +3.2 ms at worst for the hybrid
  text. The engine's composite does the same work, so re-measure per step instead of
  assuming it.
- **Holograms.** Additive holograms are not covered, as before.
