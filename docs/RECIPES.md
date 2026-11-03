# Recipes: make anything, then look at it

`@keel-engine/recipes` gives an agent one way to make a thing and see it, whatever kind of recipe the thing comes
from. Every kind answers the same four calls:

- **`reference()`**: everything needed to write a recipe of this kind, as plain data. It covers the fields, rules,
  limits, views and a working example. Hand it to the agent writing the recipe.
- **`check(input)`**: every problem at once, each with a path (`parts[2].node.params.radius`) and a message that says
  what would be right. Nothing builds until the recipe checks.
- **`build(input, { seed, detail })`**: a `Viewable`. That is the meshes, the copies of them posed at any time of
  any animation, and the animations' names and lengths.
- **`describeViewable(viewable)`**: the thing read back in words. It gives the copies, triangles, size in metres,
  where its feet are, its parts, and its animations.

`checkRecipe`, `buildRecipe` and `kindOf` pick the kind from the recipe's `format`.

## The kinds

| format | what it makes |
| --- | --- |
| `keel-shapes@1` | A thing made of named parts. Each part is a shapes node (a catalog shape, a boolean, low-poly with points moved) hung from its parent at a joint, mirrored or repeated, coloured, and moved by keyed tracks. For items, props and creatures and their motions. |
| `keel-generative-program@1` | The builder's voxel programs, with seeded ranges and picks. Import `@keel-engine/recipes/builder` to register it. |
| `keel-generative-recipe@1` | A builder program saved with its seed. |

A new kind registers itself with `registerKind` and needs nothing else. The views and the renderer only ever see a
`Viewable`.

## Shape models (`keel-shapes@1`)

```json
{ "format": "keel-shapes@1", "id": "beetle", "title": "Beetle",
  "parts": [
    { "name": "body", "node": { "shape": "ellipsoid", "params": { "rx": 0.3, "ry": 0.16, "rz": 0.42 } }, "at": [0, 0.24, 0], "colour": "#3d6b4f" },
    { "name": "head", "parent": "body", "node": { "shape": "sphere", "params": { "radius": 0.13 }, "facets": { "sides": 6 } }, "at": [0, 0.02, 0.46] },
    { "name": "leg", "parent": "body", "node": { "shape": "capsule", "params": { "radius": 0.03, "length": 0.22 }, "at": [0, -0.14, 0] },
      "at": [0.26, -0.06, -0.2], "turn": { "z": -55 }, "mirror": "x", "repeat": { "count": 3, "step": [0, 0, 0.2] } } ],
  "animations": [ { "name": "walk", "length": 0.8,
    "tracks": [ { "part": "leg", "channel": "turn.x", "keys": [[0, -25], [0.4, 25], [0.8, -25]], "phase": 0.13, "mirrorPhase": 0.4 } ] } ] }
```

- **Facing.** The model faces +z with y up, so its left side is +x. Units are metres.
- **A part's frame** starts from its parent's frame. Then come its mirror and repeat copy. Then it moves to `at`
  (the joint), turns by `turn` (degrees: round y, then x, then z, as the gallery's handles do) and sizes by
  `scale`. The part's node is drawn in that frame. Put the joint where the part pivots and draw the node down from
  there.
- **`mirror: "x"`** draws a second copy across the parent's x = 0. **`repeat`** draws `count` copies, each moved by
  `step` and turned `yaw` degrees round the parent's y. Children follow every copy of their parent.
  - Copies are named `part/<repeat index><m if mirrored>`, for example `leg/2m`.
- **Tracks** key one channel of a part:
  - `turn.x|y|z` adds degrees.
  - `at.x|y|z` adds metres.
  - `scale` multiplies.
  - Keys ease by default. A looping animation wraps from its last key round to its first.
  - `phase` delays each repeat copy and `mirrorPhase` delays the mirrored one. A gait is one track: half the length
    for `mirrorPhase` makes left and right alternate.
- **Limits:** 256 parts, 64 copies per part, 4,096 drawn copies, 32 animations, 256 tracks, 256 keys.

## Views

A view is named for the side of the thing it shows:
- `front`, `back`, `left` (+x), `right`, `top` (front at the bottom of the frame), `bottom`.
- `three-quarter`, `three-quarter-right`, `three-quarter-back`, `low`.
- `turntable:N`, or any `{ yaw, pitch }` in degrees.

`viewCamera(view, bounds, { fov, aspect })` stands a camera so the whole bounding sphere fits. The tests hold every
named view to that at three aspect ratios.

## Looking

```bash
node packages/recipes/tools/look.mjs beetle.json --animation walk --frames 8
```

It checks, builds, describes and renders, then prints JSON with the description and the path of each PNG and of a
labelled contact sheet.

- **Views.** `--views` takes names, `turntable:N` or `yaw/pitch`. The default is front, left, back, top and both
  three-quarter views.
- **Animation.** `--animation` adds a strip of frames, from `--strip-view` (default three-quarter). `--at` poses the
  views mid-animation.
- **Look.** `--look` takes `realism` or any voxel-dither style (`chunky`, `pixel`, `crt`...).
- **Other options:** `--seed` for builder programs, plus `--size`, `--detail`, `--no-floor` and `--out` (default: a
  `keel-looks` folder in the system temp directory).
- **Text only.** `--check`, `--describe`, `--kinds` and `--reference [format]` print text and render nothing.

The look is a soft floor under the thing, fogged out before the horizon, and a sun over its front-left shoulder, so
both shape and contact read. The camera holds still across an animation's frames.

Rendering needs Playwright and its Chromium: `playwright` or `playwright-core` resolvable, or `KEEL_PLAYWRIGHT`
pointing at a `playwright-core` directory. The page is bundled on first use (`tools/build.mjs`), and pixel looks
resolve `keel-modules/voxel-dither` from `KEEL_MODULES`. In a worktree where engine packages aren't linked, run node
with `--import ./packages/recipes/tools/engine-resolve.mjs` (look.mjs does this itself).

## Still to do

- **Builder characters:** capsule characters from a `character` program, and the builder's object clips as
  animations.
- **Gallery:** show a recipe from a file, with its animations playing.
- **Rendered checks:** feet on the floor, nothing floating, parts that meet. These would read the description and
  the views, not just the numbers.
