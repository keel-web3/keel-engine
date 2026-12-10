// [tattoo] Design primitives and 2D geometry. Everything is in design-local millimetres: origin at the design's centre,
// +x right, +y up (toward the head on a limb chart). Pure arithmetic, fixed order: the same seed gives the same bytes.
import type { InkName } from "./ink.ts";

export type V2 = readonly [number, number];

/** A stroke: a polyline with a width (mm) per point or one width; the needle's line. */
export interface StrokePrim { readonly k: "stroke"; readonly pts: readonly V2[]; readonly w: number | readonly number[]; readonly ink: InkName; readonly closed?: boolean; readonly alpha?: number }
/** A solid / shaded fill (even-odd). `shade` grades its alpha along a direction (whip and soft shading). */
export interface FillPrim {
  readonly k: "fill"; readonly polys: readonly (readonly V2[])[]; readonly ink: InkName; readonly alpha?: number;
  /** alpha from `a0` at dot(p, dir) = d0 to `a1` at d1 (clamped); `stipple` > 0 breaks it into needle dots (dotwork, whip) */
  readonly shade?: { readonly dir: V2; readonly d0: number; readonly d1: number; readonly a0: number; readonly a1: number; readonly stipple?: number };
}
/** Needle dots (dotwork, stipple, constellations). */
export interface DotsPrim { readonly k: "dots"; readonly pts: readonly V2[]; readonly r: number | readonly number[]; readonly ink: InkName; readonly alpha?: number }
export type Prim = StrokePrim | FillPrim | DotsPrim;

export const add = (a: V2, b: V2): V2 => [a[0] + b[0], a[1] + b[1]];
export const sub = (a: V2, b: V2): V2 => [a[0] - b[0], a[1] - b[1]];
export const mul = (a: V2, k: number): V2 => [a[0] * k, a[1] * k];
export const len = (a: V2): number => Math.hypot(a[0], a[1]);
export const lerp2 = (a: V2, b: V2, t: number): V2 => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t];
export const rot = (a: V2, r: number): V2 => { const c = Math.cos(r), s = Math.sin(r); return [a[0] * c - a[1] * s, a[0] * s + a[1] * c]; };
export const polar = (r: number, t: number): V2 => [r * Math.cos(t), r * Math.sin(t)];
export const norm = (a: V2): V2 => { const l = len(a) || 1; return [a[0] / l, a[1] / l]; };
export const perp = (a: V2): V2 => [-a[1], a[0]];

/** Cubic Bezier, n + 1 points. */
export function bez(p0: V2, p1: V2, p2: V2, p3: V2, n = 16): V2[] {
  const out: V2[] = [];
  for (let i = 0; i <= n; i++) {
    const t = i / n, u = 1 - t;
    out.push([u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0], u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]]);
  }
  return out;
}
/** Quadratic Bezier, n + 1 points. */
export function qbez(p0: V2, p1: V2, p2: V2, n = 12): V2[] {
  const out: V2[] = [];
  for (let i = 0; i <= n; i++) { const t = i / n, u = 1 - t; out.push([u * u * p0[0] + 2 * u * t * p1[0] + t * t * p2[0], u * u * p0[1] + 2 * u * t * p1[1] + t * t * p2[1]]); }
  return out;
}
/** Centripetal-free uniform Catmull-Rom through the points (open), `per` samples per span. */
export function spline(p: readonly V2[], per = 8): V2[] {
  if (p.length < 3) return p.slice();
  const out: V2[] = [];
  for (let i = 0; i < p.length - 1; i++) {
    const a = p[Math.max(0, i - 1)]!, b = p[i]!, c = p[i + 1]!, d = p[Math.min(p.length - 1, i + 2)]!;
    for (let k = 0; k < per; k++) {
      const t = k / per, t2 = t * t, t3 = t2 * t;
      out.push([
        0.5 * (2 * b[0] + (-a[0] + c[0]) * t + (2 * a[0] - 5 * b[0] + 4 * c[0] - d[0]) * t2 + (-a[0] + 3 * b[0] - 3 * c[0] + d[0]) * t3),
        0.5 * (2 * b[1] + (-a[1] + c[1]) * t + (2 * a[1] - 5 * b[1] + 4 * c[1] - d[1]) * t2 + (-a[1] + 3 * b[1] - 3 * c[1] + d[1]) * t3),
      ]);
    }
  }
  out.push(p[p.length - 1]!);
  return out;
}
export function circle(c: V2, r: number, n = 48, a0 = 0, a1 = Math.PI * 2): V2[] {
  const out: V2[] = [];
  const closed = Math.abs(a1 - a0 - Math.PI * 2) < 1e-9;
  const m = closed ? n : n + 1;
  for (let i = 0; i < m; i++) { const t = a0 + (a1 - a0) * (i / n); out.push([c[0] + r * Math.cos(t), c[1] + r * Math.sin(t)]); }
  return out;
}
export function ellipse(c: V2, rx: number, ry: number, n = 48, r = 0): V2[] {
  const out: V2[] = [];
  for (let i = 0; i < n; i++) { const t = (i / n) * Math.PI * 2; out.push(add(c, rot([rx * Math.cos(t), ry * Math.sin(t)], r))); }
  return out;
}
/** A width profile: `w` along the stroke, tapered to `tip` x w at each end over the first / last `taper` share. */
export function taper(n: number, w: number, tip = 0.25, taperA = 0.3, taperB = 0.3): number[] {
  const out: number[] = [];
  for (let i = 0; i < n; i++) {
    const t = n > 1 ? i / (n - 1) : 0.5;
    const a = taperA > 0 ? Math.min(1, t / taperA) : 1, b = taperB > 0 ? Math.min(1, (1 - t) / taperB) : 1;
    const s = Math.min(a, b);
    out.push(w * (tip + (1 - tip) * (s * s * (3 - 2 * s))));
  }
  return out;
}
/** A closed outline around an open stroke of varying width (for blades, wind bars, tribal shapes as fills). */
export function ribbon(pts: readonly V2[], w: readonly number[]): V2[] {
  const L: V2[] = [], R: V2[] = [];
  for (let i = 0; i < pts.length; i++) {
    const a = pts[Math.max(0, i - 1)]!, b = pts[Math.min(pts.length - 1, i + 1)]!;
    const n = norm(perp(sub(b, a))), h = (w[i] ?? w[w.length - 1]!) / 2;
    L.push(add(pts[i]!, mul(n, h))); R.push(sub(pts[i]!, mul(n, h)));
  }
  return [...L, ...R.reverse()];
}

export interface Xf { readonly t?: V2; readonly r?: number; readonly s?: number | V2; readonly flipX?: boolean }
export function xfPt(p: V2, x: Xf): V2 {
  const s = x.s === undefined ? [1, 1] : typeof x.s === "number" ? [x.s, x.s] : x.s;
  let q: V2 = [p[0] * s[0]! * (x.flipX ? -1 : 1), p[1] * s[1]!];
  if (x.r) q = rot(q, x.r);
  return x.t ? add(q, x.t) : q;
}
/** A transformed copy of primitives. Stroke widths and dot radii are physical (the needle's), so they never scale with
 *  the geometry: a fine-line piece stays fine line at any size (strokeScale is the explicit exception). */
export function xf(prims: readonly Prim[], x: Xf): Prim[] {
  return prims.map((p): Prim => {
    if (p.k === "stroke") return { ...p, pts: p.pts.map((q) => xfPt(q, x)) };
    if (p.k === "dots") return { ...p, pts: p.pts.map((q) => xfPt(q, x)) };
    const sh = p.shade;
    return { ...p, polys: p.polys.map((poly) => poly.map((q) => xfPt(q, x))), ...(sh ? { shade: shadeXf(sh, x) } : {}) };
  });
}
function shadeXf(sh: NonNullable<FillPrim["shade"]>, x: Xf): NonNullable<FillPrim["shade"]> {
  // carry the gradient through the transform: its two end points move, the direction is their difference
  const p0 = xfPt(mul(sh.dir, sh.d0), x), p1 = xfPt(mul(sh.dir, sh.d1), x);
  const d = sub(p1, p0), l = len(d) || 1, dir = mul(d, 1 / l);
  const d0 = p0[0] * dir[0] + p0[1] * dir[1];
  return { ...sh, dir, d0, d1: d0 + l };
}

/** The axis-aligned bounds of primitives (with stroke widths and dot radii), mm. */
export function boundsOf(prims: readonly Prim[]): { x0: number; y0: number; x1: number; y1: number } {
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  const at = (p: V2, pad: number) => { x0 = Math.min(x0, p[0] - pad); y0 = Math.min(y0, p[1] - pad); x1 = Math.max(x1, p[0] + pad); y1 = Math.max(y1, p[1] + pad); };
  for (const p of prims) {
    if (p.k === "stroke") p.pts.forEach((q, i) => at(q, (typeof p.w === "number" ? p.w : p.w[i] ?? 0) / 2));
    else if (p.k === "dots") p.pts.forEach((q, i) => at(q, typeof p.r === "number" ? p.r : p.r[i] ?? 0));
    else for (const poly of p.polys) for (const q of poly) at(q, 0);
  }
  if (!Number.isFinite(x0)) return { x0: 0, y0: 0, x1: 0, y1: 0 };
  return { x0, y0, x1, y1 };
}
/** Fit primitives into a w x h box (mm), centred, keeping their aspect; returns the scale applied. */
export function fitBox(prims: readonly Prim[], w: number, h: number): { prims: Prim[]; scale: number } {
  const b = boundsOf(prims), bw = b.x1 - b.x0 || 1, bh = b.y1 - b.y0 || 1;
  const s = Math.min(w / bw, h / bh);
  const cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2;
  return { prims: xf(xf(prims, { t: [-cx, -cy] }), { s }), scale: s };
}
/** Stroke widths are physical (needle size): after fitBox, restore them (xf scales only geometry, not stroke widths). */
export function strokeScale(prims: readonly Prim[], k: number): Prim[] {
  return prims.map((p) => (p.k === "stroke" ? { ...p, w: typeof p.w === "number" ? p.w * k : p.w.map((w) => w * k) } : p));
}
/** Points along a polyline at even arc length (n points). */
export function resample(pts: readonly V2[], n: number): V2[] {
  const cum = [0];
  for (let i = 1; i < pts.length; i++) cum.push(cum[i - 1]! + len(sub(pts[i]!, pts[i - 1]!)));
  const L = cum[cum.length - 1]!, out: V2[] = [];
  let j = 0;
  for (let i = 0; i < n; i++) {
    const d = n > 1 ? (L * i) / (n - 1) : 0;
    while (j < cum.length - 2 && cum[j + 1]! < d) j++;
    const seg = cum[j + 1]! - cum[j]! || 1;
    out.push(lerp2(pts[j]!, pts[j + 1] ?? pts[j]!, (d - cum[j]!) / seg));
  }
  return out;
}
export const arcLength = (pts: readonly V2[]): number => { let s = 0; for (let i = 1; i < pts.length; i++) s += len(sub(pts[i]!, pts[i - 1]!)); return s; };
