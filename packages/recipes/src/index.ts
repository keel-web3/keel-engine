// Recipes (docs/RECIPES.md): one way for an agent to make anything and look at it. Each kind of recipe is described
// (reference), checked (every problem with its path), built into a Viewable (meshes and their copies, posed at any
// time of any animation) and described back in words; views say where to stand to see it, and tools/look.mjs
// renders them. Shape models are built in; the builder's programs register from ./builder.
export { RecipeCheckError, buildRecipe, checkRecipe, describeViewable, kindOf, recipeKinds, registerKind, shapeModelKind, viewableBounds } from "./registry.ts";
export type { BuildOptions, Checked, Placed, RecipeKind, Viewable } from "./registry.ts";
export { CHANNELS, MODEL_FORMAT, MODEL_LIMITS, checkModel, modelMeshes, poseBounds, poseModel, sampleTrack, turnQuat } from "./model.ts";
export type { Channel, Instance, ModelAnimation, ModelPart, ModelTrack, RecipeError, ShapeModel, Turn } from "./model.ts";
export { DEFAULT_VIEWS, NAMED_VIEWS, viewAngles, viewCamera } from "./views.ts";
export type { View, ViewAngles, ViewCamera } from "./views.ts";
export { axisAngle, bakeMesh, compose, determinant3, identity, mirrorX, multiply, point } from "./mat.ts";
export type { Mat4 } from "./mat.ts";
