# @keel-engine/shapes

Every primitive shape, defined once: parameters, a signed distance, triangles at any detail, and solids for the bake
mesh pass, physics and voxels, plus booleans over placed parts. Renderer-free. See [docs/SHAPES.md](../../docs/SHAPES.md).

```ts
import { meshOf, sdfOf, solidsOf } from "@keel-engine/shapes";

const tower = { op: "union", parts: [
  { shape: "cylinder", params: { radius: 0.6, height: 3 } },
  { shape: "cone", params: { radius: 0.8, height: 1.2 }, at: [0, 2.1, 0] },
] } as const;
meshOf(tower, { detail: 3 });      // triangles
sdfOf(tower)(0, 1, 0);             // signed distance
solidsOf(tower, 0.1);              // boxes for the bake pass and physics
```
