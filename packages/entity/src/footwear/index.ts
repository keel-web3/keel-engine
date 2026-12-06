// Footwear: the `footwear` section of keel.character@1, built at runtime from the seed or explicit values and the
// foot's measurements. last.ts (the last, from the foot) -> design.ts (the pattern) -> upper.ts / sole.ts / details.ts
// (the shoe, with real thickness) -> build.ts; anatomy.ts stands a skinned body's foot in the shoe (heel height as a
// foot pose) and measures it; fit.ts is the cached stage (canonical build + per-foot morph); bind.ts skins the shoe to
// the foot, ball and calf bones.
export * from "./recipe.ts";
export * from "./foot.ts";
export { buildLast, footbed, lastPlan, type Last, type V3 } from "./last.ts";
export { MAT, PANELS, RES, type ShoeMesh, type ShoeRes } from "./mesh.ts";
export { buildShoe, type BuiltShoe, type ShoeStance } from "./build.ts";
export { fitAnatomyFoot, footClearance, type AnatomyFit, type AnatomyFootInput, type ShoeFrame } from "./anatomy.ts";
export { FootwearStage, meanFoot, type FittedShoe, type FootwearStageOptions, type FootwearStageStats } from "./fit.ts";
export { BONES, IDENTITY, bindShoe, rigidApply, rigidInv, rigidMul, rotateAbout, skinShoe, type Rigid, type ShoeBind, type ShoeBone } from "./bind.ts";
export { FOOTWEAR_GLSL, FOOTWEAR_FRAG_BODY, FOOTWEAR_FRAG_HEAD, FOOTWEAR_VERT, footwearAttributes, footwearShaders, footwearUniformValues } from "./glsl.ts";
export { footPokeThrough, openFootCheck, upperSoleLap, type OpenCheckResult, type PokeResult } from "./check.ts";
export { STRAP, strapPath, strapMesh, buckleFrame, type StrapPlane } from "./closure.ts";
export * from "./barefoot.ts";
export * from "./polish.ts";
export * from "./barefoot-glsl.ts";
export * from "../nail-plate.ts";
