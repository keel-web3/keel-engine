// The dental arches: where every tooth sits, from the mouth recipe and the face's MouthMarks. Head space, metres, rest
// (jaw closed). A beta-function arch form (Braun et al. 1998: y = D (1 - (2x/W)^2)^0.8) through the crowns' occlusal
// centres, scaled so the first molars land on the arch's intermolar width; each crown is a parametric solid (a stack of
// superellipse sections from the cervix to the incisal edge or cusp tips) placed on the arch at its cumulative width,
// inclined labially per class, with the recipe's diastema, gaps, crowding and marks. The upper arch rides the head, the
// lower the jaw. Overjet and overbite are MEASURED on the built crowns and the lower arch is moved until they equal the
// recipe's, so the occlusion check reads exactly what the geometry is. Pure, deterministic.
import { publishedStream } from "../../species.ts";
import { lipInnerZ, type MouthMarks, type V3 } from "./marks.ts";
import type { CharacterMouth, Fdi, ToothMarkKind, ToothShape } from "./recipe.ts";

export type Jaw = "upper" | "lower";
export type ToothClass = "incisor" | "canine" | "premolar" | "molar";
/** position 1..8 within a quadrant -> class */
export const CLASS_OF: readonly ToothClass[] = ["incisor", "incisor", "incisor", "canine", "premolar", "premolar", "molar", "molar", "molar"];

/** Mean crown dimensions per position 1..8 (m): mesiodistal width, crown height, labiolingual depth. Values from
 *  dental-anatomy crown tables (upper central ~8.5 mm wide, 10.5 mm tall; lower central ~5 mm wide). */
export const CROWN: Readonly<Record<Jaw, { readonly w: readonly number[]; readonly h: readonly number[]; readonly d: readonly number[] }>> = {
  upper: { w: [8.5, 6.6, 7.6, 7.1, 6.6, 10.4, 9.0, 8.6], h: [10.5, 9.0, 10.0, 8.5, 7.8, 7.5, 7.0, 6.5], d: [7.0, 6.0, 8.0, 9.0, 9.0, 11.0, 11.0, 10.5] },
  lower: { w: [5.0, 5.5, 7.0, 7.0, 7.1, 11.2, 10.5, 10.0], h: [9.0, 9.5, 11.0, 8.5, 8.0, 7.5, 7.0, 6.5], d: [6.0, 6.0, 7.5, 7.5, 8.0, 10.5, 10.0, 9.5] },
};
/** crown inclination (rad): + tips the incisal edge labially / buccally */
const INCL: Readonly<Record<Jaw, readonly number[]>> = {
  upper: [17, 15, 10, 5, 3, 0, 0, 0].map((d) => (d * Math.PI) / 180),
  lower: [12, 10, 6, 3, 0, -3, -5, -5].map((d) => (d * Math.PI) / 180),
};

export interface ToothFrame { readonly o: V3; /** mesiodistal (away from the midline) */ readonly x: V3; /** cervix -> tip */ readonly v: V3; /** labial / buccal */ readonly z: V3 }
export interface ToothDims { readonly w: number; readonly h: number; readonly d: number }
export interface ToothSpec {
  readonly fdi: Fdi;
  readonly jaw: Jaw;
  readonly pos: number;            // 1..8
  readonly cls: ToothClass;
  readonly side: 1 | -1;           // +1 left (+x), -1 right
  readonly frame: ToothFrame;      // origin at the cervical centre
  readonly dims: ToothDims;
  readonly shape: ToothShape;
  readonly wear: number;
  readonly chip: number;           // 0 = none, else chip size 0..1 (on the mesial-incisal corner)
  readonly material: "enamel" | "gold" | "silver";
}

export interface ArchLayout {
  readonly teeth: readonly ToothSpec[];
  /** arch curves (crown occlusal centres) sampled R -> L, for gums and the tongue */
  readonly curve: Readonly<Record<Jaw, readonly V3[]>>;
  /** measured, on the built crowns (equal to the recipe's within the solver's tolerance) */
  readonly overjet: number;
  readonly overbite: number;
  /** the upper central incisors' incisal edge midpoint and the lower's (rest) */
  readonly upperEdge: V3;
  readonly lowerEdge: V3;
  readonly marks: MouthMarks;
}

// ---------------------------------------------------------------- small vector helpers
const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const scl = (a: V3, s: number): V3 => [a[0] * s, a[1] * s, a[2] * s];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const crs = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const nrm = (a: V3): V3 => { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
const sstep = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
export { add, sub, scl, dot, crs, nrm, sstep };

/** rotate v about unit axis k by angle a (Rodrigues) */
export function rotAxis(v: V3, k: V3, a: number): V3 {
  const c = Math.cos(a), s = Math.sin(a), kv = crs(k, v), kd = dot(k, v);
  return [v[0] * c + kv[0] * s + k[0] * kd * (1 - c), v[1] * c + kv[1] * s + k[1] * kd * (1 - c), v[2] * c + kv[2] * s + k[2] * kd * (1 - c)];
}
/** a point carried by the jaw opened by angle a (rad, + opens) about MouthMarks.jaw */
export function jawPoint(m: MouthMarks, p: V3, a: number): V3 {
  // (y up, z forward: a positive rotation about +x carries the chin, in front of the hinge, down; driver.ts jawOpen)
  return add(m.jaw.pivot, rotAxis(sub(p, m.jaw.pivot), nrm(m.jaw.axis), a));
}

// ---------------------------------------------------------------- crown profile (shared by the mesh and the inside test)
/** superellipse exponent of a crown's sections */
export function crownExp(cls: ToothClass, shape: ToothShape): number {
  if (cls === "incisor") return shape === "square" ? 4.2 : shape === "ovoid" ? 2.6 : 2.3;
  if (cls === "canine") return 2.4;
  return cls === "premolar" ? 2.5 : 3.0;
}
/** half-width (mesiodistal) and half-depth (labiolingual) of a crown's section at fraction t (0 cervix .. 1 tip), and the
 *  section centre's labial offset (the labial face's convexity) */
export function crownSection(sp: Pick<ToothSpec, "cls" | "dims" | "shape">, t: number): { a: number; b: number; zc: number } {
  const { w, d } = sp.dims, cls = sp.cls;
  const neck = 0.72 + 0.28 * sstep(0, 0.45, t);   // cervical constriction
  if (cls === "incisor") {
    const taper = sp.shape === "tapered" ? 1 - 0.2 * t * t : sp.shape === "ovoid" ? 1 - 0.1 * sstep(0.7, 1, t) : 1;
    const b = (d / 2) * Math.max(0.16, 1 - 0.84 * t ** 1.5);   // the chisel: thin at the incisal edge
    return { a: (w / 2) * neck * taper, b, zc: (d / 2) * 0.18 * Math.sin(Math.PI * Math.min(1, t * 1.1)) };
  }
  if (cls === "canine") {
    const a = (w / 2) * (0.75 + 0.25 * sstep(0, 0.4, t)) * (1 - 0.82 * sstep(0.55, 1, t) ** 1.3);
    return { a, b: (d / 2) * (1 - 0.55 * t * t) * (1 - 0.6 * sstep(0.75, 1, t)), zc: (d / 2) * 0.15 * Math.sin(Math.PI * t) };
  }
  // premolars and molars: a squat crown, widest at the contact areas
  const bulge = 0.86 + 0.14 * Math.sin(Math.PI * Math.min(1, t * 1.2));
  return { a: (w / 2) * neck * bulge, b: (d / 2) * (0.8 + 0.2 * sstep(0, 0.4, t)) * bulge, zc: 0 };
}
/** the crown's height (fraction of h) at section-local (X, Z) normalised to the tip section (-1..1): incisal mamelons,
 *  canine point, premolar and molar cusps; wear flattens it, a chip cuts the mesial-incisal corner */
export function crownTip(sp: Pick<ToothSpec, "cls" | "wear" | "chip">, X: number, Z: number): number {
  const wear = sp.wear, cl = sp.cls;
  let h = 1 - 0.09 * wear;
  if (cl === "incisor") {
    h += (1 - sstep(0.15, 0.5, wear)) * 0.022 * Math.cos(3 * Math.PI * X) - 0.02 * X * X;   // mamelons (young, unworn)
    if (sp.chip > 0) h -= sp.chip * 0.16 * sstep(0.25, 0.85, -X);                            // mesial corner (toward the midline: X < 0)
  } else if (cl === "canine") {
    h -= (0.05 - 0.035 * wear) * Math.abs(X);
  } else {
    // cusps: premolar buccal + lingual, molar four; the grooves between them deepen less with wear
    const depth = (cl === "premolar" ? 0.12 : 0.14) * (1 - 0.7 * wear);
    const zz = Math.cos(Math.PI * Z) * 0.5 + 0.5, xx = cl === "molar" ? Math.cos(Math.PI * X) * 0.5 + 0.5 : 1;
    h -= depth * (zz * (cl === "molar" ? 0.6 + 0.4 * xx : 1));
  }
  return h;
}

/** A point in a tooth's local coordinates (X along x, V along v, Z along z), metres. */
export function toLocal(f: ToothFrame, p: V3): V3 { const q = sub(p, f.o); return [dot(q, f.x), dot(q, f.v), dot(q, f.z)]; }
export function fromLocal(f: ToothFrame, X: number, V: number, Z: number): V3 { return add(f.o, add(scl(f.x, X), add(scl(f.v, V), scl(f.z, Z)))); }

/** Depth (m, approx.) a point lies inside a crown (negative: outside). Roots are not modelled: below the cervix is outside. */
export function crownDepth(sp: ToothSpec, p: V3): number {
  // (a bounding sphere first: most queries are against distant crowns)
  const h = sp.dims.h, cx = sp.frame.o[0] + sp.frame.v[0] * h * 0.5, cy = sp.frame.o[1] + sp.frame.v[1] * h * 0.5, cz = sp.frame.o[2] + sp.frame.v[2] * h * 0.5;
  const R = Math.hypot(h * 0.6, sp.dims.w * 0.6, sp.dims.d * 0.6), dc = Math.hypot(p[0] - cx, p[1] - cy, p[2] - cz);
  if (dc > R) return R - dc;
  const [X, V, Z] = toLocal(sp.frame, p);
  const t = V / h;
  if (t < 0) return t * h;
  const s = crownSection(sp, Math.min(1, t)), n = crownExp(sp.cls, sp.shape);
  const u = X / Math.max(1e-6, s.a), w = (Z - s.zc) / Math.max(1e-6, s.b);
  const f = (Math.abs(u) ** n + Math.abs(w) ** n) ** (1 / n);
  const lateral = (1 - f) * Math.min(s.a, s.b);
  const top = (crownTip(sp, Math.max(-1, Math.min(1, u)), Math.max(-1, Math.min(1, w))) - t) * h;
  return Math.min(lateral, top);
}

// ---------------------------------------------------------------- the arch form
/** The arch form: an even quartic z = -(A x^2 + B x^4) in units of the first molars' half-width (x = 1 at the upper M1
 *  occlusal centre), tuned so the teeth placed along it by their crown widths give typical upper-arch landmarks (U,
 *  anatomy averages): intercanine width ~33 mm, the centrals ~9 deg off the midline, the first molar ~25 mm out and ~28 mm
 *  back. (A beta-function form pinned by the molars came out V-shaped at the front: the centrals 20 deg off the midline,
 *  intercanine width ~31 mm; A 0.6 / B 0.54 gave 31.8 mm.) Scale-invariant: one unit curve
 *  serves every arch, scaled by the molars' half-width. */
const ARCH_A = 0.42, ARCH_B = 0.72;
interface Curve { readonly s: Float64Array; readonly x: Float64Array; readonly z: Float64Array }
function unitArch(): Curve {
  const N = 600, XMAX = 1.45, s = new Float64Array(N + 1), x = new Float64Array(N + 1), z = new Float64Array(N + 1);
  for (let i = 0; i <= N; i++) {
    const u = (i / N) * XMAX;
    x[i] = u; z[i] = -(ARCH_A * u * u + ARCH_B * u ** 4);
    if (i) s[i] = s[i - 1]! + Math.hypot(x[i]! - x[i - 1]!, z[i]! - z[i - 1]!);
  }
  return { s, x, z };
}
let UNIT: Curve | null = null;
const unitCurve = (): Curve => (UNIT ??= unitArch());
/** point and tangent at arc length a along the arch of scale W (the molars' half-width) */
function atW(W: number, a: number): { x: number; z: number; tx: number; tz: number } {
  const q = at(unitCurve(), a / W);
  return { x: q.x * W, z: q.z * W, tx: q.tx, tz: q.tz };
}
/** point and outward normal (in xz) at arc length a along a half curve */
function at(c: Curve, a: number): { x: number; z: number; tx: number; tz: number } {
  const n = c.s.length - 1;
  if (a >= c.s[n]!) {
    const tx = c.x[n]! - c.x[n - 1]!, tz = c.z[n]! - c.z[n - 1]!, l = Math.hypot(tx, tz) || 1;
    const e = a - c.s[n]!;
    return { x: c.x[n]! + (tx / l) * e, z: c.z[n]! + (tz / l) * e, tx: tx / l, tz: tz / l };
  }
  let lo = 0, hi = n;
  while (hi - lo > 1) { const m = (lo + hi) >> 1; if (c.s[m]! <= a) lo = m; else hi = m; }
  const k = (a - c.s[lo]!) / Math.max(1e-12, c.s[hi]! - c.s[lo]!);
  const tx = c.x[hi]! - c.x[lo]!, tz = c.z[hi]! - c.z[lo]!, l = Math.hypot(tx, tz) || 1;
  return { x: c.x[lo]! + (c.x[hi]! - c.x[lo]!) * k, z: c.z[lo]! + (c.z[hi]! - c.z[lo]!) * k, tx: tx / l, tz: tz / l };
}

const MM = 0.001;
/** at rest every crown stays this far behind the lips' inner surface (mouth.behind-lips) */
export const LIP_CLEARANCE = 0.5 * MM;
/** the intermolar width (m) at the upper first molars' occlusal centres for a mean adult (U, ~50 mm) */
export const UPPER_INTERMOLAR = 0.05;
/** the lower arch's first molars sit this much inside the upper's (the buccal overjet) */
const BUCCAL_OVERJET = 0.0025;
/** the occlusal plane rises toward the back (rad, ~7 deg; U) */
const OCCLUSAL_RISE = 0.12;

interface Placed { readonly fdi: Fdi; readonly pos: number; readonly side: 1 | -1; readonly centre: number }
/** cumulative arc positions of the present teeth of one quadrant pair (both sides), from the midline */
function arcPositions(jaw: Jaw, m: CharacterMouth, scale: number, slack = 0): Placed[] {
  const out: Placed[] = [];
  const W = CROWN[jaw].w, mid = jaw === "upper" ? m.teeth.spacing / 2 : 0;
  for (const side of [1, -1] as const) {
    let a = mid;
    for (let p = 1; p <= 8; p++) {
      const w = W[p - 1]! * MM * scale;
      const q = jaw === "upper" ? (side === 1 ? 2 : 1) : (side === 1 ? 3 : 4);
      out.push({ fdi: q * 10 + p, pos: p, side, centre: a + (w * (1 + slack)) / 2 });
      a += w * (1 + slack) + m.teeth.gaps;
    }
  }
  return out;
}

function markOf(m: CharacterMouth, fdi: Fdi): { kind: ToothMarkKind; k: number } | null {
  for (const k of m.teeth.marks) if (k.tooth === fdi) return { kind: k.kind, k: k.k ?? 0.5 };
  return null;
}

/** Build the arches. `face` scales the arch: the mouth's width against the base (mouthK) and the jaw-width field. */
export function archLayout(m: CharacterMouth, marks: MouthMarks, opts: { seed?: unknown; mouthK?: number; jawWidth?: number } = {}): ArchLayout {
  const scale = 1 + m.teeth.size;
  const archK = 1 + 0.5 * ((opts.mouthK ?? 1) - 1) + 0.5 * (opts.jawWidth ?? 0);
  const st = marks.stomion;
  // the arch's front: the upper centrals' labial face just behind the upper lip's inner surface and inside the shell
  const mid = (marks.lipDepth.upper.length - 1) >> 1;
  const lipInner = st[2] - (marks.lipDepth.upper[mid] ?? 0.01);
  const shellFront = marks.cavity.c[2] + marks.cavity.r[2];
  const labialTarget = Math.min(lipInner, shellFront) - 0.5 * MM;
  const upperEdgeY = st[1] - 1.5 * MM;   // U: the upper incisal edge ~1.5 mm below the stomion with the lips closed

  const cr = publishedStream(opts.seed ?? "mouth", "face.mouth.teeth.crowding.per-tooth");
  const crowd = new Map<Fdi, { rot: number; off: number }>();
  for (const q of [1, 2, 3, 4]) for (let p = 1; p <= 8; p++) {
    const front = p <= 3 ? 1 : p <= 5 ? 0.5 : 0.2;
    crowd.set(q * 10 + p, { rot: (cr.f() - 0.5) * 2 * 0.35 * m.teeth.crowding * front, off: (cr.f() - 0.5) * 2 * 1.2 * MM * m.teeth.crowding * front });
  }

  const slack: Record<Jaw, number> = { upper: 0, lower: 0 };
  const build = (jaw: Jaw, intermolar: number, frontZ: number, tipY: (depth: number, p: number) => number): { teeth: ToothSpec[]; curve: V3[] } => {
    const placed = arcPositions(jaw, m, scale, slack[jaw]);
    const m1 = placed.find((q) => q.pos === 6 && q.side === 1)!;
    // the arch's scale so the first molar lands on the intermolar half-width (bisection on the curve's size)
    let lo = 0.01, hi = 0.06;
    for (let it = 0; it < 50; it++) {
      const W = (lo + hi) / 2;
      if (atW(W, m1.centre).x < intermolar / 2) lo = W; else hi = W;
    }
    const W = (lo + hi) / 2;
    const teeth: ToothSpec[] = [];
    for (const q of placed) {
      const mk = markOf(m, q.fdi);
      if (mk?.kind === "missing") continue;
      const P = atW(W, q.centre), cl = CLASS_OF[q.pos - 1]!;
      const depth = -P.z;
      const dims: ToothDims = { w: CROWN[jaw].w[q.pos - 1]! * MM * scale, h: CROWN[jaw].h[q.pos - 1]! * MM * scale * (1 - 0.09 * m.teeth.wear * 0) , d: CROWN[jaw].d[q.pos - 1]! * MM * scale };
      // tangent (away from the midline) and the outward normal in xz
      const tx: V3 = nrm([q.side * P.tx, 0, P.tz]), out: V3 = nrm([q.side * -P.tz, 0, P.tx]);
      const zOut: V3 = dot(out, [q.side * P.x, 0, P.z + 0.02]) >= 0 ? out : scl(out, -1);
      const cw = crowd.get(q.fdi)!;
      // tip direction: down for the upper arch, up for the lower, inclined labially about the mesiodistal axis
      const v0: V3 = jaw === "upper" ? [0, -1, 0] : [0, 1, 0];
      const incl = INCL[jaw][q.pos - 1]!;
      let v = nrm(add(scl(v0, Math.cos(incl)), scl(zOut, Math.sin(incl))));
      let z = nrm(sub(zOut, scl(v, dot(zOut, v))));
      let x = crs(v, z); if (dot(x, tx) < 0) x = scl(x, -1);
      // crowding: a rotation about the long axis and a labio-lingual shift
      if (cw.rot) { x = rotAxis(x, v, cw.rot); z = rotAxis(z, v, cw.rot); }
      const tip: V3 = [q.side * P.x + zOut[0] * cw.off, tipY(depth, q.pos), frontZ + P.z + zOut[2] * cw.off];
      const o = sub(tip, scl(v, dims.h));
      teeth.push({
        fdi: q.fdi, jaw, pos: q.pos, cls: cl, side: q.side, frame: { o, x, v, z }, dims, shape: m.teeth.shape, wear: m.teeth.wear,
        chip: mk?.kind === "chipped" ? mk.k : 0, material: mk?.kind === "gold" ? "gold" : mk?.kind === "silver-crown" ? "silver" : "enamel",
      });
    }
    const curve: V3[] = [];
    const L = (placed.filter((q) => q.side === 1).at(-1)?.centre ?? 0.05) + 0.004;
    for (let i = -40; i <= 40; i++) { const a = (Math.abs(i) / 40) * L, P = atW(W, a); curve.push([Math.sign(i) * P.x, tipY(-P.z, 1), frontZ + P.z]); }
    return { teeth, curve };
  };

  // upper: place, then shift so the centrals' most labial point meets the target
  const upperTip = (depth: number, _p: number) => upperEdgeY + OCCLUSAL_RISE * depth;
  // contacts: the arch's chords are shorter than the crowns' widths along it; open the spacing until neighbours touch
  // (overlap <= 0.1 mm), more allowed where the recipe crowds the teeth
  const allowAdj = 0.1 * MM + 1.0 * MM * Math.max(0, m.teeth.crowding - 0.15);
  const fitSlack = (jaw: Jaw, make: () => { teeth: ToothSpec[] }) => {
    let lo = 0, hi = 0.15;
    if (adjacentOverlap(make().teeth) <= allowAdj) return;
    for (let it = 0; it < 14; it++) { slack[jaw] = (lo + hi) / 2; if (adjacentOverlap(make().teeth) > allowAdj) lo = slack[jaw]; else hi = slack[jaw]; }
    slack[jaw] = hi;
  };
  fitSlack("upper", () => build("upper", UPPER_INTERMOLAR * archK, 0, upperTip));
  let U = build("upper", UPPER_INTERMOLAR * archK, 0, upperTip);
  const labialOf = (t: readonly ToothSpec[], fdis: number[]) => { let z = -Infinity; for (const s of t) if (fdis.includes(s.fdi)) for (const p of crownSamples(s)) z = Math.max(z, p[2]); return z; };
  const centrals = U.teeth.some((s) => s.fdi === 11 || s.fdi === 21) ? [11, 21] : [12, 22, 13, 23];
  U = build("upper", UPPER_INTERMOLAR * archK, labialTarget - labialOf(U.teeth, centrals), upperTip);
  const uEdge = edgeOf(U.teeth, "upper");

  // lower: posterior cusps meet the upper's; the front sits overbite above the upper edge and overjet behind it
  const lowerTip = (ob: number) => (depth: number, p: number) => upperTip(depth, p) + (p <= 3 ? ob : p === 4 ? ob * 0.5 : -0.3 * MM);
  fitSlack("lower", () => build("lower", UPPER_INTERMOLAR * archK - 2 * BUCCAL_OVERJET, 0, lowerTip(m.occlusion.overbite)));
  let ob = m.occlusion.overbite, dz = 0;
  let Lw = build("lower", UPPER_INTERMOLAR * archK - 2 * BUCCAL_OVERJET, 0, lowerTip(ob));
  for (let it = 0; it < 6; it++) {
    const mj = measureOcclusion(U.teeth, Lw.teeth);
    dz += mj.overjet - m.occlusion.overjet;
    ob += m.occlusion.overbite - mj.overbite;
    Lw = build("lower", UPPER_INTERMOLAR * archK - 2 * BUCCAL_OVERJET, dz + uEdge.labialZ - 0.004, lowerTip(ob));
    // (the first pass placed the lower front at an arbitrary depth; from here dz is the correction)
    if (it === 0) { const m2 = measureOcclusion(U.teeth, Lw.teeth); dz = m2.overjet - m.occlusion.overjet + (dz - (mj.overjet - m.occlusion.overjet)); Lw = build("lower", UPPER_INTERMOLAR * archK - 2 * BUCCAL_OVERJET, dz + uEdge.labialZ - 0.004, lowerTip(ob)); }
  }
  // a lower tooth that still bites into an upper one (a reverse overjet's canines, a deep bite) settles along its own
  // axis until clear: the occlusion stays the recipe's at the centrals, the rest only touch
  const lower = Lw.teeth.map((t) => settle(t, U.teeth));
  Lw = { teeth: lower, curve: Lw.curve };
  // behind the lips: both arches move back together (the occlusion kept) until every crown within the lips' width is
  // behind the lips' inner surface by the clearance (a reverse overjet's lower incisors, the centrals off the midline)
  let push = 0;
  for (const t of [...U.teeth, ...Lw.teeth]) for (const p of crownSamples(t, 6, 12)) {
    const zi = lipInnerZ(marks, p[0], t.jaw === "upper");
    if (zi !== null) push = Math.max(push, p[2] - (zi - LIP_CLEARANCE));
  }
  if (push > 0) {
    const back = (t: ToothSpec): ToothSpec => ({ ...t, frame: { ...t.frame, o: [t.frame.o[0], t.frame.o[1], t.frame.o[2] - push] } });
    const bc = (c: readonly V3[]) => c.map((q): V3 => [q[0], q[1], q[2] - push]);
    U = { teeth: U.teeth.map(back), curve: bc(U.curve) }; Lw = { teeth: Lw.teeth.map(back), curve: bc(Lw.curve) };
  }
  const mo = measureOcclusion(U.teeth, Lw.teeth);
  return {
    teeth: [...U.teeth, ...Lw.teeth], curve: { upper: U.curve, lower: Lw.curve },
    overjet: mo.overjet, overbite: mo.overbite, upperEdge: edgeOf(U.teeth, "upper").p, lowerEdge: edgeOf(Lw.teeth, "lower").p, marks,
  };
}

/** the deepest overlap (m) between neighbouring crowns of one arch (contact points; the two centrals are neighbours) */
export function adjacentOverlap(teeth: readonly ToothSpec[]): number {
  let worst = 0;
  for (const a of teeth) for (const b of teeth) {
    if (a === b || a.jaw !== b.jaw) continue;
    const near = (a.side === b.side && Math.abs(a.pos - b.pos) === 1) || (a.side !== b.side && a.pos === 1 && b.pos === 1);
    if (!near) continue;
    for (const p of crownSamples(a, 6, 12)) worst = Math.max(worst, crownDepth(b, p));
  }
  return worst;
}
/** a lower tooth moved down its own axis until no sample of it lies inside an upper crown by more than 0.05 mm */
function settle(t: ToothSpec, upper: readonly ToothSpec[]): ToothSpec {
  const pen = (s: ToothSpec) => { let w = 0; for (const p of crownSamples(s, 6, 12)) for (const u of upper) w = Math.max(w, crownDepth(u, p)); for (const u of upper) for (const p of crownSamples(u, 6, 12)) w = Math.max(w, crownDepth(s, p)); return w; };
  if (pen(t) <= 0.05 * MM) return t;
  const at = (d: number): ToothSpec => ({ ...t, frame: { ...t.frame, o: sub(t.frame.o, scl(t.frame.v, d)) } });
  let lo = 0, hi = 4 * MM;
  for (let it = 0; it < 16; it++) { const d = (lo + hi) / 2; if (pen(at(d)) > 0.05 * MM) lo = d; else hi = d; }
  return at(hi);
}

/** sample points on a crown's surface (rings x around + the tip), world space: for measuring and checks */
export function crownSamples(sp: ToothSpec, rings = 8, around = 16): V3[] {
  const out: V3[] = [], n = crownExp(sp.cls, sp.shape), h = sp.dims.h;
  for (let i = 0; i <= rings; i++) {
    const t = i / rings, s = crownSection(sp, t);
    for (let j = 0; j < around; j++) {
      const th = (2 * Math.PI * j) / around, c = Math.cos(th), sn = Math.sin(th);
      const X = s.a * Math.sign(c) * Math.abs(c) ** (2 / n), Z = s.zc + s.b * Math.sign(sn) * Math.abs(sn) ** (2 / n);
      const tt = i === rings ? crownTip(sp, X / Math.max(1e-6, s.a), (Z - s.zc) / Math.max(1e-6, s.b)) : t;
      out.push(fromLocal(sp.frame, X, Math.min(t, tt) * h, Z));
    }
  }
  return out;
}

/** the incisal edge of the central incisors (or the most anterior teeth present): midpoint, lowest/highest y, labial z */
function edgeOf(teeth: readonly ToothSpec[], jaw: Jaw): { p: V3; labialZ: number } {
  const front = teeth.filter((s) => s.jaw === jaw).sort((a, b) => a.pos - b.pos);
  const pmin = front[0]?.pos ?? 1;
  const cs = front.filter((s) => s.pos === pmin);
  let y = jaw === "upper" ? Infinity : -Infinity, z = -Infinity, x = 0;
  for (const s of cs) {
    const tip = fromLocal(s.frame, 0, s.dims.h * crownTip(s, 0, 0), crownSection(s, 1).zc);
    y = jaw === "upper" ? Math.min(y, tip[1]) : Math.max(y, tip[1]); x += tip[0] / cs.length;
    for (const p of crownSamples(s)) if (Math.abs(p[1] - tip[1]) < 1.2 * MM) z = Math.max(z, p[2]);
  }
  return { p: [x, y, z], labialZ: z };
}

/** overjet: horizontal distance from the upper incisal edge's labial face to the lower incisors' labial face at that
 *  height (or at the lower edge when the lower teeth do not reach it); overbite: the lower edge above the upper edge */
export function measureOcclusion(upper: readonly ToothSpec[], lower: readonly ToothSpec[]): { overjet: number; overbite: number } {
  const u = edgeOf(upper.filter((s) => s.jaw === "upper"), "upper"), l = edgeOf(lower.filter((s) => s.jaw === "lower"), "lower");
  const overbite = l.p[1] - u.p[1];
  let lz = -Infinity;
  const fr = lower.filter((s) => s.jaw === "lower" && s.pos <= 1);
  const yAt = overbite > 0 ? u.p[1] : l.p[1];
  for (const s of fr) for (const p of crownSamples(s, 16, 24)) if (Math.abs(p[1] - yAt) < 0.8 * MM) lz = Math.max(lz, p[2]);
  if (!isFinite(lz)) lz = l.labialZ;
  return { overjet: u.labialZ - lz, overbite };
}

/** the incisal opening (m) at a jaw angle: the distance between the incisal edges as a ruler measures it (clinical
 *  maximal incisal opening), from -overbite at rest. Measured edge to edge, not vertically: with a pure hinge the lower
 *  edge also swings back, and the vertical drop alone saturates on a head whose pivot is close to the incisal plane
 *  (his: 45 mm vertical was out of reach below 0.8 rad, the chord needs 0.53). */
export function jawOpening(L: ArchLayout, a: number): number {
  const d = (q: V3) => Math.hypot(L.upperEdge[0] - q[0], L.upperEdge[1] - q[1], L.upperEdge[2] - q[2]);
  return d(jawPoint(L.marks, L.lowerEdge, a)) - d(L.lowerEdge) - L.overbite;
}
/** the jaw angle (rad) that opens the incisors by `opening` (m) */
export function jawAngleFor(L: ArchLayout, opening: number): number {
  let lo = 0, hi = 0.8;
  for (let i = 0; i < 50; i++) { const a = (lo + hi) / 2; if (jawOpening(L, a) < opening) lo = a; else hi = a; }
  return (lo + hi) / 2;
}
