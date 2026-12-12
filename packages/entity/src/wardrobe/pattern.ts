// Wardrobe spike (P1): GarmentCode-style pattern programs.
//
// A garment is a program: body measurements + design parameters in, flat panels out. Each panel is four sides (bottom
// and top run left to right, left and right run bottom to top), each side a chain of named segments with a vertex
// count. The panel is meshed as a Coons patch over those sides, so every segment's vertices are known by index and a
// seam is just "segment A against segment B" (equal counts; the rest lengths come from the flat pattern, so a longer
// edge sewn to a shorter one gathers, the way ease and rib bands work).
//
// Ideas after GarmentCode (Korosteleva & Sorkine-Hornung 2023, MIT): composable bodice / sleeve / band components with
// stitch interfaces, parameterised by body measurements. Written fresh in TypeScript, no SMPL bodies anywhere.
// Pattern units: centimetres, x across, y up from the hem. Deterministic (sqrt only; no trig in the drafts).
import { dcos, dsin } from "@keel-engine/core/dmath";
import type { BodyMeasurements } from "./measure.ts";

export type P2 = [number, number];
export type FabricId = "jersey" | "rib" | "satin";

/** A fabric's drape and contact behaviour. surfaceClass follows keel-recipes DESIGN.md (`fabric.*`). */
export interface FabricSpec {
  readonly id: FabricId;
  readonly surfaceClass: string;
  /** Thickness of the cloth as it lies (m): what reads as touching, and the render shell. */
  readonly thickness: number;
  /** How much of it an outer layer may squish away (m) (DESIGN `compress`). */
  readonly compress: number;
  /** XPBD compliances (m/N): stretch along mesh edges, bending across two edges. */
  readonly stretch: number;
  readonly bend: number;
  /** Areal density (kg/m^2). */
  readonly density: number;
  readonly friction: number;
}
export const FABRICS: Record<FabricId, FabricSpec> = {
  jersey: { id: "jersey", surfaceClass: "fabric.cotton.jersey", thickness: 0.0007, compress: 0.0005, stretch: 4e-7, bend: 2.5e-3, density: 0.16, friction: 0.45 },
  rib: { id: "rib", surfaceClass: "fabric.knit.rib", thickness: 0.0034, compress: 0.0012, stretch: 2.5e-6, bend: 1.5e-4, density: 0.42, friction: 0.5 },
  // satin shell over thin batting (quilted): stiffer, few large folds
  satin: { id: "satin", surfaceClass: "fabric.nylon.satin", thickness: 0.0042, compress: 0.0018, stretch: 1.2e-7, bend: 1.2e-4, density: 0.26, friction: 0.3 },
};

/** Free (unsewn) edge finishes: how the render shell closes the edge. */
export type EdgeFinish = "seam" | "hem" | "fold" | "raw" | "zip";

export interface Seg {
  readonly name: string;
  /** Intervals along the segment (n + 1 vertices, the first shared with the previous segment's last). */
  readonly n: number;
  /** The curve as a dense polyline, resampled by arc length. */
  readonly pts: P2[];
  readonly finish?: EdgeFinish;
}
export type Side = "bottom" | "right" | "top" | "left";
export interface PanelSpec {
  readonly name: string;
  readonly fabric: FabricId;
  readonly sides: Record<Side, Seg[]>;
  /** Where the flat panel starts in 3D (rest pose, m): pattern point (cm) -> world. Seams pull it closed from there. */
  readonly place: (x: number, y: number) => [number, number, number];
  /** Quilting channel spacing (cm, 0: none), and topstitch distance from seams (cm). */
  readonly quilt?: number;
  /** Rib panels: the ribs run along y (across the band). */
  readonly rib?: boolean;
  /** Turned hem depth on free hem edges (cm): a second ply plus a coverstitch line. */
  readonly hemDepth?: number;
  /** Squish weight (0..1): how far an outer layer may compress this panel (stiff bands ~0.3). */
  readonly squish: number;
  /** Darts (cm): a wedge from the apex to its mouth on an edge, width at the mouth. Sewing it closed is taken into
   *  the rest metric (the intake folds to the inside), and its stitch line joins the seam distances. */
  readonly darts?: readonly Dart[];
}
export interface Dart { readonly apex: P2; readonly mouth: P2; readonly width: number }
export interface SegRef { readonly panel: string; readonly side: Side; readonly seg: string; readonly reverse?: boolean }
export interface SeamSpec {
  readonly a: SegRef; readonly b: SegRef;
  /** Rest gap (m): 0 for a seam, the tape width for a zip. */
  readonly gap?: number;
  /** Only the first fraction of the pairs (a zip closed partway). */
  readonly upTo?: number;
}
export interface GarmentSpec {
  readonly name: string;
  readonly panels: PanelSpec[];
  readonly seams: SeamSpec[];
  /** Layer order (0 innermost). */
  readonly layer: number;
}

// ---------------------------------------------------------------- curve helpers
export function bez(p0: P2, p1: P2, p2: P2, p3: P2, n = 24): P2[] {
  const out: P2[] = [];
  for (let i = 0; i <= n; i++) {
    const t = i / n, u = 1 - t;
    const a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
    out.push([a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0], a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]]);
  }
  return out;
}
export const line = (a: P2, b: P2): P2[] => [a, b];
export const join = (...cs: P2[][]): P2[] => { const o: P2[] = []; for (const c of cs) for (const p of c) { const l = o[o.length - 1]; if (!l || l[0] !== p[0] || l[1] !== p[1]) o.push(p); } return o; };
export const rev = (c: P2[]): P2[] => c.slice().reverse();
export const mirrorX = (c: P2[]): P2[] => c.map((p) => [-p[0], p[1]] as P2);
/** Smooth polyline through points (Catmull-Rom, centripetal-ish uniform). */
export function smooth(pts: P2[], per = 8): P2[] {
  const out: P2[] = [];
  for (let i = 0; i < pts.length - 1; i++) {
    const p0 = pts[i > 0 ? i - 1 : 0]!, p1 = pts[i]!, p2 = pts[i + 1]!, p3 = pts[i + 2 < pts.length ? i + 2 : pts.length - 1]!;
    for (let k = 0; k < per; k++) {
      const t = k / per, t2 = t * t, t3 = t2 * t;
      const f = (a: number, b: number, c: number, d: number) => 0.5 * (2 * b + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3);
      out.push([f(p0[0], p1[0], p2[0], p3[0]), f(p0[1], p1[1], p2[1], p3[1])]);
    }
  }
  out.push(pts[pts.length - 1]!);
  return out;
}
export function arcLength(c: P2[]): number {
  let s = 0;
  for (let i = 1; i < c.length; i++) { const dx = c[i]![0] - c[i - 1]![0], dy = c[i]![1] - c[i - 1]![1]; s += Math.sqrt(dx * dx + dy * dy); }
  return s;
}
/** n + 1 points evenly spaced by arc length. */
export function resample(c: P2[], n: number): P2[] {
  const L = arcLength(c), out: P2[] = [c[0]!];
  let k = 1, acc = 0;
  for (let i = 1; i < n; i++) {
    const target = (L * i) / n;
    for (;;) {
      const a = c[k - 1]!, b = c[k]!;
      const dx = b[0] - a[0], dy = b[1] - a[1], l = Math.sqrt(dx * dx + dy * dy);
      if (acc + l >= target || k === c.length - 1) {
        const t = l > 0 ? (target - acc) / l : 0;
        out.push([a[0] + dx * t, a[1] + dy * t]);
        break;
      }
      acc += l; k++;
    }
  }
  out.push(c[c.length - 1]!);
  return out;
}
/** Vertex count for a curve at a target spacing (cm). */
export const countFor = (c: P2[], h: number, min = 2): number => { const n = Math.round(arcLength(c) / h); return n < min ? min : n; };

// ---------------------------------------------------------------- placement
/** Wrap pattern coordinates round an ellipse about the torso (front: +z, back: -z). */
export interface Wrap { a: number; b: number; zc: number }
export function torsoPlace(front: boolean, top: number, topY: number, w: Wrap, yUA: number, inset = 0.62) {
  return (x: number, y: number): [number, number, number] => {
    const R = (w.a + w.b) / 2;
    const phi = x / 100 / R;
    const s = dsin(phi), c = dcos(phi);
    let t = (y - yUA) / (top - yUA); t = t < 0 ? 0 : t > 1 ? 1 : t;
    const f = 1 - inset * t * t;
    const wy = topY - (top - y) / 100 * (1 - 0.25 * t * t);
    return [w.a * s, wy, w.zc + (front ? 1 : -1) * w.b * c * f];
  };
}

// ---------------------------------------------------------------- bodice / sleeve / band components
interface BodiceDraft {
  /** Quarter widths (cm) at the underarm, waist, hem; length HPS to hem; heights from the hem. */
  qUA: number; qW: number; qH: number; L: number; yUA: number; yW: number;
  shX: number; shDrop: number; neckX: number; neckDepth: number;
}
function armhole(d: BodiceDraft, s: 1 | -1, front: boolean): P2[] {
  // underarm -> shoulder point; the front scoops deeper than the back
  const ySh = d.L - d.shDrop;
  const scoop = front ? 1.6 : 0.9;
  const c = bez([d.qUA, d.yUA], [d.shX + scoop, d.yUA], [d.shX + (front ? 0.5 : 1.0), ySh - (ySh - d.yUA) * 0.45], [d.shX, ySh], 20);
  return s === 1 ? c : mirrorX(c);
}
function sideSeam(d: BodiceDraft, s: 1 | -1): P2[] {
  const c = smooth([[d.qH, 0], [d.qW + (d.qH - d.qW) * 0.35, d.yW * 0.55], [d.qW, d.yW], [d.qUA, d.yUA]], 8);
  return s === 1 ? c : mirrorX(c);
}
function neckCurve(d: BodiceDraft, depth: number, fromX: number, toX: number): P2[] {
  // the neckline from the right neck point (-neckX) to the left (+neckX), clipped to [fromX, toX] with exact ends
  const half = bez([0, d.L - depth], [d.neckX * 0.55, d.L - depth], [d.neckX, d.L - depth * 0.62], [d.neckX, d.L], 24);
  const full = join(rev(mirrorX(half)), half);
  const at = (x: number): P2 => {
    for (let i = 1; i < full.length; i++) {
      const a = full[i - 1]!, b = full[i]!;
      if ((a[0] <= x && b[0] >= x) && b[0] > a[0]) { const t = (x - a[0]) / (b[0] - a[0]); return [x, a[1] + (b[1] - a[1]) * t]; }
    }
    return x <= full[0]![0] ? full[0]! : full[full.length - 1]!;
  };
  const inner = full.filter((p) => p[0] > fromX + 1e-6 && p[0] < toX - 1e-6);
  return [at(fromX), ...inner, at(toX)];
}

export interface TeeParams { ease: number; waistEase: number; hipEase: number; lengthBelowHip: number; sleeveLen: number; capH: number; neckBand: number; spacing: number; dart: number }
export const TEE_DEFAULT: TeeParams = { ease: 5, waistEase: 5, hipEase: 3, lengthBelowHip: 7, sleeveLen: 13, capH: 10.5, neckBand: 1.8, spacing: 1.25, dart: 3.0 };

export interface BomberParams { ease: number; bodyLen: number; band: number; cuff: number; collar: number; sleeveEase: number; zipClosed: number; spacing: number; quilt: number }
export const BOMBER_DEFAULT: BomberParams = { ease: 15, bodyLen: 5.5, band: 6, cuff: 6.5, collar: 4.2, sleeveEase: 11, zipClosed: 0.5, spacing: 1.35, quilt: 4.4 };

type V3 = [number, number, number];
/** An arm's two-bone axis: the upper arm from the shoulder along d for ua metres, then the forearm along f. */
export interface ArmAxis { o: V3; d: V3; out: V3; el: V3; ua: number; f: V3; fout: V3 }
/** A point s metres down the arm and its ring frame (e1 outward/up, e2 = dir x e1 flipped to face forward). */
function armAt(ax: ArmAxis, s: number, r: number, th: number): V3 {
  const fore = s > ax.ua;
  const dir = fore ? ax.f : ax.d, e1 = fore ? ax.fout : ax.out;
  const base: V3 = fore ? [ax.el[0] + dir[0] * (s - ax.ua), ax.el[1] + dir[1] * (s - ax.ua), ax.el[2] + dir[2] * (s - ax.ua)] : [ax.o[0] + dir[0] * s, ax.o[1] + dir[1] * s, ax.o[2] + dir[2] * s];
  const e2: V3 = [dir[1] * e1[2] - dir[2] * e1[1], dir[2] * e1[0] - dir[0] * e1[2], dir[0] * e1[1] - dir[1] * e1[0]];
  const fw = e2[2] < 0 ? -1 : 1;
  const c = dcos(th), sn = dsin(th) * fw;
  return [base[0] + r * (c * e1[0] + sn * e2[0]), base[1] + r * (c * e1[1] + sn * e2[1]), base[2] + r * (c * e1[2] + sn * e2[2])];
}

/** The rest-pose garment frame both programs share. */
export interface FitFrame {
  /** Height of the high point shoulder (m), the torso wrap at the chest, the shoulder joints and arm axes. */
  hpsY: number; chest: Wrap; waist: Wrap; hip: Wrap;
  arm: { L: ArmAxis; R: ArmAxis };
  neck: { y: number; a: number; b: number; zc: number };
  waistY: number; hipY: number;
  /** Bust point height (m) and its distance from the centre front (m). */
  bustY: number; bustX: number;
}

/** A sleeve cap whose seam length matches the armhole plus its ease: the cap height is solved (bisection), the way a
 *  patternmaker walks the cap against the armhole. */
function capCurves(hb: number, ls: number, capH: number): { back: P2[]; front: P2[] } {
  const top = ls + capH;
  return {
    back: bez([-hb, ls], [-hb + 3.6, ls + 0.4], [-hb * 0.42, top], [0, top], 24),
    front: bez([0, top], [hb * 0.38, top], [hb - 3.2, ls + 0.2], [hb, ls], 24),
  };
}
export function solveCap(hb: number, armhole: number, ease: number): number {
  let lo = 2, hi = 24;
  for (let it = 0; it < 40; it++) {
    const mid = (lo + hi) / 2;
    const c = capCurves(hb, 0, mid);
    if (arcLength(c.front) < armhole + ease) lo = mid; else hi = mid;
  }
  return (lo + hi) / 2;
}

function sleeveSpec(name: string, side: "L" | "R", fit: FitFrame, fabric: FabricId, o: {
  wB: number; wH: number; capH: number; ls: number; nCap: number; nLen: number; nHem: number; quilt?: number; hemDepth?: number; capTop: number; radius: number; hemFinish: EdgeFinish;
}): PanelSpec {
  const hb = o.wB / 2, hh = o.wH / 2;
  const top = o.ls + o.capH;
  const cap = capCurves(hb, o.ls, o.capH);
  const ax = fit.arm[side];
  return {
    name, fabric, squish: 1, ...(o.quilt !== undefined ? { quilt: o.quilt } : {}), ...(o.hemDepth !== undefined ? { hemDepth: o.hemDepth } : {}),
    sides: {
      bottom: [{ name: "hem", n: o.nHem, pts: line([-hh, 0], [hh, 0]), finish: o.hemFinish }],
      top: [{ name: "capBack", n: o.nCap, pts: cap.back }, { name: "capFront", n: o.nCap, pts: cap.front }],
      left: [{ name: "under", n: o.nLen, pts: line([-hh, 0], [-hb, o.ls]) }],
      right: [{ name: "under", n: o.nLen, pts: line([hh, 0], [hb, o.ls]) }],
    },
    place: (x: number, y: number) => {
      const s = (top - y) / 100 - o.capTop;
      return armAt(ax, s, o.radius, x / 100 / o.radius);
    },
  };
}

/** A band ring (rib): x runs along the band, y across it (0 the sewn edge). Each sewn segment's share of the band is
 *  its opening's own length times the band's stretch ratio, so a band eases evenly round a front and a back. */
function bandSpec(name: string, fabric: FabricId, ratio: number, h: number, segs: { name: string; n: number; len: number }[], nv: number,
  place: (u: number, v: number) => [number, number, number], free: EdgeFinish, ends: EdgeFinish = "seam"): PanelSpec {
  const total = segs.reduce((s, g) => s + g.n, 0);
  const len = segs.reduce((s, g) => s + g.len, 0) * ratio;
  const bottom: Seg[] = [];
  let x0 = 0;
  for (const g of segs) { const x1 = x0 + g.len * ratio; bottom.push({ name: g.name, n: g.n, pts: line([x0, 0], [x1, 0]) }); x0 = x1; }
  return {
    name, fabric, squish: 0.35, rib: true,
    sides: {
      bottom,
      top: [{ name: "free", n: total, pts: line([0, h], [len, h]), finish: free }],
      left: [{ name: "end", n: nv, pts: line([0, 0], [0, h]), finish: ends }],
      right: [{ name: "end", n: nv, pts: line([len, 0], [len, h]), finish: ends }],
    },
    place: (x: number, y: number) => place(x / len, y / h),
  };
}

/** A bodice panel with the armholes on its side chains (side seam, then armhole), the shoulders and neck on top: every
 *  side is monotonic, so the Coons patch never folds. */
function bodicePanel(name: string, fabric: FabricId, d: BodiceDraft, front: boolean, ah: P2[], neck: P2[], side: (s: 1 | -1) => P2[],
  n: { side: number; ah: number; sh: number; neck: number }, place: PanelSpec["place"], extra: Partial<PanelSpec>, hemPts?: P2[]): PanelSpec {
  const shoulder = line([d.shX, d.L - d.shDrop], [d.neckX, d.L]);
  return {
    name, fabric, squish: 1, ...extra,
    sides: {
      bottom: [{ name: "hem", n: 2 * n.sh + n.neck, pts: hemPts ?? line([-d.qH, 0], [d.qH, 0]), finish: extra.hemDepth ? "hem" : "raw" }],
      left: [{ name: "side", n: n.side, pts: side(-1) }, { name: "armholeR", n: n.ah, pts: mirrorX(ah) }],
      right: [{ name: "side", n: n.side, pts: side(1) }, { name: "armholeL", n: n.ah, pts: ah }],
      top: [{ name: "shoulderR", n: n.sh, pts: mirrorX(shoulder) }, { name: "neck", n: n.neck, pts: neck }, { name: "shoulderL", n: n.sh, pts: rev(shoulder) }],
    },
    place,
  };
  void front;
}

/** The fitted crew-neck tee. */
export function teeProgram(m: BodyMeasurements, fit: FitFrame, p: TeeParams = TEE_DEFAULT): GarmentSpec {
  const h = p.spacing;
  const L = (fit.hpsY - fit.hipY) * 100 + p.lengthBelowHip;
  const d: BodiceDraft = {
    qUA: (m.bust + p.ease) / 4, qW: (m.waist + p.waistEase) / 4, qH: (m.hip + p.hipEase) / 4,
    L, yUA: L - (m.bust / 4.6), yW: L - (fit.hpsY - fit.waistY) * 100,
    shX: m.shoulderWidth / 2 - 0.4, shDrop: 5.2, neckX: m.neck / 6 + 1.4, neckDepth: 8.5,
  };
  const ahF = armhole(d, 1, true), ahB = armhole(d, 1, false);
  const nAh = countFor(ahF, h);
  const nSh = countFor(line([d.shX, d.L - d.shDrop], [d.neckX, d.L]), h);
  const nfront = neckCurve(d, d.neckDepth, -d.neckX, d.neckX), nback = neckCurve(d, 2.2, -d.neckX, d.neckX);
  const nNeck = countFor(nfront, h);
  const nSide = countFor(sideSeam(d, 1), h);
  const counts = { side: nSide, ah: nAh, sh: nSh, neck: nNeck };
  // full-bust adjustment: the front is drafted `dw` longer below the bust and a side bust dart takes it out again at
  // the side seam, so the front gains length over the bust only (the dart stops 2.5 cm short of the bust point)
  const dw = p.dart;
  const sideF = (s: 1 | -1): P2[] => { const c = smooth([[d.qH, -dw], [d.qW + (d.qH - d.qW) * 0.35, d.yW * 0.55], [d.qW, d.yW], [d.qUA, d.yUA]], 8); return s === 1 ? c : mirrorX(c); };
  const apexY = d.L - (fit.hpsY - fit.bustY) * 100 - 1.0, mouthY = d.yUA - 5.0;
  const mouthX = d.qW + (d.qUA - d.qW) * (mouthY - d.yW) / (d.yUA - d.yW);
  const darts = dw > 0 ? [1, -1].map((s) => ({ apex: [s * (fit.bustX * 100 + 2.5), apexY] as P2, mouth: [s * (mouthX + 0.6), mouthY] as P2, width: dw })) : [];
  const front = bodicePanel("front", "jersey", d, true, ahF, nfront, sideF, counts, torsoPlace(true, d.L, fit.hpsY, fit.chest, d.yUA), { hemDepth: 2.2, darts },
    line([-d.qH, -dw], [d.qH, -dw]));
  const back = bodicePanel("back", "jersey", d, false, ahB, nback, (s) => sideSeam(d, s), counts, torsoPlace(false, d.L, fit.hpsY, fit.chest, d.yUA), { hemDepth: 2.2 });
  const wB = m.bicep + 4.5;
  const ahLen = (arcLength(ahF) + arcLength(ahB)) / 2;
  const capH = solveCap(wB / 2, ahLen, 0.4);
  const sl = (side: "L" | "R") => sleeveSpec(`sleeve${side}`, side, fit, "jersey", {
    wB, wH: wB - 1.5, capH, ls: p.sleeveLen, nCap: nAh, nLen: countFor(line([0, 0], [0, p.sleeveLen]), h), nHem: 2 * nAh,
    hemDepth: 2.0, capTop: 0.035, radius: wB / 100 / 6.283185307179586 * 1.12, hemFinish: "hem",
  });
  const nb = fit.neck;
  const band = bandSpec("neckband", "rib", 0.9, p.neckBand, [{ name: "front", n: nNeck, len: arcLength(nfront) }, { name: "back", n: nNeck, len: arcLength(nback) }], 2,
    (u, v) => {
      // a ring round the neckline: u 0 the right neck point, then the front, the left neck point, the back
      const fr = arcLength(nfront) / (arcLength(nfront) + arcLength(nback));
      const phi = u < fr ? 3.141592653589793 * (1 - u / fr) : -3.141592653589793 * (u - fr) / (1 - fr);
      const R = 1.18, sn = dsin(phi);
      return [nb.a * R * dcos(phi), nb.y + 0.006 + v * p.neckBand / 100 - (sn > 0 ? 0.035 : 0.006) * sn, nb.zc + nb.b * R * sn];
    }, "fold");
  const seams: SeamSpec[] = [
    { a: { panel: "front", side: "left", seg: "side" }, b: { panel: "back", side: "left", seg: "side" } },
    { a: { panel: "front", side: "right", seg: "side" }, b: { panel: "back", side: "right", seg: "side" } },
    { a: { panel: "front", side: "top", seg: "shoulderR" }, b: { panel: "back", side: "top", seg: "shoulderR" } },
    { a: { panel: "front", side: "top", seg: "shoulderL" }, b: { panel: "back", side: "top", seg: "shoulderL" } },
    // armholes run underarm -> shoulder (bottom to top) on both sides; the caps run back underarm -> top -> front underarm
    { a: { panel: "front", side: "left", seg: "armholeR" }, b: { panel: "sleeveR", side: "top", seg: "capFront", reverse: true } },
    { a: { panel: "back", side: "left", seg: "armholeR" }, b: { panel: "sleeveR", side: "top", seg: "capBack" } },
    { a: { panel: "front", side: "right", seg: "armholeL" }, b: { panel: "sleeveL", side: "top", seg: "capFront", reverse: true } },
    { a: { panel: "back", side: "right", seg: "armholeL" }, b: { panel: "sleeveL", side: "top", seg: "capBack" } },
    { a: { panel: "sleeveL", side: "left", seg: "under" }, b: { panel: "sleeveL", side: "right", seg: "under" } },
    { a: { panel: "sleeveR", side: "left", seg: "under" }, b: { panel: "sleeveR", side: "right", seg: "under" } },
    { a: { panel: "neckband", side: "bottom", seg: "front" }, b: { panel: "front", side: "top", seg: "neck" } },
    { a: { panel: "neckband", side: "bottom", seg: "back" }, b: { panel: "back", side: "top", seg: "neck", reverse: true } },
    { a: { panel: "neckband", side: "left", seg: "end" }, b: { panel: "neckband", side: "right", seg: "end" } },
  ];
  return { name: "tee", layer: 0, panels: [front, back, sl("L"), sl("R"), band], seams };
}

/** The cropped bomber: two fronts on a zip, a back, long one-piece sleeves with rib cuffs, a rib hem band and collar. */
export function bomberProgram(m: BodyMeasurements, fit: FitFrame, p: BomberParams = BOMBER_DEFAULT): GarmentSpec {
  const h = p.spacing;
  const L = (fit.hpsY - fit.waistY) * 100 + p.bodyLen;
  const q = (m.bust + p.ease) / 4;
  const d: BodiceDraft = {
    qUA: q, qW: q, qH: q - 0.8, L, yUA: L - (m.bust / 4.0 + 1.5), yW: L * 0.5,
    shX: m.shoulderWidth / 2 + 2.2, shDrop: 5.4, neckX: m.neck / 6 + 2.6, neckDepth: 9.5,
  };
  const ahF = armhole(d, 1, true), ahB = armhole(d, 1, false);
  const nAh = countFor(ahF, h);
  const shoulder = line([d.shX, d.L - d.shDrop], [d.neckX, d.L]);
  const nSh = countFor(shoulder, h);
  const zip = 0.5;
  const nbk = neckCurve(d, 2.6, -d.neckX, d.neckX);
  const nNeckB = countFor(nbk, h);
  const nfR = neckCurve(d, d.neckDepth, -d.neckX, -zip), nfL = neckCurve(d, d.neckDepth, zip, d.neckX);
  const nNeckF = countFor(nfL, h);
  const side = (s: 1 | -1) => (s === 1 ? line([d.qH, 0], [d.qUA, d.yUA]) : line([-d.qH, 0], [-d.qUA, d.yUA]));
  const nSide = countFor(side(1), h);
  const topBack = 2 * nSh + nNeckB;
  const shR = mirrorX(shoulder);
  const cf = (s: 1 | -1) => line([s * zip, 0], [s * zip, d.L - d.neckDepth]);
  const nCF = countFor(cf(1), h);
  // a front's right (or left) side is the CF edge; its side seam is on the other side. The Coons patch needs equal
  // counts on opposite sides: the CF edge is longer than the side seam + armhole start, so the side seam's chain
  // includes nothing else; the counts are matched by resampling the side seam to the CF's count.
  const back = bodicePanel("back", "satin", d, false, ahB, nbk, side, { side: nSide, ah: nAh, sh: nSh, neck: nNeckB },
    torsoPlace(false, d.L, fit.hpsY, { ...fit.chest, a: fit.chest.a + 0.018, b: fit.chest.b + 0.02 }, d.yUA), { quilt: p.quilt });
  // fronts: the side seam is a chain [side seam, armhole] on the outer side so both vertical sides reach the top
  const frontR: PanelSpec = {
    name: "frontR", fabric: "satin", squish: 1, quilt: p.quilt,
    sides: {
      bottom: [{ name: "hem", n: nSh + nNeckF, pts: line([-d.qH, 0], [-zip, 0]) }],
      left: [{ name: "side", n: nSide, pts: side(-1) }, { name: "armholeR", n: nAh, pts: rev(mirrorX(rev(ahF))).reverse().reverse() }],
      right: [{ name: "cf", n: nCF, pts: cf(-1), finish: "zip" }],
      top: [{ name: "shoulderR", n: nSh, pts: shR }, { name: "neck", n: nNeckF, pts: nfR }],
    },
    place: torsoPlace(true, d.L, fit.hpsY, { ...fit.chest, a: fit.chest.a + 0.018, b: fit.chest.b + 0.026 }, d.yUA),
  };
  const frontL: PanelSpec = {
    name: "frontL", fabric: "satin", squish: 1, quilt: p.quilt,
    sides: {
      bottom: [{ name: "hem", n: nSh + nNeckF, pts: line([zip, 0], [d.qH, 0]) }],
      left: [{ name: "cf", n: nCF, pts: cf(1), finish: "zip" }],
      right: [{ name: "side", n: nSide, pts: side(1) }, { name: "armholeL", n: nAh, pts: ahF }],
      top: [{ name: "neck", n: nNeckF, pts: nfL }, { name: "shoulderL", n: nSh, pts: rev(shoulder) }],
    },
    place: torsoPlace(true, d.L, fit.hpsY, { ...fit.chest, a: fit.chest.a + 0.018, b: fit.chest.b + 0.026 }, d.yUA),
  };
  // the right front's outer side runs bottom -> top: side seam then the armhole from the underarm up to the shoulder
  (frontR.sides.left as Seg[])[1] = { name: "armholeR", n: nAh, pts: mirrorX(ahF) };
  // opposite sides need equal counts: left = nSide + nAh vs right = nCF; re-split the CF to match
  const nV = nSide + nAh;
  (frontR.sides.right as Seg[])[0] = { name: "cf", n: nV, pts: cf(-1), finish: "zip" };
  (frontL.sides.left as Seg[])[0] = { name: "cf", n: nV, pts: cf(1), finish: "zip" };

  const armLen = (m.upperArm + m.forearm) * 100;
  const sleeveLen = armLen + 0.5 - p.cuff;
  const wB = m.bicep + p.sleeveEase, wH = m.wrist + 12;
  const capH = solveCap(wB / 2, (arcLength(ahF) + arcLength(ahB)) / 2, 0.8);
  const ls = sleeveLen - capH;
  const nLen = countFor(line([0, 0], [0, ls]), h);
  const sl = (s: "L" | "R") => sleeveSpec(`sleeve${s}`, s, fit, "satin", {
    wB, wH, capH, ls, nCap: nAh, nLen, nHem: 2 * nAh, quilt: p.quilt, capTop: 0.045, radius: wB / 100 / 6.283185307179586 * 1.1, hemFinish: "seam",
  });
  // rib bands
  const TAU = 6.283185307179586;
  const nHemF = nSh + nNeckF;
  const hw = fit.waist;
  const hemBand = bandSpec("hemband", "rib", 0.84, p.band, [{ name: "frontR", n: nHemF, len: d.qH - zip }, { name: "back", n: topBack, len: 2 * d.qH }, { name: "frontL", n: nHemF, len: d.qH - zip }], 4,
    (u, v) => {
      const phi = -TAU * (0.004 + u * 0.992);
      const yTop = fit.hpsY - L / 100;
      return [(hw.a + 0.03) * dsin(phi), yTop - v * p.band / 100 - 0.004, hw.zc + (hw.b + 0.035) * dcos(phi)];
    }, "fold", "zip");
  const cuff = (s: "L" | "R") => {
    const ax = fit.arm[s];
    const r = (m.wrist + 4) / 100 / TAU;
    const s0 = (sleeveLen) / 100 - 0.045;
    return bandSpec(`cuff${s}`, "rib", (m.wrist + 3.5) / wH, p.cuff, [{ name: "hem", n: 2 * nAh, len: wH }], 4, (u, v) => {
      return armAt(ax, s0 + v * p.cuff / 100, r, (u - 0.5) * TAU);
    }, "fold");
  };
  const nk = fit.neck;
  const collar = bandSpec("collar", "rib", 0.93, p.collar, [{ name: "frontR", n: nNeckF, len: arcLength(nfR) }, { name: "back", n: nNeckB, len: arcLength(nbk) }, { name: "frontL", n: nNeckF, len: arcLength(nfL) }], 4,
    (u, v) => {
      // piecewise by the opening's own lengths: the right front to the right neck point (-90deg), the back, the left front
      const lR = arcLength(nfR), lB = arcLength(nbk), lT = lR + lB + arcLength(nfL);
      const a = lR / lT, b = (lR + lB) / lT, P = 3.141592653589793, e = 0.12;
      const phi = u < a ? -(e + (P / 2 - e) * u / a) : u < b ? -(P / 2 + P * (u - a) / (b - a)) : -(1.5 * P + (P / 2 - e) * (u - b) / (1 - b));
      // a stand that rolls: it leaves the neckline close round the neck base and leans out as it rises
      const R = 1.2 + 0.2 * v;
      const front = dcos(phi);
      return [nk.a * R * dsin(phi), nk.y + 0.002 - (front > 0 ? 0.055 * front * front : 0.004) + v * p.collar / 100 * 0.7, nk.zc + nk.b * R * 1.08 * dcos(phi)];
    }, "fold", "zip");
  const seams: SeamSpec[] = [
    { a: { panel: "frontR", side: "left", seg: "side" }, b: { panel: "back", side: "left", seg: "side" } },
    { a: { panel: "frontL", side: "right", seg: "side" }, b: { panel: "back", side: "right", seg: "side" } },
    { a: { panel: "frontR", side: "top", seg: "shoulderR" }, b: { panel: "back", side: "top", seg: "shoulderR" } },
    { a: { panel: "frontL", side: "top", seg: "shoulderL" }, b: { panel: "back", side: "top", seg: "shoulderL" } },
    // frontR's armhole runs underarm -> shoulder (bottom -> top); frontL's too
    { a: { panel: "frontR", side: "left", seg: "armholeR" }, b: { panel: "sleeveR", side: "top", seg: "capFront", reverse: true } },
    { a: { panel: "back", side: "left", seg: "armholeR" }, b: { panel: "sleeveR", side: "top", seg: "capBack" } },
    { a: { panel: "frontL", side: "right", seg: "armholeL" }, b: { panel: "sleeveL", side: "top", seg: "capFront", reverse: true } },
    { a: { panel: "back", side: "right", seg: "armholeL" }, b: { panel: "sleeveL", side: "top", seg: "capBack" } },
    { a: { panel: "sleeveL", side: "left", seg: "under" }, b: { panel: "sleeveL", side: "right", seg: "under" } },
    { a: { panel: "sleeveR", side: "left", seg: "under" }, b: { panel: "sleeveR", side: "right", seg: "under" } },
    // the zip: closed from the hem up to zipClosed of the front's height, tape 1 cm
    { a: { panel: "frontR", side: "right", seg: "cf" }, b: { panel: "frontL", side: "left", seg: "cf" }, gap: 0.009, upTo: p.zipClosed },
    // rib bands
    { a: { panel: "hemband", side: "bottom", seg: "frontR" }, b: { panel: "frontR", side: "bottom", seg: "hem", reverse: true } },
    { a: { panel: "hemband", side: "bottom", seg: "back" }, b: { panel: "back", side: "bottom", seg: "hem" } },
    { a: { panel: "hemband", side: "bottom", seg: "frontL", reverse: true }, b: { panel: "frontL", side: "bottom", seg: "hem" } },
    { a: { panel: "hemband", side: "left", seg: "end" }, b: { panel: "hemband", side: "right", seg: "end" }, gap: 0.009 },
    { a: { panel: "cuffL", side: "bottom", seg: "hem" }, b: { panel: "sleeveL", side: "bottom", seg: "hem" } },
    { a: { panel: "cuffL", side: "left", seg: "end" }, b: { panel: "cuffL", side: "right", seg: "end" } },
    { a: { panel: "cuffR", side: "bottom", seg: "hem" }, b: { panel: "sleeveR", side: "bottom", seg: "hem" } },
    { a: { panel: "cuffR", side: "left", seg: "end" }, b: { panel: "cuffR", side: "right", seg: "end" } },
    { a: { panel: "collar", side: "bottom", seg: "frontR" }, b: { panel: "frontR", side: "top", seg: "neck", reverse: true } },
    { a: { panel: "collar", side: "bottom", seg: "back" }, b: { panel: "back", side: "top", seg: "neck" } },
    { a: { panel: "collar", side: "bottom", seg: "frontL" }, b: { panel: "frontL", side: "top", seg: "neck", reverse: true } },
  ];
  return { name: "bomber", layer: 1, panels: [back, frontR, frontL, sl("L"), sl("R"), hemBand, cuff("L"), cuff("R"), collar], seams };
}
