// [tattoo] Body charts and placement regions. A chart is a local parameterisation of one body surface with physical
// extents (mm): `v` runs along the part (0 at its proximal / upper end), `u` across it: for a cylinder chart the arc
// length round the limb at the local circumference (u = 0 the outer / dorsal line, the seam at u = +-C/2 on the inner
// line), for a plane chart the lateral distance from its centre line. Sizes come from the proportion record (§8 segment
// lengths) and circumferences from the ANSUR II rows below, or, better, from the renderer's own measured mesh
// (measuredCharts), which is the real surface. A region is a named zone on a chart where tattoos are placed.
import type { ProportionRecord } from "../../proportion.ts";

export type ChartId = "upper-arm" | "forearm" | "hand" | "neck" | "ear" | "torso-front" | "torso-back" | "ribs" | "thigh" | "calf" | "foot";
export type Side = "L" | "R" | "C";
export type ChartKind = "cylinder" | "plane";

export interface Crease {
  readonly name: string;
  /** the band along v (mm) where the skin folds at a joint */
  readonly v0: number;
  readonly v1: number;
}
export interface Chart {
  readonly id: ChartId;
  readonly side: Side;
  readonly kind: ChartKind;
  /** along the part, mm */
  readonly length: number;
  /** cylinder: circumference (mm) sampled evenly along v (>= 2 samples); plane: width (mm) sampled the same way */
  readonly across: readonly number[];
  readonly creases: readonly Crease[];
  /** where the numbers came from: "measured" (the renderer's mesh) or "proportion" (record + ANSUR circumferences) */
  readonly source: "measured" | "proportion";
}

/** Width across (circumference or plane width, mm) at v. */
export function acrossAt(c: Chart, v: number): number {
  const a = c.across, n = a.length - 1;
  const t = Math.max(0, Math.min(1, v / Math.max(1e-9, c.length))) * n, i = Math.min(n - 1, Math.floor(t));
  return a[i]! + (a[i + 1]! - a[i]!) * (t - i);
}

// ---------------------------------------------------------------- ANSUR II circumferences (mm: P5 / P50 / P95)

const ANSUR = "ergoassessment.cam ANSUR II data explorer, \"All 134 ANSUR II measurements\" table (https://ergoassessment.cam/ansur-2-data-explorer/, read 2026-12-05)";
export interface CircRow { readonly id: string; readonly label: string; readonly f: readonly [number, number, number]; readonly m: readonly [number, number, number]; readonly verified: string }
export const CIRCUMFERENCES: readonly CircRow[] = [
  { id: "forearmFlexed", label: "forearm circumference, flexed", f: [235, 263, 296], m: [275, 310, 348], verified: `${ANSUR}, row "Forearm circumference, flexed"` },
  { id: "bicepsFlexed", label: "flexed biceps circumference", f: [259, 304, 360], m: [303, 357, 418], verified: `${ANSUR}, row "Flexed biceps circumference"` },
  { id: "wrist", label: "wrist circumference", f: [142, 154, 168], m: [162, 176, 191], verified: `${ANSUR}, row "Wrist circumference"` },
  { id: "calf", label: "calf circumference", f: [328, 372, 423], m: [346, 392, 443], verified: `${ANSUR}, row "Calf circumference"` },
  { id: "neck", label: "neck circumference", f: [302, 328, 363], m: [360, 395, 443], verified: `${ANSUR}, row "Neck circumference"` },
  { id: "neckBase", label: "neck base circumference", f: [340, 370, 405], m: [395, 433, 479], verified: `${ANSUR}, row "Neck base circumference"` },
  { id: "chest", label: "chest circumference", f: [824, 940, 1094], m: [922, 1056, 1207], verified: `${ANSUR}, row "Chest circumference"` },
  { id: "ankle", label: "ankle circumference (narrowest)", f: [193, 215, 242], m: [206, 228, 254], verified: `${ANSUR}, row "Ankle circumference"` },
  { id: "handBreadth", label: "hand breadth", f: [72, 78, 85], m: [81, 88, 96], verified: `${ANSUR}, row "Hand width (HAND BREADTH)"` },
  { id: "thigh", label: "thigh circumference", f: [527, 613, 711], m: [532, 624, 723], verified: `${ANSUR}, row "Thigh circumference"` },
];
const circ = (id: string, sex: "f" | "m", scale: number): number => { const r = CIRCUMFERENCES.find((c) => c.id === id)!; return r[sex][1] * scale; };

/**
 * Shape factors along each limb (derived, unverified as profiles: a flexed circumference is the part's maximum, the
 * relaxed limb ~0.93 of it; the profile's other samples are studio estimates of where the muscle belly sits).
 */
export const PROFILE_NOTE = "derived: relaxed = 0.93 x the ANSUR flexed maximum; along-limb profiles are unverified studio estimates";

export interface BodyMeasures {
  readonly sex: "f" | "m";
  /** metres; the proportion record's seg (upperArm, forearm, hand, neck, thigh, shank, biacromial, hipToAcromion, stature) */
  readonly seg: Readonly<Record<string, number>>;
}
export const measuresOf = (rec: ProportionRecord): BodyMeasures => ({ sex: rec.sex === "male" ? "m" : "f", seg: rec.seg });

/** Charts from the proportion record (when the renderer has not measured its mesh). Every chart scales with stature. */
export function proportionCharts(b: BodyMeasures): Chart[] {
  const s = b.seg, sx = b.sex;
  const H = (s.stature ?? (sx === "f" ? 1.6285 : 1.7564)) / (sx === "f" ? 1.6285 : 1.7564);   // circumferences scale ~ with stature
  const mm = (k: string, d: number) => (s[k] ?? d) * 1000;
  const ua = mm("upperArm", sx === "f" ? 0.311 : 0.338), fa = mm("forearm", sx === "f" ? 0.24 : 0.262), hand = mm("hand", sx === "f" ? 0.18 : 0.193);
  const neck = mm("neck", 0.085), thigh = mm("thigh", 0.407), shank = mm("shank", 0.374), bi = mm("biacromial", sx === "f" ? 0.365 : 0.41), trunk = mm("hipToAcromion", 0.49);
  const B = circ("bicepsFlexed", sx, H) * 0.93, F = circ("forearmFlexed", sx, H) * 0.93, W = circ("wrist", sx, H);
  const out: Chart[] = [];
  for (const side of ["L", "R"] as const) {
    out.push({ id: "upper-arm", side, kind: "cylinder", length: ua, across: [B * 1.08, B * 1.02, B, B * 0.94, B * 0.86], creases: [{ name: "armpit", v0: 0, v1: ua * 0.12 }, { name: "elbow", v0: ua - 22, v1: ua }], source: "proportion" });
    out.push({ id: "forearm", side, kind: "cylinder", length: fa, across: [F * 0.97, F, F * 0.9, F * 0.76, W * 1.02], creases: [{ name: "elbow", v0: 0, v1: 22 }, { name: "wrist", v0: fa - 12, v1: fa }], source: "proportion" });
    out.push({ id: "hand", side, kind: "plane", length: hand * 0.48, across: [circ("handBreadth", sx, H) * 0.9, circ("handBreadth", sx, H)], creases: [{ name: "wrist", v0: 0, v1: 8 }, { name: "knuckles", v0: hand * 0.48 - 8, v1: hand * 0.48 }], source: "proportion" });
    out.push({ id: "thigh", side, kind: "cylinder", length: thigh, across: [circ("thigh", sx, H), circ("thigh", sx, H) * 0.86, circ("thigh", sx, H) * 0.7], creases: [{ name: "hip", v0: 0, v1: 30 }, { name: "knee", v0: thigh - 40, v1: thigh }], source: "proportion" });
    out.push({ id: "calf", side, kind: "cylinder", length: shank, across: [circ("calf", sx, H) * 0.92, circ("calf", sx, H), circ("calf", sx, H) * 0.82, circ("ankle", sx, H) * 1.05], creases: [{ name: "knee", v0: 0, v1: 35 }, { name: "ankle", v0: shank - 25, v1: shank }], source: "proportion" });
    out.push({ id: "foot", side, kind: "plane", length: 70 * H, across: [60 * H, 72 * H], creases: [{ name: "ankle", v0: 0, v1: 10 }], source: "proportion" });
    out.push({ id: "ear", side, kind: "plane", length: 42 * H, across: [20 * H, 22 * H], creases: [], source: "proportion" });
    out.push({ id: "ribs", side, kind: "plane", length: trunk * 0.46, across: [130 * H, 150 * H, 120 * H], creases: [], source: "proportion" });
  }
  out.push({ id: "neck", side: "C", kind: "cylinder", length: neck, across: [circ("neck", sx, H), circ("neckBase", sx, H)], creases: [], source: "proportion" });
  out.push({ id: "torso-front", side: "C", kind: "plane", length: trunk * 0.62, across: [bi * 1.05, bi * 0.98, bi * 0.86], creases: [], source: "proportion" });
  out.push({ id: "torso-back", side: "C", kind: "plane", length: trunk * 0.95, across: [bi * 1.05, bi, bi * 0.88, bi * 0.84], creases: [], source: "proportion" });
  return out;
}
/** The renderer's measured charts replace the proportion charts they match (same id and side). */
export function mergeCharts(base: readonly Chart[], measured: readonly Chart[]): Chart[] {
  return base.map((c) => measured.find((m) => m.id === c.id && m.side === c.side) ?? c);
}
export const chartOf = (charts: readonly Chart[], id: ChartId, side: Side): Chart | undefined => charts.find((c) => c.id === id && c.side === side);

// ---------------------------------------------------------------- regions (placement zones)

export type RegionId =
  | "forearm-outer" | "forearm-inner" | "wrist" | "forearm-sleeve" | "upper-arm-outer" | "upper-arm-inner" | "shoulder" | "upper-sleeve" | "arm-band"
  | "hand" | "neck-side" | "nape" | "behind-ear" | "collarbone" | "chest" | "sternum" | "ribs" | "upper-back" | "shoulder-blade" | "lower-back"
  | "thigh" | "calf" | "ankle";
export interface Region {
  readonly id: RegionId;
  readonly chart: ChartId;
  /** sided regions draw L or R; centre regions (neck, torso) use side C (u picks the side for e.g. neck-side) */
  readonly sided: boolean;
  /** the zone along v and across u, as fractions (v of the chart's length; u of the local width / circumference,
   *  0 the outer line, +-0.5 the seam); `uWrap`: the zone is the whole circumference (a band or a sleeve) */
  readonly v: readonly [number, number];
  readonly u: readonly [number, number];
  readonly uWrap?: boolean;
  /** pieces here run along the part (rotate script / long designs to the limb's axis) */
  readonly alongAxis: boolean;
  /** a sleeve composition: covers the zone and is allowed to cross its creases */
  readonly sleeve?: boolean;
  /** seen in daily life (the far tier keeps it), or usually under clothes */
  readonly vis: "exposed" | "sometimes" | "covered";
  readonly description: string;
}
export const REGIONS: readonly Region[] = [
  { id: "forearm-outer", chart: "forearm", sided: true, v: [0.12, 0.9], u: [-0.22, 0.22], alongAxis: true, vis: "exposed", description: "the outer (dorsal) forearm, between elbow and wrist" },
  { id: "forearm-inner", chart: "forearm", sided: true, v: [0.12, 0.88], u: [0.3, 0.7], alongAxis: true, vis: "exposed", description: "the inner (palm-side) forearm; script runs along it" },
  { id: "wrist", chart: "forearm", sided: true, v: [0.72, 0.93], u: [0.32, 0.68], alongAxis: false, vis: "exposed", description: "the inner wrist just above the crease: small pieces" },
  { id: "forearm-sleeve", chart: "forearm", sided: true, v: [0.02, 0.97], u: [-0.5, 0.5], uWrap: true, alongAxis: true, sleeve: true, vis: "exposed", description: "a half sleeve, elbow to wrist, all round" },
  { id: "upper-arm-outer", chart: "upper-arm", sided: true, v: [0.15, 0.88], u: [-0.25, 0.25], alongAxis: true, vis: "sometimes", description: "the outer upper arm (biceps / triceps side)" },
  { id: "upper-arm-inner", chart: "upper-arm", sided: true, v: [0.2, 0.85], u: [0.32, 0.68], alongAxis: true, vis: "covered", description: "the inner upper arm" },
  { id: "shoulder", chart: "upper-arm", sided: true, v: [0.0, 0.42], u: [-0.3, 0.3], alongAxis: false, vis: "sometimes", description: "the shoulder cap over the deltoid" },
  { id: "upper-sleeve", chart: "upper-arm", sided: true, v: [0.0, 0.97], u: [-0.5, 0.5], uWrap: true, alongAxis: true, sleeve: true, vis: "sometimes", description: "an upper half sleeve, shoulder to elbow, all round" },
  { id: "arm-band", chart: "upper-arm", sided: true, v: [0.4, 0.75], u: [-0.5, 0.5], uWrap: true, alongAxis: false, vis: "sometimes", description: "a band round the upper arm" },
  { id: "hand", chart: "hand", sided: true, v: [0.15, 0.85], u: [-0.42, 0.42], alongAxis: false, vis: "exposed", description: "the back of the hand" },
  { id: "neck-side", chart: "neck", sided: true, v: [0.1, 0.9], u: [0.15, 0.35], alongAxis: false, vis: "exposed", description: "the side of the neck" },
  { id: "nape", chart: "neck", sided: false, v: [0.3, 1.0], u: [0.4, 0.6], alongAxis: false, vis: "sometimes", description: "the nape, below the hairline" },
  { id: "behind-ear", chart: "ear", sided: true, v: [0.05, 0.95], u: [-0.45, 0.45], alongAxis: true, vis: "sometimes", description: "the skin behind the ear: tiny pieces" },
  { id: "collarbone", chart: "torso-front", sided: true, v: [0.02, 0.16], u: [0.12, 0.42], alongAxis: false, vis: "sometimes", description: "along a collarbone: script or a fine-line sprig" },
  { id: "chest", chart: "torso-front", sided: true, v: [0.12, 0.5], u: [0.06, 0.44], alongAxis: false, vis: "covered", description: "one side of the chest (pec)" },
  { id: "sternum", chart: "torso-front", sided: false, v: [0.3, 0.7], u: [-0.12, 0.12], alongAxis: true, vis: "covered", description: "the sternum, between the breasts / pecs" },
  { id: "ribs", chart: "ribs", sided: true, v: [0.1, 0.9], u: [-0.42, 0.42], alongAxis: true, vis: "covered", description: "the ribs on the side" },
  { id: "upper-back", chart: "torso-back", sided: false, v: [0.04, 0.4], u: [-0.42, 0.42], alongAxis: false, vis: "covered", description: "across the upper back" },
  { id: "shoulder-blade", chart: "torso-back", sided: true, v: [0.08, 0.45], u: [0.1, 0.45], alongAxis: false, vis: "covered", description: "over one shoulder blade" },
  { id: "lower-back", chart: "torso-back", sided: false, v: [0.78, 0.98], u: [-0.42, 0.42], alongAxis: false, vis: "covered", description: "the lower back" },
  { id: "thigh", chart: "thigh", sided: true, v: [0.15, 0.82], u: [-0.3, 0.3], alongAxis: true, vis: "covered", description: "the front / outer thigh" },
  { id: "calf", chart: "calf", sided: true, v: [0.12, 0.8], u: [-0.3, 0.3], alongAxis: true, vis: "sometimes", description: "the outer calf" },
  { id: "ankle", chart: "calf", sided: true, v: [0.8, 0.92], u: [0.1, 0.4], alongAxis: false, vis: "sometimes", description: "just above the ankle bone" },
];
export const REGION_IDS = REGIONS.map((r) => r.id);
export const regionOf = (id: RegionId): Region => REGIONS.find((r) => r.id === id)!;

/** A region's usable extent on a chart (mm): along v, and across u at the zone's middle. */
export function regionExtent(r: Region, c: Chart): { along: number; across: number; vMid: number } {
  const v0 = r.v[0] * c.length, v1 = r.v[1] * c.length, vMid = (v0 + v1) / 2;
  const A = acrossAt(c, vMid);
  return { along: v1 - v0, across: (r.u[1] - r.u[0]) * A, vMid };
}
