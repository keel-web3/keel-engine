// keel.character@1 `body` + `face` sections from a seed: bodyOf(seed).
//
// A person is a seeded blend of the basis's BASE BODIES (archetypes per sex: slim, athletic, curvy/soft, heavy,
// tall-lean, short-stocky; data in the basis, so they ship once per engine version) plus small correlated deltas.
// Bodies vary continuously between the buckets that garment drapes and seat correctives are computed for.
//
// Every draw comes from its own stream, choiceStream(seed, "body.<field>") / ("face.<axis>"), like entityOf and
// lookOf: pinning one field never shifts another. A portrait commission passes explicit values (`pins`), which win
// over the draw. A body that fails the anatomy checks re-rolls on a derived stream ("body.<field>#<attempt>") at
// mint time; review sheets report the failure instead (opts.reroll = false).
import { publishedStream } from "./species.ts";
import { shapeBody, standingChecks } from "./parametric-body.ts";
import type { BaseBody, BodyParams, FaceParams, Finding, PersonParams, SharedBasis } from "./parametric-body.ts";

export interface BodyOfOptions {
  /** explicit values (portrait commission / saved recipe edits): they replace the seeded draw field by field */
  pins?: { body?: Partial<Omit<BodyParams, "shape" | "ethnic">> & { shape?: Record<string, number>; ethnic?: BodyParams["ethnic"] }; face?: Record<string, number>; sex?: "female" | "male"; bases?: Record<string, number> };
  /** extra acceptance test (e.g. the seated checks in every car); the standing landmark checks always run */
  accept?: (p: PersonParams) => boolean;
  /** re-roll failures on derived streams (mint time). false: return the first draw with its findings (review) */
  reroll?: boolean;
  maxAttempts?: number;
}
export interface BodyDraw {
  person: PersonParams;
  sex: "female" | "male";
  /** base body weights (sum 1) */
  blend: [string, number][];
  attempt: number;
  pass: boolean;
  findings: Finding[];
}

const STATURE = { female: { mean: 1.645, sd: 0.05 }, male: { mean: 1.755, sd: 0.055 } } as const;
export const STATURE_RANGE = [1.55, 1.82] as const;
const clamp = (x: number, a: number, b: number) => Math.max(a, Math.min(b, x));
const NUM = ["stature", "gender", "muscle", "weight", "height", "proportions", "cup", "firmness"] as const;

/** a weighted blend of base bodies (parameter space; the shaped meshes are linear in these to first order) */
export function blendBases(bases: readonly BaseBody[], weights: readonly [string, number][]): PersonParams {
  const body: BodyParams = { stature: 0, gender: 0, muscle: 0, weight: 0, height: 0, proportions: 0, cup: 0, firmness: 0, ethnic: { african: 0, asian: 0, caucasian: 0 }, shape: {} };
  const shape: Record<string, number> = {}, face: Record<string, number> = {};
  const tot = weights.reduce((a, [, w]) => a + w, 0) || 1;
  for (const [name, w0] of weights) {
    const b = bases.find((x) => x.name === name);
    if (!b) throw new Error(`body-recipe: no base ${name}`);
    const w = w0 / tot;
    for (const k of NUM) (body as unknown as Record<string, number>)[k] += w * b.body[k];
    for (const e of ["african", "asian", "caucasian"] as const) body.ethnic[e] += w * b.body.ethnic[e];
    for (const [k, v] of Object.entries(b.body.shape)) shape[k] = (shape[k] ?? 0) + w * v;
    for (const [k, v] of Object.entries(b.face)) face[k] = (face[k] ?? 0) + w * v;
  }
  body.shape = shape;
  return { body, face };
}

export function bodyOf(seed: unknown, basis: SharedBasis, opts: BodyOfOptions = {}): BodyDraw {
  const bases = basis.data.bases ?? [];
  if (!bases.length) throw new Error("body-recipe: the basis has no base bodies");
  const max = opts.reroll === false ? 1 : opts.maxAttempts ?? 8;
  let last: BodyDraw | null = null;
  for (let attempt = 0; attempt < max; attempt++) {
    const s = (field: string) => publishedStream(seed, attempt ? `${field}#${attempt}` : field);
    const pins = opts.pins ?? {};
    // sex, then the base blend within it (a primary archetype, a secondary, a little of a third)
    const sex = pins.sex ?? (s("body.sex").chance(0.5) ? "female" : "male");
    const mine = bases.filter((b) => b.sex === sex).map((b) => b.name);
    let blend: [string, number][];
    if (pins.bases) blend = Object.entries(pins.bases);
    else {
      const r = s("body.base");
      const a = r.pick(mine), rest1 = mine.filter((n) => n !== a), b = r.pick(rest1), c = r.pick(rest1.filter((n) => n !== b));
      const w1 = r.between(0.45, 0.85), w2 = (1 - w1) * r.between(0.55, 1);
      blend = [[a, w1], [b, w2], [c, Math.max(0, 1 - w1 - w2)]];
    }
    const { body, face } = blendBases(bases, blend);
    // correlated deltas: weight drives waist, hips, thighs and the face's fullness; muscle drives the shoulders
    const dw = s("body.weight").between(-0.1, 0.1), dm = s("body.muscle").between(-0.1, 0.1);
    body.weight = clamp(body.weight + dw, 0, 1);
    body.muscle = clamp(body.muscle + dm, 0, 1);
    const sh = { ...body.shape } as Record<string, number>;
    sh.waist = (sh.waist ?? 0) + 0.6 * dw; sh.hips = (sh.hips ?? 0) + 0.3 * dw; sh.thighs = (sh.thighs ?? 0) + 0.4 * dw;
    sh.shoulders = (sh.shoulders ?? 0) + 0.3 * dm;
    const fc = { ...face } as Record<string, number>;
    fc.headFat = (fc.headFat ?? 0) + 0.8 * dw; fc.cheekVolume = (fc.cheekVolume ?? 0) + 0.6 * dw;
    body.gender = sex === "female" ? clamp(body.gender + s("body.gender").between(0, 0.08), 0, 0.12) : clamp(body.gender - s("body.gender").between(0, 0.08), 0.88, 1);
    body.height = clamp(body.height + s("body.height").between(-0.12, 0.12), 0, 1);
    body.proportions = clamp(body.proportions + s("body.proportions").between(-0.1, 0.05), 0, 1);
    if (sex === "female") { body.cup = clamp(body.cup + s("body.cup").between(-0.15, 0.15), 0, 1); body.firmness = clamp(body.firmness + s("body.firmness").between(-0.12, 0.12), 0, 1); }
    // stature: the blend's own (its archetypes are tall or short) + a bell-shaped draw (sum of three uniforms),
    // correlated with the macro height (MakeHuman's height target changes proportions, the stature the size)
    const st = s("body.stature"), z = (st.f() + st.f() + st.f() - 1.5) * 2;
    body.stature = clamp(body.stature + z * STATURE[sex].sd * 0.8 + (body.height - 0.5) * 0.04, STATURE_RANGE[0], STATURE_RANGE[1]);
    // ancestry mix (face and body): one dominant with a chance of a mixed heritage
    const e = s("body.ethnic"), dom = e.int(0, 2), mixw = e.chance(0.45) ? e.between(0.15, 0.5) : e.between(0, 0.08), other = e.int(0, 1);
    const eth = [0, 0, 0]; eth[dom] = 1 - mixw; eth[(dom + 1 + other) % 3] += mixw;
    body.ethnic = { african: eth[0]!, asian: eth[1]!, caucasian: eth[2]! };
    // small independent local deltas
    for (const name of basis.bodyAxes.keys()) { const d = s(`body.shape.${name}`).between(-0.12, 0.12); sh[name] = clamp((sh[name] ?? 0) + d, -1, 1); }
    // the face: the blend's structure plus a per-axis draw
    for (const name of basis.faceAxes.keys()) {
      const r = s(`face.${name}`);
      const uni = !basis.faceAxes.get(name)!.neg;
      const d = uni ? r.between(0, 0.35) : r.between(-0.45, 0.45);
      fc[name] = clamp((fc[name] ?? 0) + d, uni ? 0 : -1, 1);
    }
    body.shape = sh;
    // explicit values win
    if (pins.body) {
      const { shape, ethnic, ...rest } = pins.body;
      Object.assign(body, rest);
      if (ethnic) body.ethnic = { ...ethnic };
      if (shape) body.shape = { ...body.shape, ...shape };
    }
    if (pins.face) Object.assign(fc, pins.face);
    const person: PersonParams = { body: round(body), face: roundRec(fc) };
    const chk = standingChecks(shapeBody(basis, person.body));
    const pass = chk.pass && (opts.accept ? opts.accept(person) : true);
    last = { person, sex, blend: blend.map(([n, w]) => [n, +w.toFixed(4)]), attempt, pass, findings: chk.findings };
    if (pass) return last;
  }
  return last!;
}
// recipes are stored rounded (1e-4) so a saved recipe re-evaluates to the same bytes as the live draw
const r4 = (x: number) => Math.round(x * 1e4) / 1e4;
const roundRec = (o: Record<string, number>) => Object.fromEntries(Object.entries(o).filter(([, v]) => Math.abs(v) > 1e-4).sort(([a], [b]) => a.localeCompare(b)).map(([k, v]) => [k, r4(v)]));
function round(b: BodyParams): BodyParams {
  return { stature: r4(b.stature), gender: r4(b.gender), muscle: r4(b.muscle), weight: r4(b.weight), height: r4(b.height), proportions: r4(b.proportions), cup: r4(b.cup), firmness: r4(b.firmness), ethnic: { african: r4(b.ethnic.african), asian: r4(b.ethnic.asian), caucasian: r4(b.ethnic.caucasian) }, shape: roundRec(b.shape as Record<string, number>) };
}
