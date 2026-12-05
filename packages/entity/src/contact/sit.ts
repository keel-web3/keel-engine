// P4 `sit` (pairing/recipes/P4-SIT.md, approved 2026-12-05), steps S1-S3: a body resting on any seatable surface,
// solved from the surface's classes and the body's measured patches and mass, never from hand-typed hip heights.
//
//   S1  supportField (the support derive op over a type's own triangles), the foam and tissue load curves
//       (keel/surface-classes 1.3.0 foam / halfPressure / ifdScale), the sitting body (keel/sit-body) with its mass
//       from the proportion record (record.seg.mass) or, until a record carries it, bodyMassEstimate (one function).
//   S2  sitSolve on any support: contact (rest, not float), static equilibrium (vertical force, the seat body's moment
//       about the hip axis, each thigh's moment about its hip, the back's share), friction (slides, with its margin),
//       feet (a floor within reach, a fixed pedal by two-bone reach, or free).
//   S3  compression by load: foam (IFD curve) and tissue in series, the pair law's allowance as a red residual.
//
// The solve is statics in the seat's sagittal plane (forward u along the sit.support axis, up y), one pelvis+trunk body
// and two thighs pinned at the hip axis (a pin carries no moment, so each body's moment balance about the hip axis is
// its own equation). It is a damped Newton with a central-difference Jacobian, a fixed iteration count and order, and
// only plain arithmetic and core dmath: the same inputs give the same bytes everywhere (P0 rules).
//
// Every expectation it makes of the contact is an obligation on the `sit:<surface>` ActionContract it emits, which the
// runtime resolver and the offline checker read (collision contract); its residuals are the same checks offline.

import { datan, datan2, dcos, dhypot, dsin } from "@keel-engine/core";
import { SIT_BODY, SIT_BODY_1, encode, sha256, toHex } from "@keel-engine/codec";
import { ContactFreezeError, type ClassId, type Foam, type FrozenClassTable, type ResolvedClass, type ResolvedLaw } from "./classes.ts";
import { classFieldRefs, defineAction, type ActionContract, type ContactObligation } from "./collision.ts";
import { selects, type ContactGeometry, type Selector } from "./types.ts";
import { SURFACE_CLASSES } from "./table.ts";

export type V3 = readonly [number, number, number];
const bad = (why: string): never => { throw new ContactFreezeError(why); };
const DEG = 180 / 3.141592653589793;
/** Standard gravity, m/s². */
export const G = 9.80665;

/* ================================================================== S1: load curves (foam, tissue) */

/** ASTM D3574 indenter area (323 cm², the 50 in² foot): IFD is measured on it. */
export const IFD_INDENTER = .0323;
/** Past every curve: a stiff floor so compression stays invertible (1 MPa per mm). */
const K_HARD = 1e9;

/**
 * Foam strain under a pressure (Pa): linear to 25 % at IFD25, linear to 65 % at IFD65 = sag x IFD25, then densifying
 * toward 80 % (a saturating rational, no transcendental). `scale` is the pair law's ifdScale (a firmer car seat).
 */
export function foamStrain(p: number, foam: Foam, scale = 1): number {
  if (!(p > 0)) return 0;
  const s25 = foam.ifd25 * scale / IFD_INDENTER, s65 = foam.sag * s25;
  if (p <= s25) return .25 * p / s25;
  if (p <= s65) return .25 + .40 * (p - s25) / (s65 - s25);
  const x = p - s65;
  return .65 + .15 * x / (x + s65);
}
/** Foam compression (m) at a pressure: strain x depth; a class without foam does not compress here. */
export const foamCompression = (p: number, cls: Pick<ResolvedClass, "foam">, scale = 1) => cls.foam ? foamStrain(p, cls.foam, scale) * cls.foam.depth : 0;
/** Tissue / padding compression (m): compress x p / (p + halfPressure), saturating at the class's give. */
export const tissueCompression = (p: number, cls: Pick<ResolvedClass, "compress" | "halfPressure">) => p > 0 ? cls.compress * p / (p + cls.halfPressure) : 0;

/** The body side's give at a pressure: its own class, plus the skin under it when it is a garment. */
function bodyGive(p: number, body: ResolvedClass, skin: ResolvedClass | undefined): number {
  // A garment over the region's tissue; bare skin is the region's tissue (skin.glute under the ischia, ...).
  if (body.kind === "cloth") return tissueCompression(p, body) + (skin ? tissueCompression(p, skin) : 0);
  return tissueCompression(p, body.kind === "skin" && skin ? skin : body);
}
/** Total compression (m) of a body patch on a support at a pressure (Pa): foam and tissue in series, then the floor. */
export function seriesCompression(p: number, body: ResolvedClass, support: ResolvedClass, scale = 1, skin?: ResolvedClass): number {
  return p > 0 ? foamCompression(p, support, scale) + bodyGive(p, body, skin) + p / K_HARD : 0;
}
/** The pressure (Pa) that compresses a patch by `depth` (m): bisection, 64 fixed steps (monotone, deterministic). */
export function pressureFor(depth: number, body: ResolvedClass, support: ResolvedClass, scale = 1, skin?: ResolvedClass): number {
  if (!(depth > 0)) return 0;
  let lo = 0, hi = 1e8;
  for (let i = 0; i < 64; i++) { const mid = (lo + hi) / 2; if (seriesCompression(mid, body, support, scale, skin) < depth) lo = mid; else hi = mid; }
  return (lo + hi) / 2;
}

/* ================================================================== S1: supports */

/** A surface a body can rest on: its class and its height under a world (x, z) (NaN off the surface). */
export interface SitSupport {
  readonly class: ClassId;
  height(x: number, z: number): number;
}
/** A plane through `point` with `normal` (pointing out of the surface), optionally bounded to |offset| <= halfExtent along x / z. */
export function planeSupport(o: { readonly point: V3; readonly normal: V3; readonly class: ClassId; readonly halfExtent?: readonly [number, number] }): SitSupport {
  const [px, py, pz] = o.point, [nx, ny, nz] = o.normal;
  if (!(ny > 1e-6)) bad(`planeSupport: the normal must point up (got ${o.normal.join(", ")})`);
  return { class: o.class, height(x, z) {
    if (o.halfExtent && (Math.abs(x - px) > o.halfExtent[0] || Math.abs(z - pz) > o.halfExtent[1])) return NaN;
    return py - (nx * (x - px) + nz * (z - pz)) / ny;
  } };
}

/** The support derive op's output: the top surface of a selection of the type's own triangles, as a height grid. */
export interface SupportField extends SitSupport {
  readonly origin: readonly [number, number];   // world x, z of cell (0, 0)'s centre
  readonly cell: number;
  readonly nx: number; readonly nz: number;
  /** Row-major (z, then x): heights of up-facing triangles, the highest per cell; NaN where none. */
  readonly heights: Float64Array;
}
/**
 * The support derive op (S1): rasterise the up-facing triangles a selector picks from a type's geometry onto a grid
 * (`cell`, default 1 cm), keeping the highest surface per cell centre. Heights read bilinearly; a cell with no surface
 * falls back to its nearest neighbours in the 2x2; outside, NaN.
 */
export function supportField(geometry: ContactGeometry, from: Selector, o: { readonly class: ClassId; readonly cell?: number }): SupportField {
  const cell = o.cell ?? .01;
  const tris: number[] = [];
  for (const name of Object.keys(geometry).sort()) {
    const part = geometry[name]!;
    if (!selects(from, { kind: "part", name, part })) continue;
    const T = part.triangles;
    for (let t = 0; t + 8 < T.length; t += 9) {
      const ux = T[t + 3]! - T[t]!, uy = T[t + 4]! - T[t + 1]!, uz = T[t + 5]! - T[t + 2]!, vx = T[t + 6]! - T[t]!, vy = T[t + 7]! - T[t + 1]!, vz = T[t + 8]! - T[t + 2]!;
      const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, l2 = nx * nx + ny * ny + nz * nz;
      if (!(l2 > 0) || ny * ny < .25 * l2) continue;   // up- or down-facing (winding either way on generated parts)
      for (let k = 0; k < 9; k++) tris.push(T[t + k]!);
    }
  }
  if (!tris.length) bad(`supportField: "${from}" selects no up-facing triangles`);
  let x0 = Infinity, x1 = -Infinity, z0 = Infinity, z1 = -Infinity;
  for (let i = 0; i < tris.length; i += 3) { x0 = Math.min(x0, tris[i]!); x1 = Math.max(x1, tris[i]!); z0 = Math.min(z0, tris[i + 2]!); z1 = Math.max(z1, tris[i + 2]!); }
  const nx = Math.max(1, Math.floor((x1 - x0) / cell) + 1), nz = Math.max(1, Math.floor((z1 - z0) / cell) + 1);
  const ox = x0 + cell / 2, oz = z0 + cell / 2;
  const heights = new Float64Array(nx * nz).fill(NaN);
  for (let t = 0; t < tris.length; t += 9) {
    const ax = tris[t]!, ay = tris[t + 1]!, az = tris[t + 2]!, bx = tris[t + 3]!, by = tris[t + 4]!, bz = tris[t + 5]!, cx = tris[t + 6]!, cy = tris[t + 7]!, cz = tris[t + 8]!;
    const det = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz);
    if (det === 0) continue;
    const i0 = Math.max(0, Math.ceil((Math.min(ax, bx, cx) - ox) / cell)), i1 = Math.min(nx - 1, Math.floor((Math.max(ax, bx, cx) - ox) / cell));
    const k0 = Math.max(0, Math.ceil((Math.min(az, bz, cz) - oz) / cell)), k1 = Math.min(nz - 1, Math.floor((Math.max(az, bz, cz) - oz) / cell));
    for (let k = k0; k <= k1; k++) for (let i = i0; i <= i1; i++) {
      const x = ox + i * cell, z = oz + k * cell;
      const l1 = ((bz - cz) * (x - cx) + (cx - bx) * (z - cz)) / det, l2 = ((cz - az) * (x - cx) + (ax - cx) * (z - cz)) / det, l3 = 1 - l1 - l2;
      if (l1 < -1e-9 || l2 < -1e-9 || l3 < -1e-9) continue;
      const y = l1 * ay + l2 * by + l3 * cy, at = k * nx + i;
      if (!(heights[at]! >= y)) heights[at] = y;
    }
  }
  const H = (i: number, k: number) => i < 0 || k < 0 || i >= nx || k >= nz ? NaN : heights[k * nx + i]!;
  return {
    class: o.class, origin: [ox, oz], cell, nx, nz, heights,
    height(x, z) {
      const fx = (x - ox) / cell, fz = (z - oz) / cell, i = Math.floor(fx), k = Math.floor(fz), tx = fx - i, tz = fz - k;
      const c = [[H(i, k), (1 - tx) * (1 - tz)], [H(i + 1, k), tx * (1 - tz)], [H(i, k + 1), (1 - tx) * tz], [H(i + 1, k + 1), tx * tz]] as const;
      let sw = 0, sh = 0;
      for (const [h, w] of c) if (h === h && w > 0) { sw += w; sh += w * h; }
      if (sw > 0) return sh / sw;
      // Exactly on a cell centre line with weight 0 elsewhere: the nearest defined corner.
      for (const [h] of c) if (h === h) return h;
      return NaN;
    },
  };
}

/* ================================================================== S1: the sitting body */

export type Sex = "female" | "male";
export type Build = "slight" | "average" | "heavy";
/** de Leva 1996 segment mass fractions (adjusted Zatsiorsky-Seluyanov). upper = head + trunk + both arms. */
export const DE_LEVA: { readonly [s in Sex]: { readonly upper: number; readonly thigh: number; readonly shank: number; readonly foot: number } } = {
  female: { upper: .0668 + .4257 + 2 * (.0255 + .0138 + .0056), thigh: .1478, shank: .0481, foot: .0129 },
  male: { upper: .0694 + .4346 + 2 * (.0271 + .0162 + .0061), thigh: .1416, shank: .0433, foot: .0137 },
};
/**
 * The mass band (stand-in until the proportion record carries record.seg.mass for a body): ANSUR II weight by sex as
 * the catalogue's band uses it (women P5/P50/P95 51.3 / 66.8 / 87.1 kg, men 64.4 / 84.6 / 110.7; SD = (P95 - P5) / 3.29),
 * read as BMI at the median statures so it scales with stature: women 25.2 +/- 4.1, men 27.5 +/- 4.6 kg/m². Build presets
 * are the catalogue's +/-1.3 SD. Her 1.653 m reads 68.9 kg and Him 1.78 m 87.1 kg (the record: 68.9 / 87.0).
 */
export const MASS_BAND: { readonly [s in Sex]: { readonly bmi: number; readonly sd: number } } = { female: { bmi: 25.2, sd: 4.1 }, male: { bmi: 27.5, sd: 4.6 } };
export const BUILD_Z: { readonly [b in Build]: number } = { slight: -1.3, average: 0, heavy: 1.3 };
/** The one stand-in for body mass (kg) until the record has it: BMI band x stature², build in SD. */
export function bodyMassEstimate(stature: number, sex: Sex, build: Build = "average"): number {
  const b = MASS_BAND[sex];
  return Math.round((b.bmi + BUILD_Z[build] * b.sd) * stature * stature * 100) / 100;
}

/** The body the solve reads (keel/sit-body). Positions are in the pelvis / trunk frames about the hip-joint axis. */
export interface SitBody {
  readonly id: string;
  /** The body's collision layer ("her/body"): obligations name its proxies. */
  readonly layer: string;
  readonly sex: Sex;
  readonly mass: number;
  /** Where the mass came from: "record.seg.mass" or "bodyMassEstimate(...)". */
  readonly massSource: string;
  /** Hip-joint centres at +/- this from the mid-sagittal plane (m). */
  readonly hipHalfWidth: number;
  /** The ischial tuberosity patch: its centre `below` and `behind` the hip axis in the pelvis frame, at +/- halfWidth,
   *  a rounded patch of `radius` (rocking) and contact `area` each; tissue class. */
  readonly ischial: { readonly below: number; readonly behind: number; readonly halfWidth: number; readonly radius: number; readonly area: number; readonly class: ClassId };
  /** The femur hip to knee; the posterior thigh surface below its axis, `radius` at the buttock crease tapering to
   *  `radiusKnee` (so the thigh leaves the buttock squared); contact area per sample (3 a thigh). */
  readonly thigh: { readonly length: number; readonly radius: number; readonly radiusKnee: number; readonly area: number; readonly class: ClassId };
  /** Knee to the heel's ground contact. */
  readonly shank: { readonly length: number };
  readonly sacrum: { readonly above: number; readonly behind: number; readonly area: number; readonly class: ClassId };
  /** Hip axis to shoulder line; the upper body's centre of mass above the hip axis; the scapula patches. */
  readonly trunk: { readonly length: number; readonly comAbove: number; readonly scapulaAt: number; readonly scapulaBehind: number; readonly scapulaHalfWidth: number; readonly area: number; readonly class: ClassId };
  /** The tissue class under each region's garment (1.4.0: skin.glute, skin.thigh); absent: the table's "skin". */
  readonly tissue?: { readonly ischial: ClassId; readonly thigh: ClassId; readonly sacrum: ClassId; readonly trunk: ClassId };
  /** Where the segment lengths came from. */
  readonly segmentsSource: string;
}
/** The proportion record's fields the sit body reads (KEEL humans solveHuman). Segment lengths when present. */
export interface SitRecord {
  readonly stature: number;
  readonly sex: Sex;
  readonly build?: Build;
  readonly seg?: { readonly mass?: number; readonly thigh?: number; readonly shank?: number; readonly hipBreadth?: number };
}
/**
 * The sitting body of a record. Mass: record.seg.mass, else bodyMassEstimate. Segment lengths: the record's where it
 * has them; otherwise stature ratios (Drillis & Contini; ischial and tissue offsets from seated anthropometry) as a
 * stand-in, named in `segmentsSource` so a report shows which bodies still use it.
 */
/**
 * The rigid-seat reference pressures (Pa) at which seated anthropometry is measured: the 1.3.0 solve of Her on a rigid
 * bench (ischia 12.0 kPa, thigh underside about 4 kPa). The body's ratios are that LOADED shape; with region tissue
 * classes the unloaded surface lies further out by what the region's tissue takes up there beyond plain skin, so on
 * a rigid seat the body still sits where the anthropometry says (variant B; `rebase: false` is variant A).
 */
export const SIT_REFERENCE_PRESSURE = { ischial: 12000, thigh: 4000 } as const;
export function sitBodyOf(r: SitRecord, o: { readonly id: string; readonly layer: string; readonly classes?: { readonly seat?: ClassId; readonly thigh?: ClassId; readonly back?: ClassId }; readonly tissue?: Partial<NonNullable<SitBody["tissue"]>>; readonly table?: FrozenClassTable; readonly rebase?: boolean }): SitBody {
  const H = r.stature;
  if (!(H > .5 && H < 2.6)) bad(`sitBodyOf ${o.id}: stature ${H} m is not a person's`);
  const mass = r.seg?.mass ?? bodyMassEstimate(H, r.sex, r.build ?? "average");
  const cs = o.classes?.seat ?? "skin", ct = o.classes?.thigh ?? cs, cb = o.classes?.back ?? cs;
  const ratio = !(r.seg?.thigh && r.seg?.shank);
  const table = o.table ?? SURFACE_CLASSES;
  const tissue = { ischial: o.tissue?.ischial ?? "skin.glute", thigh: o.tissue?.thigh ?? "skin.thigh", sacrum: o.tissue?.sacrum ?? "skin", trunk: o.tissue?.trunk ?? "skin" };
  const extra = (c: ClassId, p: number) => o.rebase === false || !table.has(c) || !table.has("skin") ? 0 : Math.max(0, tissueCompression(p, table.cls(c)) - tissueCompression(p, table.cls("skin")));
  const dI = Math.round(extra(tissue.ischial, SIT_REFERENCE_PRESSURE.ischial) * 1e5) / 1e5, dT = Math.round(extra(tissue.thigh, SIT_REFERENCE_PRESSURE.thigh) * 1e5) / 1e5;
  return {
    id: o.id, layer: o.layer, sex: r.sex, mass,
    massSource: r.seg?.mass !== undefined ? "record.seg.mass" : `bodyMassEstimate(${H}, ${r.sex}, ${r.build ?? "average"})`,
    hipHalfWidth: (r.seg?.hipBreadth ?? .104 * H) / 2,
    // The ischial patch is the buttock's load-bearing region (about 14 x 14 cm a side), not the bone's peak point.
    ischial: { below: .052 * H + dI, behind: .010 * H, halfWidth: .036 * H, radius: .018 * H, area: .0070 * H * H, class: cs },
    thigh: { length: r.seg?.thigh ?? .245 * H, radius: .050 * H + dT, radiusKnee: .036 * H + dT, area: .0042 * H * H, class: ct },
    shank: { length: r.seg?.shank ?? .285 * H },
    sacrum: { above: .04 * H, behind: .06 * H, area: .0028 * H * H, class: cb },
    trunk: { length: .288 * H, comAbove: .16 * H, scapulaAt: .8, scapulaBehind: .048 * H, scapulaHalfWidth: .05 * H, area: .0035 * H * H, class: cb },
    segmentsSource: (ratio ? "stature ratios (stand-in until the record carries segments)" : "record.seg") + (dI || dT ? `; unloaded tissue +${(dI * 1000).toFixed(1)} / +${(dT * 1000).toFixed(1)} mm (ischia / thigh) over the rigid-seat anthropometry` : ""),
    tissue,
  };
}
const g5 = (x: number) => Math.round(x * 1e5) / 1e5;
/** The body's identity for the sit cache: sha256 of its keel/sit-body bytes, 16 hex. */
export function sitBodyHash(b: SitBody): string {
  const L = (x: number) => g5(x), A = (x: number) => Math.round(x * 1e6) / 1e6;
  const rec = {
    id: b.id, layer: b.layer, sex: b.sex, mass: Math.round(b.mass * 100) / 100, massSource: b.massSource, hipHalfWidth: L(b.hipHalfWidth),
    ischial: { below: L(b.ischial.below), behind: L(b.ischial.behind), halfWidth: L(b.ischial.halfWidth), radius: L(b.ischial.radius), area: A(b.ischial.area), class: b.ischial.class },
    thigh: { length: L(b.thigh.length), radius: L(b.thigh.radius), radiusKnee: L(b.thigh.radiusKnee), area: A(b.thigh.area), class: b.thigh.class },
    shank: { length: L(b.shank.length) },
    sacrum: { above: L(b.sacrum.above), behind: L(b.sacrum.behind), area: A(b.sacrum.area), class: b.sacrum.class },
    trunk: { length: L(b.trunk.length), comAbove: L(b.trunk.comAbove), scapulaAt: Math.round(b.trunk.scapulaAt * 1000) / 1000, scapulaBehind: L(b.trunk.scapulaBehind), scapulaHalfWidth: L(b.trunk.scapulaHalfWidth), area: A(b.trunk.area), class: b.trunk.class },
    segmentsSource: b.segmentsSource,
    ...(b.tissue ? { tissue: { ...b.tissue } } : {}),
  };
  // keel/sit-body @1 for a body without per-region tissue (its hash as shipped), @2 with it.
  return toHex(sha256(encode((b.tissue ? SIT_BODY : SIT_BODY_1) as typeof SIT_BODY, rec as never))).slice(0, 16);
}

/* ================================================================== S2 / S3: the solve */

/** A seatable surface as the solve reads it (from the type's recipe: support field, back, feet). */
export interface SitSurface {
  /** The contact type ("redline/seat", "bench", "ground/slope-20"). */
  readonly id: string;
  /** Its collision layer: obligations name `<layer>@sit.support` etc. */
  readonly layer: string;
  /** file:line of the surface's declaration (the action's `at`). */
  readonly at?: string;
  readonly support: SitSupport;
  /** sit.support: where the ischia aim (x, z), and the forward axis (horizontal). */
  readonly anchor: { readonly pos: V3; readonly axis: V3 };
  /** sit.back: a plane (point, normal toward the sitter) and its class. */
  readonly back?: { readonly point: V3; readonly normal: V3; readonly class: ClassId };
  /** sit.feet: a floor (height, heel range along the axis from the anchor), a fixed pedal point, or free (hanging allowed). */
  readonly feet?: { readonly kind: "floor"; readonly y: number; readonly u: readonly [number, number]; readonly class?: ClassId } | { readonly kind: "point"; readonly at: V3 } | { readonly kind: "free" };
}
export interface SitOptions {
  readonly table?: FrozenClassTable;
  /** The law of a body class on a support class (default table.law); pass a compiled world's law to apply overrides. */
  readonly lawOf?: (body: ClassId, support: ClassId) => ResolvedLaw;
  readonly phase?: string;
  /** Thigh-angle bands (owner, 2026-12-05): the thigh follows the cushion and leaves the pelvis squared; degrees. */
  readonly thighBand?: { readonly cushion?: number; readonly pelvis?: number };
  /** The share of trunk recline the pelvis takes (lumbo-pelvic rhythm; default .5). */
  readonly pelvisShare?: number;
  /**
   * Whether the cushion dent (sitDent, drawn in the cushion's vertex pass) is live where this result is shown. The
   * allowance is the visible-overlap budget (manager ruling, 2026-12-05): real sink is drawn by the cushion deforming.
   * "pending" (default): soft-pair sink past the allowance is the amber event `awaiting-dent`. "live": the dent draws it
   * (visible overlap 0), so it passes. A non-soft pair past its allowance is red either way.
   */
  readonly dent?: "pending" | "live";
  /**
   * Whether the body's seated flattening corrective (anatomy M2, glute / under-thigh) reads patches[].tissue where this
   * result is shown (manager ruling, 2026-12-05). Flesh flattens on a hard seat: on a non-soft pair the body's solved
   * tissue compression is `awaiting-dent` (target "body") while "pending", and passes once "live". Past it is red.
   */
  readonly bodyFlatten?: "pending" | "live";
}
export type SitResidualKind = "missed-contact" | "over-compression" | "thigh-angle" | "reach" | "slide" | "unsolved" | "source";
export type SitSeverity = "green" | "amber" | "red";
export interface SitResidual {
  /** The obligation or check: "sit.ischia", "sit.thigh-underside", "thigh.cushion.l", "heel-reach.l", "stable" ... */
  readonly id: string;
  readonly kind: SitResidualKind;
  /** Passes the gate: green, or amber with a named event. */
  readonly ok: boolean;
  readonly severity: SitSeverity;
  /** The named event of an amber residual ("awaiting-dent"). */
  readonly event?: string;
  /** Who draws an awaiting-dent sink: the cushion (sitDent) or the body (its seated flattening corrective). */
  readonly target?: "cushion" | "body" | "table";
  readonly value: number;
  readonly limit: number;
  readonly note: string;
}
export interface SitPatch {
  /** Its proxy id on the body ("ischial.l", "thigh.post.r.2", "scapula.l", "sacrum"). */
  readonly id: string;
  readonly on: "support" | "back";
  readonly point: V3;
  readonly normal: V3;
  /** Gap (m, > 0 apart) and compression (m, > 0 pressed): one of them is 0. */
  readonly gap: number;
  readonly compression: number;
  readonly load: number;          // N
  readonly pressure: number;      // kPa
  readonly law: string;
  /** The support class it presses into, and whether that pair's law is soft (its sink is drawn by the dent). */
  readonly support: ClassId;
  readonly soft: boolean;
  /** The compression split (m; foam + tissue = compression): the support's foam (drawn by sitDent) and the body's
   *  tissue under it, garment and skin (drawn by the body's seated flattening corrective, M2: glute / under-thigh). */
  readonly foam: number;
  readonly tissue: number;
}
export interface SitResult {
  readonly surface: string;
  readonly body: string;
  readonly bodyHash: string;
  /** Hip-joint centre (the SAE H-point equivalent), world. */
  readonly hpoint: V3;
  readonly pelvis: { readonly pos: V3; readonly tilt: number; readonly yaw: number };
  /** Trunk recline from vertical, rad (positive back). */
  readonly recline: number;
  /** thighPitch: the femur axis below horizontal (info); undersidePitch: the thigh's underside line, which the
   *  thigh-angle residuals read (the silhouette the owner judges). */
  readonly legs: { readonly [side in "l" | "r"]: { readonly thighPitch: number; readonly undersidePitch: number; readonly knee: V3; readonly heel: V3 | null } };
  readonly patches: readonly SitPatch[];
  readonly residuals: readonly SitResidual[];
  readonly loads: { readonly seat: number; readonly back: number; readonly feet: number; readonly weight: number };
  readonly stable: { readonly ok: boolean; readonly demand: number; readonly mu: number; readonly slideMargin: number };
  readonly contract: ActionContract;
  /** Scaled equilibrium residual after the solve (forces / weight). */
  readonly balance: number;
  readonly hash: string;
}

type P2 = readonly [number, number];
const add = (a: P2, b: P2): P2 => [a[0] + b[0], a[1] + b[1]];
const mul = (a: P2, k: number): P2 => [a[0] * k, a[1] * k];
const cross = (r: P2, f: P2) => r[0] * f[1] - r[1] * f[0];

/** Solve A x = b (n <= 6): Gaussian elimination with partial pivoting (fixed order). */
function solveLinear(A: number[][], b: number[]): number[] | null {
  const n = b.length, M = A.map((r, i) => [...r, b[i]!]);
  for (let c = 0; c < n; c++) {
    let p = c;
    for (let r = c + 1; r < n; r++) if (Math.abs(M[r]![c]!) > Math.abs(M[p]![c]!)) p = r;
    if (!(Math.abs(M[p]![c]!) > 1e-14)) return null;
    [M[c], M[p]] = [M[p]!, M[c]!];
    for (let r = c + 1; r < n; r++) { const f = M[r]![c]! / M[c]![c]!; for (let k = c; k <= n; k++) M[r]![k]! -= f * M[c]![k]!; }
  }
  const x = new Array<number>(n).fill(0);
  for (let r = n - 1; r >= 0; r--) { let s = M[r]![n]!; for (let k = r + 1; k < n; k++) s -= M[r]![k]! * x[k]!; x[r] = s / M[r]![r]!; }
  return x;
}

/**
 * Seat a body on a surface (S2 / S3). Deterministic: the same surface, body and options give the same result bytes.
 * Never clamps a defect away: a float, an over-compression, a lifted thigh, an unreachable pedal or a slide is a
 * residual, and the `sit:<surface>` contract carries the obligations the checker reads.
 */
export function sitSolve(surface: SitSurface, body: SitBody, o: SitOptions = {}): SitResult {
  const table = o.table ?? SURFACE_CLASSES;
  const lawOf = o.lawOf ?? ((a: ClassId, b: ClassId) => table.law(a, b, o.phase));
  const share = o.pelvisShare ?? .5;
  const bandC = (o.thighBand?.cushion ?? 3) / DEG, bandP = (o.thighBand?.pelvis ?? 3) / DEG;
  const skin = table.has("skin") ? table.cls("skin") : undefined;
  // The tissue under each patch's garment: the body's region class where the table has it, else the table's skin.
  const tissueCls = new Map<string, ResolvedClass | undefined>();
  const tissueOf = (id: string): ResolvedClass | undefined => {
    const t = body.tissue, c = !t ? undefined : id.startsWith("ischial.") ? t.ischial : id.startsWith("thigh.") ? t.thigh : id === "sacrum" ? t.sacrum : t.trunk;
    if (c === undefined) return skin;
    if (!tissueCls.has(c)) tissueCls.set(c, table.has(c) ? table.cls(c) : skin);
    return tissueCls.get(c);
  };
  const [ax, ay, az] = surface.anchor.pos;
  let fx = surface.anchor.axis[0], fz = surface.anchor.axis[2];
  { const l = dhypot(fx, fz); if (!(l > 0)) bad(`sit ${surface.id}: sit.support axis must be horizontal-ish`); fx /= l; fz /= l; }
  const lx = fz, lz = -fx;   // lateral (left) = up x forward
  const world = (u: number, v: number, y: number): V3 => [ax + u * fx + v * lx, y, az + u * fz + v * lz];
  const supportCls = table.cls(surface.support.class);
  const h = (u: number, v: number) => { const w = world(u, v, 0); return surface.support.height(w[0], w[2]); };
  /** The support's height and its sagittal unit normal (u, y) at (u, v); off the surface: NaN. */
  const surf = (u: number, v: number): { y: number; n: P2 } => {
    const y = h(u, v), e = .01, s = (h(u + e, v) - h(u - e, v)) / (2 * e);
    const ss = s === s ? s : 0, l = dhypot(ss, 1);
    return { y, n: [-ss / l, 1 / l] };
  };
  const m = body.mass, f = DE_LEVA[body.sex];
  const W = m * G, mU = f.upper * m, mT = f.thigh * m, mSF = (f.shank + f.foot) * m;
  const lawCache = new Map<string, ResolvedLaw>();
  const law = (a: ClassId, b: ClassId) => { const k = a + "|" + b; let l = lawCache.get(k); if (!l) { l = lawOf(a, b); lawCache.set(k, l); } return l; };
  const back = surface.back;
  const backN: P2 | undefined = back ? (() => { const nu = back.normal[0] * fx + back.normal[2] * fz, ny = back.normal[1], l = dhypot(nu, ny); return [nu / l, ny / l] as P2; })() : undefined;
  const backP: P2 | undefined = back ? [(back.point[0] - ax) * fx + (back.point[2] - az) * fz, back.point[1]] : undefined;
  // The back plane's lean from vertical: the trunk starts along it.
  const backRecline = backN ? datan2(backN[1], backN[0]) : 0;   // normal (cos r, sin r) toward the sitter for a back reclined by r
  // No back-share rule: with the trunk on the back its moment balance already fixes the back's load, and a separate
  // share (P4 draft: .10 sin r / sin .47) overdetermines the solve. The posture is the least-friction one instead.

  const feet = surface.feet ?? { kind: "free" as const };
  const pointFeet = feet.kind === "point";
  const hasBack = !!back;
  // Unknowns: y (hip height), tau, theta (trunk recline), [phiL, phiR] unless a pedal fixes them, [u] when a back takes load.
  // tau: the friction the support mobilises, as a share of each contact's normal load (uniform mobilisation), along
  // the support's forward tangent; the horizontal balance sets it, and |tau| <= mu is the stability check.
  type State = { y: number; th: number; phi: [number, number]; u: number; tau: number };
  const ischialMid = (th: number): P2 => {
    const tp = share * th, c = dcos(tp), s = dsin(tp);
    const a = -body.ischial.behind, b = -body.ischial.below + body.ischial.radius;
    return [a * c - b * s, a * s + b * c];
  };
  const uNoBack = (th: number) => -ischialMid(th)[0];
  const thighRadius = (t: number) => body.thigh.radius + (body.thigh.radiusKnee - body.thigh.radius) * t;
  const heelTarget: P2 | undefined = feet.kind === "point" ? [(feet.at[0] - ax) * fx + (feet.at[2] - az) * fz, feet.at[1]] : undefined;
  const ikPhi = (H: P2): { phi: number; reach: number } => {
    const T = heelTarget!, dx = T[0] - H[0], dy = T[1] - H[1], D = dhypot(dx, dy), a = body.thigh.length, b = body.shank.length;
    const base = datan2(dy, dx);
    if (D >= a + b) return { phi: -base, reach: D - (a + b) };
    if (D <= Math.abs(a - b)) return { phi: -base, reach: D - Math.abs(a - b) };
    // Two knees: the one whose thigh lies nearer the support's line under it (where the thigh would rest).
    const cosA = (a * a + D * D - b * b) / (2 * a * D), A = datan2(Math.sqrt(Math.max(0, 1 - cosA * cosA)), cosA);
    const u1 = H[0] + .3 * a, u3 = H[0] + .8 * a, h1 = h(u1, 0), h3 = h(u3, 0), rest = h1 === h1 && h3 === h3 ? datan2(h1 - h3, u3 - u1) : 0;
    const up = -(base + A), down = -(base - A);
    return { phi: Math.abs(up - rest) <= Math.abs(down - rest) ? up : down, reach: 0 };
  };

  interface Eval { r: number[]; patches: SitPatch[]; seatN: number; backN: number; feetN: number; fu: number; fn: number; knees: [P2, P2]; heels: [P2 | null, P2 | null]; reach: [number, number]; H: P2; phi: [number, number] }
  const evaluate = (s: State): Eval => {
    const th = s.th, tp = share * th;
    const u = hasBack ? s.u : uNoBack(th);
    const H: P2 = [u, s.y];
    const ct = dcos(th), st = dsin(th), cp = dcos(tp), sp = dsin(tp);
    const pel = (a: number, b: number): P2 => [u + a * cp - b * sp, s.y + a * sp + b * cp];
    const tru = (a: number, b: number): P2 => [u + a * ct - b * st, s.y + a * st + b * ct];
    const patches: SitPatch[] = [];
    let Fy = 0, Fu = 0, Mseat = 0, seatN = 0, backNsum = 0, normalSum = 0;
    const Mth: [number, number] = [0, 0];
    const contact = (id: string, on: "support" | "back", centre: P2, v: number, r: number, area: number, cls: ClassId, toHip: "seat" | 0 | 1) => {
      let n: P2, gap: number, sup: ResolvedClass, lw: ResolvedLaw;
      if (on === "support") {
        const sf = surf(centre[0], v);
        if (sf.y !== sf.y) { patches.push({ id, on, point: world(centre[0], v, centre[1]), normal: [0, 1, 0], gap: Infinity, compression: 0, load: 0, pressure: 0, law: "off the surface", support: surface.support.class, soft: false, foam: 0, tissue: 0 }); return; }
        n = sf.n; gap = (centre[1] - sf.y) * n[1] - r; sup = supportCls; lw = law(cls, surface.support.class);
      } else {
        n = backN!; gap = (centre[0] - backP![0]) * n[0] + (centre[1] - backP![1]) * n[1] - r; sup = table.cls(back!.class); lw = law(cls, back!.class);
      }
      const point: P2 = [centre[0] - r * n[0], centre[1] - r * n[1]];
      const depth = Math.max(0, -gap);
      const p = pressureFor(depth, table.cls(cls), sup, lw.ifdScale, tissueOf(id)), fc = Math.min(depth, foamCompression(p, sup, lw.ifdScale));
      const F = p * area, t: P2 = [n[1], -n[0]], Fv: P2 = on === "support" ? add(mul(n, F), mul(t, s.tau * F)) : mul(n, F);
      Fy += Fv[1]; Fu += Fv[0]; normalSum += on === "support" ? F : 0;
      if (on === "support") seatN += F * n[1]; else backNsum += F;
      const rr: P2 = [point[0] - H[0], point[1] - H[1]];
      if (toHip === "seat") Mseat += cross(rr, Fv); else Mth[toHip] += cross(rr, Fv);
      patches.push({ id, on, point: world(point[0], v, point[1]), normal: [n[0] * fx, n[1], n[0] * fz], gap: Math.max(0, gap), compression: depth, load: F, pressure: p / 1000, law: lw.name, support: on === "support" ? surface.support.class : back!.class, soft: lw.behaviour === "soft", foam: fc, tissue: Math.max(0, depth - fc) });
    };
    // Seat body: ischia, sacrum, scapulae; the upper body's weight at its centre of mass.
    for (const [side, sv] of [["l", 1], ["r", -1]] as const) {
      contact(`ischial.${side}`, "support", pel(-body.ischial.behind, -body.ischial.below + body.ischial.radius), sv * body.ischial.halfWidth, body.ischial.radius, body.ischial.area, body.ischial.class, "seat");
    }
    if (hasBack) {
      contact("sacrum", "back", pel(-body.sacrum.behind, body.sacrum.above), 0, 0, body.sacrum.area, body.sacrum.class, "seat");
      for (const [side, sv] of [["l", 1], ["r", -1]] as const)
        contact(`scapula.${side}`, "back", tru(-body.trunk.scapulaBehind, body.trunk.scapulaAt * body.trunk.length), sv * body.trunk.scapulaHalfWidth, 0, body.trunk.area, body.trunk.class, "seat");
    }
    const com = tru(0, body.trunk.comAbove);
    Mseat += cross([com[0] - H[0], com[1] - H[1]], [0, -mU * G]);
    // Thighs: pinned at the hip; contacts at 30 / 55 / 80 % of the femur; weight at half; the shank's at the knee if it hangs.
    const knees: [P2, P2] = [[0, 0], [0, 0]], heels: [P2 | null, P2 | null] = [null, null], reach: [number, number] = [0, 0];
    const phi: [number, number] = [s.phi[0], s.phi[1]];
    let feetN = 0;
    for (const [i, side, sv] of [[0, "l", 1], [1, "r", -1]] as const) {
      if (pointFeet) { const k = ikPhi(H); phi[i] = k.phi; reach[i] = k.reach; }
      const d: P2 = [dcos(phi[i]), -dsin(phi[i])], L = body.thigh.length;
      for (const [j, t] of [[1, .3], [2, .55], [3, .8]] as const)
        contact(`thigh.post.${side}.${j}`, "support", add(H, mul(d, t * L)), sv * body.hipHalfWidth, thighRadius(t), body.thigh.area, body.thigh.class, i);
      Mth[i] += cross(mul(d, L / 2), [0, -mT * G]);
      const K = add(H, mul(d, L)); knees[i] = K;
      if (feet.kind === "free") { Mth[i] += cross(mul(d, L), [0, -mSF * G]); }
      else if (feet.kind === "floor") {
        const dy = K[1] - feet.y, b = body.shank.length;
        if (dy > b) { Mth[i] += cross(mul(d, L), [0, -mSF * G]); reach[i] = dy - b; }   // the feet don't reach: they hang
        else {
          const hu = K[0] + Math.sqrt(Math.max(0, b * b - dy * dy));
          heels[i] = [hu, feet.y]; feetN += mSF * G;
          reach[i] = hu < feet.u[0] ? hu - feet.u[0] : hu > feet.u[1] ? hu - feet.u[1] : 0;
        }
      } else {
        // A pedal fixes the thigh; the knee force that holds it there goes down the shank to the pedal.
        heels[i] = heelTarget!;
        const Fk = Math.abs(K[0] - H[0]) > 1e-9 ? -Mth[i] / (K[0] - H[0]) : 0;
        feetN += mSF * G + Fk; Mth[i] = 0;
      }
    }
    const weight = W;
    const r: number[] = [(Fy + feetN - weight) / weight, Fu / weight, Mseat / (weight * .1)];
    if (!pointFeet) r.push(Mth[0] / (weight * .1), Mth[1] / (weight * .1));
    return { r, patches, seatN, backN: backNsum, feetN, fu: Fu, fn: normalSum, knees, heels, reach, H, phi };
  };

  // Start: the ischia on the anchor, hips the ischial drop above it, thighs along the support, upright (or along the back).
  const s0 = surf(0, 0);
  if (s0.y !== s0.y) bad(`sit ${surface.id}: sit.support (${surface.anchor.pos.join(", ")}) is off its support`);
  // In contact from the start (a force-free start has a flat Jacobian): the ischia 5 mm in, each thigh pitched until
  // its middle sample is 5 mm in, the trunk along the back.
  const start: State = { y: s0.y + body.ischial.below - .005, th: hasBack ? backRecline : 0, phi: [0, 0], u: 0, tau: 0 };
  if (hasBack) {
    // Back into the seat until the sacrum is 5 mm into the back (bisection over the hips' fore / aft position), then
    // the hips down until the ischia are 5 mm into the support there; three rounds settle both.
    const tp = share * start.th, cp = dcos(tp), sp = dsin(tp), im = ischialMid(start.th);
    for (let round = 0; round < 3; round++) {
      let lo = backP![0] - 1, hi = backP![0] + 1;
      for (let k = 0; k < 50; k++) {
        const mid = (lo + hi) / 2, c: P2 = [mid - body.sacrum.behind * cp - body.sacrum.above * sp, start.y - body.sacrum.behind * sp + body.sacrum.above * cp];
        const gap = (c[0] - backP![0]) * backN![0] + (c[1] - backP![1]) * backN![1];
        if (gap < -.005) lo = mid; else hi = mid;
      }
      start.u = (lo + hi) / 2;
      const sf = surf(start.u + im[0], body.ischial.halfWidth);
      if (sf.y === sf.y) start.y = sf.y + body.ischial.radius - im[1] - .005 / Math.max(.2, sf.n[1]);
    }
  }
  {
    const L = body.thigh.length;
    for (const i of [0, 1] as const) {
      const v = (i === 0 ? 1 : -1) * body.hipHalfWidth, hu = hasBack ? start.u : uNoBack(start.th);
      let lo = -.6, hi = .9;
      // The pitch at which the middle sample's skin is 5 mm into the support (bisection, fixed steps).
      for (let k = 0; k < 40; k++) {
        const mid = (lo + hi) / 2, a: P2 = [hu + .55 * L * dcos(mid), start.y - .55 * L * dsin(mid)], sf = surf(a[0], v);
        const gap = sf.y === sf.y ? (a[1] - sf.y) * sf.n[1] - thighRadius(.55) : -1;
        if (gap > -.005) lo = mid; else hi = mid;
      }
      start.phi[i] = (lo + hi) / 2;
    }
  }
  const pack = (s: State) => [s.y, s.tau, s.th, ...(pointFeet ? [] : s.phi), ...(hasBack ? [s.u] : [])];
  const unpack = (x: number[]): State => { let k = 3; const phi: [number, number] = pointFeet ? [0, 0] : [x[k++]!, x[k++]!]; return { y: x[0]!, tau: x[1]!, th: x[2]!, phi, u: hasBack ? x[k]! : 0 }; };
  // Step caps: the hips 2 cm, friction .5, an angle .1 rad.
  const caps = pack({ y: .02, tau: .5, th: .1, phi: [.1, .1], u: .02 });
  const norm = (r: number[]) => r.reduce((a, v) => a + v * v, 0);
  // Levenberg-Marquardt over the central-difference Jacobian: a fixed budget, fixed order, deterministic.
  const lm = (x0: number[], f: (x: number[]) => number[], cap: number[]) => {
    let x = x0, r = f(x), lambda = 1e-6;
    for (let it = 0; it < 80 && norm(r) > 1e-26; it++) {
      const n = x.length, m = r.length, J: number[][] = Array.from({ length: m }, () => new Array<number>(n).fill(0));
      for (let c = 0; c < n; c++) {
        const e = 1e-7, xp = [...x], xm = [...x]; xp[c]! += e; xm[c]! -= e;
        const rp = f(xp), rm = f(xm);
        for (let q = 0; q < m; q++) J[q]![c] = (rp[q]! - rm[q]!) / (2 * e);
      }
      const JtJ = Array.from({ length: n }, (_, i) => Array.from({ length: n }, (_, j) => J.reduce((a, row) => a + row[i]! * row[j]!, 0)));
      const Jtr = Array.from({ length: n }, (_, i) => -J.reduce((a, row, q) => a + row[i]! * r[q]!, 0));
      let moved = false;
      for (let k = 0; k < 16 && !moved; k++) {
        const A = JtJ.map((row, i) => row.map((v, j) => i === j ? v + lambda * (1 + v) : v));
        const dx = solveLinear(A, Jtr);
        if (dx) {
          let lim = 1;
          for (let c = 0; c < n; c++) lim = Math.min(lim, cap[c]! / Math.max(1e-15, Math.abs(dx[c]!)));
          const nx = x.map((v, i) => v + lim * dx[i]!), nr = f(nx);
          if (norm(nr) < norm(r)) { x = nx; r = nr; lambda = Math.max(1e-12, lambda / 10); moved = true; continue; }
        }
        lambda *= 10;
      }
      if (!moved) break;
    }
    return x;
  };
  let x = pack(start);
  if (!hasBack) x = lm(x, v => evaluate(unpack(v)).r, caps);
  else {
    // Statically indeterminate (the hips can sit anywhere along the back that friction allows): first the
    // least-friction posture (the balance plus a light weight on tau), then tau held there and the balance solved exact.
    const EPS = 1e-3;
    x = lm(x, v => [...evaluate(unpack(v)).r, EPS * v[1]!], caps);
    const tau = x[1]!, drop = (v: number[]) => v.filter((_, i) => i !== 1), put = (v: number[]) => [v[0]!, tau, ...v.slice(1)];
    x = put(lm(drop(x), v => evaluate(unpack(put(v))).r, drop(caps)));
  }
  const cur = evaluate(unpack(x));
  const st = unpack(x), ev = cur;
  const balance = Math.sqrt(norm(ev.r));
  const residuals: SitResidual[] = [];
  const R = (id: string, kind: SitResidualKind, ok: boolean, value: number, limit: number, note: string, amber?: { event: string; target: "cushion" | "body" | "table" }) =>
    residuals.push({ id, kind, ok: ok || !!amber, severity: ok ? "green" : amber ? "amber" : "red", ...(amber && !ok ? amber : {}), value: g5(value), limit: g5(limit), note });
  const dentLive = o.dent === "live", flatLive = o.bodyFlatten === "live";
  R("balance", "unsolved", balance < 1e-6, balance, 1e-6, "equilibrium residual (forces / weight)");
  // Rest, not float; over-compression against the pair's allowance (a red residual, never clamped).
  const group = (pre: string) => ev.patches.filter(p => p.id.startsWith(pre) && p.on === "support");
  for (const [ob, pre, cls] of [["sit.ischia", "ischial.", body.ischial.class], ["sit.thigh-underside", "thigh.post.", body.thigh.class]] as const) {
    const lw = law(cls, surface.support.class), ps = group(pre);
    const worstGap = Math.max(...ps.map(p => p.gap)), lifted = ps.filter(p => p.gap > lw.touch).map(p => p.id);
    R(ob, "missed-contact", !lifted.length, worstGap, lw.touch, lifted.length ? `${lifted.join(", ")} ${(worstGap * 1000).toFixed(1)} mm above ${surface.layer}@sit.support (touch ${(lw.touch * 1000).toFixed(1)} mm)` : "resting");
    // The allowance is the visible-overlap budget. On a soft pair the solved sink is real and the dent draws it: amber
    // `awaiting-dent` until the dent is live, then passes. Never traded away to pass the allowance (no clamping).
    // On a non-soft pair the tissue is the compliant side (ruling, 2026-12-05): up to its solved tissue compression the
    // body's seated flattening corrective draws it (amber, target body); anything past that is red.
    const worstC = Math.max(...ps.map(p => p.compression)), within = worstC <= lw.allowance + 1e-9, soft = lw.behaviour === "soft";
    const tissueOnly = !soft && ps.every(p => p.compression <= p.tissue + 1e-12);
    const said = `${(worstC * 1000).toFixed(1)} mm into ${surface.support.class} at ${m} kg (${lw.name} allowance ${(lw.allowance * 1000).toFixed(1)} mm)`;
    R(`${ob}.compression`, "over-compression", within || (soft && dentLive) || (tissueOnly && flatLive), worstC, lw.allowance,
      within ? said
        : soft ? `${said}: ${dentLive ? "drawn by the dent" : "awaiting-dent (sitDent draws it)"}`
        : tissueOnly ? `${said}: ${flatLive ? "drawn by the body's seated flattening" : "awaiting-dent (the body's seated flattening corrective draws the tissue)"}`
        : `${said}: ${lw.behaviour} pair, past the solved tissue compression`,
      soft ? { event: "awaiting-dent", target: "cushion" } : tissueOnly ? { event: "awaiting-dent", target: "body" } : undefined);
  }
  if (hasBack) {
    const lw = law(body.trunk.class, back!.class), ps = ev.patches.filter(p => p.id.startsWith("scapula."));
    R("sit.scapulae", "missed-contact", ps.every(p => p.gap <= lw.touch), Math.max(...ps.map(p => p.gap)), lw.touch, "scapulae on sit.back");
  }
  // Thigh angles (owner): along the cushion under it, and squared to the pelvis. Both read the thigh's underside line
  // (the silhouette the owner judges), which the taper (radius at the crease, radiusKnee at the knee) tips up from the axis.
  const tp = share * st.th, taper = datan((body.thigh.radius - body.thigh.radiusKnee) / body.thigh.length);
  for (const [i, side, sv] of [[0, "l", 1], [1, "r", -1]] as const) {
    const L = body.thigh.length, phi = ev.phi[i] - taper, H = ev.H;
    const p1 = H[0] + .3 * L * dcos(phi), p3 = H[0] + .8 * L * dcos(phi), h1 = h(p1, sv * body.hipHalfWidth), h3 = h(p3, sv * body.hipHalfWidth);
    if (h1 === h1 && h3 === h3) {
      const cushion = datan2(h1 - h3, p3 - p1);
      R(`thigh.cushion.${side}`, "thigh-angle", Math.abs(phi - cushion) <= bandC + 1e-12, Math.abs(phi - cushion) * DEG, bandC * DEG, `thigh underside ${(phi * DEG).toFixed(1)} deg vs cushion ${(cushion * DEG).toFixed(1)} deg below horizontal (femur axis ${(ev.phi[i] * DEG).toFixed(1)} deg, info)`);
    }
    R(`thigh.pelvis.${side}`, "thigh-angle", Math.abs(tp + phi) <= bandP + 1e-12, Math.abs(tp + phi) * DEG, bandP * DEG, `pelvis-to-thigh underside ${(90 + (tp + phi) * DEG).toFixed(1)} deg (squared: 90; femur axis ${(90 + (tp + ev.phi[i]) * DEG).toFixed(1)} deg, info)`);
    if (feet.kind !== "free") {
      const v = ev.reach[i];
      R(`heel-reach.${side}`, "reach", Math.abs(v) <= .005, v, .005, v > 0 ? `the heel misses sit.feet by ${(v * 1000).toFixed(0)} mm` : v < 0 ? `the leg is ${(-v * 1000).toFixed(0)} mm too long for sit.feet (cramped)` : "reached");
    }
  }
  // Sources: a class this solve read whose value is not yet verified against a cited source is amber (1.4.0 rows).
  const read = new Map<string, readonly string[]>();
  for (const c of [surface.support.class, ...(back ? [back.class] : [])]) read.set(c, table.cls(c).unverified);
  for (const pa of ev.patches) { const t = tissueOf(pa.id); if (t) read.set(t.id, t.unverified); }
  const unverified = [...read].filter(([, f]) => f.length).sort(([a], [b]) => a < b ? -1 : a > b ? 1 : 0).map(([c, f]) => `${c}.${f.join("/")}`);
  if (unverified.length) R("source", "source", false, unverified.length, 0, `unverified table values: ${unverified.join(", ")}`, { event: "unverified", target: "table" });
  // Friction: the tangential load the support must carry against what its static friction can.
  const mu = law(body.ischial.class, surface.support.class).friction.static;
  // Tangential balance: the contacts' forward components (back included) plus friction at the support sum to zero.
  const demand = Math.abs(st.tau);
  const slideMargin = datan(mu) - datan(demand);
  R("stable", "slide", slideMargin >= 0, demand, mu, slideMargin >= 0 ? `holds (${(slideMargin * DEG).toFixed(1)} deg to slide)` : `slides: needs mu ${demand.toFixed(3)} > ${mu}`);

  const H3 = world(ev.H[0], 0, ev.H[1]);
  const legs = { l: { thighPitch: ev.phi[0], undersidePitch: ev.phi[0] - taper, knee: world(ev.knees[0][0], body.hipHalfWidth, ev.knees[0][1]), heel: ev.heels[0] ? world(ev.heels[0][0], body.hipHalfWidth, ev.heels[0][1]) : null },
    r: { thighPitch: ev.phi[1], undersidePitch: ev.phi[1] - taper, knee: world(ev.knees[1][0], -body.hipHalfWidth, ev.knees[1][1]), heel: ev.heels[1] ? world(ev.heels[1][0], -body.hipHalfWidth, ev.heels[1][1]) : null } };
  const yaw = datan2(fx, fz);
  // The solved sink as each obligation's gap lower bound (manager ruling 3): on a soft pair, depth past the law's
  // allowance but within the solved sink is the checker's amber `awaiting-dent` until the dent is live; deeper is red.
  // A bound is only set past the allowance (within it the law already holds); the upper bound stays the law's touch.
  // On a non-soft pair the bound is the solved tissue compression (the body's flattening draws it; target body).
  // The bound's sources: every unverified field of the classes the sink was computed from (the body side, the support,
  // each patch's tissue class), so the checker's event on it is amber with them named (report @5 unverifiedClass).
  const sinkGap = (pre: string, cls: ClassId, sup: ClassId): Pick<ContactObligation, "gap" | "gapSource"> => {
    const lw = law(cls, sup), ps = ev.patches.filter(p => p.id.startsWith(pre));
    const sink = Math.max(0, ...ps.map(p => lw.behaviour === "soft" ? p.compression : p.tissue));
    if (!(sink > lw.allowance)) return {};
    const classes = new Set<ClassId>([cls, sup, ...ps.flatMap(p => { const t = tissueOf(p.id); return t ? [t.id] : []; })]);
    const gapSource = [...classes].flatMap(c => table.cls(c).unverified.map(field => ({ class: c, field })));
    return { gap: [-Math.ceil(sink * 1e4) / 1e4, null], ...(gapSource.length ? { gapSource: classFieldRefs(gapSource, `sit ${pre}`) } : {}) };
  };
  const obligations: ContactObligation[] = [
    { id: "sit.ischia", a: `${body.layer}:ischial.*`, b: `${surface.layer}@sit.support`, ...sinkGap("ischial.", body.ischial.class, surface.support.class), span: { during: ["seated"] }, tiers: ["hero", "mid"] },
    { id: "sit.thigh-underside", a: `${body.layer}:thigh.post.*`, b: `${surface.layer}@sit.support`, ...sinkGap("thigh.post.", body.thigh.class, surface.support.class), span: { during: ["seated"] }, tiers: ["hero", "mid"] },
    ...(hasBack ? [{ id: "sit.scapulae", a: `${body.layer}:scapula.*`, b: `${surface.layer}@sit.back`, ...sinkGap("scapula.", body.trunk.class, back!.class), span: { during: ["seated"] }, tiers: ["hero"] } as ContactObligation] : []),
    ...(feet.kind !== "free" ? [{ id: "sit.feet", a: `${body.layer}:heel.*`, b: `${surface.layer}@sit.feet`, span: { during: ["seated"] } } as ContactObligation] : []),
  ];
  const contract = defineAction({
    id: `sit:${surface.id}`, at: surface.at ?? `sit:${surface.id}`, obligations,
    pins: [{ id: `seated.${surface.id.replace(/[^a-z0-9.-]+/g, "-")}`, mode: "floor", tier: "hero", scope: { kind: "action", action: `sit:${surface.id}` }, during: ["seated"], reason: "the seat contact is the shot" }],
  });
  const loads = { seat: ev.seatN, back: ev.backN, feet: ev.feetN, weight: W };
  const bodyHash = sitBodyHash(body);
  const canon = {
    surface: surface.id, body: body.id, bodyHash, hpoint: H3.map(g5), tilt: g5(tp), recline: g5(st.th), yaw: g5(yaw),
    legs: [legs.l.thighPitch, legs.r.thighPitch].map(g5),
    patches: ev.patches.map(p => [p.id, g5(p.gap), g5(p.compression), Math.round(p.load * 100) / 100]),
    residuals: residuals.map(r => [r.id, r.severity, r.value, r.limit]),
    loads: [loads.seat, loads.back, loads.feet].map(v => Math.round(v * 100) / 100),
  };
  const hash = toHex(sha256(new TextEncoder().encode(JSON.stringify(canon)))).slice(0, 16);
  return {
    surface: surface.id, body: body.id, bodyHash, hpoint: H3, pelvis: { pos: H3, tilt: tp, yaw }, recline: st.th, legs,
    patches: ev.patches, residuals, loads, stable: { ok: slideMargin >= 0, demand, mu, slideMargin }, contract, balance, hash,
  };
}

/* ================================================================== S4-pre: the cushion dent */

/** One patch's dent: the support pressed `depth` along -normal at `centre`, flat over `core`, easing to 0 by `core + falloff`. */
export interface DentPatch { readonly id: string; readonly centre: V3; readonly normal: V3; readonly depth: number; readonly core: number; readonly falloff: number }
export interface SitDent {
  readonly patches: readonly DentPatch[];
  /** The displacement (m, along -normal of the patch that wins) of a support point; 0 outside every patch. */
  depthAt(p: V3): number;
  /** The cushion's vertex pass: a copy of `positions` (xyz, 3 per vertex) with each vertex pressed by the deepest patch. */
  apply(positions: ArrayLike<number>): Float32Array;
  readonly hash: string;
}
/**
 * The cushion dent of a sit (manager ruling 3, 2026-12-05: S4-pre). The allowance is the visible-overlap budget; the
 * real sink is drawn by the cushion deforming, from the same numbers as the gate: one displacement per soft patch, by
 * its solved compression, over its contact core (sqrt(area / pi)), easing out (smoothstep) over the support class's
 * foam depth (a class with no foam eases out over the core). Overlapping patches take the deepest, in patch order:
 * deterministic, and cheap (patches x vertices, no solve). Under each patch the dented support meets the body's
 * surface, so the visible overlap there is 0.
 */
export function sitDent(r: SitResult, body: SitBody, o: { readonly table?: FrozenClassTable; readonly bodyFlatten?: "pending" | "live" } = {}): SitDent {
  const table = o.table ?? SURFACE_CLASSES;
  const areaOf = (id: string) => id.startsWith("ischial.") ? body.ischial.area : id.startsWith("thigh.post.") ? body.thigh.area : id === "sacrum" ? body.sacrum.area : body.trunk.area;
  const patches: DentPatch[] = [];
  for (const p of r.patches) {
    // While the body's flattening corrective is pending the dent draws the whole sink (zero visible overlap); once it is
    // live and draws patches[].tissue, the dent draws only the foam's share.
    const depth = o.bodyFlatten === "live" ? p.foam : p.compression;
    if (!p.soft || !(depth > 0)) continue;
    const core = Math.sqrt(areaOf(p.id) / Math.PI), foam = table.cls(p.support).foam;
    // The patch point is the body's skin; the undented support lies `compression` above it along the normal.
    patches.push({ id: p.id, centre: [p.point[0] + p.normal[0] * p.compression, p.point[1] + p.normal[1] * p.compression, p.point[2] + p.normal[2] * p.compression], normal: p.normal, depth, core, falloff: foam ? foam.depth : core });
  }
  const one = (d: DentPatch, x: number, y: number, z: number) => {
    const dx = x - d.centre[0], dy = y - d.centre[1], dz = z - d.centre[2];
    const along = dx * d.normal[0] + dy * d.normal[1] + dz * d.normal[2];
    // Only the support's own surface layer: within the dent's depth plus a centimetre of the undented surface.
    if (along > .01 || along < -(d.depth + .01)) return 0;
    const px = dx - along * d.normal[0], py = dy - along * d.normal[1], pz = dz - along * d.normal[2], rho = Math.sqrt(px * px + py * py + pz * pz);
    if (rho <= d.core) return d.depth;
    const t = (rho - d.core) / d.falloff;
    return t >= 1 ? 0 : d.depth * (1 - t * t * (3 - 2 * t));
  };
  const deepest = (x: number, y: number, z: number): [number, DentPatch | undefined] => {
    let best = 0, by: DentPatch | undefined;
    for (const d of patches) { const v = one(d, x, y, z); if (v > best) { best = v; by = d; } }
    return [best, by];
  };
  const hash = toHex(sha256(new TextEncoder().encode(JSON.stringify(patches.map(d => [d.id, d.centre.map(g5), d.normal.map(g5), g5(d.depth), g5(d.core), g5(d.falloff)]))))).slice(0, 16);
  return {
    patches, hash,
    depthAt: p => deepest(p[0], p[1], p[2])[0],
    apply(positions) {
      const out = Float32Array.from(positions as ArrayLike<number>);
      for (let i = 0; i + 2 < out.length; i += 3) {
        const [v, d] = deepest(positions[i]!, positions[i + 1]!, positions[i + 2]!);
        if (d) { out[i] = positions[i]! - d.normal[0] * v; out[i + 1] = positions[i + 1]! - d.normal[1] * v; out[i + 2] = positions[i + 2]! - d.normal[2] * v; }
      }
      return out;
    },
  };
}
