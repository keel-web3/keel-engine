// keel.character@1 `face.mouth`: teeth, gums and tongue from the recipe and the face's MouthMarks (pairing/speech/DESIGN.md
// §2), their diagnose (§7), and the jaw clamp the lip-sync and expression layers use.
export * from "./marks.ts";
export * from "./recipe.ts";
export { archLayout, measureOcclusion, jawOpening, jawAngleFor, jawPoint, crownDepth, crownSamples, adjacentOverlap, CROWN, CLASS_OF, UPPER_INTERMOLAR, type ArchLayout, type ToothSpec, type ToothFrame, type ToothDims, type ToothClass, type Jaw } from "./arch.ts";
export { buildMouth, crownMesh, TONGUE_HANDLES, type MouthBuild, type MouthMesh, type MouthTier, type MouthMaterial } from "./teeth.ts";
export { diagnoseMouth, shellVisibility, jawClamp, MOUTH_LIMITS, type Finding } from "./diagnose.ts";
