// Every primitive shape, defined once (docs/SHAPES.md): its parameters, a signed distance, triangles at any detail and
// solids. Generators reach for one where a plain shape is the right part; their own builders (leaves, blades, bodies)
// stay theirs.
export { SHAPES, shape, shapeParams, shapeSchema } from "./catalog.ts";
export type { ParamSpec, Params, ShapeDef, ShapeId, Solid, V3 } from "./catalog.ts";
export { boundsOf, createShapeCache, detailFor, facetPoints, mergeMeshes, meshOf, paramsOf, quatOf, rotate, sdfOf } from "./compose.ts";
export type { Bounds, MeshOptions, Node, OpNode, Placement, Quat, ShapeCache, ShapeNode } from "./compose.ts";
export { DETAIL_SIDES, MAX_DETAIL, MeshBuilder, arc, extrude, line, parametric, revolve, roundedBox, sidesAt, sidesPart, sweep, triangulate } from "./mesh.ts";
export type { CurvePoint, Detail, MeshData, ProfilePoint } from "./mesh.ts";
export { facetMesh, movedPoints, reachOf, weld } from "./facets.ts";
export type { Facets, PointMove, Welded } from "./facets.ts";
export { checkNode } from "./check.ts";
export type { NodeError } from "./check.ts";
export { surfaceNets } from "./nets.ts";
export type { Field } from "./nets.ts";
export * as sdf from "./sdf.ts";
export { fill, solidsOf, voxelBoxes } from "./solid.ts";
export type { PlacedSolid, Voxels } from "./solid.ts";
