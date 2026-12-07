// KEEL body diagnostics: what the penetration grid cannot see.
//
// The contact layers (contact-layers.ts, body-contact.ts) flag parts going INTO each other. A body can pass all of
// them and still be visibly broken: a jacket that stops short of the jeans, a sleeve that floats off the shoulder, a
// hole through the waist, a knee that bends above the knee, a seat that hangs below the thighs. This module checks those,
// on the exact posed world meshes the inspector rasterizes, and returns findings an agent can act on (rule, part pair,
// size, where, owner file:line).
//
//   1. SEAMS        declared attachments (data, `SeamDecl`, relation "attached-to"): per frame the largest gap along each
//                   seam (24 bins round the seam's axis) and whether that gap is VISIBLE: rays from outside, every
//                   bin x 5 elevations, 1 mm apart across the seam; a run of rays that passes between the two parts and
//                   lands on something else (another layer, the inside of a cap, nothing) is a visible gap. Red when
//                   the GEOMETRIC gap (or the visible one) > maxGap: a gap the seat or an arm happens to hide is still
//                   a gap (Her seated: visible 0, geometric 13.95 mm). The visible gap is reported alongside.
//   2. SEE-THROUGH  multi-view orthographic id buffers (front, side, back, 3/4, top ...): background regions enclosed by
//                   ONE body chain (a hole through the body, not the loop of an arm on a hip), and visible pieces not
//                   connected to the body.
//   3. ANATOMY      landmark proportions against published adult ranges (ANATOMY_BANDS, sources cited) with a stylisation
//                   tolerance; joint pivots against the mesh (the joint must sit inside its own cross-section); seated
//                   pelvis rules (sit bones lowest, gluteal mass never below the thigh line, no thigh under the seat,
//                   pelvis tilt with recline) and the standing gluteal fold.
//   5. STRETCH      per garment edge, posed length over rest length (the bind / the pattern's drape): woven cloth barely
//                   stretches, so a skinned sleeve or denim that stretches 20 %+ at a bend reads as rubber, and one
//                   that collapses to half its length reads as a candy wrapper.
//   4. LOOK         a shaded multi-view raster for the look sheet (look-review/RUBRIC.md is the critic's rubric).
//
// Everything here is generic: parts are ids with optional per-vertex labels; landmarks are named points. The game
// (SKYWAY tools/inspect/diagnose.ts) names its parts and landmarks and declares its seams.
import { createRaster, drawText, type Raster, type RGB } from "./motion-inspect.ts";

export type V3 = readonly [number, number, number];
type M3 = [number, number, number];

/* ------------------------------------------------------------------ vectors */

const sub = (a: V3, b: V3): M3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const add = (a: V3, b: V3): M3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const scl = (a: V3, s: number): M3 => [a[0] * s, a[1] * s, a[2] * s];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: V3, b: V3): M3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const len = (a: V3) => Math.hypot(a[0], a[1], a[2]);
const unit = (a: V3): M3 => { const l = len(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
const mid = (a: V3, b: V3): M3 => [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2];
const P3 = (P: ArrayLike<number>, v: number): M3 => [P[v * 3]!, P[v * 3 + 1]!, P[v * 3 + 2]!];
/** Any unit vector perpendicular to u. */
function perp(u: V3): M3 { return unit(Math.abs(u[1]) < .9 ? cross(u, [0, 1, 0]) : cross(u, [1, 0, 0])); }
const deg = (r: number) => r * 180 / Math.PI;

/* ------------------------------------------------------------------ parts */

export type PartKind = "body" | "garment" | "prop" | "hair";
/** Which limb chain a part (or a labelled region of it) belongs to: holes closed by two chains are limb loops. */
export type Chain = "trunk" | "arm.left" | "arm.right" | "leg.left" | "leg.right" | "prop";
export interface DiagPart {
  /** "jacket", "jeans", "sleeve.left", "hand.right", "head" ... */
  readonly id: string;
  /** World-space XYZ, as posed. */
  readonly position: ArrayLike<number>;
  readonly index?: ArrayLike<number>;
  /** Per-vertex region labels (e.g. the denim's driver.pelvis / driver.thigh.left ...). */
  readonly labels?: { readonly parts: ArrayLike<number>; readonly names: readonly string[] };
  readonly kind?: PartKind;
  /** The chain of the part, or of a vertex label (labelled parts). */
  readonly chain?: Chain | ((label: string | undefined) => Chain);
  /** Owner file:line (where the part's shape is made). */
  readonly at?: string;
  /** Albedo for the look sheet (0-255). */
  readonly color?: RGB;
  /** The same vertices at rest (bind / pattern drape), for cloth stretch. Same order and index as `position`; NaN marks
   *  vertices that are not cloth (a shell's inner face and rolled edges). */
  readonly rest?: ArrayLike<number>;
  /** The fabric's stretch limits (p99 edge ratio): woven 1.10 / 1.20 by default; a jersey knit may set 1.25 / 1.50. */
  readonly stretch?: { readonly amber: number; readonly red: number };
}

/** "jacket" | "sleeve.*" | "jeans@driver.pelvis" | "jeans@driver.thigh.*" | "a|b" (any of). */
export type PartSelector = string;
const globRe = (g: string) => new RegExp("^" + g.split("*").map(s => s.replace(/[.+?^${}()|[\]\\]/g, "\\$&")).join(".*") + "$");
export function selectorMatch(sel: PartSelector) {
  const alts = sel.split("|").map(s => { const [p, l] = s.split("@") as [string, string | undefined]; return { p: globRe(p), l: l ? globRe(l) : undefined }; });
  return (part: string, label?: string) => alts.some(a => a.p.test(part) && (!a.l || (label !== undefined && a.l.test(label))));
}
const labelOfVertex = (p: DiagPart, v: number) => p.labels ? p.labels.names[p.labels.parts[v]!] : undefined;
const chainOf = (p: DiagPart, label?: string): Chain => typeof p.chain === "function" ? p.chain(label) : p.chain ?? (p.kind === "prop" ? "prop" : "trunk");

/** Vertices of the parts matching `sel`. */
export function selectVertices(parts: readonly DiagPart[], sel: PartSelector) {
  const m = selectorMatch(sel), out: M3[] = [];
  for (const p of parts) {
    const n = p.position.length / 3;
    if (!p.labels) { if (m(p.id)) for (let v = 0; v < n; v++) out.push(P3(p.position, v)); continue; }
    for (let v = 0; v < n; v++) if (m(p.id, labelOfVertex(p, v))) out.push(P3(p.position, v));
  }
  return out;
}

/* ------------------------------------------------------------------ ray grid */

export interface RayHit { t: number; part: number; label?: string; point: M3; tri: number }
/** Uniform grid over the triangles of some parts (Amanatides-Woo traversal, Moller-Trumbore). */
export class RayGrid {
  private tris: Float32Array; private triPart: Int32Array; private triVertex: Int32Array;
  private cells = new Map<number, number[]>();
  private lo: M3; private n: M3; private cell: number;
  constructor(readonly parts: readonly DiagPart[], o: { cell?: number; keep?: (cx: number, cy: number, cz: number) => boolean } = {}) {
    const tris: number[] = [], tp: number[] = [], tv: number[] = [];
    parts.forEach((p, pi) => {
      const P = p.position, I = p.index, count = I ? I.length : P.length / 3;
      for (let t = 0; t + 2 < count; t += 3) {
        const a = I ? I[t]! : t, b = I ? I[t + 1]! : t + 1, c = I ? I[t + 2]! : t + 2;
        const cx = (P[a * 3]! + P[b * 3]! + P[c * 3]!) / 3, cy = (P[a * 3 + 1]! + P[b * 3 + 1]! + P[c * 3 + 1]!) / 3, cz = (P[a * 3 + 2]! + P[b * 3 + 2]! + P[c * 3 + 2]!) / 3;
        if (o.keep && !o.keep(cx, cy, cz)) continue;
        for (const v of [a, b, c]) tris.push(P[v * 3]!, P[v * 3 + 1]!, P[v * 3 + 2]!);
        tp.push(pi); tv.push(a);
      }
    });
    this.tris = Float32Array.from(tris); this.triPart = Int32Array.from(tp); this.triVertex = Int32Array.from(tv);
    const lo: M3 = [Infinity, Infinity, Infinity], hi: M3 = [-Infinity, -Infinity, -Infinity];
    for (let i = 0; i < this.tris.length; i += 3) for (let k = 0; k < 3; k++) { lo[k] = Math.min(lo[k]!, this.tris[i + k]!); hi[k] = Math.max(hi[k]!, this.tris[i + k]!); }
    if (!this.tris.length) { lo.fill(0); hi.fill(0); }
    this.cell = o.cell ?? .012;
    this.lo = [lo[0] - 1e-4, lo[1] - 1e-4, lo[2] - 1e-4];
    this.n = [0, 1, 2].map(k => Math.max(1, Math.ceil((hi[k]! - lo[k]! + 2e-4) / this.cell))) as M3;
    for (let t = 0; t < this.triPart.length; t++) {
      const o9 = t * 9, a = [Infinity, Infinity, Infinity], b = [-Infinity, -Infinity, -Infinity];
      for (let v = 0; v < 3; v++) for (let k = 0; k < 3; k++) { const x = this.tris[o9 + v * 3 + k]!; a[k] = Math.min(a[k]!, x); b[k] = Math.max(b[k]!, x); }
      const i0 = a.map((x, k) => this.ix(x, k)), i1 = b.map((x, k) => this.ix(x, k));
      for (let x = i0[0]!; x <= i1[0]!; x++) for (let y = i0[1]!; y <= i1[1]!; y++) for (let z = i0[2]!; z <= i1[2]!; z++) {
        const key = (x * this.n[1] + y) * this.n[2] + z; let c = this.cells.get(key); if (!c) this.cells.set(key, c = []); c.push(t);
      }
    }
  }
  get triangles() { return this.triPart.length; }
  private ix(x: number, k: number) { return Math.max(0, Math.min(this.n[k]! - 1, Math.floor((x - this.lo[k]!) / this.cell))); }
  private triHit(t: number, o: V3, d: V3, tmax: number) {
    const T = this.tris, q = t * 9;
    const e1: M3 = [T[q + 3]! - T[q]!, T[q + 4]! - T[q + 1]!, T[q + 5]! - T[q + 2]!], e2: M3 = [T[q + 6]! - T[q]!, T[q + 7]! - T[q + 1]!, T[q + 8]! - T[q + 2]!];
    const p = cross(d, e2), det = dot(e1, p);
    if (Math.abs(det) < 1e-12) return Infinity;
    const inv = 1 / det, s: M3 = [o[0] - T[q]!, o[1] - T[q + 1]!, o[2] - T[q + 2]!];
    const u = dot(s, p) * inv; if (u < 0 || u > 1) return Infinity;
    const qv = cross(s, e1), v = dot(d, qv) * inv; if (v < 0 || u + v > 1) return Infinity;
    const tt = dot(e2, qv) * inv;
    return tt > 1e-6 && tt < tmax ? tt : Infinity;
  }
  /** First hit along o + t d (d unit), t < tmax. */
  cast(o: V3, d: V3, tmax = 10): RayHit | undefined {
    // clip to the grid box
    let t0 = 0, t1 = tmax;
    const hi = [0, 1, 2].map(k => this.lo[k]! + this.n[k]! * this.cell);
    for (let k = 0; k < 3; k++) {
      if (Math.abs(d[k]!) < 1e-12) { if (o[k]! < this.lo[k]! || o[k]! > hi[k]!) return undefined; continue; }
      let a = (this.lo[k]! - o[k]!) / d[k]!, b = (hi[k]! - o[k]!) / d[k]!; if (a > b) [a, b] = [b, a];
      t0 = Math.max(t0, a); t1 = Math.min(t1, b); if (t0 > t1) return undefined;
    }
    const start = add(o, scl(d, t0 + 1e-6));
    const c = [0, 1, 2].map(k => this.ix(start[k]!, k));
    const step = [0, 1, 2].map(k => d[k]! > 0 ? 1 : -1);
    const tMax = [0, 1, 2].map(k => Math.abs(d[k]!) < 1e-12 ? Infinity : (this.lo[k]! + (c[k]! + (d[k]! > 0 ? 1 : 0)) * this.cell - o[k]!) / d[k]!);
    const tDelta = [0, 1, 2].map(k => Math.abs(d[k]!) < 1e-12 ? Infinity : this.cell / Math.abs(d[k]!));
    let best = Infinity, bt = -1;
    for (;;) {
      const list = this.cells.get((c[0]! * this.n[1] + c[1]!) * this.n[2] + c[2]!);
      if (list) for (const t of list) { const h = this.triHit(t, o, d, best); if (h < best) { best = h; bt = t; } }
      const k = tMax[0]! < tMax[1]! ? (tMax[0]! < tMax[2]! ? 0 : 2) : (tMax[1]! < tMax[2]! ? 1 : 2);
      if (best <= tMax[k]! || tMax[k]! > t1) break;
      c[k] = c[k]! + step[k]!; if (c[k]! < 0 || c[k]! >= this.n[k]!) break;
      tMax[k] = tMax[k]! + tDelta[k]!;
    }
    if (bt < 0) return undefined;
    const part = this.triPart[bt]!, p = this.parts[part]!;
    return { t: best, part, label: labelOfVertex(p, this.triVertex[bt]!), point: add(o, scl(d, best)), tri: bt };
  }
}

/* ------------------------------------------------------------------ 1. seams */

/** A required connection between two parts (data; the recipe system's `attached-to` relation).
 *  The seam is measured round an axis between two named landmarks, `axis[0]` on B's side, `axis[1]` on A's side. */
export interface SeamDecl {
  readonly id: string;
  readonly relation: "attached-to";
  /** The part on the axis' far side (e.g. the jacket over the waist). */
  readonly a: PartSelector;
  /** The part on the axis' near side (e.g. the jeans' waistband). */
  readonly b: PartSelector;
  readonly axis: readonly [string, string];
  /** Parts that may legitimately show in the seam (an under-layer meant to be seen). Default none. */
  readonly fill?: PartSelector;
  /** Red above this gap (m): the geometric gap along the axis, or the visible one if larger. Default 2 mm. */
  readonly maxGap?: number;
  /** Red above this VISIBLE gap (m): what a camera sees through the seam from where nothing is in front (a seat, an arm). Default 2 mm, whatever maxGap is: a seam that
   *  legitimately stands far apart along the axis (a cropped top over a high-rise waistband, maxGap raised) must still show no band of background or under-layer. */
  readonly visibleMax?: number;
  /** Red above this side-on step between B's surface and A's where one becomes the other (m, 75th percentile over the
   *  bins). Unset = not checked (a neck into shoulders is a step by nature). */
  readonly maxStep?: number;
  /** Vertices further than this from the axis line are not part of the seam (m). Default .22. */
  readonly radius?: number;
  /** Where along the axis the seam is searched, from axis[0] (m); default the whole axis. */
  readonly span?: readonly [number, number];
  /** Half-width of the band the rays sweep across the seam (m). Default .035. */
  readonly window?: number;
  readonly why?: string;
  /** Owner file:line of the declaration (filled by defineSeams). */
  readonly at?: string;
}

export interface SeamBin { az: number; axialGap: number; rA: number; rB: number; visible: number; exposed?: string; step: number }
export interface SeamResult {
  id: string; a: string; b: string;
  /** Largest gap along the seam's axis between A's end and B's end, from the vertices (m, negative = overlap; coarse:
   *  a decimated mesh's long triangles span bins, so the rays are the authority); NaN if not measurable. */
  maxGap: number;
  /** Largest step across the seam seen side-on: the radius of A's first surface minus B's last, where the surface
   *  passes from B to A (m). A hem standing proud of the waistband as a ring, or a sleeve narrower than its armhole. */
  step: number; stepAz?: number; stepPoint?: M3;
  /** Largest gap a camera outside can see through (m). Informational: the status is set by `gap`. */
  visibleGap: number;
  /** The gap the status is judged by (m): max(maxGap, visibleGap). Something in front (a seat, an arm) can hide a
   *  gap from every ray and it is still open. */
  gap: number;
  /** Bins (of 24) where one side has no geometry at all near the seam. */
  open: number;
  worst?: { az: number; el: number; point: M3; exposed: string; from: M3; hits: M3[]; edges: M3[] };
  status: "red" | "amber" | "ok";
  bins: SeamBin[];
  center: M3; axis: M3;
  note?: string;
}

/** Capture the caller's file:line for each declaration (owner of the data). */
export function defineSeams(seams: readonly SeamDecl[]): SeamDecl[] {
  const at = callerLine();
  return seams.map(s => ({ ...s, at: s.at ?? at }));
}
export function callerLine(depth = 3) {
  const line = new Error().stack?.split("\n")[depth] ?? "";
  const m = /\(?((?:file:\/\/)?[^()\s]+):(\d+):\d+\)?$/.exec(line.trim());
  return m ? `${m[1]!.replace(/^file:\/\//, "")}:${m[2]}` : "unknown";
}

const BINS = 24, ELEVATIONS = [-40, -20, 0, 20, 40];
export function measureSeam(parts: readonly DiagPart[], landmarks: Readonly<Record<string, V3>>, decl: SeamDecl, grid?: RayGrid): SeamResult {
  const from = landmarks[decl.axis[0]], to = landmarks[decl.axis[1]];
  const base = { id: decl.id, a: decl.a, b: decl.b, bins: [] as SeamBin[], center: [0, 0, 0] as M3, axis: [0, 1, 0] as M3 };
  if (!from || !to) return { ...base, maxGap: NaN, visibleGap: NaN, gap: NaN, step: NaN, open: 0, status: "amber", note: `landmark missing: ${!from ? decl.axis[0] : decl.axis[1]}` };
  const u = unit(sub(to, from)), L = len(sub(to, from)), e1 = perp(u), e2 = cross(u, e1);
  const R = decl.radius ?? .22, [s0, s1] = decl.span ?? [-.05, L + .05], W = decl.window ?? .035;
  const mA = selectorMatch(decl.a), mB = selectorMatch(decl.b), mF = decl.fill ? selectorMatch(decl.fill) : () => false;
  // chains the seam belongs to: a hit on another chain (a hand on the hip, an arm across the waist) is in front of the
  // seam, not seen through it
  const seamChains = new Set<Chain>();
  for (const p of parts) { const n = p.position.length / 3; for (let v = 0; v < n; v += 17) { const l = labelOfVertex(p, v); if (mA(p.id, l) || mB(p.id, l)) seamChains.add(chainOf(p, l)); } }
  const az = (q: V3) => { const r = sub(q, add(from, scl(u, dot(sub(q, from), u)))); return (Math.atan2(dot(r, e2), dot(r, e1)) + 2 * Math.PI) % (2 * Math.PI); };
  const binOf = (q: V3) => Math.min(BINS - 1, Math.floor(az(q) / (2 * Math.PI) * BINS));
  const lowA = new Float64Array(BINS).fill(Infinity), highB = new Float64Array(BINS).fill(-Infinity);
  const ptsA: { s: number; r: number; b: number }[] = [], ptsB: typeof ptsA = [];
  for (const p of parts) {
    const n = p.position.length / 3;
    for (let v = 0; v < n; v++) {
      const lab = labelOfVertex(p, v), isA = mA(p.id, lab), isB = !isA && mB(p.id, lab);
      if (!isA && !isB) continue;
      const q = P3(p.position, v), s = dot(sub(q, from), u);
      if (s < s0 || s > s1) continue;
      const r = len(sub(q, add(from, scl(u, s))));
      if (r > R) continue;
      const b = binOf(q);
      if (isA) { ptsA.push({ s, r, b }); lowA[b] = Math.min(lowA[b]!, s); }
      else { ptsB.push({ s, r, b }); highB[b] = Math.max(highB[b]!, s); }
    }
  }
  if (!ptsA.length || !ptsB.length) return { ...base, maxGap: NaN, visibleGap: NaN, gap: NaN, step: NaN, open: BINS, status: "red", note: `no ${!ptsA.length ? decl.a : decl.b} geometry near the seam` };
  // The seam: where A ends and B ends along the axis (medians over the bins that have both).
  const both = [...Array(BINS).keys()].filter(b => Number.isFinite(lowA[b]!) && Number.isFinite(highB[b]!));
  const med = (xs: number[]) => { const s = [...xs].sort((x, y) => x - y); return s[s.length >> 1] ?? NaN; };
  const sStar = (med(both.map(b => lowA[b]!)) + med(both.map(b => highB[b]!))) / 2;
  const center = add(from, scl(u, sStar));
  // Per bin: axial gap, and each side's outer radius near the seam.
  const rA = new Float64Array(BINS), rB = new Float64Array(BINS);
  for (const q of ptsA) if (Math.abs(q.s - sStar) < W + .02) rA[q.b] = Math.max(rA[q.b]!, q.r);
  for (const q of ptsB) if (Math.abs(q.s - sStar) < W + .02) rB[q.b] = Math.max(rB[q.b]!, q.r);
  let open = 0, maxGap = -Infinity;
  const bins: SeamBin[] = [];
  for (let b = 0; b < BINS; b++) {
    const g = lowA[b]! - highB[b]!;
    if (!Number.isFinite(g)) open++; else maxGap = Math.max(maxGap, g);
    bins.push({ az: (b + .5) * 360 / BINS, axialGap: g, rA: rA[b]!, rB: rB[b]!, visible: 0, step: 0 });
  }
  // Visibility: rays from outside at every bin x elevation, 1 mm apart across the band, aimed at the axis.
  const g = grid ?? new RayGrid(parts, { keep: (x, y, z) => len(sub([x, y, z], center)) < R + .2 });
  const STEP = .001, n = Math.round(2 * W / STEP) + 1;
  let visibleGap = 0, worst: SeamResult["worst"];
  const stepAt: (M3 | undefined)[] = [];
  for (let b = 0; b < BINS; b++) {
    const th = (b + .5) / BINS * 2 * Math.PI, rhat = add(scl(e1, Math.cos(th)), scl(e2, Math.sin(th)));
    const env = Math.max(1e-3, Math.min(rA[b]! || Infinity, rB[b]! || Infinity));
    for (const el of ELEVATIONS) {
      const ce = Math.cos(el * Math.PI / 180), se = Math.sin(el * Math.PI / 180), dir = unit(add(scl(rhat, -ce), scl(u, -se)));
      const cls: number[] = [], hits: (RayHit | undefined)[] = [];
      for (let i = 0; i < n; i++) {
        const s = sStar - W + i * STEP, target = add(from, scl(u, s)), origin = sub(target, scl(dir, .6));
        const h = g.cast(origin, dir, .6 + env + .3);
        hits.push(h);
        // 1 = A, 2 = B, 3 = fill, 0 = exposed (another part inside the seam, the far inside of A or B, nothing),
        // -1 = occluded (the first thing hit is outside the seam's cylinder: something else is in front, not the seam)
        let c = 0;
        if (h) {
          const p = g.parts[h.part]!, rr = len(sub(h.point, add(from, scl(u, dot(sub(h.point, from), u)))));
          // (A or B seen at any depth is A or B: a hem's underside or a narrowing below the waistband is still the garment.
          // Exposed = something that should be covered at the seam: an under-layer, the far side of the body, nothing.)
          // A ray aimed at the axis that lands PAST the axis went through the body's inside: whatever it hits there
          // (the inside of the far side's waistband, the far hem) is seen through the gap.
          const axisAt = add(from, scl(u, dot(sub(h.point, from), u)));
          const deep = dot(sub(h.point, axisAt), dir) > .005;
          if (rr > R || !seamChains.has(chainOf(p, h.label))) c = -1;
          else if (!deep && mA(p.id, h.label)) c = 1; else if (!deep && mB(p.id, h.label)) c = 2; else if (!deep && mF(p.id, h.label)) c = 3;
        }
        cls.push(c);
      }
      if ((globalThis as any).process?.env?.DIAG_DEBUG_SEAM === decl.id && el === 0) console.error(`[seam ${decl.id}] bin ${b} az ${((b + .5) * 360 / BINS).toFixed(0)} lowA ${(lowA[b]! - sStar).toFixed(3)} highB ${(highB[b]! - sStar).toFixed(3)} env ${env.toFixed(3)} | ` +
        cls.map((c, i) => i % 2 ? "" : (c === 1 ? "A" : c === 2 ? "B" : c === 3 ? "f" : c === -1 ? "x" : hits[i] ? "o" : ".")).join(""));
      // The step where the surface passes from B to A (side-on only).
      if (el === 0) {
        const radial = (q: V3) => len(sub(q, add(from, scl(u, dot(sub(q, from), u)))));
        for (let i = 1; i < n; i++) {
          const a0 = cls[i - 1], a1 = cls[i];
          let k = i; while (k < n && cls[k] === 0) k++;
          if (a0 === 2 && k < n && cls[k] === 1 && k - i <= 3) {
            const st = Math.abs(radial(hits[k]!.point) - radial(hits[i - 1]!.point));
            if (st > bins[b]!.step) { bins[b]!.step = st; stepAt[b] = mid(hits[k]!.point, hits[i - 1]!.point); }
          }
          void a1;
        }
      }
      // Runs of exposed samples with A on one side and B on the other.
      for (let i = 0; i < n;) {
        if (cls[i] !== 0) { i++; continue; }
        let e = i; while (e + 1 < n && cls[e + 1] === 0) e++;
        const before = i > 0 ? cls[i - 1] : -1, after = e + 1 < n ? cls[e + 1] : -1;
        if ((before === 2 && after === 1) || (before === 1 && after === 2)) {
          const size = (e - i + 1) * STEP * ce;
          if (size > bins[b]!.visible) {
            const h = hits[(i + e) >> 1];
            bins[b]!.visible = size;
            const pastAxis = h && dot(sub(h.point, add(from, scl(u, dot(sub(h.point, from), u)))), dir) > .005;
            bins[b]!.exposed = h ? `${pastAxis ? "the body's far inside: " : ""}${g.parts[h.part]!.id}${h.label ? "@" + h.label : ""}` : "background (see-through)";
          }
          if (size > visibleGap) {
            const sm = sStar - W + ((i + e) / 2) * STEP, target = add(from, scl(u, sm));
            visibleGap = size;
            const run = hits.slice(i, e + 1).filter((x): x is RayHit => !!x).map(x => x.point);
            const edge = [hits[i - 1], hits[e + 1]].filter((x): x is RayHit => !!x).map(x => x.point);
            worst = { az: (b + .5) * 360 / BINS, el, point: edge.length === 2 ? mid(edge[0]!, edge[1]!) : add(target, scl(rhat, env)), exposed: bins[b]!.exposed!, from: sub(target, scl(dir, .6)), hits: run, edges: edge };
          }
        }
        i = e + 1;
      }
    }
  }
  // the step: the 75th percentile over the bins where B passes into A side-on (one grazing bin is not a ledge)
  const withStep = bins.map((x, i) => ({ s: x.step, i })).filter(x => stepAt[x.i]).sort((a, b) => a.s - b.s);
  const pick = withStep[Math.floor(withStep.length * .75)];
  const stepMax = decl.maxStep !== undefined && pick ? pick.s : 0, stepAz = pick ? bins[pick.i]!.az : undefined, stepPoint = pick ? stepAt[pick.i] : undefined;
  const lim = decl.maxGap ?? .002, visLim = decl.visibleMax ?? .002, stepLim = decl.maxStep ?? Infinity;
  // Judged by the geometry: the visible gap only says whether a camera could see it from where nothing is in front.
  const gap = Math.max(Number.isFinite(maxGap) ? maxGap : -Infinity, visibleGap);
  const geo = Number.isFinite(maxGap) ? maxGap : -Infinity;
  const status = geo > lim || visibleGap > visLim || open > BINS / 3 || stepMax > stepLim ? "red" : (stepMax > stepLim * .6 || open > 0) ? "amber" : "ok";
  return { id: decl.id, a: decl.a, b: decl.b, maxGap: Number.isFinite(maxGap) ? maxGap : NaN, visibleGap, gap, open, worst, status, bins, center, axis: u, step: stepMax, stepAz, stepPoint };
}

/* ------------------------------------------------------------------ 2. see-through (id buffers) */

export interface IdView { name: string; dir: V3; up?: V3 }
/** Views for the see-through check: front, side, back, 3/4, top, in the body's own frame (forward, right, up). */
export function bodyViews(forward: V3, up: V3 = [0, 1, 0]): IdView[] {
  const f = unit(forward), r = unit(cross(f, up)), b = scl(f, -1);
  return [
    { name: "front", dir: b }, { name: "back", dir: f }, { name: "side.left", dir: r }, { name: "side.right", dir: scl(r, -1) },
    { name: "threeq.front", dir: unit(add(b, r)) }, { name: "threeq.back", dir: unit(add(f, scl(r, -1))) },
    { name: "top", dir: scl(unit(up), -1), up: f },
  ];
}

export interface IdBuffer {
  width: number; height: number; view: IdView;
  /** Per pixel: 0 background, else 1 + index into `codes`. */
  id: Int32Array; depth: Float32Array;
  codes: { part: number; label?: string }[];
  /** Pixel -> world (at a given depth along the view). */
  world(x: number, y: number, depth: number): M3;
  /** World -> pixel. */
  pixel(p: V3): [number, number];
  metresPerPixel: number;
}

/** Orthographic id buffer of the parts along `view.dir`, framed on their bounds (+ margin). */
export function renderIds(parts: readonly DiagPart[], view: IdView, size = 512, margin = .06): IdBuffer {
  const d = unit(view.dir), upHint = view.up ?? [0, 1, 0];
  const right = unit(cross(d, upHint)), up = cross(right, d);
  let x0 = Infinity, x1 = -Infinity, y0 = Infinity, y1 = -Infinity;
  for (const p of parts) for (let v = 0; v < p.position.length / 3; v++) { const q = P3(p.position, v), x = dot(q, right), y = dot(q, up); x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); }
  const span = Math.max(x1 - x0, y1 - y0) + 2 * margin, mpp = span / size;
  const cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
  const width = size, height = size;
  const id = new Int32Array(width * height), depth = new Float32Array(width * height).fill(Infinity);
  const codes: IdBuffer["codes"] = [], codeOf = new Map<string, number>();
  const code = (part: number, label?: string) => { const k = part + "|" + (label ?? ""); let c = codeOf.get(k); if (c === undefined) { codeOf.set(k, c = codes.length); codes.push({ part, label }); } return c + 1; };
  const px = (q: V3): [number, number, number] => [(dot(q, right) - cx) / mpp + width / 2, height / 2 - (dot(q, up) - cy) / mpp, dot(q, d)];
  parts.forEach((p, pi) => {
    const P = p.position, I = p.index, count = I ? I.length : P.length / 3, n = P.length / 3;
    const sx = new Float32Array(n), sy = new Float32Array(n), sz = new Float32Array(n);
    for (let v = 0; v < n; v++) { const [a, b, c] = px(P3(P, v)); sx[v] = a; sy[v] = b; sz[v] = c; }
    for (let t = 0; t + 2 < count; t += 3) {
      const a = I ? I[t]! : t, b = I ? I[t + 1]! : t + 1, c = I ? I[t + 2]! : t + 2;
      const ax = sx[a]!, ay = sy[a]!, bx = sx[b]!, by = sy[b]!, cxx = sx[c]!, cyy = sy[c]!;
      const area = (bx - ax) * (cyy - ay) - (by - ay) * (cxx - ax);
      if (!area) continue;
      const k = code(pi, labelOfVertex(p, a));
      const minX = Math.max(0, Math.floor(Math.min(ax, bx, cxx))), maxX = Math.min(width - 1, Math.ceil(Math.max(ax, bx, cxx)));
      const minY = Math.max(0, Math.floor(Math.min(ay, by, cyy))), maxY = Math.min(height - 1, Math.ceil(Math.max(ay, by, cyy)));
      for (let y = minY; y <= maxY; y++) for (let x = minX; x <= maxX; x++) {
        const qx = x + .5, qy = y + .5;
        const w0 = ((bx - qx) * (cyy - qy) - (by - qy) * (cxx - qx)) / area, w1 = ((cxx - qx) * (ay - qy) - (cyy - qy) * (ax - qx)) / area, w2 = 1 - w0 - w1;
        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
        const z = w0 * sz[a]! + w1 * sz[b]! + w2 * sz[c]!, o = y * width + x;
        if (z < depth[o]!) { depth[o] = z; id[o] = k; }
      }
    }
  });
  return {
    width, height, view, id, depth, codes, metresPerPixel: mpp,
    world: (x, y, z) => add(add(add(scl(right, (x + .5 - width / 2) * mpp + cx), scl(up, (height / 2 - y - .5) * mpp + cy)), scl(d, z)), [0, 0, 0]),
    pixel: q => { const [a, b] = px(q); return [a, b]; },
  };
}

export interface HoleFinding {
  view: string; kind: "hole" | "limb-loop"; area: number; areaMm2: number;
  bbox: [number, number, number, number]; centre: [number, number]; world: M3;
  /** Parts (id@label) on its rim. */
  rim: string[]; chains: Chain[]; status: "red" | "ok";
}
export interface PieceFinding { view: string; area: number; parts: string[]; bbox: [number, number, number, number]; world: M3; status: "red" | "ok" }

/** Background regions not reachable from the border (holes), and visible components not connected to the body. */
export function findHoles(parts: readonly DiagPart[], buf: IdBuffer, o: { minHolePx?: number; minPiecePx?: number } = {}) {
  const { width: W, height: H, id } = buf, minHole = o.minHolePx ?? 4, minPiece = o.minPiecePx ?? 6;
  const isProp = (c: number) => { const k = buf.codes[c - 1]!; return parts[k.part]!.kind === "prop" || parts[k.part]!.kind === "hair"; };
  const name = (c: number) => { const k = buf.codes[c - 1]!; return parts[k.part]!.id + (k.label ? "@" + k.label : ""); };
  const chain = (c: number) => { const k = buf.codes[c - 1]!; return chainOf(parts[k.part]!, k.label); };
  // background flood from the border (4-connected)
  const seen = new Uint8Array(W * H), stack: number[] = [];
  const pushIf = (x: number, y: number) => { if (x < 0 || y < 0 || x >= W || y >= H) return; const k = y * W + x; if (seen[k] || id[k] !== 0) return; seen[k] = 1; stack.push(k); };
  for (let x = 0; x < W; x++) { pushIf(x, 0); pushIf(x, H - 1); }
  for (let y = 0; y < H; y++) { pushIf(0, y); pushIf(W - 1, y); }
  while (stack.length) { const k = stack.pop()!, x = k % W, y = (k / W) | 0; pushIf(x + 1, y); pushIf(x - 1, y); pushIf(x, y + 1); pushIf(x, y - 1); }
  const holes: HoleFinding[] = [];
  const comp = new Int32Array(W * H).fill(-1);
  for (let k0 = 0; k0 < W * H; k0++) {
    if (id[k0] !== 0 || seen[k0]) continue;
    const pix: number[] = []; seen[k0] = 1; stack.push(k0);
    const rim = new Map<number, number>();
    while (stack.length) {
      const k = stack.pop()!; pix.push(k); const x = k % W, y = (k / W) | 0;
      for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1]] as const) {
        const nx = x + dx, ny = y + dy; if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
        const q = ny * W + nx;
        if (id[q] !== 0) { rim.set(id[q]!, (rim.get(id[q]!) ?? 0) + 1); continue; }
        if (!seen[q]) { seen[q] = 1; stack.push(q); }
      }
    }
    const xs = pix.map(k => k % W), ys = pix.map(k => (k / W) | 0);
    const chains = [...new Set([...rim.keys()].map(chain))].filter(c => c !== "prop") as Chain[];
    const kind = chains.length >= 2 ? "limb-loop" as const : "hole" as const;
    const cxp = xs.reduce((a, b) => a + b, 0) / pix.length, cyp = ys.reduce((a, b) => a + b, 0) / pix.length;
    // world point of the hole: at the mean depth of its rim
    let dz = 0, dn = 0; for (const k of pix) { const x = k % W, y = (k / W) | 0; for (const q of [k + 1, k - 1, k + W, k - W]) if (q >= 0 && q < W * H && id[q] !== 0) { dz += buf.depth[q]!; dn++; } void x; void y; }
    // a loop through a prop (an earring hoop, the glasses' frame, a cigarette between fingers) is the prop's; a loop
    // closed only by one hand's own skin is the fingers' (a curled hand), not a hole through the body
    const anyProp = [...rim.keys()].some(isProp);
    const handOnly = [...rim.keys()].every(c => /^(hand|nails)\b/.test(parts[buf.codes[c - 1]!.part]!.id));
    const allProp = anyProp || handOnly;
    holes.push({ view: buf.view.name, kind, area: pix.length, areaMm2: pix.length * (buf.metresPerPixel * 1000) ** 2,
      bbox: [Math.min(...xs), Math.min(...ys), Math.max(...xs), Math.max(...ys)], centre: [cxp, cyp], world: buf.world(cxp, cyp, dn ? dz / dn : 0),
      rim: [...rim.entries()].sort((a, b) => b[1] - a[1]).map(([c]) => name(c)), chains, status: kind === "hole" && !allProp && pix.length >= minHole ? "red" : "ok" });
  }
  // visible components (8-connected over body pixels)
  const pieces: { pix: number[]; codes: Set<number> }[] = [];
  for (let k0 = 0; k0 < W * H; k0++) {
    if (id[k0] === 0 || comp[k0] >= 0) continue;
    const ci = pieces.length, pix: number[] = [], codes = new Set<number>(); comp[k0] = ci; stack.push(k0);
    while (stack.length) {
      const k = stack.pop()!; pix.push(k); codes.add(id[k]!); const x = k % W, y = (k / W) | 0;
      for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) {
        const nx = x + dx, ny = y + dy; if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
        const q = ny * W + nx; if (id[q] !== 0 && comp[q] < 0) { comp[q] = ci; stack.push(q); }
      }
    }
    pieces.push({ pix, codes });
  }
  pieces.sort((a, b) => b.pix.length - a.pix.length);
  const loose: PieceFinding[] = pieces.slice(1).map(pc => {
    const xs = pc.pix.map(k => k % W), ys = pc.pix.map(k => (k / W) | 0);
    const allProp = [...pc.codes].every(isProp);
    const c = pc.pix[pc.pix.length >> 1]!;
    return { view: buf.view.name, area: pc.pix.length, parts: [...new Set([...pc.codes].map(name))], bbox: [Math.min(...xs), Math.min(...ys), Math.max(...xs), Math.max(...ys)] as [number, number, number, number],
      world: buf.world(c % W, (c / W) | 0, buf.depth[c]!), status: !allProp && pc.pix.length >= minPiece ? "red" as const : "ok" as const };
  });
  return { holes, pieces: loose };
}

/** An id buffer as a picture: parts in stable colours, holes outlined red. */
export function idBufferRaster(buf: IdBuffer, mark: readonly { bbox: [number, number, number, number]; color?: RGB }[] = []): Raster {
  const r = createRaster(buf.width, buf.height, [12, 14, 20]);
  for (let k = 0; k < buf.id.length; k++) {
    const c = buf.id[k]!; if (!c) continue;
    const h = (buf.codes[c - 1]!.part * 2654435761 + (buf.codes[c - 1]!.label?.length ?? 0) * 40503) >>> 0;
    r.rgba[k * 4] = 70 + (h & 127); r.rgba[k * 4 + 1] = 70 + ((h >> 8) & 127); r.rgba[k * 4 + 2] = 70 + ((h >> 16) & 127);
  }
  for (const m of mark) box(r, m.bbox, m.color ?? [255, 40, 40]);
  return r;
}
export function box(r: Raster, [x0, y0, x1, y1]: readonly number[], color: RGB, pad = 3) {
  const put = (x: number, y: number) => { if (x < 0 || y < 0 || x >= r.width || y >= r.height) return; const k = (y * r.width + x) * 4; r.rgba[k] = color[0]; r.rgba[k + 1] = color[1]; r.rgba[k + 2] = color[2]; };
  for (let x = x0! - pad; x <= x1! + pad; x++) { put(x, y0! - pad); put(x, y1! + pad); put(x, y0! - pad - 1); put(x, y1! + pad + 1); }
  for (let y = y0! - pad; y <= y1! + pad; y++) { put(x0! - pad, y); put(x1! + pad, y); put(x0! - pad - 1, y); put(x1! + pad + 1, y); }
}

/* ------------------------------------------------------------------ 3. anatomy */

/** A band: value must lie in [lo, hi]; stylisation widens it by `tolerance` (fraction of the band's centre). */
export interface Band { id: string; label: string; lo: number; hi: number; unit: string; source: string; landmarks: string }
/**
 * Adult proportion bands. Fractions of stature H unless noted. Sources:
 *  [DC]  Drillis R, Contini R (1966) Body segment parameters, NYU Tech Rep 1166-03, as tabulated in Winter DA (2009)
 *        Biomechanics and Motor Control of Human Movement, 4th ed., Wiley, Fig. 4.1 (segment lengths as fractions of H).
 *  [AN]  Gordon CC et al. (2014) 2012 Anthropometric Survey of U.S. Army Personnel (ANSUR II), NATICK/TR-15/007:
 *        female / male summary means; bands are the means +- about 2 SD, rounded outward.
 *  [WHO] WHO (2008/2011) Waist circumference and waist-hip ratio: report of a WHO expert consultation (circumference
 *        ratios; the breadth ratio here is the frontal-silhouette analogue and is banded wider for that reason).
 *  [CL]  Clauser CE, McConville JT, Young JW (1969) Weight, volume and center of mass of segments of the human body,
 *        AMRL-TR-69-70 (sitting: ischial tuberosities bear the seated load; buttock-popliteal geometry).
 * Stylised characters get `tolerance` on top (default 10% of the band's centre). These are checks for gross errors
 * (a knee 6 cm off, a seat below the thighs), not a model sheet.
 */
/**
 * Standing buttock depth behind the hip joint: the rearmost seat surface (within the hip breadth, 16 cm under to 6 cm
 * over the hip joints) behind the hip-joint centre, in the profile, / H. The hip-joint centre sits about mid-depth of the
 * pelvis section through the buttocks' apex, so the band is half the [AN] buttock depth range (adult women and men
 * ~23-25 cm mean, +- about 2 SD of ~2.2 cm, rounded outward) over the survey's mean stature. THE bar for a standing seat:
 * diagnose (checkProportions, landmark `buttockBehindHip`) and the SKYWAY gait gate (driver-gait-carriage.test.ts,
 * via `bandAt`) both read it here.
 */
export const BUTTOCK_DEPTH: Record<"female" | "male", Band> = {
  female: { id: "buttock-depth", label: "standing buttock surface behind the hip joint / H", lo: .058, hi: .086, unit: "H",
    source: "[AN] buttock depth ~23.5 cm (19-28 cm), halved, / 162.9 cm", landmarks: "hip-joint centre, rearmost seat surface" },
  male: { id: "buttock-depth", label: "standing buttock surface behind the hip joint / H", lo: .056, hi: .081, unit: "H",
    source: "[AN] buttock depth ~24 cm (19.5-28.5 cm), halved, / 175.6 cm", landmarks: "hip-joint centre, rearmost seat surface" },
};
/**
 * Leg and trunk proportions from [AN] summary means over the survey's mean stature (female 162.9 cm, male 175.6 cm),
 * +- about 2 SD rounded outward: the owner's "legs too long" check. Landmarks are the standing ones (Landmarks):
 *  - trochanteric height: the hip joints' height (the trochanterion sits within ~1 cm of the joint centre's level).
 *  - tibiale height: the knee joints' height (the tibial plateau, the joint line).
 *  - sitting height: a standing proxy, crown less the hip joints' height plus the hip joint's height over a seat (.054 H;
 *    Clauser [CL] / the ischia under the joint), so a standing body is checked for the seated trunk it will have.
 *  - arm span: a standing proxy, the shoulder joints' span plus both arms (shoulder-elbow-wrist) plus two hands (.108 H,
 *    [DC]), fingertip to fingertip.
 * Values (cm): trochanterion F 83.6 / M 91.9; tibiale F 42.6 / M 46.6; sitting height F 85.2 / M 91.6; span F 162.8 /
 * M 180.6 (approximate ANSUR II means as tabulated in Gordon et al. 2014; widen with `tolerance` for stylisation).
 */
export const LEG_TRUNK_BANDS: Record<"female" | "male", Band[]> = {
  female: [
    { id: "trochanteric-height", label: "trochanteric (hip joint) height / H", lo: .485, hi: .54, unit: "H", source: "[AN] trochanterion height ~83.6 / 162.9 cm = .513", landmarks: "hips, floor" },
    { id: "tibiale-height", label: "tibiale (knee joint line) height / H", lo: .245, hi: .28, unit: "H", source: "[AN] tibiale height ~42.6 / 162.9 cm = .262", landmarks: "knees, floor" },
    { id: "sitting-height", label: "sitting height (standing proxy) / H", lo: .50, hi: .545, unit: "H", source: "[AN] sitting height ~85.2 / 162.9 cm = .523", landmarks: "crown, hips (+ .054 H hip joint over the seat)" },
    { id: "arm-span", label: "arm span (joint proxy) / H", lo: 1.00, hi: 1.08, unit: "H", source: "[AN] span ~162.8 / 162.9 cm = 1.00 fingertip to fingertip; the joint proxy reads ~.04 H over it (the shoulder joints sit inside the acromia, the wrist-to-fingertip is longer than [DC]'s hand)", landmarks: "shoulders, elbows, wrists (+ 2 x .108 H hands)" },
  ],
  male: [
    { id: "trochanteric-height", label: "trochanteric (hip joint) height / H", lo: .495, hi: .55, unit: "H", source: "[AN] trochanterion height ~91.9 / 175.6 cm = .523", landmarks: "hips, floor" },
    { id: "tibiale-height", label: "tibiale (knee joint line) height / H", lo: .245, hi: .285, unit: "H", source: "[AN] tibiale height ~46.6 / 175.6 cm = .265", landmarks: "knees, floor" },
    { id: "sitting-height", label: "sitting height (standing proxy) / H", lo: .50, hi: .545, unit: "H", source: "[AN] sitting height ~91.6 / 175.6 cm = .522", landmarks: "crown, hips (+ .054 H hip joint over the seat)" },
    { id: "arm-span", label: "arm span (joint proxy) / H", lo: 1.03, hi: 1.11, unit: "H", source: "[AN] span ~180.6 / 175.6 cm = 1.03 fingertip to fingertip; the joint proxy reads ~.04 H over it", landmarks: "shoulders, elbows, wrists (+ 2 x .108 H hands)" },
  ],
};
/** A band in metres for a body of stature H (bands in units of H), with the stylisation tolerance's outer limits. */
export function bandAt(sex: "female" | "male", id: string, H: number, tolerance = .10) {
  const b = ANATOMY_BANDS[sex].find(x => x.id === id);
  if (!b) throw new Error(`no anatomy band ${id}`);
  const k = b.unit === "H" ? H : 1, c = (b.lo + b.hi) / 2;
  return { lo: b.lo * k, hi: b.hi * k, redLo: (b.lo - c * tolerance) * k, redHi: (b.hi + c * tolerance) * k, band: b };
}
export const ANATOMY_BANDS: Record<"female" | "male", Band[]> = {
  female: [
    { id: "head-height", label: "head (vertex-menton) / H", lo: .118, hi: .142, unit: "H", source: "[DC] .130H; [AN] head height ~21.5 cm / 162.9 cm", landmarks: "crown, chin" },
    { id: "chin-height", label: "chin height / H", lo: .855, hi: .885, unit: "H", source: "[DC] .870H", landmarks: "chin, floor" },
    { id: "shoulder-height", label: "shoulder (acromion) height / H", lo: .80, hi: .84, unit: "H", source: "[DC] .818H; [AN] acromial height ~133 / 163 cm", landmarks: "shoulders, floor" },
    { id: "c7-height", label: "cervicale (C7) height / H", lo: .835, hi: .875, unit: "H", source: "[AN] cervicale height ~139 / 163 cm", landmarks: "c7, floor" },
    { id: "elbow-height", label: "elbow height (arm hanging) / H", lo: .60, hi: .66, unit: "H", source: "[DC] .630H", landmarks: "elbows, floor" },
    { id: "hip-height", label: "hip joint / trochanter height / H", lo: .50, hi: .56, unit: "H", source: "[DC] .530H (greater trochanter)", landmarks: "hips, floor" },
    { id: "crotch-height", label: "crotch height / H", lo: .43, hi: .49, unit: "H", source: "[AN] crotch height ~74 / 163 cm", landmarks: "crotch, floor" },
    { id: "knee-height", label: "knee height / H", lo: .265, hi: .305, unit: "H", source: "[DC] .285H", landmarks: "knees, floor" },
    { id: "upperarm", label: "upper arm (shoulder-elbow) / H", lo: .165, hi: .205, unit: "H", source: "[DC] .186H", landmarks: "shoulders, elbows" },
    { id: "forearm", label: "forearm (elbow-wrist) / H", lo: .130, hi: .162, unit: "H", source: "[DC] .146H", landmarks: "elbows, wrists" },
    { id: "arm-length", label: "arm (shoulder-wrist) / H", lo: .30, hi: .36, unit: "H", source: "[DC] .186H + .146H = .332H", landmarks: "shoulders, wrists" },
    { id: "thigh", label: "thigh (hip-knee) / H", lo: .225, hi: .265, unit: "H", source: "[DC] .245H", landmarks: "hips, knees" },
    { id: "shank", label: "shank (knee-ankle) / H", lo: .225, hi: .265, unit: "H", source: "[DC] .246H", landmarks: "knees, ankles" },
    { id: "forearm-upperarm", label: "forearm : upper arm", lo: .70, hi: .90, unit: "ratio", source: "[DC] .146/.186 = .785", landmarks: "shoulders, elbows, wrists" },
    { id: "shank-thigh", label: "shank : thigh", lo: .88, hi: 1.12, unit: "ratio", source: "[DC] .246/.245 = 1.00", landmarks: "hips, knees, ankles" },
    { id: "shoulder-hip", label: "shoulder breadth (bideltoid) : hip breadth", lo: 1.02, hi: 1.30, unit: "ratio", source: "[AN] bideltoid ~43 cm, hip breadth ~37 cm (female)", landmarks: "shoulder breadth, hip breadth" },
    { id: "waist-hip", label: "waist breadth : hip breadth", lo: .68, hi: .88, unit: "ratio", source: "[AN] waist breadth ~28-30 cm / hip ~37 cm; [WHO] WHR (circumference) typical .70-.85", landmarks: "waist breadth, hip breadth" },
    { id: "hip-breadth", label: "hip breadth / H", lo: .19, hi: .25, unit: "H", source: "[DC] .191H (bitrochanteric); [AN] hip breadth ~37/163 cm", landmarks: "hip breadth" },
    BUTTOCK_DEPTH.female,
    ...LEG_TRUNK_BANDS.female,
  ],
  male: [
    { id: "head-height", label: "head (vertex-menton) / H", lo: .118, hi: .142, unit: "H", source: "[DC] .130H; [AN] head height ~23 cm / 175.6 cm", landmarks: "crown, chin" },
    { id: "chin-height", label: "chin height / H", lo: .855, hi: .885, unit: "H", source: "[DC] .870H", landmarks: "chin, floor" },
    { id: "shoulder-height", label: "shoulder (acromion) height / H", lo: .80, hi: .84, unit: "H", source: "[DC] .818H; [AN] acromial height ~144 / 176 cm", landmarks: "shoulders, floor" },
    { id: "c7-height", label: "cervicale (C7) height / H", lo: .84, hi: .88, unit: "H", source: "[AN] cervicale height ~151 / 176 cm", landmarks: "c7, floor" },
    { id: "elbow-height", label: "elbow height (arm hanging) / H", lo: .60, hi: .66, unit: "H", source: "[DC] .630H", landmarks: "elbows, floor" },
    { id: "hip-height", label: "hip joint / trochanter height / H", lo: .50, hi: .56, unit: "H", source: "[DC] .530H (greater trochanter)", landmarks: "hips, floor" },
    { id: "crotch-height", label: "crotch height / H", lo: .44, hi: .50, unit: "H", source: "[AN] crotch height ~83 / 176 cm", landmarks: "crotch, floor" },
    { id: "knee-height", label: "knee height / H", lo: .265, hi: .305, unit: "H", source: "[DC] .285H", landmarks: "knees, floor" },
    { id: "upperarm", label: "upper arm (shoulder-elbow) / H", lo: .165, hi: .205, unit: "H", source: "[DC] .186H", landmarks: "shoulders, elbows" },
    { id: "forearm", label: "forearm (elbow-wrist) / H", lo: .130, hi: .162, unit: "H", source: "[DC] .146H", landmarks: "elbows, wrists" },
    { id: "arm-length", label: "arm (shoulder-wrist) / H", lo: .30, hi: .36, unit: "H", source: "[DC] .186H + .146H = .332H", landmarks: "shoulders, wrists" },
    { id: "thigh", label: "thigh (hip-knee) / H", lo: .225, hi: .265, unit: "H", source: "[DC] .245H", landmarks: "hips, knees" },
    { id: "shank", label: "shank (knee-ankle) / H", lo: .225, hi: .265, unit: "H", source: "[DC] .246H", landmarks: "knees, ankles" },
    { id: "forearm-upperarm", label: "forearm : upper arm", lo: .70, hi: .90, unit: "ratio", source: "[DC] .146/.186 = .785", landmarks: "shoulders, elbows, wrists" },
    { id: "shank-thigh", label: "shank : thigh", lo: .88, hi: 1.12, unit: "ratio", source: "[DC] .246/.245 = 1.00", landmarks: "hips, knees, ankles" },
    { id: "shoulder-hip", label: "shoulder breadth (bideltoid) : hip breadth", lo: 1.20, hi: 1.55, unit: "ratio", source: "[AN] bideltoid ~51 cm, hip breadth ~35 cm (male)", landmarks: "shoulder breadth, hip breadth" },
    { id: "waist-hip", label: "waist breadth : hip breadth", lo: .80, hi: .98, unit: "ratio", source: "[AN] waist breadth ~31-33 cm / hip ~35 cm; [WHO] WHR (circumference) typical .85-.95", landmarks: "waist breadth, hip breadth" },
    { id: "hip-breadth", label: "hip breadth / H", lo: .18, hi: .23, unit: "H", source: "[DC] .191H (bitrochanteric); [AN] hip breadth ~35/176 cm", landmarks: "hip breadth" },
    BUTTOCK_DEPTH.male,
    ...LEG_TRUNK_BANDS.male,
  ],
};

/** Landmarks measured on a standing body (world points; breadths in m). */
export interface Landmarks {
  floor: number; crown: M3; chin: M3; c7: M3;
  shoulders: { left: M3; right: M3 }; elbows: { left: M3; right: M3 }; wrists: { left: M3; right: M3 };
  hips: { left: M3; right: M3 }; knees: { left: M3; right: M3 }; ankles: { left: M3; right: M3 };
  heel?: { left: M3; right: M3 }; toe?: { left: M3; right: M3 };
  crotch: M3; waist: { y: number; breadth: number }; hip: { y: number; breadth: number }; shoulder: { y: number; breadth: number };
  /** Footwear lift under the heel (m), subtracted from heights so the bands read barefoot. */
  lift?: number;
  /** Standing: the rearmost seat surface behind the hip-joint centre (m, profile); unset: that band is not checked. */
  buttockBehindHip?: number;
}

export interface AnatomyFinding { rule: string; label: string; value: number; lo: number; hi: number; unit: string; status: "red" | "amber" | "ok"; off: string; landmarks: string; source: string }
export function checkProportions(L: Landmarks, sex: "female" | "male", tolerance = .10): AnatomyFinding[] {
  const lift = L.lift ?? 0, floor = L.floor + lift, H = L.crown[1] - floor;
  const avg = (s: { left: M3; right: M3 }, f: (q: M3) => number) => (f(s.left) + f(s.right)) / 2;
  const segAvg = (a: { left: M3; right: M3 }, b: { left: M3; right: M3 }) => (len(sub(a.left, b.left)) + len(sub(a.right, b.right))) / 2;
  const values: Record<string, number> = {
    "head-height": (L.crown[1] - L.chin[1]) / H,
    "chin-height": (L.chin[1] - floor) / H,
    "shoulder-height": (avg(L.shoulders, q => q[1]) - floor) / H,
    "c7-height": (L.c7[1] - floor) / H,
    "elbow-height": (avg(L.elbows, q => q[1]) - floor) / H,
    "hip-height": (avg(L.hips, q => q[1]) - floor) / H,
    "crotch-height": (L.crotch[1] - floor) / H,
    "knee-height": (avg(L.knees, q => q[1]) - floor) / H,
    "upperarm": segAvg(L.shoulders, L.elbows) / H,
    "forearm": segAvg(L.elbows, L.wrists) / H,
    "arm-length": (segAvg(L.shoulders, L.elbows) + segAvg(L.elbows, L.wrists)) / H,
    "thigh": segAvg(L.hips, L.knees) / H,
    "shank": segAvg(L.knees, L.ankles) / H,
    "forearm-upperarm": segAvg(L.elbows, L.wrists) / segAvg(L.shoulders, L.elbows),
    "shank-thigh": segAvg(L.knees, L.ankles) / segAvg(L.hips, L.knees),
    "shoulder-hip": L.shoulder.breadth / L.hip.breadth,
    "waist-hip": L.waist.breadth / L.hip.breadth,
    "hip-breadth": L.hip.breadth / H,
    ...(L.buttockBehindHip !== undefined ? { "buttock-depth": L.buttockBehindHip / H } : {}),
    "trochanteric-height": (avg(L.hips, q => q[1]) - floor) / H,
    "tibiale-height": (avg(L.knees, q => q[1]) - floor) / H,
    "sitting-height": (L.crown[1] - avg(L.hips, q => q[1])) / H + .054,
    "arm-span": (len(sub(L.shoulders.left, L.shoulders.right)) + 2 * (segAvg(L.shoulders, L.elbows) + segAvg(L.elbows, L.wrists))) / H + 2 * .108,
  };
  return ANATOMY_BANDS[sex].filter(b => b.id in values).map(b => {
    const v = values[b.id]!, c = (b.lo + b.hi) / 2, lo = b.lo - c * tolerance, hi = b.hi + c * tolerance;
    const status = !Number.isFinite(v) ? "amber" : v < lo || v > hi ? "red" : v < b.lo || v > b.hi ? "amber" : "ok";
    const by = v < b.lo ? v - b.lo : v > b.hi ? v - b.hi : 0;
    const off = !by ? "in band" : b.unit === "H" ? `${by > 0 ? "+" : ""}${(by * H * 100).toFixed(1)} cm vs the band edge (${(by * 100).toFixed(1)}% H)` : `${by > 0 ? "+" : ""}${by.toFixed(3)} vs the band edge`;
    return { rule: `anatomy:${b.id}`, label: b.label, value: v, lo: b.lo, hi: b.hi, unit: b.unit, status, off, landmarks: b.landmarks, source: b.source };
  });
}

/** Mesh breadth across `right` of the points with height (along up) in [y0, y1]: the widest slice, or the narrowest. */
export function breadthProfile(points: readonly V3[], up: V3, right: V3, y0: number, y1: number, step = .01) {
  const rows: { y: number; lo: number; hi: number }[] = [];
  for (let y = y0; y <= y1 + 1e-9; y += step) rows.push({ y, lo: Infinity, hi: -Infinity });
  for (const q of points) { const y = dot(q, up), k = Math.round((y - y0) / step); const r = rows[k]; if (!r) continue; const x = dot(q, right); r.lo = Math.min(r.lo, x); r.hi = Math.max(r.hi, x); }
  return rows.filter(r => Number.isFinite(r.lo)).map(r => ({ y: r.y, breadth: r.hi - r.lo }));
}

/** Is the joint where the mesh bends? The joint must lie inside its limb's cross-section, near its centre. */
export interface PivotFinding { rule: string; joint: string; offset: number; radius: number; ratio: number; status: "red" | "amber" | "ok"; point: M3; centroid: M3 }
export function pivotCentering(joint: string, J: V3, toPrev: V3, toNext: V3, points: readonly V3[], o: { slab?: number; reach?: number } = {}): PivotFinding {
  // plane through the joint, normal along the bisector of the two bones (the limb's direction at the joint)
  const a = unit(sub(J, toPrev)), b = unit(sub(toNext, J)), n = unit(add(a, b));
  const slab = o.slab ?? .012, reach = o.reach ?? .14;
  const sel: M3[] = [];
  for (const q of points) { const d = sub(q, J); if (Math.abs(dot(d, n)) < slab && len(d) < reach) sel.push([q[0], q[1], q[2]]); }
  if (sel.length < 6) return { rule: `pivot:${joint}`, joint, offset: NaN, radius: NaN, ratio: NaN, status: "amber", point: [J[0], J[1], J[2]], centroid: [NaN, NaN, NaN] };
  // the section's centre: the middle of its extents on 8 bearings in the plane (vertex means follow the decimation's
  // density, not the shape)
  const e1 = perp(n), e2 = cross(n, e1);
  let cx = 0, cy = 0, rad = 0;
  for (let k = 0; k < 4; k++) {
    const a = k * Math.PI / 4, ax: M3 = add(scl(e1, Math.cos(a)), scl(e2, Math.sin(a)));
    let lo = Infinity, hi = -Infinity; for (const q of sel) { const t = dot(sub(q, J), ax); lo = Math.min(lo, t); hi = Math.max(hi, t); }
    const m = (lo + hi) / 2; rad += (hi - lo) / 2 / 4;
    cx += m * Math.cos(a) / 2; cy += m * Math.sin(a) / 2;   // least squares of the 4 bearings' mid offsets
  }
  const c = add(J, add(scl(e1, cx), scl(e2, cy)));
  const radius = rad, offset = Math.hypot(cx, cy), ratio = offset / Math.max(1e-6, radius);
  return { rule: `pivot:${joint}`, joint, offset, radius, ratio, status: ratio > .6 ? "red" : ratio > .4 ? "amber" : "ok", point: [J[0], J[1], J[2]], centroid: c };
}

/** Seated pelvis rules (manager's owner case: "her legs are going under her ass"). Frames are world; up is gravity up. */
export interface SeatedPelvisInput {
  hips: { left: V3; right: V3 }; knees: { left: V3; right: V3 }; shoulders: { left: V3; right: V3 };
  /** Points of the pelvis/seat region of the lower garment or skin (behind and below the hips). */
  pelvis: readonly V3[];
  thighs: { left: readonly V3[]; right: readonly V3[] };
  up?: V3;
  /** Recline of the trunk from vertical (rad), if the caller has it. */
  recline?: number;
}
export interface SeatedFinding { rule: string; label: string; value: number; limit: string; status: "red" | "amber" | "ok"; point: M3; detail: string }
export function checkSeatedPelvis(i: SeatedPelvisInput): SeatedFinding[] {
  const up = unit(i.up ?? [0, 1, 0]);
  const hipMid = mid(i.hips.left, i.hips.right), kneeMid = mid(i.knees.left, i.knees.right);
  // forward: from the hips toward the knees, flattened onto the floor plane
  let fwd = sub(kneeMid, hipMid); fwd = unit(sub(fwd, scl(up, dot(fwd, up))));
  const out: SeatedFinding[] = [];
  const h = (q: V3) => dot(sub(q, hipMid), up), f = (q: V3) => dot(sub(q, hipMid), fwd);
  // Gluteal mass: pelvis points behind the hip joints' frontal plane.
  const glute = i.pelvis.filter(q => f(q) < -.01);
  const thighs = [...i.thighs.left, ...i.thighs.right];
  if (!glute.length || !thighs.length) return [{ rule: "seated:geometry", label: "seated pelvis geometry", value: NaN, limit: "", status: "amber", point: hipMid, detail: "no gluteal or thigh points" }];
  const low = glute.reduce((a, b) => h(b) < h(a) ? b : a);
  // 1. the lowest point of the seat mass sits under the sit bones (2-12 cm behind the hip joints' plane in a seated adult, [CL]);
  //    far behind = a ball hanging off the back of the pelvis.
  const behind = -f(low);
  out.push({ rule: "seated:sitbone-position", label: "lowest seat point behind the hip joints", value: behind, limit: "<= .12 m (ischial tuberosities sit ~2-10 cm behind the hip joint when seated)",
    status: behind > .14 ? "red" : behind > .12 ? "amber" : "ok", point: [...low] as M3, detail: `${(behind * 100).toFixed(1)} cm behind, ${(-h(low) * 100).toFixed(1)} cm below the hip joints` });
  // 2. the thigh line: the underside of each thigh, from hip to knee, extended back to the sit bones. The seat mass must
  //    not hang below it (compressed and flattened on the seat, never a ball under the thigh line).
  const underside = thighs.filter(q => f(q) > .02).map(q => ({ f: f(q), h: h(q) }));
  // lowest thigh height in 2 cm bins near the hip, fitted as a line h = a + b f
  const bins = new Map<number, number>(); for (const q of underside) { const k = Math.round(q.f / .02); bins.set(k, Math.min(bins.get(k) ?? Infinity, q.h)); }
  const pts = [...bins.entries()].filter(([k]) => k * .02 < .30).map(([k, v]) => [k * .02, v] as const);
  let a = NaN, b = 0;
  if (pts.length >= 3) { const n = pts.length, sf = pts.reduce((s, p) => s + p[0], 0), sh = pts.reduce((s, p) => s + p[1], 0), sff = pts.reduce((s, p) => s + p[0] * p[0], 0), sfh = pts.reduce((s, p) => s + p[0] * p[1], 0); b = (n * sfh - sf * sh) / Math.max(1e-9, n * sff - sf * sf); a = (sh - b * sf) / n; }
  if (Number.isFinite(a)) {
    const lineAt = a + b * f(low), hang = lineAt - h(low);
    out.push({ rule: "seated:glute-below-thigh-line", label: "seat mass below the thigh underside line", value: hang, limit: "<= .015 m",
      status: hang > .025 ? "red" : hang > .015 ? "amber" : "ok", point: [...low] as M3, detail: `lowest seat point ${(hang * 100).toFixed(1)} cm under the thighs' underside line extended back (line slope ${b.toFixed(2)})` });
  }
  // 3. no thigh volume under the seat mass: thigh points with seat-mass points straight above them (within 2.5 cm in the
  //    floor plane, at least 1 cm higher). In a seated adult only the fold, at the thigh's root, is overlapped; when the
  //    thigh tubes run on under a separate seat ball, most of the seat's depth has thigh beneath it.
  const side = unit(cross(up, fwd));
  const plane = (q: V3) => [f(q), dot(sub(q, hipMid), side)] as const;
  const gCols = glute.map(g => ({ p: plane(g), h: h(g), q: g }));
  const under: { q: V3; f: number; over: number }[] = [];
  for (const t of thighs) {
    const [tf, ts] = plane(t), th = h(t);
    if (tf > -.02) continue;   // (the thigh's root at the hip joint lies under the hip by nature)
    let over = 0;
    for (const g of gCols) if (Math.abs(g.p[0] - tf) < .025 && Math.abs(g.p[1] - ts) < .025 && g.h > th + .01) over = Math.max(over, g.h - th);
    if (over > 0) under.push({ q: t, f: tf, over });
  }
  const rear = Math.min(...glute.map(f)), depth = Math.max(.01, -rear);
  const reach = under.length ? -Math.min(...under.map(x => x.f)) : 0, frac = Math.max(0, reach) / depth;
  const deepest = under.length ? under.reduce((x, y) => y.f < x.f ? y : x) : undefined;
  out.push({ rule: "seated:thigh-under-glute", label: "thigh volume passing under the seat mass", value: frac, limit: "thighs under at most 35% of the seat's depth behind the hip joints",
    status: under.length >= 10 && frac > .45 ? "red" : under.length >= 10 && frac > .35 ? "amber" : "ok", point: deepest ? [...deepest.q] as M3 : hipMid,
    detail: under.length ? `${under.length} thigh vertices under the seat mass, reaching ${(reach * 100).toFixed(1)} cm behind the hip joints = ${(frac * 100).toFixed(0)}% of the seat's ${(depth * 100).toFixed(1)} cm depth (behind the hip joints only)` : "clean" });
  // 4. pelvis tilt and lumbar: the sit-bone -> hip line against the trunk (hip -> shoulders). Seated adults: posterior
  //    pelvic tilt, lumbar flexion within ~0-45 deg of the trunk line; a trunk folded back over a pelvis that points
  //    forward (or the reverse) is implausible.
  const shoulderMid = mid(i.shoulders.left, i.shoulders.right);
  const trunk = unit(sub(shoulderMid, hipMid)), pelvisAxis = unit(sub(hipMid, low));
  const sag = (v: V3) => Math.atan2(dot(v, fwd), dot(v, up));   // + leaning forward
  const lumbar = deg(sag(pelvisAxis) - sag(trunk));
  out.push({ rule: "seated:lumbar", label: "pelvis axis (sit bones -> hips) vs trunk, sagittal", value: lumbar, limit: "-20 .. 50 deg",
    status: lumbar < -30 || lumbar > 60 ? "red" : lumbar < -20 || lumbar > 50 ? "amber" : "ok", point: hipMid, detail: `pelvis ${deg(sag(pelvisAxis)).toFixed(0)} deg, trunk ${deg(sag(trunk)).toFixed(0)} deg from vertical${i.recline !== undefined ? `, recline ${deg(i.recline).toFixed(0)} deg` : ""}` });
  return out;
}

/**
 * Standing profile flow (the owner: "the right fluidness and connectedness, especially the front"): the side silhouette
 * of the lower trunk and thighs, front and back, from the waist (16 cm over the hip joints) down to mid-thigh (22 cm
 * under them), in 1 cm rows across the hip breadth (|lateral| < 17 cm of the hips' midpoint). A healthy profile is one
 * smooth S: in front, a flat to gently convex lower abdomen into the mons and over the front of the hip into the thigh;
 * behind, the lumbar curve out into the buttock and down into the back of the thigh, the gluteal fold the only crease
 * (at the bottom, under `foldY`).
 *  - notch: a row sitting `depth` in from the silhouette both above and below it within 8 cm (a dent or a step back in):
 *    red > 8 mm, amber > 4 mm (behind, rows under foldY + 2 cm are the fold's and are not read).
 *  - kink: the silhouette turning by more than 6 mm per cm per cm (second difference over 1 cm rows): a crease where a
 *    bulge is stuck on (amber; red > 12 mm).
 */
export interface ProfileFinding { rule: string; side: "front" | "back"; status: "red" | "amber" | "ok"; value: number; y: number; point: M3; detail: string }
export function checkProfileFlow(i: { hips: { left: V3; right: V3 }; forward: V3; foldY: number; points: readonly V3[]; up?: V3 }): ProfileFinding[] {
  const up = i.up ?? [0, 1, 0] as V3, fl = Math.hypot(i.forward[0], i.forward[2]) || 1, f: V3 = [i.forward[0] / fl, 0, i.forward[2] / fl], lat: V3 = [-f[2], 0, f[0]];
  const m: V3 = [(i.hips.left[0] + i.hips.right[0]) / 2, (i.hips.left[1] + i.hips.right[1]) / 2, (i.hips.left[2] + i.hips.right[2]) / 2];
  const y0 = -.22, y1 = .16, n = Math.round((y1 - y0) / .01) + 1;
  const front = new Float64Array(n).fill(-Infinity), back = new Float64Array(n).fill(-Infinity), cf = new Int32Array(n), cb = new Int32Array(n);
  for (const p of i.points) {
    const d: V3 = [p[0] - m[0], p[1] - m[1], p[2] - m[2]], y = dot(d, up), k = Math.round((y - y0) / .01);
    if (k < 0 || k >= n || Math.abs(dot(d, lat)) > .17) continue;
    const z = dot(d, f);
    if (z > front[k]!) front[k] = z;
    if (-z > back[k]!) back[k] = -z;
    if (z > 0) cf[k]++; else cb[k]++;
  }
  // (the rows the part really covers: up to 2 cm under its top edge on that side -- a waistband's edge is not a crease)
  const clip = (a: Float64Array, c: Int32Array) => { let top = -1; for (let k = 0; k < n; k++) if (c[k]! >= 12) top = k; for (let k = Math.max(0, top - 1); k < n; k++) a[k] = -Infinity; };
  clip(front, cf); clip(back, cb);
  const out: ProfileFinding[] = [];
  const read = (side: "front" | "back", a: Float64Array) => {
    // (a light 3-row smoothing: the mesh's own facets are not kinks)
    const s = Array.from(a, (_, k) => { let t = 0, c = 0; for (let j = k - 1; j <= k + 1; j++) if (j >= 0 && j < n && Number.isFinite(a[j]!)) { t += a[j]!; c++; } return c ? t / c : NaN; });
    let notch = { v: 0, k: -1 }, kink = { v: 0, k: -1 };
    for (let k = 1; k < n - 1; k++) {
      const y = y0 + k * .01;
      if (!Number.isFinite(s[k]!)) continue;
      if (side === "back" && m[1] + y < i.foldY + .02) continue;
      let hiA = -Infinity, hiB = -Infinity;
      for (let j = k + 1; j <= Math.min(n - 1, k + 8); j++) if (Number.isFinite(s[j]!)) hiA = Math.max(hiA, s[j]!);
      for (let j = Math.max(0, k - 8); j < k; j++) if (Number.isFinite(s[j]!)) hiB = Math.max(hiB, s[j]!);
      const dip = Math.min(hiA, hiB) - s[k]!;
      if (dip > notch.v) notch = { v: dip, k };
      if (Number.isFinite(s[k - 1]!) && Number.isFinite(s[k + 1]!)) { const c = Math.abs(s[k + 1]! - 2 * s[k]! + s[k - 1]!); if (c > kink.v) kink = { v: c, k }; }
    }
    const at = (k: number): M3 => { const y = y0 + k * .01, z = side === "front" ? s[k]! : -s[k]!; return [m[0] + up[0] * y + f[0] * z, m[1] + up[1] * y + f[1] * z, m[2] + up[2] * y + f[2] * z]; };
    out.push({ rule: `profile:${side}-notch`, side, status: notch.v > .008 ? "red" : notch.v > .004 ? "amber" : "ok", value: notch.v, y: notch.k < 0 ? NaN : y0 + notch.k * .01, point: notch.k < 0 ? [m[0], m[1], m[2]] as M3 : at(notch.k),
      detail: `${side} silhouette ${(notch.v * 1000).toFixed(1)} mm in from above and below${notch.k < 0 ? "" : ` at ${((y0 + notch.k * .01) * 100).toFixed(0)} cm from the hip joints`}` });
    out.push({ rule: `profile:${side}-kink`, side, status: kink.v > .012 ? "red" : kink.v > .006 ? "amber" : "ok", value: kink.v, y: kink.k < 0 ? NaN : y0 + kink.k * .01, point: kink.k < 0 ? [m[0], m[1], m[2]] as M3 : at(kink.k),
      detail: `${side} silhouette turns ${(kink.v * 1000).toFixed(1)} mm per cm per cm${kink.k < 0 ? "" : ` at ${((y0 + kink.k * .01) * 100).toFixed(0)} cm from the hip joints`}` });
  };
  read("front", front); read("back", back);
  return out;
}

/** Standing gluteal fold: where the buttock's underside meets the back of the thigh, against crotch and trochanter. */
export function checkGlutealFold(i: { hips: { left: V3; right: V3 }; crotchY: number; forward: V3; up?: V3; legPoints: { left: readonly V3[]; right: readonly V3[] }; tolerance?: number }): SeatedFinding[] {
  const up = unit(i.up ?? [0, 1, 0]), fwd = unit(i.forward), out: SeatedFinding[] = [];
  for (const side of ["left", "right"] as const) {
    const hip = i.hips[side], pts = i.legPoints[side];
    const hy = dot(hip, up), cy = i.crotchY;
    // posterior profile: rearmost point per 5 mm height, from 18 cm under the crotch to the hip joint
    const step = .005, rows = new Map<number, number>();
    for (const q of pts) { const y = dot(q, up); if (y < cy - .18 || y > hy + .02) continue; const k = Math.round((y - cy) / step); rows.set(k, Math.max(rows.get(k) ?? -Infinity, -dot(sub(q, hip), fwd))); }
    const prof = [...rows.entries()].sort((a, b) => a[0] - b[0]).map(([k, back]) => ({ y: cy + k * step, back }));
    if (prof.length < 10) { out.push({ rule: `standing:gluteal-fold.${side}`, label: "gluteal fold", value: NaN, limit: "", status: "amber", point: [...hip] as M3, detail: "too few points" }); continue; }
    const apex = prof.reduce((a, b) => b.back > a.back ? b : a);
    const thighRow = prof.find(r => r.y >= cy - .15) ?? prof[0]!;
    const thr = thighRow.back + .25 * (apex.back - thighRow.back);
    let fold = prof.filter(r => r.y < apex.y && r.back <= thr).pop();
    fold ??= prof[0]!;
    const vsCrotch = fold.y - cy, underTroch = hy - fold.y, tol = i.tolerance ?? .02;
    // Gluteal fold ~0-6 cm under the crotch line and ~8-15 cm under the hip joint / trochanter in a standing adult
    // (surface anatomy: the fold crosses the thigh at the level of the ischial tuberosity's lower edge, below the
    // crotch; Drillis-Contini hip .530H vs crotch ~.46H puts the fold a hand's breadth under the trochanter).
    const st = vsCrotch > .02 + tol || vsCrotch < -.07 - tol || underTroch < .06 - tol || underTroch > .17 + tol ? "red" : vsCrotch > .02 || vsCrotch < -.07 || underTroch < .06 || underTroch > .17 ? "amber" : "ok";
    out.push({ rule: `standing:gluteal-fold.${side}`, label: "gluteal fold vs crotch and trochanter", value: vsCrotch, limit: "fold 0-7 cm under the crotch, 6-17 cm under the hip joint",
      status: st, point: [...add(hip, add(scl(up, fold.y - hy), scl(fwd, -fold.back)))] as M3,
      detail: `fold ${(vsCrotch * 100).toFixed(1)} cm vs crotch, ${(underTroch * 100).toFixed(1)} cm under the hip joint; buttock apex ${((apex.y - cy) * 100).toFixed(1)} cm above crotch, ${((apex.back - thighRow.back) * 100).toFixed(1)} cm proud of the thigh` });
  }
  return out;
}

/* ------------------------------------------------------------------ 4. look raster */

export interface LookLight { dir: V3; color: RGB; intensity: number }
export const LOOK_LIGHTS: Record<"neutral" | "film", { ambient: RGB; background: RGB; lights: LookLight[] }> = {
  /** Neutral grey studio: soft key, fill, top. Reads form and value, not mood. */
  neutral: { ambient: [70, 70, 74], background: [118, 120, 128], lights: [
    { dir: [-.5, .7, .6], color: [255, 250, 240], intensity: .85 }, { dir: [.7, .2, .5], color: [230, 236, 255], intensity: .35 }, { dir: [0, 1, 0], color: [255, 255, 255], intensity: .2 }] },
  /** SKYWAY film proxy: dark violet ambient, cool teal key, hot magenta rim from behind (the Bay's neon). A CPU proxy of
   *  the mood, not the game shader. */
  film: { ambient: [26, 18, 38], background: [14, 10, 22], lights: [
    { dir: [-.6, .5, .6], color: [120, 220, 255], intensity: .8 }, { dir: [.7, .3, -.7], color: [255, 60, 190], intensity: .9 }, { dir: [0, 1, .2], color: [180, 160, 255], intensity: .25 }] },
};

/** Perspective-free shaded render (orthographic, per-pixel normal from the face) of parts with their albedo. */
export function renderLook(parts: readonly DiagPart[], view: IdView, rig: keyof typeof LOOK_LIGHTS, size = 512, o: { frame?: { lo: V3; hi: V3 }; margin?: number; height?: number; marks?: readonly { p: V3; color: RGB; size?: number }[] } = {}): Raster {
  const L = LOOK_LIGHTS[rig];
  const d = unit(view.dir), right = unit(cross(d, view.up ?? [0, 1, 0])), up = cross(right, d);
  let x0 = Infinity, x1 = -Infinity, y0 = Infinity, y1 = -Infinity;
  const pts = o.frame ? [o.frame.lo, o.frame.hi, [o.frame.lo[0], o.frame.hi[1], o.frame.lo[2]] as V3, [o.frame.hi[0], o.frame.lo[1], o.frame.hi[2]] as V3,
    [o.frame.lo[0], o.frame.lo[1], o.frame.hi[2]] as V3, [o.frame.hi[0], o.frame.hi[1], o.frame.lo[2]] as V3, [o.frame.lo[0], o.frame.hi[1], o.frame.hi[2]] as V3, [o.frame.hi[0], o.frame.lo[1], o.frame.lo[2]] as V3] : undefined;
  const visit = (q: V3) => { const x = dot(q, right), y = dot(q, up); x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); };
  if (pts) pts.forEach(visit); else for (const p of parts) for (let v = 0; v < p.position.length / 3; v++) visit(P3(p.position, v));
  const H = o.height ?? size, Wd = size, margin = o.margin ?? .04;
  const mpp = Math.max((x1 - x0 + 2 * margin) / Wd, (y1 - y0 + 2 * margin) / H), cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
  const r = createRaster(Wd, H, L.background);
  const lights = L.lights.map(l => ({ ...l, dir: unit(l.dir) }));
  for (const p of parts) {
    const P = p.position, I = p.index, count = I ? I.length : P.length / 3, n = P.length / 3, col = p.color ?? [160, 160, 160];
    const sx = new Float32Array(n), sy = new Float32Array(n), sz = new Float32Array(n);
    for (let v = 0; v < n; v++) { const q = P3(P, v); sx[v] = (dot(q, right) - cx) / mpp + Wd / 2; sy[v] = H / 2 - (dot(q, up) - cy) / mpp; sz[v] = dot(q, d); }
    for (let t = 0; t + 2 < count; t += 3) {
      const a = I ? I[t]! : t, b = I ? I[t + 1]! : t + 1, c = I ? I[t + 2]! : t + 2;
      const ax = sx[a]!, ay = sy[a]!, bx = sx[b]!, by = sy[b]!, cx2 = sx[c]!, cy2 = sy[c]!;
      const area = (bx - ax) * (cy2 - ay) - (by - ay) * (cx2 - ax); if (!area) continue;
      let nrm = unit(cross(sub(P3(P, b), P3(P, a)), sub(P3(P, c), P3(P, a)))); if (dot(nrm, d) > 0) nrm = scl(nrm, -1);
      let lr = L.ambient[0] / 255, lg = L.ambient[1] / 255, lb = L.ambient[2] / 255;
      for (const l of lights) { const k = Math.max(0, dot(nrm, l.dir)) * l.intensity; lr += k * l.color[0] / 255; lg += k * l.color[1] / 255; lb += k * l.color[2] / 255; }
      // rim: grazing normals pick up the back light more (silhouette read)
      const rim = Math.pow(1 - Math.abs(dot(nrm, d)), 3) * (rig === "film" ? .6 : .15);
      const rr = Math.min(255, col[0] * lr + 255 * rim * (rig === "film" ? 1 : .6)), gg = Math.min(255, col[1] * lg + 255 * rim * (rig === "film" ? .3 : .6)), bb = Math.min(255, col[2] * lb + 255 * rim * (rig === "film" ? .8 : .6));
      const minX = Math.max(0, Math.floor(Math.min(ax, bx, cx2))), maxX = Math.min(Wd - 1, Math.ceil(Math.max(ax, bx, cx2)));
      const minY = Math.max(0, Math.floor(Math.min(ay, by, cy2))), maxY = Math.min(H - 1, Math.ceil(Math.max(ay, by, cy2)));
      for (let y = minY; y <= maxY; y++) for (let x = minX; x <= maxX; x++) {
        const qx = x + .5, qy = y + .5;
        const w0 = ((bx - qx) * (cy2 - qy) - (by - qy) * (cx2 - qx)) / area, w1 = ((cx2 - qx) * (ay - qy) - (cy2 - qy) * (ax - qx)) / area, w2 = 1 - w0 - w1;
        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
        const z = w0 * sz[a]! + w1 * sz[b]! + w2 * sz[c]!, k = y * Wd + x;
        if (z >= r.depth[k]!) continue;
        r.depth[k] = z; r.rgba[k * 4] = rr; r.rgba[k * 4 + 1] = gg; r.rgba[k * 4 + 2] = bb;
      }
    }
  }
  for (const m of o.marks ?? []) {
    const x = Math.round((dot(m.p, right) - cx) / mpp + Wd / 2), y = Math.round(H / 2 - (dot(m.p, up) - cy) / mpp), n = m.size ?? 2;
    for (let k = -n; k <= n; k++) for (const [px, py] of [[x + k, y], [x, y + k]] as const) {
      if (px < 0 || py < 0 || px >= Wd || py >= H) continue; const q = (py * Wd + px) * 4; r.rgba[q] = m.color[0]; r.rgba[q + 1] = m.color[1]; r.rgba[q + 2] = m.color[2];
    }
  }
  return r;
}

/** Downsample (box filter) a raster: the 128 px read. */
export function downsample(r: Raster, w: number, h = Math.round(r.height * w / r.width)): Raster {
  const o = createRaster(w, h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const xa = Math.floor(x * r.width / w), xb = Math.max(xa + 1, Math.floor((x + 1) * r.width / w)), ya = Math.floor(y * r.height / h), yb = Math.max(ya + 1, Math.floor((y + 1) * r.height / h));
    let s0 = 0, s1 = 0, s2 = 0, n = 0;
    for (let yy = ya; yy < yb; yy++) for (let xx = xa; xx < xb; xx++) { const k = (yy * r.width + xx) * 4; s0 += r.rgba[k]!; s1 += r.rgba[k + 1]!; s2 += r.rgba[k + 2]!; n++; }
    const k = (y * w + x) * 4; o.rgba[k] = s0 / n; o.rgba[k + 1] = s1 / n; o.rgba[k + 2] = s2 / n;
  }
  return o;
}

/** A labelled grid overlay so a critic can name coordinates ("B3"): columns A.., rows 1.. every `cell` px. */
export function gridOverlay(r: Raster, cell = 64, tag = "") {
  const cols = Math.ceil(r.width / cell), rows = Math.ceil(r.height / cell);
  for (let i = 1; i < cols; i++) for (let y = 0; y < r.height; y += 2) { const k = (y * r.width + i * cell) * 4; r.rgba[k] = r.rgba[k]! * .5 + 128 * .5; r.rgba[k + 1] = r.rgba[k + 1]! * .5 + 128 * .5; r.rgba[k + 2] = r.rgba[k + 2]! * .5 + 128 * .5; }
  for (let j = 1; j < rows; j++) for (let x = 0; x < r.width; x += 2) { const k = (j * cell * r.width + x) * 4; r.rgba[k] = r.rgba[k]! * .5 + 128 * .5; r.rgba[k + 1] = r.rgba[k + 1]! * .5 + 128 * .5; r.rgba[k + 2] = r.rgba[k + 2]! * .5 + 128 * .5; }
  for (let i = 0; i < cols; i++) drawText(r, i * cell + 2, 2, String.fromCharCode(65 + i), [200, 200, 210]);
  for (let j = 0; j < rows; j++) drawText(r, 2, j * cell + 12, String(j + 1), [200, 200, 210]);
  if (tag) drawText(r, 14, r.height - 12, tag, [255, 255, 255]);
  return r;
}

/* ------------------------------------------------------------------ the look sheet */

export interface LookFrame { tag: string; mode: string; parts: readonly DiagPart[]; forward: V3 }
export interface LookTile { id: string; frame: string; mode: string; view: string; light: string; px: number; x: number; y: number; w: number; h: number }
/** Nearest-neighbour upscale (a 128 px tile shown at 2x so the critic sees its pixels). */
export function upscale(r: Raster, k: number): Raster {
  const o = createRaster(r.width * k, r.height * k);
  for (let y = 0; y < o.height; y++) for (let x = 0; x < o.width; x++) { const a = (Math.floor(y / k) * r.width + Math.floor(x / k)) * 4, b = (y * o.width + x) * 4; o.rgba[b] = r.rgba[a]!; o.rgba[b + 1] = r.rgba[a + 1]!; o.rgba[b + 2] = r.rgba[a + 2]!; o.rgba[b + 3] = 255; }
  return o;
}
/** A tile's own 4x4 coordinate grid (columns a-d, rows 1-4) and its id: the critic names "T12:b3". */
function tileGrid(r: Raster, id: string, caption: string) {
  const n = 4, cw = r.width / n, ch = r.height / n;
  const dim = (k: number) => { r.rgba[k] = r.rgba[k]! * .6 + 160 * .4; r.rgba[k + 1] = r.rgba[k + 1]! * .6 + 160 * .4; r.rgba[k + 2] = r.rgba[k + 2]! * .6 + 170 * .4; };
  for (let i = 1; i < n; i++) { const x = Math.round(i * cw); for (let y = 0; y < r.height; y += 3) dim((y * r.width + x) * 4); }
  for (let j = 1; j < n; j++) { const y = Math.round(j * ch); for (let x = 0; x < r.width; x += 3) dim((y * r.width + x) * 4); }
  for (let i = 0; i < n; i++) drawText(r, Math.round(i * cw + cw / 2 - 3), r.height - 22, "abcd"[i]!, [190, 190, 200]);
  for (let j = 0; j < n; j++) drawText(r, r.width - 10, Math.round(j * ch + ch / 2), String(j + 1), [190, 190, 200]);
  drawText(r, 3, 3, id, [255, 235, 120]);
  drawText(r, 3, r.height - 11, caption.slice(0, Math.floor(r.width / 6)), [235, 235, 240]);
}
/** The automated contact sheet: an 8-view turntable of the standing frame (neutral and film light), the walk and seated
 *  frames, and the same at 128 px. Every tile carries an id and a 4x4 grid so a critic can name where a defect is. */
export function lookSheet(frames: readonly LookFrame[], o: { tile?: number; title?: string; elevated?: boolean } = {}) {
  const T = o.tile ?? 256;
  const rot = (f: V3, a: number): M3 => { const c = Math.cos(a), s = Math.sin(a); return [f[0] * c + f[2] * s, 0, -f[0] * s + f[2] * c]; };
  const view = (fr: LookFrame, az: number, elevation = 0): IdView => {
    const cam = rot(fr.forward, az * Math.PI / 180);
    const pitch = elevation * Math.PI / 180;
    return {
      name: `az${az}${elevation ? `-up${elevation}` : ""}`,
      dir: [-cam[0] * Math.cos(pitch), -Math.sin(pitch), -cam[2] * Math.cos(pitch)],
    };
  };
  const standing = frames.find(f => f.mode === "standing") ?? frames[0]!, walks = frames.filter(f => f.mode === "walk"), seats = frames.filter(f => f.mode === "seated");
  const plan: { fr: LookFrame; az: number; elevation?: number; light: "neutral" | "film"; px: number }[][] = [];
  const AZ = [0, 45, 90, 135, 180, 225, 270, 315];
  plan.push(AZ.map(az => ({ fr: standing, az, light: "neutral" as const, px: T })));
  plan.push(AZ.map(az => ({ fr: standing, az, light: "film" as const, px: T })));
  if (o.elevated) {
    plan.push(AZ.map(az => ({ fr: standing, az, elevation: 30, light: "neutral", px: T })));
    plan.push(AZ.map(az => ({ fr: standing, az, elevation: 30, light: "film", px: T })));
  }
  plan.push([...walks.slice(0, 3).flatMap(fr => [0, 45].map(az => ({ fr, az, light: "neutral" as const, px: T }))), ...seats.slice(0, 2).map(fr => ({ fr, az: 90, light: "neutral" as const, px: T }))].slice(0, 8));
  if (seats.length) plan.push([...seats.slice(0, 2).flatMap(fr => [0, 45, 315].map(az => ({ fr, az, light: "film" as const, px: T }))), ...walks.slice(1, 3).map(fr => ({ fr, az: 90, light: "film" as const, px: T }))].slice(0, 8));
  plan.push([...[0, 45, 90, 180].map(az => ({ fr: standing, az, light: "neutral" as const, px: 128 })), ...(walks[1] ? [{ fr: walks[1], az: 45, light: "neutral" as const, px: 128 }] : []),
    ...seats.slice(0, 2).map(fr => ({ fr, az: 45, light: "neutral" as const, px: 128 })), { fr: standing, az: 0, light: "film" as const, px: 128 }].slice(0, 8));
  const tiles: LookTile[] = [];
  let n = 0;
  const rows = plan.map((row, ri) => row.map((t, ci) => {
    const id = `T${++n}`;
    const camera = view(t.fr, t.az, t.elevation);
    let r = renderLook(t.fr.parts, camera, t.light, t.px === 128 ? 512 : T);
    if (t.px === 128) r = upscale(downsample(r, 128), T / 128);
    tileGrid(r, id, `${t.fr.tag} ${camera.name} ${t.light}${t.px === 128 ? " 128px" : ""}`);
    tiles.push({ id, frame: t.fr.tag, mode: t.fr.mode, view: camera.name, light: t.light, px: t.px, x: ci * (T + 2), y: ri * (T + 2), w: T, h: T });
    return r;
  }));
  return { rows, tiles };
}

/* ------------------------------------------------------------------ cloth stretch */

export interface StretchFinding {
  rule: "cloth:stretch" | "cloth:collapse"; part: string; region?: string; status: "red" | "amber" | "ok";
  p1: number; p50: number; p99: number; max: number; overFrac: number; edges: number; scale: number; point: M3; detail: string;
}
/** Edge strain of one garment against its rest: per region (label) when labelled. Lengths are divided by the part's
 *  median ratio when that is off 1 by more than 3 % (a uniformly scaled bind is a proportion matter, not stretch).
 *  Limits: woven cloth (denim, satin shell) 1.10 amber / 1.20 red at the 99th percentile of edges; collapse (an edge
 *  shorter than .55 of rest at the 1st percentile) red, .70 amber. Fabric with stretch can pass its own limits. */
export function clothStretch(part: DiagPart, o: { amber?: number; red?: number; collapseAmber?: number; collapseRed?: number; minEdges?: number; minEdge?: number } = {}): StretchFinding[] {
  const P = part.position, R = part.rest, I = part.index;
  if (!R || !I || R.length !== P.length) return [];
  const minEdge = o.minEdge ?? .0015, amber = o.amber ?? part.stretch?.amber ?? 1.10, red = o.red ?? part.stretch?.red ?? 1.20, cA = o.collapseAmber ?? .70, cR = o.collapseRed ?? .55, minEdges = o.minEdges ?? 40;
  const seen = new Set<number>(), n = P.length / 3;
  const ratios: { r: number; a: number; b: number; region: string | undefined }[] = [];
  const reg = (v: number) => part.labels ? part.labels.names[part.labels.parts[v]!] : undefined;
  for (let t = 0; t + 2 < I.length; t += 3) for (let e = 0; e < 3; e++) {
    let a = I[t + e]!, b = I[t + (e + 1) % 3]!; if (a > b) [a, b] = [b, a];
    const k = a * n + b; if (seen.has(k)) continue; seen.add(k);
    const lr = len(sub(P3(R, a), P3(R, b))); if (!(lr >= minEdge)) continue;   // NaN rest = not cloth (shell thickness, rolled edges)   // sub-mm rest edges (welds, decimation slivers) read any move as 10x
    ratios.push({ r: len(sub(P3(P, a), P3(P, b))) / lr, a, b, region: reg(a) });
  }
  if (!ratios.length) return [];
  const sorted = ratios.map(x => x.r).sort((x, y) => x - y), med = sorted[sorted.length >> 1]!;
  const scale = Math.abs(med - 1) > .03 ? med : 1;
  const groups = new Map<string | undefined, typeof ratios>();
  for (const x of ratios) { const g = groups.get(x.region) ?? groups.set(x.region, []).get(x.region)!; g.push(x); }
  const out: StretchFinding[] = [];
  for (const [region, g] of groups) {
    if (g.length < minEdges) continue;
    const rs = g.map(x => x.r / scale).sort((x, y) => x - y), q = (f: number) => rs[Math.min(rs.length - 1, Math.floor(f * rs.length))]!;
    const p1 = q(.01), p50 = q(.5), p99 = q(.99), max = rs[rs.length - 1]!;
    const worst = g.reduce((m, x) => x.r > m.r ? x : m), least = g.reduce((m, x) => x.r < m.r ? x : m);
    const at = (x: { a: number; b: number }) => mid(P3(P, x.a), P3(P, x.b));
    const sStatus = p99 > red ? "red" : p99 > amber ? "amber" : "ok";
    out.push({ rule: "cloth:stretch", part: part.id, region, status: sStatus, p1, p50, p99, max, overFrac: rs.filter(r => r > red).length / rs.length, edges: rs.length, scale, point: at(worst),
      detail: `edges vs rest: p99 ${(p99 * 100 - 100).toFixed(0)}% longer, max ${(max * 100 - 100).toFixed(0)}%, ${(rs.filter(r => r > red).length / rs.length * 100).toFixed(1)}% of ${rs.length} edges over ${(red * 100 - 100).toFixed(0)}%` });
    const cStatus = p1 < cR ? "red" : p1 < cA ? "amber" : "ok";
    if (cStatus !== "ok") out.push({ rule: "cloth:collapse", part: part.id, region, status: cStatus, p1, p50, p99, max, overFrac: rs.filter(r => r < cR).length / rs.length, edges: rs.length, scale, point: at(least),
      detail: `edges vs rest: p1 at ${(p1 * 100).toFixed(0)}% of rest length (folds collapsed into the mesh, not cloth buckling)` });
  }
  return out;
}

/* ------------------------------------------------------------------ findings */

/** One line per finding, the shape the motion CLI prints and the gate blocks on. */
export interface DiagFinding {
  rule: string; status: "red" | "amber" | "ok";
  frame: string; pair: string; size: string; value: number;
  where?: M3; detail: string; owner: string[]; still?: string;
}
export const formatFinding = (f: DiagFinding) =>
  `${f.status.toUpperCase().padEnd(5)} ${f.rule}  frame ${f.frame}  pair ${f.pair}  size ${f.size}${f.detail ? `  (${f.detail})` : ""}\n        owner ${f.owner.join(" ; ")}${f.still ? `\n        still ${f.still}` : ""}`;
