// The builder's programs as a recipe kind: a keel-generative-program@1 (with a seed) or a keel-generative-recipe@1
// (program and seed together) is checked by the builder's own validator and run, and its voxels drawn as boxes, one
// mesh per group and role, coloured as the builder colours them. Imported on its own (./builder), since the builder
// brings the engine's object, entity and runtime packages with it; importing it registers both formats.
//
// Not yet: capsule characters (a `character` program) and the builder's object clips.

import { oklch } from "@keel-engine/core";
import { DEFAULT_COLOURS, metreBoxes } from "@keel-engine/builder";
import {
  GENERATIVE_PROGRAM_FORMAT, GENERATIVE_RECIPE_FORMAT, buildGenerativeProgram, generativeProgramReference, parseGenerativeRecipe, validateGenerativeProgram,
} from "@keel-engine/builder/generative";
import type { GenerativeBuild, InvalidGenerativeProgram } from "@keel-engine/builder/generative";
import { mergeMeshes, meshOf } from "@keel-engine/shapes";
import type { MeshData } from "@keel-engine/shapes";
import { identity } from "./mat.ts";
import type { BuildOptions, RecipeKind, Viewable } from "./registry.ts";
import { RecipeCheckError, registerKind } from "./registry.ts";

const hex = (rgb: readonly number[]): string => `#${rgb.map((c) => Math.max(0, Math.min(255, Math.round(c))).toString(16).padStart(2, "0")).join("")}`;

function viewableOf(run: GenerativeBuild, format: string): Viewable {
  const { session } = run;
  if (session.design) throw new RangeError("Views of capsule characters (a `character` program) aren't in yet; a `new` (voxel object) program can be viewed");
  const boxes = metreBoxes(session.editor.model), byMesh = new Map<string, { role: string; meshes: MeshData[] }>();
  for (const b of boxes) {
    const id = b.group ? `${b.group}:${b.role}` : b.role;
    const entry = byMesh.get(id) ?? { role: b.role, meshes: [] };
    entry.meshes.push(meshOf({ shape: "box", params: { width: b.h[0] * 2, height: b.h[1] * 2, depth: b.h[2] * 2 }, at: b.c }));
    byMesh.set(id, entry);
  }
  const colours = { ...DEFAULT_COLOURS, ...session.colours };
  const meshes = new Map([...byMesh].map(([id, e]) => [id, mergeMeshes(e.meshes)]));
  const placed = [...byMesh].map(([id, e]) => {
    const c = colours[e.role] ?? colours.primary!;
    return { name: id, mesh: id, matrix: identity(), colour: hex(oklch(c[0], c[1], c[2])) };
  });
  return { format, title: run.program.title, meshes, animations: [], pose: () => placed };
}

const errorsOf = (r: InvalidGenerativeProgram): RecipeCheckError => new RecipeCheckError(r.errors);

export const builderProgramKind: RecipeKind = {
  format: GENERATIVE_PROGRAM_FORMAT,
  title: "Builder program",
  summary: "A voxel object built by the builder's ops (boxes, spheres and lines of cells by role), with seeded ranges and picks so one program makes many variants. For blocky, voxel-styled objects that should vary by seed.",
  reference: () => JSON.parse(generativeProgramReference()) as unknown,
  check(input) {
    const r = validateGenerativeProgram(input);
    return r.ok ? { ok: true } : { ok: false, errors: r.errors };
  },
  build(input, options: BuildOptions = {}) {
    const r = buildGenerativeProgram(input, options.seed ?? "1");
    if (!r.ok) throw errorsOf(r);
    return viewableOf(r, GENERATIVE_PROGRAM_FORMAT);
  },
};

export const builderRecipeKind: RecipeKind = {
  format: GENERATIVE_RECIPE_FORMAT,
  title: "Builder recipe",
  summary: "A builder program with its seed, as saved: the same object every time.",
  reference: () => ({ format: GENERATIVE_RECIPE_FORMAT, wraps: GENERATIVE_PROGRAM_FORMAT, fields: { runtime: "the runtime version", program: "a builder program", seed: "a string" } }),
  check(input) {
    const r = parseGenerativeRecipe(input);
    return r.ok ? { ok: true } : { ok: false, errors: r.errors };
  },
  build(input) {
    const parsed = parseGenerativeRecipe(input);
    if (!parsed.ok) throw errorsOf(parsed);
    const r = buildGenerativeProgram(parsed.program, parsed.seed);
    if (!r.ok) throw errorsOf(r);
    return viewableOf(r, GENERATIVE_RECIPE_FORMAT);
  },
};

registerKind(builderProgramKind);
registerKind(builderRecipeKind);
