import { defineManifest } from "@keel-engine/runtime";

// (Renderer-free: plain typed arrays, so any module meshes, collides or voxelises a shape without an import of its own.)
export const manifest = defineManifest({
  id: "keel/shapes",
  version: "0.1.0",
  kind: "runtime",
  needs: [],
  title: "KEEL Engine shapes",
  description: "Every primitive shape, defined once: named parameters, a signed distance, triangles at any detail, low-poly facets with points to move, and solids for the bake mesh, physics and voxels. Booleans over placed parts.",
});
