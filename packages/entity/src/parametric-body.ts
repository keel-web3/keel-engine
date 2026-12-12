// Parametric skinned human body, evaluated at runtime from ONE shared basis (keel.character@1 `body` / `face`).
//
// Stage graph (pairing SYSTEM.md section 6: compute only what is unique per person):
//   loadBasis(data)          shared, once per engine version: topology, Catmull-Clark stencil, rig, skin weights,
//                            decoded shape basis (macro principal components + local axes)
//   shapeBody(basis, body)   pure, cached by hash(body fields + basis version): the shaped rest cage (macro model +
//                            body axes, scaled to stature), the skeleton re-derived from it, measurements, foot data
//   faceOf(basis, face)      pure, cached by hash(face fields + basis version): the face delta (head vertices only).
//                            A face change never re-shapes the body or moves the skeleton.
//   createBody(basis, person) the posable instance (cheap: copies the two stage outputs, binds the shared stencil)
//
// Frame: +y up, +z the face, +x the body's LEFT (the gait kernel's path frame), metres, soles on y = 0 at rest.
// Everything is plain float64 arithmetic in a fixed order (deterministic across devices, so caches can be shared);
// no time and no RNG here (seeded choices live in body-recipe.ts `bodyOf`).
//
//   const basis = loadBasis(BODY_BASIS);
//   const body = createBody(basis, { body, face });
//   body.resetPose(); body.setRoot(pos, rot); body.aim("thigh_l", dir); ...; body.update();   // FK + skin + subdivide
//   body.contact(planes)                                                                        // seat compression
//   body.positions / body.normals / body.index                                                  // the render surface
//   body.measures / body.foot("l")                                                              // for the generators
import { apply, mul, rotateOnto, transpose, IDENTITY } from "./rig.ts";
import type { Vec3 } from "@keel-engine/core";
import type { Mat3, Mat3Like } from "@keel-engine/scene";

/* ------------------------------------------------------------------ data */
export interface SparseTarget { n: number; s: number; i: string; d: string }
export interface AxisData { name: string; pos: SparseTarget; neg: SparseTarget | null }
export interface BodyBasisData {
  version: string;
  nv: number; nRender: number; nBody: number; quads: string; nQuads: number;
  bones: readonly string[]; parents: readonly number[]; joints: readonly (readonly (readonly number[])[])[];
  skinB: string; skinW: string; base: string;
  macro: { targets: readonly string[]; k: number; k16: number; coefS: readonly number[]; coef: string; comps: readonly { s: number; q: string }[] };
  bodyAxes: readonly AxisData[]; faceAxes: readonly AxisData[];
  /** the body buckets: named archetype recipes a person is a blend of (body-recipe.ts) */
  bases?: readonly BaseBody[];
  /** the basis's anatomical correction layer, blended by gender and added under every body's own axes (MakeHuman's
   *  female feet are ~12% of stature, real ~14.5%; its male forearm is longer than the upper arm) */
  correct?: { female: Readonly<Record<string, number>>; male: Readonly<Record<string, number>> };
}
/** keel.character@1 `body` section, fully explicit (bodyOf fills seeded fields) */
export interface BodyParams {
  /** barefoot stature, soles to the skull top (m) */
  stature: number;
  /** MakeHuman macro values, 0..1 (young adult) */
  gender: number; muscle: number; weight: number; height: number; proportions: number; cup: number; firmness: number;
  ethnic: { african: number; asian: number; caucasian: number };
  /** local signed body axes, about -1..1 (basis.bodyAxes names) */
  shape: Readonly<Record<string, number>>;
}
/** keel.character@1 `face` section: signed face axes (basis.faceAxes names) */
export type FaceParams = Readonly<Record<string, number>>;
export interface PersonParams { body: BodyParams; face: FaceParams }
export interface BaseBody { name: string; sex: "female" | "male"; body: BodyParams; face: FaceParams }

export interface BodyOptions {
  /** Catmull-Clark levels of the render surface (0: the cage) */
  subdivide?: 0 | 1;
  /** a label for debugging and mesh names */
  name?: string;
}
/** A soft-contact half-space: points with dot(n, p) < d are pushed out onto it (tissue compresses into it). */
export interface ContactPlane { n: Vec3; d: number; /** only vertices this close to `near` (m) are affected */ near?: Vec3; radius?: number; /** sink allowed into the surface (m, the foam's give) */ sink?: number }

function b64(s: string): Uint8Array {
  const bin = typeof atob === "function" ? atob(s) : (globalThis as any).Buffer.from(s, "base64").toString("binary");
  const a = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) a[i] = bin.charCodeAt(i);
  return a;
}
const sub = (a: Vec3, b: Vec3): Vec3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const add = (a: Vec3, b: Vec3): Vec3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const scl = (a: Vec3, s: number): Vec3 => [a[0] * s, a[1] * s, a[2] * s];
const dot = (a: Vec3, b: Vec3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const len = (a: Vec3) => Math.sqrt(dot(a, a));
const unit = (a: Vec3): Vec3 => { const l = len(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
const cross = (a: Vec3, b: Vec3): Vec3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];

/* ------------------------------------------------------------------ hashing (stage keys) */
/** canonical JSON (sorted keys, numbers rounded to 1e-6) -> FNV-1a 64 as hex: the stage cache key */
export function stageKey(...parts: unknown[]): string {
  const canon = (v: unknown): string => {
    if (typeof v === "number") return String(Math.round(v * 1e6) / 1e6);
    if (Array.isArray(v)) return `[${v.map(canon).join(",")}]`;
    if (v && typeof v === "object") return `{${Object.keys(v).sort().filter((k) => { const x = (v as Record<string, unknown>)[k]; return x !== undefined && x !== 0; }).map((k) => `${k}:${canon((v as Record<string, unknown>)[k])}`).join(",")}}`;
    return JSON.stringify(v ?? null);
  };
  const s = parts.map(canon).join("|");
  let h1 = 0x811c9dc5, h2 = 0x01000193;
  for (let i = 0; i < s.length; i++) { const c = s.charCodeAt(i); h1 = Math.imul(h1 ^ c, 0x01000193) >>> 0; h2 = Math.imul(h2 ^ c, 0x5bd1e995) >>> 0; }
  return h1.toString(16).padStart(8, "0") + h2.toString(16).padStart(8, "0");
}

/* ------------------------------------------------------------------ shared basis (once per engine version) */
interface Sparse { idx: Uint32Array; d: Float64Array }
export interface Stencil { off: Uint32Array; idx: Uint32Array; w: Float64Array }
export interface SharedBasis {
  readonly data: BodyBasisData;
  readonly version: string;
  readonly nv: number; readonly nr: number; readonly nBody: number;
  readonly base: Float64Array;
  readonly comps: Float32Array[];
  readonly coef: Float64Array;
  readonly targetIndex: ReadonlyMap<string, number>;
  readonly bodyAxes: ReadonlyMap<string, { pos: Sparse; neg: Sparse | null }>;
  readonly faceAxes: ReadonlyMap<string, { pos: Sparse; neg: Sparse | null }>;
  readonly sB: Uint8Array; readonly sW: Float64Array;
  readonly quads: Uint16Array; readonly nq: number;
  /** cage edges (pairs, body + eyes), for slices */
  readonly edges: Uint32Array;
  readonly adj: readonly (readonly number[])[];
  /** level 1 Catmull-Clark (built lazily, shared) */
  fine(level: 0 | 1): { n: number; index: Uint32Array; parentOf: Uint32Array; stencil: Stencil | null };
  /** time spent decoding (ms) */
  readonly loadMs: number;
}
const BASES = new WeakMap<object, SharedBasis>();
const now = () => (typeof performance !== "undefined" ? performance.now() : Date.now());

function decodeSparse(t: SparseTarget): Sparse {
  const di = new Uint16Array(b64(t.i).buffer), q = new Int8Array(b64(t.d).buffer);
  const idx = new Uint32Array(t.n), d = new Float64Array(t.n * 3);
  let k = 0;
  for (let j = 0; j < t.n; j++) { k += di[j]!; idx[j] = k; d[j * 3] = q[j * 3]! * t.s; d[j * 3 + 1] = q[j * 3 + 1]! * t.s; d[j * 3 + 2] = q[j * 3 + 2]! * t.s; }
  return { idx, d };
}

export function loadBasis(data: BodyBasisData): SharedBasis {
  const hit = BASES.get(data);
  if (hit) return hit;
  const t0 = now();
  const nv = data.nv, nr = data.nRender, D = nv * 3;
  const base = Float64Array.from(new Float32Array(b64(data.base).buffer));
  const M = data.macro, K = M.k;
  const comps: Float32Array[] = [];
  for (let k = 0; k < K; k++) {
    const raw = b64(M.comps[k]!.q), s = M.comps[k]!.s, out = new Float32Array(D);
    if (k < M.k16) {
      const q = new Int16Array(D);
      for (let i = 0; i < D; i++) q[i] = (raw[i]! | (raw[D + i]! << 8)) + (i >= 3 ? q[i - 3]! : 0); // wraps like the encoder
      for (let i = 0; i < D; i++) out[i] = q[i]! * s;
    } else {
      const d = new Int8Array(raw.buffer), q = new Int8Array(D);
      for (let i = 0; i < D; i++) q[i] = d[i]! + (i >= 3 ? q[i - 3]! : 0);
      for (let i = 0; i < D; i++) out[i] = q[i]! * s;
    }
    comps.push(out);
  }
  const cq = new Int16Array(b64(M.coef).buffer), NT = M.targets.length;
  const coef = new Float64Array(NT * K);
  for (let t = 0; t < NT; t++) for (let k = 0; k < K; k++) coef[t * K + k] = cq[t * K + k]! * M.coefS[k]!;
  const axes = (list: readonly AxisData[]) => new Map(list.map((a) => [a.name, { pos: decodeSparse(a.pos), neg: a.neg ? decodeSparse(a.neg) : null }]));
  const sB = b64(data.skinB), sWq = b64(data.skinW);
  const sW = new Float64Array(nr * 4);
  for (let i = 0; i < nr * 4; i++) sW[i] = sWq[i]! / 255;
  const quads = new Uint16Array(b64(data.quads).buffer), nq = data.nQuads;
  const faceV = (f: number) => { const a = quads[f * 4]!, b = quads[f * 4 + 1]!, c = quads[f * 4 + 2]!, d = quads[f * 4 + 3]!; return d === c ? [a, b, c] : [a, b, c, d]; };
  const adj: number[][] = Array.from({ length: nr }, () => []);
  const eset = new Set<number>(), elist: number[] = [];
  for (let f = 0; f < nq; f++) {
    const v = faceV(f);
    v.forEach((x, k) => { const y = v[(k + 1) % v.length]!; adj[x]!.push(y); adj[y]!.push(x); const key = x < y ? x * 65536 + y : y * 65536 + x; if (!eset.has(key)) { eset.add(key); elist.push(x, y); } });
  }
  const fines: Partial<Record<0 | 1, ReturnType<SharedBasis["fine"]>>> = {};
  const shared: SharedBasis = {
    data, version: data.version, nv, nr, nBody: data.nBody, base, comps, coef,
    targetIndex: new Map(M.targets.map((n, i) => [n, i])),
    bodyAxes: axes(data.bodyAxes), faceAxes: axes(data.faceAxes),
    sB, sW, quads, nq, edges: Uint32Array.from(elist), adj,
    fine(level) { return (fines[level] ??= buildFine(level, nr, nq, faceV)); },
    loadMs: 0,
  };
  (shared as { loadMs: number }).loadMs = now() - t0;
  BASES.set(data, shared);
  return shared;
}

function buildFine(level: 0 | 1, nr: number, nq: number, faceV: (f: number) => number[]) {
  if (level === 0) {
    const tris: number[] = [];
    for (let f = 0; f < nq; f++) { const v = faceV(f); tris.push(v[0]!, v[1]!, v[2]!); if (v.length === 4) tris.push(v[0]!, v[2]!, v[3]!); }
    return { n: nr, index: Uint32Array.from(tris), parentOf: Uint32Array.from({ length: nr }, (_, i) => i), stencil: null };
  }
  const ekey = (a: number, b: number) => (a < b ? a * 65536 + b : b * 65536 + a);
  const edges = new Map<number, { a: number; b: number; f: number[]; id: number }>();
  const vFaces: number[][] = Array.from({ length: nr }, () => []);
  for (let f = 0; f < nq; f++) {
    const v = faceV(f);
    v.forEach((a, k) => { const b = v[(k + 1) % v.length]!; const key = ekey(a, b); let e = edges.get(key); if (!e) { e = { a, b, f: [], id: 0 }; edges.set(key, e); } e.f.push(f); vFaces[a]!.push(f); });
  }
  const ne = edges.size;
  const n = nr + nq + ne;
  const rows: Map<number, number>[] = new Array(n);
  const facePt = (f: number) => { const v = faceV(f); const m = new Map<number, number>(); for (const a of v) m.set(a, (m.get(a) ?? 0) + 1 / v.length); return m; };
  const addTo = (m: Map<number, number>, src: Map<number, number>, w: number) => { for (const [k, x] of src) m.set(k, (m.get(k) ?? 0) + x * w); };
  for (let f = 0; f < nq; f++) rows[nr + f] = facePt(f);
  let ei = 0;
  const vEdges: { a: number; b: number; f: number[] }[][] = Array.from({ length: nr }, () => []);
  for (const e of edges.values()) {
    e.id = nr + nq + ei++;
    const m = new Map<number, number>();
    if (e.f.length === 2) { m.set(e.a, .25); m.set(e.b, (m.get(e.b) ?? 0) + .25); addTo(m, rows[nr + e.f[0]!]!, .25); addTo(m, rows[nr + e.f[1]!]!, .25); }
    else { m.set(e.a, .5); m.set(e.b, (m.get(e.b) ?? 0) + .5); }
    rows[e.id] = m;
    vEdges[e.a]!.push(e); vEdges[e.b]!.push(e);
  }
  for (let i = 0; i < nr; i++) {
    const es = vEdges[i]!, m = new Map<number, number>();
    if (!es.length) { m.set(i, 1); rows[i] = m; continue; }
    const bnd = es.filter((e) => e.f.length < 2);
    if (bnd.length) {
      if (bnd.length >= 2) { m.set(i, .75); for (const e of bnd.slice(0, 2)) { const o = e.a === i ? e.b : e.a; m.set(o, (m.get(o) ?? 0) + .125); } }
      else m.set(i, 1);
      rows[i] = m; continue;
    }
    const k = es.length, fs = vFaces[i]!;
    m.set(i, (k - 3) / k);
    for (const f of fs) addTo(m, rows[nr + f]!, 1 / (k * fs.length));
    for (const e of es) { m.set(e.a, (m.get(e.a) ?? 0) + 1 / (k * k)); m.set(e.b, (m.get(e.b) ?? 0) + 1 / (k * k)); }
    rows[i] = m;
  }
  const off = new Uint32Array(n + 1);
  let tot = 0;
  for (let i = 0; i < n; i++) { off[i] = tot; tot += rows[i]!.size; }
  off[n] = tot;
  const idx = new Uint32Array(tot), w = new Float64Array(tot);
  const parentOf = new Uint32Array(n);
  for (let i = 0; i < n; i++) {
    let o = off[i]!, best = -1, bw = -1;
    for (const [k, x] of rows[i]!) { idx[o] = k; w[o++] = x; if (x > bw) { bw = x; best = k; } }
    parentOf[i] = best;
  }
  const tris: number[] = [];
  for (let f = 0; f < nq; f++) {
    const v = faceV(f);
    v.forEach((a, k) => {
      const b = v[(k + 1) % v.length]!, p = v[(k + v.length - 1) % v.length]!;
      const q = [a, edges.get(ekey(a, b))!.id, nr + f, edges.get(ekey(p, a))!.id];
      tris.push(q[0]!, q[1]!, q[2]!, q[0]!, q[2]!, q[3]!);
    });
  }
  return { n, index: Uint32Array.from(tris), parentOf, stencil: { off, idx, w } };
}

/* ------------------------------------------------------------------ the macro model (MakeHuman, young adult) */
// Each axis splits into two linear segments between named corners; a macro target's weight is the product of its
// corners' weights (MakeHuman's macro modifier, macro.json). Identical to tools/anatomy-body.mjs `macroWeights`.
const ETH = ["african", "asian", "caucasian"] as const;
const MU = ["minmuscle", "averagemuscle", "maxmuscle"] as const, WT = ["minweight", "averageweight", "maxweight"] as const;
const CUP = ["mincup", "averagecup", "maxcup"] as const, FIRM = ["minfirmness", "averagefirmness", "maxfirmness"] as const;
const clamp01 = (x: number) => Math.max(0, Math.min(1, x));
function seg3(x: number, c: readonly [string, string, string]): [string, number][] {
  x = clamp01(x);
  const r: [string, number][] = x < 0.5 ? [[c[0], 1 - x / 0.5], [c[1], x / 0.5]] : [[c[1], 1 - (x - 0.5) / 0.5], [c[2], (x - 0.5) / 0.5]];
  return r.filter(([, w]) => w > 1e-12);
}
export function macroWeights(m: BodyParams): [string, number][] {
  const out: [string, number][] = [];
  const g = clamp01(m.gender);
  const es = ETH.map((e) => Math.max(0, m.ethnic[e] ?? 0)), et = es.reduce((a, b) => a + b, 0) || 1;
  for (const [sex, ws] of [["female", 1 - g], ["male", g]] as const) {
    if (ws <= 1e-12) continue;
    ETH.forEach((e, i) => out.push([`macrodetails/${e}-${sex}-young`, ws * es[i]! / et]));
    for (const [mu, wm] of seg3(m.muscle, MU)) for (const [wt, ww] of seg3(m.weight, WT)) {
      const w = ws * wm * ww, h = clamp01(m.height), p = clamp01(m.proportions);
      out.push([`macrodetails/universal-${sex}-young-${mu}-${wt}`, w]);
      if (h < 0.5) out.push([`macrodetails/height/${sex}-young-${mu}-${wt}-minheight`, w * (0.5 - h) * 2]);
      if (h > 0.5) out.push([`macrodetails/height/${sex}-young-${mu}-${wt}-maxheight`, w * (h - 0.5) * 2]);
      if (p > 0.5) out.push([`macrodetails/proportions/${sex}-young-${mu}-${wt}-idealproportions`, w * (p - 0.5) * 2]);
      if (p < 0.5) out.push([`macrodetails/proportions/${sex}-young-${mu}-${wt}-uncommonproportions`, w * (0.5 - p) * 2]);
      if (sex === "female") for (const [c, wc] of seg3(m.cup, CUP)) for (const [f, wf] of seg3(m.firmness, FIRM)) if (!(c === "averagecup" && f === "averagefirmness")) out.push([`breast/female-young-${mu}-${wt}-${c}-${f}`, w * wc * wf]);
    }
  }
  return out.filter(([, w]) => w > 1e-12);
}
function addAxis(rest: Float64Array, ax: { pos: Sparse; neg: Sparse | null } | undefined, v: number, s = 1) {
  if (!ax || !v) return;
  const t = v > 0 ? ax.pos : ax.neg;
  if (!t) return;
  const w = Math.abs(v) * s;
  for (let j = 0; j < t.idx.length; j++) { const k = t.idx[j]! * 3; rest[k]! += w * t.d[j * 3]!; rest[k + 1]! += w * t.d[j * 3 + 1]!; rest[k + 2]! += w * t.d[j * 3 + 2]!; }
}

/* ------------------------------------------------------------------ stage: shaped body */
export interface FootData {
  /** rest (standing, barefoot) measurements, metres */
  length: number; ballWidth: number; heelWidth: number; instepGirth: number; ballGirth: number; archHeight: number;
  /** rest landmarks: ankle pivot (foot bone head), ball pivot (ball bone head), toe tip, heel back, heel contact */
  ankle: Vec3; ball: Vec3; toeTip: Vec3; heelBack: Vec3; heelContact: Vec3;
  /** cage vertices of the heel back / toe tip (follow them on the posed cage) */
  heelVertex: number; toeVertex: number;
}
export interface BodyMeasures {
  stature: number; hipJointY: number; kneeY: number; ankleY: number; shoulderY: number; crotchY: number;
  shoulderWidth: number; hipJointWidth: number; hipWidth: number;
  upperArm: number; foreArm: number; thigh: number; shin: number; torso: number; headHeight: number;
  waist: number; waistY: number; hips: number; hipsY: number; bust: number; bustY: number; underbust: number;
  thighGirth: number; calfGirth: number; neckGirth: number; neckY: number; seatDepth: number;
}
export interface ShapedBody {
  readonly key: string;
  readonly params: BodyParams;
  /** shaped, scaled rest cage incl. joint helpers (nv x 3) */
  readonly rest: Float64Array;
  /** basis metres -> body metres */
  readonly scale: number;
  readonly stature: number;
  readonly restHead: readonly Vec3[];
  readonly restTail: readonly Vec3[];
  readonly measures: BodyMeasures;
  readonly foot: { l: FootData; r: FootData };
  readonly evalMs: number;
}
const SHAPED = new Map<string, ShapedBody>(), FACES = new Map<string, Sparse & { key: string; evalMs: number }>();
const LRU = 256;
const remember = <T>(m: Map<string, T>, k: string, v: T) => { m.set(k, v); if (m.size > LRU) m.delete(m.keys().next().value!); return v; };
export const stageStats = { bodyHits: 0, bodyMisses: 0, faceHits: 0, faceMisses: 0 };

export function shapeBody(basis: SharedBasis, body: BodyParams): ShapedBody {
  const key = stageKey("body", basis.version, body);
  const hit = SHAPED.get(key);
  if (hit) { stageStats.bodyHits++; return hit; }
  stageStats.bodyMisses++;
  const t0 = now();
  const nv = basis.nv, D = nv * 3, K = basis.comps.length;
  const rest = Float64Array.from(basis.base);
  // macro: weights -> K coefficients -> one weighted sum of components
  const c = new Float64Array(K);
  for (const [n, w] of macroWeights(body)) { const t = basis.targetIndex.get(n); if (t === undefined) continue; for (let k = 0; k < K; k++) c[k]! += w * basis.coef[t * K + k]!; }
  for (let k = 0; k < K; k++) { const ck = c[k]!; if (!ck) continue; const u = basis.comps[k]!; for (let i = 0; i < D; i++) rest[i]! += ck * u[i]!; }
  const shape: Record<string, number> = { ...body.shape };
  const cor = basis.data.correct, g = clamp01(body.gender);
  if (cor) for (const k of new Set([...Object.keys(cor.female), ...Object.keys(cor.male)])) shape[k] = (shape[k] ?? 0) + (1 - g) * (cor.female[k] ?? 0) + g * (cor.male[k] ?? 0);
  for (const name of Object.keys(shape).sort()) addAxis(rest, basis.bodyAxes.get(name), shape[name]!);
  // stature: soles on y 0, soles -> skull top = stature
  let y0 = Infinity, y1 = -Infinity;
  for (let k = 0; k < basis.nBody; k++) { const y = rest[k * 3 + 1]!; if (y < y0) y0 = y; if (y > y1) y1 = y; }
  const s = body.stature / (y1 - y0);
  for (let k = 0; k < nv; k++) { rest[k * 3]! *= s; rest[k * 3 + 1] = (rest[k * 3 + 1]! - y0) * s; rest[k * 3 + 2]! *= s; }
  const mean = (ids: readonly number[]): Vec3 => { let x = 0, y = 0, z = 0; for (const i of ids) { x += rest[i * 3]!; y += rest[i * 3 + 1]!; z += rest[i * 3 + 2]!; } const n = ids.length || 1; return [x / n, y / n, z / n]; };
  const restHead = basis.data.joints.map((j) => mean(j[0]!)), restTail = basis.data.joints.map((j) => mean(j[1]!));
  const bi = (n: string) => basis.data.bones.indexOf(n);
  const measures = measure(basis, rest, restHead, restTail, body.stature, bi);
  const foot = { l: footData(basis, rest, restHead, restTail, "l", bi), r: footData(basis, rest, restHead, restTail, "r", bi) };
  const out: ShapedBody = { key, params: body, rest, scale: s, stature: body.stature, restHead, restTail, measures, foot, evalMs: now() - t0 };
  return remember(SHAPED, key, out);
}

/** stage: the face delta (basis metres, head vertices only); added to a shaped body scaled by its `scale` */
export function faceOf(basis: SharedBasis, face: FaceParams): Sparse & { key: string; evalMs: number } {
  const key = stageKey("face", basis.version, face);
  const hit = FACES.get(key);
  if (hit) { stageStats.faceHits++; return hit; }
  stageStats.faceMisses++;
  const t0 = now();
  const acc = new Float64Array(basis.nv * 3);
  for (const name of Object.keys(face).sort()) addAxis(acc, basis.faceAxes.get(name), face[name]!);
  const ids: number[] = [];
  for (let k = 0; k < basis.nv; k++) if (acc[k * 3] || acc[k * 3 + 1] || acc[k * 3 + 2]) ids.push(k);
  const d = new Float64Array(ids.length * 3);
  ids.forEach((k, j) => { d[j * 3] = acc[k * 3]!; d[j * 3 + 1] = acc[k * 3 + 1]!; d[j * 3 + 2] = acc[k * 3 + 2]!; });
  return remember(FACES, key, { idx: Uint32Array.from(ids), d, key, evalMs: now() - t0 });
}

/* ------------------------------------------------------------------ measurements */
function hullPerimeter(pts: [number, number][]): number {
  if (pts.length < 3) return 0;
  const p = pts.slice().sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  const cr = (o: number[], a: number[], b: number[]) => (a[0]! - o[0]!) * (b[1]! - o[1]!) - (a[1]! - o[1]!) * (b[0]! - o[0]!);
  const lo: [number, number][] = [], hi: [number, number][] = [];
  for (const q of p) { while (lo.length >= 2 && cr(lo[lo.length - 2]!, lo[lo.length - 1]!, q) <= 0) lo.pop(); lo.push(q); }
  for (const q of p.reverse()) { while (hi.length >= 2 && cr(hi[hi.length - 2]!, hi[hi.length - 1]!, q) <= 0) hi.pop(); hi.push(q); }
  const h = lo.slice(0, -1).concat(hi.slice(0, -1));
  let s = 0;
  for (let i = 0; i < h.length; i++) { const a = h[i]!, b = h[(i + 1) % h.length]!; s += Math.hypot(a[0] - b[0], a[1] - b[1]); }
  return s;
}
/** convex perimeter of the body's section by the plane dot(n, p) = d (cage edges crossing it), restricted by `keep`;
 *  `u`, `v` span the plane. A tape measure's girth (it bridges concavities). */
function section(basis: SharedBasis, rest: Float64Array, n: Vec3, d: number, u: Vec3, v: Vec3, keep: (p: Vec3) => boolean): { girth: number; pts: Vec3[] } {
  const E = basis.edges, pts: Vec3[] = [], uv: [number, number][] = [];
  for (let e = 0; e < E.length; e += 2) {
    const a = E[e]!, b = E[e + 1]!;
    if (a >= basis.nBody || b >= basis.nBody) continue;
    const pa: Vec3 = [rest[a * 3]!, rest[a * 3 + 1]!, rest[a * 3 + 2]!], pb: Vec3 = [rest[b * 3]!, rest[b * 3 + 1]!, rest[b * 3 + 2]!];
    const da = dot(n, pa) - d, db = dot(n, pb) - d;
    if ((da > 0) === (db > 0)) continue;
    const t = da / (da - db), p = add(pa, scl(sub(pb, pa), t));
    if (!keep(p)) continue;
    pts.push(p); uv.push([dot(p, u), dot(p, v)]);
  }
  return { girth: hullPerimeter(uv), pts };
}
const Y: Vec3 = [0, 1, 0], X: Vec3 = [1, 0, 0], Z: Vec3 = [0, 0, 1];
function measure(basis: SharedBasis, rest: Float64Array, head: readonly Vec3[], tail: readonly Vec3[], stature: number, bi: (n: string) => number): BodyMeasures {
  const h = (n: string) => head[bi(n)]!;
  const hor = (y: number, keep: (p: Vec3) => boolean) => section(basis, rest, Y, y, X, Z, keep).girth;
  const hipL = h("thigh_l"), sh = h("upperarm_l"), nb = basis.nBody;
  // crotch: the highest point of the gap between the legs (lowest midline body point below the hip joints)
  let crotchY = Infinity;
  for (let i = 0; i < nb; i++) { const x = rest[i * 3]!, y = rest[i * 3 + 1]!; if (Math.abs(x) < 0.006 && y > hipL[1] - 0.25 && y < hipL[1] && rest[i * 3 + 2]! < 0.08) crotchY = Math.min(crotchY, y); }
  // bust: the most forward chest point beside the midline
  let bustY = 0, bz = -1;
  for (let i = 0; i < nb; i++) { const x = Math.abs(rest[i * 3]!), y = rest[i * 3 + 1]!, z = rest[i * 3 + 2]!; if (x > 0.05 && x < 0.13 && y > sh[1] - 0.3 && y < sh[1] - 0.05 && z > bz) { bz = z; bustY = y; } }
  const torsoOnly = (lim: number) => (p: Vec3) => Math.abs(p[0]) < lim;
  const armX = Math.abs(sh[0]) - 0.03;
  let waist = Infinity, waistY = 0;
  for (let y = h("pelvis")[1] + 0.03; y < h("spine_03")[1]; y += 0.004) { const g = hor(y, torsoOnly(armX * 0.95)); if (g > 0 && g < waist) { waist = g; waistY = y; } }
  let hips = 0, hipsY = 0;
  for (let y = crotchY + 0.01; y < waistY; y += 0.004) { const g = hor(y, torsoOnly(0.3)); if (g > hips) { hips = g; hipsY = y; } }
  let hipWidth = 0;
  for (let i = 0; i < nb; i++) if (Math.abs(rest[i * 3 + 1]! - hipsY) < 0.03 && Math.abs(rest[i * 3]!) < 0.3 && rest[i * 3 + 1]! > crotchY) hipWidth = Math.max(hipWidth, 2 * Math.abs(rest[i * 3]!));
  // seat depth: the buttock's furthest point behind the hip joints
  let seatDepth = 0;
  for (let i = 0; i < nb; i++) { const y = rest[i * 3 + 1]!; if (y > crotchY - 0.05 && y < hipL[1] + 0.05 && Math.abs(rest[i * 3]!) < 0.2) seatDepth = Math.max(seatDepth, hipL[2] - rest[i * 3 + 2]!); }
  // head height: skull top to the chin (the lowest point of the face's midline)
  let chinY = Infinity;
  const hd = h("head"), hb = bi("head");
  for (let i = 0; i < nb; i++) { if (Math.abs(rest[i * 3]!) > 0.008 || rest[i * 3 + 2]! < hd[2] + 0.03) continue; let w = 0; for (let j = 0; j < 4; j++) if (basis.sB[i * 4 + j] === hb) w += basis.sW[i * 4 + j]!; if (w >= 0.5) chinY = Math.min(chinY, rest[i * 3 + 1]!); }
  const thighY = crotchY - 0.03, calfY = h("calf_l")[1] - 0.11;
  return {
    stature, hipJointY: hipL[1], kneeY: h("calf_l")[1], ankleY: h("foot_l")[1], shoulderY: sh[1], crotchY,
    shoulderWidth: 2 * Math.abs(sh[0]), hipJointWidth: 2 * Math.abs(hipL[0]), hipWidth,
    upperArm: len(sub(h("lowerarm_l"), sh)), foreArm: len(sub(h("hand_l"), h("lowerarm_l"))),
    thigh: len(sub(h("calf_l"), hipL)), shin: len(sub(h("foot_l"), h("calf_l"))), torso: h("neck_01")[1] - h("pelvis")[1],
    headHeight: stature - chinY,
    waist, waistY, hips, hipsY, bust: hor(bustY, torsoOnly(armX)), bustY, underbust: hor(bustY - 0.07 * stature / 1.7, torsoOnly(armX)),
    thighGirth: hor(thighY, (p) => p[0] > 0.004), calfGirth: hor(calfY, (p) => p[0] > 0.004),
    neckGirth: hor(h("neck_01")[1] + 0.03, torsoOnly(0.1)), neckY: h("neck_01")[1] + 0.03, seatDepth,
  };
}
function footData(basis: SharedBasis, rest: Float64Array, head: readonly Vec3[], tail: readonly Vec3[], side: "l" | "r", bi: (n: string) => number): FootData {
  const fb = bi(`foot_${side}`), bb = bi(`ball_${side}`), cb = bi(`calf_${side}`);
  const ankle = head[fb]!, ball = head[bb]!;
  const ids: number[] = [];
  for (let i = 0; i < basis.nBody; i++) { let w = 0; for (let j = 0; j < 4; j++) { const b = basis.sB[i * 4 + j]!; if (b === fb || b === bb) w += basis.sW[i * 4 + j]!; } if (w >= 0.5) ids.push(i); }
  const P = (i: number): Vec3 => [rest[i * 3]!, rest[i * 3 + 1]!, rest[i * 3 + 2]!];
  // the foot's long axis: heel-to-ball direction on the ground
  const ax = unit([ball[0] - ankle[0], 0, ball[2] - ankle[2]]), across = unit(cross(Y, ax));
  let lo = Infinity, hi = -Infinity, heelVertex = ids[0]!, toeVertex = ids[0]!, groundY = Infinity;
  for (const i of ids) { const p = P(i), t = dot(p, ax); if (t < lo) { lo = t; heelVertex = i; } if (t > hi) { hi = t; toeVertex = i; } groundY = Math.min(groundY, p[1]); }
  const tBall = dot(ball, ax), tAnk = dot(ankle, ax);
  let bw0 = Infinity, bw1 = -Infinity, hw0 = Infinity, hw1 = -Infinity, heelContact: Vec3 = P(heelVertex), hcY = Infinity;
  for (const i of ids) {
    const p = P(i), t = dot(p, ax), s = dot(p, across);
    if (Math.abs(t - tBall) < 0.012) { bw0 = Math.min(bw0, s); bw1 = Math.max(bw1, s); }
    if (t < lo + 0.04 && p[1] < ankle[1]) { hw0 = Math.min(hw0, s); hw1 = Math.max(hw1, s); }
    if (t < lo + 0.05 && p[1] < hcY) { hcY = p[1]; heelContact = p; }
  }
  // girths: planes across the foot (normal = the long axis), the foot and lower calf only
  const near = (p: Vec3) => p[1] < ankle[1] + 0.02 && Math.abs(dot(sub(p, ankle), across)) < 0.08;
  const tInstep = tAnk + 0.45 * (tBall - tAnk);
  const instepGirth = section(basis, rest, ax, tInstep, across, Y, near).girth;
  const ballGirth = section(basis, rest, ax, tBall, across, Y, near).girth;
  // arch: the highest medial-sole point between heel and ball (medial = toward the midline)
  const medial = side === "l" ? -1 : 1;
  let arch = 0;
  for (const i of ids) { const p = P(i), t = dot(p, ax), s = dot(p, across) * (side === "l" ? 1 : -1); void s; if (t > lo + 0.3 * (hi - lo) && t < tBall - 0.02 && dot(sub(p, ankle), across) * medial * (side === "l" ? 1 : -1) > 0.01 && p[1] < ankle[1] - 0.03) arch = Math.max(arch, Math.min(p[1] - groundY, 0.05)); }
  void cb; void tail;
  return { length: hi - lo, ballWidth: bw1 - bw0, heelWidth: hw1 - hw0, instepGirth, ballGirth, archHeight: arch, ankle, ball, toeTip: P(toeVertex), heelBack: P(heelVertex), heelContact, heelVertex, toeVertex };
}

/* ------------------------------------------------------------------ anatomy checks (standing landmark bands) */
export interface Finding { check: string; value: number; lo: number; hi: number; pass: boolean }
/** Standing landmark bands, as fractions of stature unless noted (adult anthropometry: ANSUR II / CAESAR means
 *  +- ~3 SD, widened a little for the film's stylised legs). Seated checks live with the seat solver. */
export const STANDING_BANDS: Readonly<Record<string, readonly [number, number]>> = {
  stature: [1.55, 1.82],
  "hipJointY/stature": [0.48, 0.56],
  "crotchY/stature": [0.43, 0.52],
  "kneeY/stature": [0.25, 0.31],
  "shoulderY/stature": [0.77, 0.86],
  "shoulderWidth/stature": [0.17, 0.265],
  "headHeight/stature": [0.115, 0.15],
  "waist/hips": [0.6, 1.02],
  "hipWidth/stature": [0.18, 0.26],
  "thigh/shin": [0.85, 1.25],
  "upperArm/foreArm": [1.05, 1.45],
  "seatDepth (m)": [0.07, 0.17],
  "foot.length/stature": [0.135, 0.165],
  "foot.ballWidth/foot.length": [0.33, 0.46],
  "foot.heelWidth/foot.ballWidth": [0.5, 0.85],
};
export function standingChecks(sb: ShapedBody): { pass: boolean; findings: Finding[] } {
  const m = sb.measures, f = sb.foot.l;
  const v: Record<string, number> = {
    stature: m.stature, "hipJointY/stature": m.hipJointY / m.stature, "crotchY/stature": m.crotchY / m.stature,
    "kneeY/stature": m.kneeY / m.stature, "shoulderY/stature": m.shoulderY / m.stature, "shoulderWidth/stature": m.shoulderWidth / m.stature,
    "headHeight/stature": m.headHeight / m.stature, "waist/hips": m.waist / m.hips, "hipWidth/stature": m.hipWidth / m.stature,
    "thigh/shin": m.thigh / m.shin, "upperArm/foreArm": m.upperArm / m.foreArm, "seatDepth (m)": m.seatDepth,
    "foot.length/stature": f.length / m.stature, "foot.ballWidth/foot.length": f.ballWidth / f.length, "foot.heelWidth/foot.ballWidth": f.heelWidth / f.ballWidth,
  };
  let nan = false;
  for (let i = 0; i < sb.rest.length; i++) if (!Number.isFinite(sb.rest[i]!)) { nan = true; break; }
  const findings: Finding[] = Object.entries(STANDING_BANDS).map(([check, [lo, hi]]) => ({ check, value: +v[check]!.toFixed(4), lo, hi, pass: v[check]! >= lo && v[check]! <= hi }));
  findings.push({ check: "finite", value: nan ? 0 : 1, lo: 1, hi: 1, pass: !nan });
  return { pass: findings.every((x) => x.pass), findings };
}

/* ------------------------------------------------------------------ the posable instance */
export interface ParametricBody {
  readonly who: string;
  readonly bones: readonly string[];
  readonly parents: readonly number[];
  /** rest joints after shaping and scaling: head / tail per bone */
  readonly restHead: readonly Vec3[];
  readonly restTail: readonly Vec3[];
  /** rest cage positions (nv x 3, joint helpers included after nRender) */
  readonly rest: Float64Array;
  readonly nRender: number;
  readonly nBody: number;
  readonly stature: number;
  readonly params: PersonParams;
  readonly shaped: ShapedBody;
  readonly measures: BodyMeasures;
  /** posed globals after update(): rotation (bone rest frame = world axes) and head position */
  readonly G: Mat3[];
  readonly P: Vec3[];
  /** per bone local rotation (relative to the parent, rest = identity); set then update() */
  readonly local: Mat3[];
  bone(name: string): number;
  resetPose(): void;
  /** root (pelvis) placement: the pelvis head goes to `pos`, rotated by `rot` about it */
  setRoot(pos: Vec3, rot: Mat3Like): void;
  /** forward kinematics only (G, P), from local + root */
  fk(): void;
  /** world rotation of a bone after fk() */
  global(b: number): Mat3;
  /** set a bone's local so its rest direction (head -> tail) points along `dir` (world), keeping the minimal twist;
   *  `extra` optionally rotates about the new direction afterwards. Requires the parent's fk to be current. */
  aim(name: string, dir: Vec3, extra?: Mat3Like): void;
  /** set a bone's global rotation (world) given the parent's fk is current */
  setGlobal(name: string, g: Mat3Like): void;
  /** skin + subdivide + normals into positions / normals */
  update(): void;
  /** posed joint position (head) of a bone after fk */
  head(name: string): Vec3;
  tail(name: string): Vec3;
  /** skinned cage positions after update() (before contact / subdivision) */
  readonly cage: Float64Array;
  /** soft-tissue contact on the cage, then re-subdivide: returns per-plane worst depth (m) before correction */
  contact(planes: ContactPlane[], opts?: { bulge?: number; passes?: number }): number[];
  /** the render surface */
  readonly positions: Float32Array;
  readonly normals: Float32Array;
  readonly index: Uint32Array;
  /** per render vertex the dominant bone (for masks) */
  readonly renderBone: Uint8Array;
  /** rest render positions (subdivided rest), for rest-space shading */
  readonly restRender: Float32Array;
  /** lowest rendered point of a set of bones' vertices after update (e.g. the sit bones) */
  lowest(boneNames: string[], minWeight?: number): { y: number; at: Vec3 };
  /** cage vertex indices whose dominant weight is one of the bones */
  verticesOf(boneNames: string[], minWeight?: number): number[];
  /** the foot for footwear: rest measurements + the posed frames (after fk/update). `frame`/`ballFrame` are the foot
   *  and ball bones' world rotations (rest = world axes: +z toward the toes, +y up, +x the body's left) */
  foot(side: "l" | "r"): FootData & { posed: { ankle: Vec3; ball: Vec3; toeTip: Vec3; heelBack: Vec3; frame: Mat3; ballFrame: Mat3 } };
  /** stage timings of this body (ms) and whether each stage was a cache hit */
  readonly timing: { body: number; face: number; instance: number; bodyHit: boolean; faceHit: boolean };
}

export function createBody(basisOrData: SharedBasis | BodyBasisData, person: PersonParams, opts: BodyOptions = {}): ParametricBody {
  const t0 = now();
  const basis = "base" in basisOrData && basisOrData.base instanceof Float64Array ? basisOrData as SharedBasis : loadBasis(basisOrData as BodyBasisData);
  const data = basis.data;
  const h0 = stageStats.bodyHits, f0 = stageStats.faceHits;
  const tb = now();
  const shaped = shapeBody(basis, person.body);
  const tBody = now() - tb, tf = now();
  const face = faceOf(basis, person.face);
  const tFace = now() - tf;
  const nv = data.nv, nr = data.nRender, nb = data.bones.length;
  // per person: the shaped rest + the face delta (scaled like the body); the skeleton comes from the body stage only
  const rest = Float64Array.from(shaped.rest);
  for (let j = 0; j < face.idx.length; j++) { const k = face.idx[j]! * 3; if (face.idx[j]! >= nr) continue; for (let c = 0; c < 3; c++) rest[k + c]! += face.d[j * 3 + c]! * shaped.scale; }
  void nv;
  const restHead = shaped.restHead, restTail = shaped.restTail, stature = shaped.stature;
  const parents = data.parents;
  const sB = basis.sB, sW = basis.sW, quads = basis.quads, nq = basis.nq;
  const fine = basis.fine(opts.subdivide ?? 1);
  const stencil = fine.stencil;
  const N = fine.n;
  const positions = new Float32Array(N * 3), normals = new Float32Array(N * 3);
  const renderBone = new Uint8Array(N);
  for (let i = 0; i < N; i++) renderBone[i] = sB[fine.parentOf[i]! * 4]!;
  const cage = new Float64Array(nr * 3);
  const restRender = new Float32Array(N * 3);

  // ---- pose state
  const local: Mat3[] = Array.from({ length: nb }, () => [...IDENTITY] as Mat3);
  const G: Mat3[] = Array.from({ length: nb }, () => [...IDENTITY] as Mat3);
  const P: Vec3[] = restHead.map((h) => [...h] as Vec3);
  const index = new Map(data.bones.map((b, i) => [b, i]));
  const pelvis = index.get("pelvis")!;
  let rootPos: Vec3 = [...restHead[pelvis]!] as Vec3, rootRot: Mat3 = [...IDENTITY] as Mat3;
  const bone = (name: string) => { const b = index.get(name); if (b === undefined) throw new Error(`parametric-body: no bone ${name}`); return b; };

  function fk() {
    for (let b = 0; b < nb; b++) {
      const p = parents[b]!;
      if (p < 0) { G[b] = mul(rootRot, local[b]!); P[b] = [...rootPos] as Vec3; continue; }
      G[b] = mul(G[p]!, local[b]!);
      P[b] = add(P[p]!, apply(G[p]!, sub(restHead[b]!, restHead[p]!)));
    }
  }
  function skin() {
    for (let i = 0; i < nr; i++) {
      const rx = rest[i * 3]!, ry = rest[i * 3 + 1]!, rz = rest[i * 3 + 2]!;
      let x = 0, y = 0, z = 0;
      for (let j = 0; j < 4; j++) {
        const w = sW[i * 4 + j]!;
        if (w <= 0) continue;
        const b = sB[i * 4 + j]!, g = G[b]!, h = restHead[b]!, p = P[b]!;
        const dx = rx - h[0], dy = ry - h[1], dz = rz - h[2];
        x += w * (g[0] * dx + g[1] * dy + g[2] * dz + p[0]);
        y += w * (g[3] * dx + g[4] * dy + g[5] * dz + p[1]);
        z += w * (g[6] * dx + g[7] * dy + g[8] * dz + p[2]);
      }
      cage[i * 3] = x; cage[i * 3 + 1] = y; cage[i * 3 + 2] = z;
    }
  }
  function refine(src: Float64Array | Float32Array, out: Float32Array) {
    if (!stencil) { for (let i = 0; i < nr * 3; i++) out[i] = src[i]!; return; }
    const { off, idx, w } = stencil;
    for (let i = 0; i < N; i++) {
      let x = 0, y = 0, z = 0;
      for (let o = off[i]!; o < off[i + 1]!; o++) { const k = idx[o]! * 3, ww = w[o]!; x += ww * src[k]!; y += ww * src[k + 1]!; z += ww * src[k + 2]!; }
      out[i * 3] = x; out[i * 3 + 1] = y; out[i * 3 + 2] = z;
    }
  }
  const triIdx = fine.index;
  function computeNormals() {
    normals.fill(0);
    for (let t = 0; t < triIdx.length; t += 3) {
      const a = triIdx[t]! * 3, b = triIdx[t + 1]! * 3, c = triIdx[t + 2]! * 3;
      const ux = positions[b]! - positions[a]!, uy = positions[b + 1]! - positions[a + 1]!, uz = positions[b + 2]! - positions[a + 2]!;
      const vx = positions[c]! - positions[a]!, vy = positions[c + 1]! - positions[a + 1]!, vz = positions[c + 2]! - positions[a + 2]!;
      const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
      normals[a]! += nx; normals[a + 1]! += ny; normals[a + 2]! += nz;
      normals[b]! += nx; normals[b + 1]! += ny; normals[b + 2]! += nz;
      normals[c]! += nx; normals[c + 1]! += ny; normals[c + 2]! += nz;
    }
    for (let i = 0; i < N; i++) { const l = Math.hypot(normals[i * 3]!, normals[i * 3 + 1]!, normals[i * 3 + 2]!) || 1; normals[i * 3]! /= l; normals[i * 3 + 1]! /= l; normals[i * 3 + 2]! /= l; }
  }
  refine(rest, restRender);
  const adj = basis.adj;
  const cageNormals = () => {
    const nn = new Float64Array(nr * 3);
    for (let f = 0; f < nq; f++) {
      const a = quads[f * 4]!, b = quads[f * 4 + 1]!, c = quads[f * 4 + 2]!, d = quads[f * 4 + 3]!;
      const p = (i: number): Vec3 => [cage[i * 3]!, cage[i * 3 + 1]!, cage[i * 3 + 2]!];
      const n1 = cross(sub(p(b), p(a)), sub(p(c), p(a)));
      const n2 = d === c ? [0, 0, 0] as Vec3 : cross(sub(p(c), p(a)), sub(p(d), p(a)));
      const fn = add(n1, n2);
      for (const i of d === c ? [a, b, c] : [a, b, c, d]) { nn[i * 3]! += fn[0]; nn[i * 3 + 1]! += fn[1]; nn[i * 3 + 2]! += fn[2]; }
    }
    for (let i = 0; i < nr; i++) { const l = Math.hypot(nn[i * 3]!, nn[i * 3 + 1]!, nn[i * 3 + 2]!) || 1; nn[i * 3]! /= l; nn[i * 3 + 1]! /= l; nn[i * 3 + 2]! /= l; }
    return nn;
  };
  const cageP = (i: number): Vec3 => [cage[i * 3]!, cage[i * 3 + 1]!, cage[i * 3 + 2]!];

  const timing = { body: tBody, face: tFace, instance: 0, bodyHit: stageStats.bodyHits > h0, faceHit: stageStats.faceHits > f0 };
  const body: ParametricBody = {
    who: opts.name ?? shaped.key.slice(0, 8), bones: data.bones, parents, restHead, restTail, rest, nRender: nr, nBody: data.nBody, stature,
    params: person, shaped, measures: shaped.measures, timing,
    G, P, local,
    cage, positions, normals, index: triIdx, renderBone, restRender,
    bone,
    resetPose() { for (const l of local) l.splice(0, 9, ...IDENTITY); rootPos = [...restHead[pelvis]!] as Vec3; rootRot = [...IDENTITY] as Mat3; },
    setRoot(pos, rot) { rootPos = [...pos] as Vec3; rootRot = [...rot] as Mat3; },
    fk,
    global: (b) => G[b]!,
    aim(name, dir, extra) {
      const b = bone(name), p = parents[b]!;
      const restDir = unit(sub(restTail[b]!, restHead[b]!));
      let g = rotateOnto(restDir, unit(dir)) as Mat3;
      if (extra) g = mul(extra, g);
      const pg = p < 0 ? rootRot : G[p]!;
      local[b] = mul(transpose(pg), g);
      fk();
    },
    setGlobal(name, g) { const b = bone(name), p = parents[b]!; const pg = p < 0 ? rootRot : G[p]!; local[b] = mul(transpose(pg), g as Mat3); fk(); },
    update() { fk(); skin(); refine(cage, positions); computeNormals(); },
    head: (name) => [...P[bone(name)]!] as Vec3,
    tail(name) { const b = bone(name); return add(P[b]!, apply(G[b]!, sub(restTail[b]!, restHead[b]!))); },
    contact(planes, o = {}) {
      const bulge = o.bulge ?? 0.45, passes = o.passes ?? 10;
      const depthOut: number[] = [];
      const comp = new Float64Array(nr);
      const nn = cageNormals();
      for (const pl of planes) {
        let worst = 0;
        const sink = pl.sink ?? 0;
        for (let i = 0; i < nr; i++) {
          const p = cageP(i);
          if (pl.near && len(sub(p, pl.near)) > (pl.radius ?? 0.5)) continue;
          const d = pl.d - sink - dot(pl.n, p);
          if (d > 0) {
            worst = Math.max(worst, d);
            cage[i * 3]! += pl.n[0] * d; cage[i * 3 + 1]! += pl.n[1] * d; cage[i * 3 + 2]! += pl.n[2] * d;
            comp[i] = Math.max(comp[i]!, d);
          }
        }
        depthOut.push(worst + sink);
      }
      // displaced tissue bulges out round the contact patch: spread the compression over the surface, push the
      // uncompressed neighbours out along their normal (tangential to the seat) by a share of it
      let f = Float64Array.from(comp);
      for (let k = 0; k < passes; k++) {
        const g2 = new Float64Array(nr);
        for (let i = 0; i < nr; i++) { const a = adj[i]!; let sm = 0; for (const j of a) sm += f[j]!; g2[i] = a.length ? Math.max(f[i]! * .5, sm / a.length) : f[i]!; }
        f = g2;
      }
      for (let i = 0; i < nr; i++) {
        if (comp[i]! > 0) continue;
        const e = f[i]! * bulge;
        if (e <= 0) continue;
        let n: Vec3 = [nn[i * 3]!, nn[i * 3 + 1]!, nn[i * 3 + 2]!];
        for (const pl of planes) { const t = dot(n, pl.n); if (t < 0) n = sub(n, scl(pl.n, t)); }
        cage[i * 3]! += n[0] * e; cage[i * 3 + 1]! += n[1] * e; cage[i * 3 + 2]! += n[2] * e;
      }
      refine(cage, positions); computeNormals();
      return depthOut;
    },
    lowest(names, minW = .5) {
      let y = Infinity, at: Vec3 = [0, 0, 0];
      for (const i of body.verticesOf(names, minW)) if (cage[i * 3 + 1]! < y) { y = cage[i * 3 + 1]!; at = [cage[i * 3]!, y, cage[i * 3 + 2]!]; }
      return { y, at };
    },
    verticesOf(names, minW = .5) {
      const set = new Set(names.map(bone));
      const out: number[] = [];
      for (let i = 0; i < nr; i++) { let w = 0; for (let j = 0; j < 4; j++) if (set.has(sB[i * 4 + j]!)) w += sW[i * 4 + j]!; if (w >= minW) out.push(i); }
      return out;
    },
    foot(side) {
      const f = shaped.foot[side], fb = bone(`foot_${side}`), bb = bone(`ball_${side}`);
      return { ...f, posed: { ankle: [...P[fb]!] as Vec3, ball: [...P[bb]!] as Vec3, toeTip: cageP(f.toeVertex), heelBack: cageP(f.heelVertex), frame: [...G[fb]!] as Mat3, ballFrame: [...G[bb]!] as Mat3 } };
    },
  };
  fk(); skin(); refine(cage, positions); computeNormals();
  timing.instance = now() - t0 - tBody - tFace;
  return body;
}
