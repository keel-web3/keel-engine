# Shapes: every primitive, defined once

`@keel-engine/shapes` is the engine's one set of primitive shapes. Each shape is written once and gives every form a
generator needs:

- **Parameters** with names, ranges, defaults and units (`shapeParams`, `shapeSchema`), so an editor draws its
  controls from the catalog and untrusted input is bounded the same way everywhere.
- **A signed distance** (`sdfOf`), for SDF bodies, the scene kit, collision queries and booleans.
- **Triangles at any detail** (`meshOf`, levels 0 to 6: 8 to 64 sides round a turn, or exact sides as few as 3).
  `detailFor` and `createShapeCache().meshOnScreen` pick the level from the size on screen and make each level once.
- **Solids** (`solidsOf`) for the bake mesh pass, physics and the voxel builder: a box, wedge or capsule shape is
  given as itself; anything else is filled into voxels (`fill`) and merged into as few boxes as cover them.

Every shape sits in its own frame, centred on its bounds, y up, in metres. A node places it (`at`, `yaw`, `turn`,
`scale`) or combines parts: `union`, `smooth` (filleted by `k`), `cut` (the first part less the rest) and `intersect`.
A plain union keeps each part's own triangles. The others are meshed from the distance by surface nets.

## Live generation and one-off baking

A game can call `meshOf(node, { detail: 3 })` in TypeScript or `keel::shapes::mesh_of(node, 3)` in C++ to get
positions, normals and triangle indices. A full model recipe is optional. For repeated draws share the mesh or
use `createShapeCache()`. When sampling boolean shapes or voxels, keep the field returned by `sdfOf(node)`;
it prepares the fixed polygon outline of a gear, star or prism once.

Build the headless baker once from the engine root. It uses the native mesher and KEEL's CPU sprite renderer.

```sh
cmake -S native -B native/build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build/engine --target keel_shape_bake
bake=native/build/engine/generate/keel_shape_bake

"$bake" gear gear.glb
"$bake" gear gear.png --size 192 --view iso
"$bake" gear gear.bake --size 192 --view iso
echo '{"op":"cut","parts":[{"shape":"box"},{"shape":"cylinder","params":{"radius":0.25,"height":2}}]}' | "$bake" - plate.glb
```

For a model and preview together, give the baker a fresh `.bake` directory name. It meshes the source once
and publishes `model.glb` and `preview.png` together. A successful run prints their combined byte count and
the mesh's triangle count. An existing bundle is preserved. C++ callers can use
`keel::generate::bake_shape(source, keel::generate::ShapeOutputs::glb_and_png, detail, view, size)`.

The input can also be a shape node in a `.json` file. A GLB contains a static indexed mesh in metres, Y-up,
with the live mesh's positions and normals. Choose `--detail 0..6` as in the game. For a transparent PNG,
`--size` sets the cell width and height. Choose `iso`, `top`, `side` or `one` for one view and `four`,
`eight` or `sixteen` for a horizontal turntable sheet. A C++ generator that already has a
`keel::shapes::Mesh` can call `keel::generate::mesh_glb(mesh, name)` from `keel/generate/shape_bake.hpp`
by linking `keel_shape_export`. The same header exposes `mesh_png(mesh, "iso", 128)` for a sprite, and
`build_shape(source, detail)` for a JSON node or catalog ID. A generator with its own mesh can use both exporters directly.

### WebAssembly in a game or Web Worker

The standalone WebAssembly target uses the native C++ mesher. Build it once, then serve the two files
`keel_shape_web.mjs` and `keel_shape_web.wasm` together from `native/build/wasm/generate/`.

```sh
emcmake cmake -S native -B native/build/wasm -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build/wasm --target keel_shape_web keel_generate_web
```

For example, a module worker can generate a mesh for each parameter change and transfer its owned arrays
to the renderer. The module loads once per worker.

```js
import createShapeEngine from "./keel_shape_web.mjs";

const ready = createShapeEngine();
self.onmessage = async ({ data }) => {
  const engine = await ready;
  const mesh = engine.meshShape(data.node, data.detail ?? 3);
  self.postMessage(mesh, [mesh.positions.buffer, mesh.normals.buffer, mesh.indices.buffer]);
};
```

Both paths use the engine's game geometry rules. A union assembles the component triangles. Cuts,
intersections and smooth unions sample a distance field at the selected detail. Check thin walls and
small holes at the detail used for delivery. CAD manifold guarantees and editable bevel operations are
outside this model.

The worker can also export its existing mesh with `engine.meshGlb(mesh, "plate")` or
`engine.meshPng(mesh, "eight", 96)`. Each returns an owned `Uint8Array` suitable for download, local storage
or transfer to another worker. Bake before transferring the mesh buffers to the renderer.

An agent or worker that wants both files can call `const { glb, png, triangles } = engine.bakeShape(node, 3, "iso", 192)`.
It meshes once and keeps the intermediate vertices in WebAssembly memory. Only the two finished files cross into JavaScript.

### Choosing when a modeled asset loads

`keel::generate::add_shape_source(engine, node)` in C++ and `loader.addShape(node)` in the browser register the
same definition and return the same content address. Ask for `id + "(format:glb)"`, `id + "(format:mesh,detail:2)"`
for KEEL's KMS1 mesh, or `id + "(format:png,view:iso,size:128)"`. The target profile can generate live,
prepare on load, cache on first run, or ship a build-time pack. Output cache keys include the engine digest.
Share a baked mesh once for repeated placements, or share the definition and rebuild it on each device.

For a hybrid target, run `keel_generate_tool shape-id model.json` and put the returned ID in a target's
`prepare` list, for example `"<id>(format:glb) generate: build"`. With `generate: "live"` as the target
default, an edited model automatically gets a new ID and can generate on demand. Build and verify the pack with
`keel_generate_tool pack --target target.json --shape model.json --out world.pack` and
`keel_generate_tool check-pack --target target.json --shape model.json --pack world.pack`.

`node tools/test-shape-targets.mjs` checks the native and WebAssembly outputs after building `keel_shape_bake`,
`keel_generate_tool`, `keel_shape_web` and `keel_generate_web` in the directories above.
A server can distribute updated definitions to multiple games through the [world API](WORLD_API.md).

## The catalog

| Family | Shapes |
| --- | --- |
| Round | sphere, ellipsoid, cylinder, cone, frustum, round cone, capsule, dome, superquadric |
| Box | box, rounded box, wedge |
| Prism | pyramid, prism (3 to 16 sides), star, gear |
| Ring | torus, tube |
| Special | arch, helix |

Each shape says how far to trust its distance:

- **exact**: never steeper than one, and true everywhere.
- **bound**: never more than the true distance. Pyramid and arch.
- **estimate**: right sign, close near the surface. Ellipsoid, superquadric and helix.

The tests hold every shape's triangles to its distance at every level. They check that the triangles lie on the
surface, face out, close with no holes, wind consistently and fill the shape's bounds.


## Low-poly on purpose

A shape node can carry `facets: { sides, flat?, moves? }`:

- **Sides** sets the number of sides round a turn, from 3 to 256. The level of detail never changes it, because the
  look is authored. Six sides makes a ball 48 triangles.
- **Flat** (the default) gives each face its own normal, so every facet reads. With `flat: false`, normals are
  smoothed only across faces the shape itself smoothed across, so a cylinder's rim stays sharp.
- **Moves** shift points one at a time. A point is a corner of the welded mesh: every copy of one position, across
  seams, caps and poles, counts as one point. So moving a point never cracks the surface.
  - Points are numbered in the order the mesh first reaches them. One shape with the same parameters and sides
    always numbers them the same way.
  - `facetPoints(node)` lists them, so an editor or an agent can pick points by where they stand.
  - Moves on the same point add up. A new number of sides renumbers the points.

The moves change the triangles only. The distance and solids are still the shape's own, and its bounds take in the
moved points. A faceted shape that gets cut, filled or collided still reads as its smooth self.

`checkNode(input)` checks a node from outside before it is used. It reports every problem at once, each with its
path and a message saying what would be right: the shapes there are, a parameter's keys and range, a point's
numbers. Building never needs it, because `shapeParams` bounds what it's given. Checking is for the author: someone
who asked for a radius of 400 should hear that they didn't get it.
