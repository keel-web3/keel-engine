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

`packages/shapes/tools/gallery.html` (build with `node packages/shapes/tools/build.mjs`) draws the whole catalog and
the booleans through keel/lit. `?detail=0..6` fixes the level and `?wire` shows the triangles.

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

The gallery (`packages/shapes/tools/gallery.html`) edits all of this:
- The **Low poly** panel sets the sides and flat faces.
- **Points (V)** shows the points. Click one to pick it, shift-click to add more, and drag the move arrows.

## Use a shape where a shape is right

The catalog is a toolbox, not a style. Generators reach for a primitive where a plain shape is the right part: a
capsule limb, a domed roof, a gear in a machine, an arch in a wall. Builders made for one kind of thing stay with
their generators:

- flora's leaves, lumps and blade clumps
- tree-render's blades, sprays and needles
- the people body field
- fauna's limbs

A scene built only from catalog shapes reads as primitives. Reach for one where it beats a purpose-built part.

## Bringing the existing sets onto it

A survey found about 16 separate shape sets. A box is built 9 ways, a capsule 9, a sphere 7, a wedge and a cylinder
5 each. Each set moves over one at a time, its output checked against what it drew before:

1. `bake` mesh (`boxMesh`, `wedgeMesh`, `capsuleMesh`), `physics` solids and `object` (`solid.*`). These hold most of
   the copies, and their solids are exactly `solidsOf`'s.
2. `core/sdf.ts` and `scene/kit.ts`. Core keeps its scalar functions, which the NOCTURNES equality tests pin, and
   the kit's shapes become catalog nodes.
3. `import/write.ts` (export meshes) and `studio/mesh.ts`.
4. `lit/geometry` keeps its existing signatures and builds from the catalog underneath.
5. `architecture/frame.ts` and the entity and fauna pens: their boxes and capsules become nodes.

## C++ and WebAssembly

`keel_shapes` (`native/keel/src/shapes/`, header `keel/shapes.hpp`) is the same library in C++20: the catalog, every
distance, the builders, nodes, facets and their points, surface nets, voxels and solids. It reads a node as the same
model (`keel::shapes::Node`; the vector runner reads it from the JSON an editor or an agent writes), so a node made in
one runs in the other.

It's held to the TypeScript to the bit by `vectors/suites/shapes.vec`, on every host and as WebAssembly:

- every shape's specs and bounded parameters
- distances at drawn points
- triangles at every level, at exact side counts, and with drawn parameters
- placed and combined nodes (bounds, triangles, distances), and booleans at a fixed cell
- facet points and moves
- solids, voxels and boxes
- the detail picked by size on screen, and the errors a bad node gets

The TypeScript takes Math from its JS host. In C++ that host is `keel::jsmath` and `keel::dhypot`, so sin, cos, atan2,
asin, pow and hypot round as V8 does on Apple silicon (the suite is generated there). Math.min and Math.max are kept as
JavaScript has them, -0 below +0. `checkNode` and the mesh cache stay TypeScript: one writes messages for an author,
and the other is a host's memory.

## In the editor

A shape is an object with a `shape` member holding a node, so it saves, undoes and syncs like any other edit. The
viewport meshes it with `keel_shapes` (`editor/viewport/shape.cpp`, the node read by `keel/shapes_json.hpp`) as a
one-part asset, and a pick names it, such as `sphere(radius: 0.5)`. The Shapes panel and the palette ("Add shape: …")
place each catalog shape and the four ways to combine; the Inspector edits the picked one's parameters, a smooth
union's fillet, low-poly sides and flat faces, its turn and scale. The move handle moves it along one axis; a press on the thing itself slides it along the level it stands
on. A shape dragged from the panel onto the picture lands on the floor under the pointer and follows it until let go, as one
edit. The editor's work light stands the scene on a floor (y = 0, or just under the lowest thing) with a steady light;
**Light: Game** shows the game's own light instead. An agent places one with
the same call (docs/editor/PROTOCOL.md):

```json
{"method":"op.set","params":{"path":"objects/post-1","value":{"name":"Post","kind":"shape","shape":{"shape":"cylinder","params":{"radius":0.1,"height":2},"facets":{"sides":6}},"pos":[2,1,0],"yaw":0,"scale":1}}}
```

## Still to do

- The module wrapping (`keel.module.json`, `keel/entry.ts`), so a shape set ships as a verified KEEL module.
- The migrations above.
