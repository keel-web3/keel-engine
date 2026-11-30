// @keel-engine/crisp: importance and crisp layers.
//
// Recipes name what must stay legible (text, faces, detail) by class; the renderer keeps those parts from
// breaking while the rest is stylized or drawn at a lower resolution: exempt from the stylization in the
// scene pass, or drawn again on the crisp layer at output resolution and composited back, depth-tested,
// under glass and smoke. The legibility guard decides per fragment from the feature's size in output
// pixels; the ladder decides per rung which classes keep which protection, so lowering the scale degrades
// the unimportant content first. Pure policy (importance, route, ladder) plus keel/lit's layer and GLSL.
// See README.md.

export {
  CRISP_BAND, CRISP_CODE, CRISP_ROUTES, GLASS_VEIL, IMPORTANCE_CLASSES, IMPORTANCE_HINTS, IMPORTANCE_RULES, LAYER_DEPTH, LAYER_MASKED, SMOKE_VEIL,
  crispAttribute, decodeCode, importanceOfPart, importancePaint, importanceRank, importanceRules, isImportance, partImportance, veilCoverage,
} from "./importance.ts";
export type { CrispRoute, Importance, ImportanceRule, ImportanceRules, ImportanceTable } from "./importance.ts";
export { featurePixels, routeFor, texelPixels } from "./route.ts";
export type { RouteContext, RouteDecision, RungRule } from "./route.ts";
export { CRISP_LADDER, crispRungAt, lodTau, planCrisp } from "./ladder.ts";
export type { CrispPlan, CrispRung, PlanOptions } from "./ladder.ts";
export { CRISP_COMPOSITE_GLSL, CRISP_DECODE_GLSL, CRISP_FRAGMENT_GLSL, CRISP_GLSL, CRISP_VERTEX_GLSL } from "./glsl.ts";
export {
  CRISP_LAYER, applyImportance, applyPlan, createCrispComposite, createCrispLayer, createCrispUniforms, crispCompositeUniforms, crispMaterial, crispUniformsFor,
  guardCrispAlpha, importanceOf, markCrispParts, markImportance,
} from "./layer.ts";
export type { CameraLike, CrispComposite, CrispLayer, CrispLayerOptions, CrispUniforms } from "./layer.ts";
