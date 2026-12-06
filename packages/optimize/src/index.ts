// @keel-engine/optimize: the post-generation pass. After a character, car or scene is generated live from its seed:
//   occlusion.ts  covered-layer culling (exact, conservative, margin + one-ring safety, union over poses)
//                 backends: WASM SIMD (native/occlusion.cpp via Emscripten) and JS, one interface (RayKernel)
//   merge.ts      exact static merges (same parent, material, local matrix, layout): lossless by construction
//   tiers.ts      screen-size view tiers off the ONE table (@keel-engine/lod SCREEN_TIERS), hysteresis, dwell, fades,
//                 capped by camera class (overview / in-car use cheap tiers on their own)
//   budget.ts     shadow casters and lights per view, sub-pixel floors per view
//   cache.ts      per-scene results by the generator's key (seed, outfit, pose set)
//   lit.ts        (@keel-engine/optimize/lit) the pass on a lit scene graph
export { buildGrid, coveredTriangles, compactIndex, dilate, jsKernel, rayOccluded, soupOf, sphereDirections } from "./occlusion.ts";
export type { ClassifyOptions, CoveredResult, OccluderGrid, RayKernel, TriMesh } from "./occlusion.ts";
export { bestKernel, wasmKernel } from "./occlusion-wasm.ts";
export { createHairWasmSim, hairWasmAvailable } from "./hair-wasm.ts";
export type { HairSimInitData, HairWasmSim } from "./hair-wasm.ts";
export { mergeArrays, planMerges } from "./merge.ts";
export type { FlatGeometry, MergePart } from "./merge.ts";
export { CAMERA_CAPS, createViewTiers, projectedPx } from "./tiers.ts";
export type { CameraClass, ObjectRole, TierPolicy, TierState, ViewTiers } from "./tiers.ts";
export { VIEW_FLOORS, lightsFor, shadowCasters } from "./budget.ts";
export type { Caster, PointLight, ViewFloors } from "./budget.ts";
export { createSceneCache } from "./cache.ts";
