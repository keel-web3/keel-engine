// Recipe kinds, one interface: whatever an agent is making (a shape model, a builder program, a kind added later), it
// asks for the kind's reference, checks its recipe (every problem, with a path), builds it into something viewable
// (meshes, and the copies of them posed at any time in any animation) and reads a description. The views and the
// renderer only ever see a Viewable, so a new kind needs no new tooling.

import type { MeshData, V3 } from "@keel-engine/shapes";
import type { Mat4 } from "./mat.ts";
import { point } from "./mat.ts";
import type { RecipeError } from "./model.ts";
import { CHANNELS, MODEL_FORMAT, MODEL_LIMITS, checkModel, modelMeshes, poseModel } from "./model.ts";
import type { ShapeModel } from "./model.ts";
import { DEFAULT_VIEWS, NAMED_VIEWS } from "./views.ts";

/** One copy of a mesh, placed. */
export interface Placed {
  readonly name: string;
  readonly mesh: string;
  readonly matrix: Mat4;
  readonly colour: string;
}
export interface Viewable {
  readonly format: string;
  readonly title: string;
  /** Meshes by id, in their own frames (copies share them). */
  readonly meshes: ReadonlyMap<string, MeshData>;
  readonly animations: readonly { readonly name: string; readonly length: number; readonly loop: boolean }[];
  /** Every copy at a time in an animation, or at rest. */
  pose(animation?: string, t?: number): readonly Placed[];
}
export interface BuildOptions {
  /** 0 to 6 (shapes' detail levels). */
  readonly detail?: number;
  /** For kinds that vary by seed. */
  readonly seed?: string;
}
export type Checked = { readonly ok: true } | { readonly ok: false; readonly errors: readonly RecipeError[] };

export interface RecipeKind {
  /** The `format` a recipe of this kind carries. */
  readonly format: string;
  readonly title: string;
  /** What it makes and when to reach for it. */
  readonly summary: string;
  /** Everything an agent needs to write one: fields, rules, an example. Plain data. */
  reference(): unknown;
  check(input: unknown): Checked;
  /** Builds a recipe that checks; one that doesn't is a RecipeCheckError. */
  build(input: unknown, options?: BuildOptions): Viewable;
}

export class RecipeCheckError extends Error {
  readonly errors: readonly RecipeError[];
  constructor(errors: readonly RecipeError[]) {
    super(`The recipe doesn't check:\n${errors.map((e) => `  ${e.path || "(top)"}: ${e.message}`).join("\n")}`);
    this.errors = errors;
  }
}

const kinds = new Map<string, RecipeKind>();
export function registerKind(kind: RecipeKind): void { kinds.set(kind.format, kind); }
export const recipeKinds = (): readonly RecipeKind[] => [...kinds.values()];

/** The kind a recipe names in its format (unknown is a RangeError that lists the kinds). */
export function kindOf(input: unknown): RecipeKind {
  const format = typeof input === "object" && input !== null ? (input as { format?: unknown }).format : undefined;
  const kind = typeof format === "string" ? kinds.get(format) : undefined;
  if (!kind) throw new RangeError(`Unknown recipe format ${JSON.stringify(format)}; the kinds are ${[...kinds.keys()].join(", ")}`);
  return kind;
}

export function checkRecipe(input: unknown): Checked {
  try { return kindOf(input).check(input); } catch (e) { return { ok: false, errors: [{ path: "format", message: (e as Error).message }] }; }
}
export const buildRecipe = (input: unknown, options?: BuildOptions): Viewable => kindOf(input).build(input, options);

/** The box round a pose. */
export function viewableBounds(v: Viewable, animation?: string, t?: number): { min: V3; max: V3 } {
  const local = new Map<string, { min: number[]; max: number[] }>();
  for (const [id, m] of v.meshes) {
    const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
    for (let i = 0; i < m.positions.length; i += 1) {
      min[i % 3] = Math.min(min[i % 3]!, m.positions[i]!);
      max[i % 3] = Math.max(max[i % 3]!, m.positions[i]!);
    }
    local.set(id, { min, max });
  }
  const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
  for (const p of v.pose(animation, t)) {
    const b = local.get(p.mesh);
    if (!b || !Number.isFinite(b.min[0]!)) continue;
    for (let c = 0; c < 8; c += 1) {
      const q = point(p.matrix, [c & 1 ? b.max[0]! : b.min[0]!, c & 2 ? b.max[1]! : b.min[1]!, c & 4 ? b.max[2]! : b.min[2]!]);
      for (let i = 0; i < 3; i += 1) {
        min[i] = Math.min(min[i]!, q[i]!);
        max[i] = Math.max(max[i]!, q[i]!);
      }
    }
  }
  return { min: min as unknown as V3, max: max as unknown as V3 };
}

/** A description to read back: what's drawn, how many triangles, how big, which way it stands, what moves. */
export function describeViewable(v: Viewable): string {
  const pose = v.pose(), b = viewableBounds(v), size = b.max.map((x, i) => x - b.min[i]!);
  const tris = pose.reduce((s, p) => s + (v.meshes.get(p.mesh)?.indices.length ?? 0) / 3, 0);
  const counts = new Map<string, number>();
  for (const p of pose) counts.set(p.mesh, (counts.get(p.mesh) ?? 0) + 1);
  const m = (x: number): string => `${x.toFixed(2)} m`;
  return [
    `${v.title} (${v.format})`,
    `${String(pose.length)} drawn copies of ${String(v.meshes.size)} meshes, ${String(tris)} triangles`,
    `size ${m(size[0]!)} wide (x) x ${m(size[1]!)} tall (y) x ${m(size[2]!)} deep (z); feet at y = ${b.min[1].toFixed(2)}, centre (${b.min.map((x, i) => ((x + b.max[i]!) / 2).toFixed(2)).join(", ")})`,
    `parts: ${[...counts].map(([id, n]) => (n > 1 ? `${id} x${String(n)}` : id)).join(", ")}`,
    v.animations.length ? `animations: ${v.animations.map((a) => `${a.name} (${a.length.toFixed(2)} s${a.loop ? ", loops" : ""})`).join(", ")}` : "no animations",
  ].join("\n");
}

// ---------------------------------------------------------------- the shape model kind

const EXAMPLE: ShapeModel = {
  format: MODEL_FORMAT, id: "beetle", title: "Beetle",
  parts: [
    { name: "body", node: { shape: "ellipsoid", params: { rx: 0.3, ry: 0.16, rz: 0.42 } }, at: [0, 0.24, 0], colour: "#3d6b4f" },
    { name: "head", parent: "body", node: { shape: "sphere", params: { radius: 0.13 }, facets: { sides: 6 } }, at: [0, 0.02, 0.46], colour: "#2c3e33" },
    { name: "leg", parent: "body", node: { shape: "capsule", params: { radius: 0.03, length: 0.22 }, at: [0, -0.14, 0] }, at: [0.26, -0.06, -0.2], turn: { z: -55 }, mirror: "x", repeat: { count: 3, step: [0, 0, 0.2] }, colour: "#1d2420" },
  ],
  animations: [{ name: "walk", length: 0.8, tracks: [{ part: "leg", channel: "turn.x", keys: [[0, -25], [0.4, 25], [0.8, -25]], phase: 0.13, mirrorPhase: 0.4 }] }],
};

export const shapeModelKind: RecipeKind = {
  format: MODEL_FORMAT,
  title: "Shape model",
  summary: "A thing made of named parts, each a catalog shape or a boolean over shapes (smooth or low-poly, points movable), hung from its parent at a joint, mirrored or repeated, coloured and animated by keyed tracks. For items, props and creatures and their motions, built straight from shapes.",
  reference: () => ({
    format: MODEL_FORMAT,
    frame: "The model faces +z with y up (its left side is +x); metres. A part's frame: its parent's, then its mirror and repeat copy, then moved to at, turned by turn (degrees round y, then x, then z), sized by scale. Its node is drawn in that frame.",
    model: { format: MODEL_FORMAT, id: "lowercase-id", title: "Readable title", parts: ["part, parents first"], animations: ["optional"] },
    part: {
      name: "lowercase, unique", node: "a shapes node: { shape, params?, facets?, at?, yaw?, turn?: quaternion, scale? } or { op: union|smooth|cut|intersect, k?, parts: [nodes] }",
      parent: "a part listed earlier", at: "[x, y, z] joint in the parent's frame", turn: "{ x?, y?, z? } degrees", scale: "number", colour: "#rrggbb",
      mirror: '"x": also draw it mirrored across the parent\'s x = 0', repeat: "{ count, step?: [x, y, z] per copy, yaw?: degrees per copy round the parent's y }",
    },
    facets: "On a shape node, { sides: 3-256, flat?: true, moves?: [{ point, by: [x, y, z] }] }: low-poly on purpose, with points (numbered as facetPoints gives them) moved. Few sides is the cheap, faceted look; prefer it to piling up shapes.",
    animation: { name: "lowercase", length: "seconds", loop: "default true", tracks: [{ part: "a part", channel: CHANNELS.join(" | "), keys: "[[seconds, value], ...] in order", ease: "smooth | linear", phase: "seconds later per repeat copy", mirrorPhase: "seconds later for the mirrored copy" }] },
    rules: [
      "Parents come before their children. Names are unique.",
      "turn.* adds degrees to the part's turn; at.* adds metres to its joint; scale multiplies its size.",
      "Rest a creature on y = 0: check the description's feet height.",
      "Put a part's joint where it pivots (a leg at the hip, not its middle), and draw its node down from there.",
      "Use the fewest shapes that read; facets with few sides before more parts.",
      `Limits: ${JSON.stringify(MODEL_LIMITS)}.`,
      "Look at it before calling it done: front, left, top and three-quarter at least, and an animation over a few frames.",
    ],
    views: { named: Object.fromEntries(Object.entries(NAMED_VIEWS).map(([k, v]) => [k, v[2]])), default: DEFAULT_VIEWS, also: "turntable:N, or { yaw, pitch } in degrees" },
    example: EXAMPLE,
  }),
  check(input) {
    const errors = checkModel(input);
    return errors.length ? { ok: false, errors } : { ok: true };
  },
  build(input, options = {}) {
    const errors = checkModel(input);
    if (errors.length) throw new RecipeCheckError(errors);
    const model = input as ShapeModel;
    const meshes = modelMeshes(model, options.detail ?? 3);
    return {
      format: MODEL_FORMAT,
      title: model.title,
      meshes,
      animations: (model.animations ?? []).map((a) => ({ name: a.name, length: a.length, loop: a.loop ?? true })),
      pose: (animation, t) => poseModel(model, animation, t).map((i) => ({ name: i.name, mesh: i.part, matrix: i.matrix, colour: i.colour })),
    };
  },
};
registerKind(shapeModelKind);
