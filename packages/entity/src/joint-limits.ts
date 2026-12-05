// Human limbs, by construction: the range of motion a person has, measured on any posed body, enforced by the limb
// solver, and kept between targets by the path planner. Rig-agnostic: it works on joint positions and body axes, so a
// KEEL rig, SKYWAY's film driver, a standing actor or a recipe-generated body all go through the same checks.
//
//   romFor(recipe)            the range of motion for a body (sex, age band, flexibility), soft and hard limits
//   measurePose(pose)         every joint as anatomical angles (degrees)
//   checkPose(angles, rom)    what is past a hard limit (red) or inside the soft band (amber)
//   createLimbMonitor(...)    the same per frame, plus what only shows between frames: pole flips (the bend plane's
//                             normal changing sign), swivel jumps, joint pops, bone stretch, limbs inside or swept
//                             through a body (one's own trunk, pelvis, head, thighs; another person)
//   anatomicalPole(...)       the elbow / knee direction for a reach, from the body's anatomy: a swing field whose
//                             one singular direction points into the trunk, where no hand or foot can be, so it never
//                             flips across a reachable line
//   solveLimb(...)            two-bone IK on that pole (optionally carried from the previous frame), held to the ROM;
//                             what the limb can't reach without breaking a limit is helped by the clavicle / pelvis and
//                             then returned as the residual, never bent into an inhuman pose
//   planLimbPath(...)         the hand (or foot) between two targets: interpolated in joint space under the limits,
//                             checked against body cores and boundary capsules, routed via the side of the body when
//                             the direct way goes through it, timed min-jerk
//
// Conventions. Body axes are {o, left, up, fwd} (unit, right-handed: left x up = fwd). Per limb, everything is measured
// in that side's "outward" coordinates [out, up, fwd] (out = the body's left for the left limbs, its right for the
// right ones), so one set of numbers and signs serves both sides (the right side's coordinates are the mirror image).
// Angles are degrees. Signs: shoulder plane 0 forward flexion, +90 abduction, +-180 behind; humeral / hip twist
// + internal; elbow / knee flexion + (0 straight); pronation + (palm turning down from thumb-up); wrist extension +
// (toward the back of the hand), ulnar deviation +; hip flexion + forward, abduction + out; ankle dorsiflexion + (toes
// up), inversion +; spine / neck flexion + forward, lateral bend + toward the left, twist + toward the left.
//
// Sources for the tables: AAOS normal ROM; Soucie et al. 2011 (Haemophilia 17:500, healthy ROM by sex and age band);
// Engin & Chen 1986 and Wang et al. 1998 (the shoulder's sinus cone: the most elevation reachable in each plane);
// Boone & Azen 1979 (age); Kendall (functional internal rotation, hand behind the back). Rounded.
// Pure and deterministic: no Math.random, no clocks, the KEEL deterministic trig (dmath) for every angle.

import { dacos, dasin, datan2, dcos, dsin } from "@keel-engine/core";

export type V3 = readonly [number, number, number];
type M3 = [number, number, number];
export type Side = "left" | "right";
export type LimbKind = "arm" | "leg";
export interface BodyAxes { readonly o: V3; readonly left: V3; readonly up: V3; readonly fwd: V3 }

const D2R = Math.PI / 180, R2D = 180 / Math.PI;
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: V3, b: V3): M3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const add = (a: V3, b: V3): M3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a: V3, b: V3): M3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const scl = (a: V3, s: number): M3 => [a[0] * s, a[1] * s, a[2] * s];
const len = (a: V3) => Math.sqrt(dot(a, a));
const unit = (a: V3): M3 => { const l = len(a); return l > 1e-12 ? [a[0] / l, a[1] / l, a[2] / l] : [0, 0, 0]; };
const clamp = (x: number, lo: number, hi: number) => Math.min(hi, Math.max(lo, x));
const acosD = (c: number) => dacos(clamp(c, -1, 1)) * R2D;
const lerp = (a: number, b: number, t: number) => a + (b - a) * t;
const mix3 = (a: V3, b: V3, t: number): M3 => [lerp(a[0], b[0], t), lerp(a[1], b[1], t), lerp(a[2], b[2], t)];
/** Rotate v about unit axis k by a (radians, Rodrigues). */
const rot = (v: V3, k: V3, a: number): M3 => { const c = dcos(a), s = dsin(a); return add(add(scl(v, c), scl(cross(k, v), s)), scl(k, dot(k, v) * (1 - c))); };
/** Signed angle (degrees) from a to b about axis n (a, b perpendicular to n). */
const signed = (a: V3, b: V3, n: V3) => datan2(dot(cross(a, b), n), dot(a, b)) * R2D;
/** The shortest rotation taking unit a onto unit b, applied to v (undefined only for b = -a: returns v rotated 180 about any normal). */
function swingApply(a: V3, b: V3, v: V3): M3 {
  const k = cross(a, b), s = len(k), c = dot(a, b);
  if (s < 1e-9) return c > 0 ? [v[0], v[1], v[2]] : rot(v, unit(Math.abs(a[0]) < .9 ? cross(a, [1, 0, 0]) : cross(a, [0, 1, 0])), Math.PI);
  return rot(v, scl(k, 1 / s), datan2(s, c));
}
/** The side's outward coordinates of a world direction: [out, up, fwd]. */
export const outward = (ax: BodyAxes, side: Side, v: V3): M3 => [dot(v, ax.left) * (side === "left" ? 1 : -1), dot(v, ax.up), dot(v, ax.fwd)];
/** Back to a world direction. */
export const fromOutward = (ax: BodyAxes, side: Side, c: V3): M3 => add(add(scl(ax.left, c[0] * (side === "left" ? 1 : -1)), scl(ax.up, c[1])), scl(ax.fwd, c[2]));
const bodyLocal = (ax: BodyAxes, v: V3): M3 => [dot(v, ax.left), dot(v, ax.up), dot(v, ax.fwd)];
/** Smoothstep. */
const sstep = (a: number, b: number, x: number) => { const t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };

// ======================================================================================== range of motion

export type Range = readonly [number, number];
/** A body's range of motion (degrees). `soft` is the band inside each hard limit where cost rises (amber). */
export interface LimbRom {
  readonly profile: string;
  readonly soft: number;
  /** The shoulder's sinus cone: the most elevation from hanging reachable in each plane of elevation [plane, max]
   *  (cyclic over -180..180), and the humeral rotation (+ internal). */
  readonly shoulder: { readonly cone: readonly (readonly [number, number])[]; readonly twist: Range };
  readonly elbow: { readonly flex: Range; readonly pron: Range; readonly twistPerBone: number };
  /** extension + (toward the back of the hand) / palmar flexion -; ulnar deviation + / radial - */
  readonly wrist: { readonly flex: Range; readonly dev: Range };
  readonly hip: { readonly flex: Range; readonly abd: Range; readonly twist: Range };
  readonly knee: { readonly flex: Range };
  /** dorsiflexion (+ toes up) / inversion (+); `turn`: the foot's yaw off the knee's plane at full knee flexion
   *  (tibial rotation + subtalar; ~ a third of it with the knee straight). */
  readonly ankle: { readonly flex: Range; readonly dev: Range; readonly turn: number };
  /** the trunk (chest against pelvis: lumbar + thoracic) and the neck (head against chest) */
  readonly spine: { readonly flex: Range; readonly lat: number; readonly twist: number };
  readonly neck: { readonly flex: Range; readonly lat: number; readonly twist: number };
  /** finger joints (MCP / PIP / DIP / spread, thumb CMC / MCP / IP / spread): rig angle conventions vary, so a rig
   *  may pass its own (SKYWAY's film hand does). */
  readonly fingers: { readonly mcp: Range; readonly pip: Range; readonly dip: Range; readonly spread: Range; readonly tcmc: Range; readonly tmcp: Range; readonly tip: Range; readonly tspread: Range };
  /** The longest a bone may read off its rest length (fraction). */
  readonly stretch: number;
  /** population bands replacing a range's end ("elbow.pron.hi" ...): amber past mean + 1 SD, red past the clamp */
  readonly bands?: Readonly<Record<string, RomBand>>;
}

// ======================================================================================== population bands

/** A joint motion as a population band: the mean and SD of healthy adults (20-44) of one sex, the hard clamp (red past
 *  it; default mean + 2 SD), its source and how far it is checked. A pose past mean + 1 SD is amber (unusual for the
 *  population, still human), past the clamp red. `side`: "hi" bands the range's positive end, "lo" its negative end
 *  (as a positive magnitude). */
export interface RomBand {
  readonly key: string; readonly side: "hi" | "lo"; readonly sex: "male" | "female";
  readonly mean: number; readonly sd: number; readonly clamp: number;
  readonly source: string; readonly url: string;
  /** verified: the number is on the cited page; derived: computed from it (the note says how); unverified: not checked */
  readonly status: { readonly mean: "verified" | "derived" | "unverified"; readonly sd: "verified" | "derived" | "unverified" };
  readonly note?: string;
}
const CDC = "CDC Normal Joint Range of Motion Study (Soucie et al., Haemophilia 2011;17:500-507), reference values, ages 20-44";
const CDC_URL = "https://archive.cdc.gov/www_cdc_gov/ncbddd/jointrom/index.html";
/** SD from the page's 95 % CI of the mean: half-width x sqrt(n) / 1.96, with n = 84 (674 subjects over 2 sexes x 4 age
 *  bands; the page gives no per-cell n, so the SD is derived, not verified). */
const sdOfCI = (lo: number, hi: number, n = 84) => ((hi - lo) / 2) * Math.sqrt(n) / 1.96;
const cdc = (key: string, side: "hi" | "lo", sex: "male" | "female", mean: number, lo: number, hi: number): RomBand => {
  const sd = sdOfCI(lo, hi);
  return { key, side, sex, mean, sd, clamp: mean + 2 * sd, source: CDC, url: CDC_URL, status: { mean: "verified", sd: "derived" },
    note: `mean ${mean} (95% CI ${lo}-${hi}) as listed; SD from the CI with n=84 assumed` };
};
/** The bands with a checked source (CDC table, ages 20-44, both sexes). checkPose uses the forearm's (pronation,
 *  supination); the others are listed for the tables' next revision -- switching a hard limit to its band moves gate
 *  verdicts, so it is done row by row. */
export const ROM_BANDS: readonly RomBand[] = [
  cdc("elbow.pron", "hi", "male", 76.9, 75.6, 78.2), cdc("elbow.pron", "hi", "female", 82.0, 81.0, 83.0),
  cdc("elbow.pron", "lo", "male", 85.0, 83.8, 86.2), cdc("elbow.pron", "lo", "female", 90.6, 89.2, 92.0),
  cdc("elbow.flex", "hi", "male", 144.6, 143.6, 145.6), cdc("elbow.flex", "hi", "female", 150.0, 149.1, 150.9),
  cdc("elbow.flex", "lo", "male", 0.8, 0.1, 1.5), cdc("elbow.flex", "lo", "female", 4.7, 3.9, 5.5),
  cdc("shoulder.flex", "hi", "male", 168.8, 167.3, 170.3), cdc("shoulder.flex", "hi", "female", 172.0, 170.9, 173.1),
  cdc("hip.flex", "hi", "male", 130.4, 129.0, 131.8), cdc("hip.flex", "hi", "female", 133.8, 132.5, 135.1),
  cdc("hip.flex", "lo", "male", 17.4, 16.3, 18.5), cdc("hip.flex", "lo", "female", 18.1, 17.0, 19.2),
  cdc("knee.flex", "hi", "male", 137.7, 136.5, 138.9), cdc("knee.flex", "hi", "female", 141.9, 140.9, 142.9),
  cdc("knee.flex", "lo", "male", 1.0, 0.6, 1.4), cdc("knee.flex", "lo", "female", 1.6, 1.1, 2.1),
  cdc("ankle.flex", "hi", "male", 12.7, 11.6, 13.8), cdc("ankle.flex", "hi", "female", 13.8, 12.9, 14.7),
  cdc("ankle.flex", "lo", "male", 54.6, 53.2, 56.0), cdc("ankle.flex", "lo", "female", 62.1, 60.6, 63.6),
];
/** The bands checkPose applies (key.side -> band), by sex. */
const BANDS_USED = ["elbow.pron"];
const bandsOf = (sex: "male" | "female") => Object.fromEntries(ROM_BANDS.filter((b) => b.sex === sex && BANDS_USED.includes(b.key)).map((b) => [`${b.key}.${b.side}`, b]));

/** Healthy adult (20-44) male. The shoulder cone per Engin & Chen / Wang: flexion and abduction to ~170, horizontal
 *  abduction ~45 behind the frontal plane, extension 60, the arm across the front only as far as the trunk allows
 *  (low) but across the chest when raised (horizontal adduction to ~50 past forward). */
const ADULT_MALE: LimbRom = {
  profile: "adult-male", soft: 8,
  shoulder: {
    cone: [[-180, 60], [-150, 52], [-120, 38], [-90, 22], [-60, 135], [-45, 150], [-30, 165], [0, 170], [45, 170], [90, 170], [120, 140], [135, 110], [150, 75], [165, 64]],
    // (internal to 95: the hand behind the back, Kendall's functional IR; external 90)
    twist: [-90, 95],
  },
  // (pronation / supination: the CDC bands, ROM_BANDS; the range's ends are their clamps)
  elbow: { flex: [-2, 145], pron: [-(85.0 + 2 * sdOfCI(83.8, 86.2)), 76.9 + 2 * sdOfCI(75.6, 78.2)], twistPerBone: 60 },
  wrist: { flex: [-80, 70], dev: [-20, 30] },
  // (extension to 30: AAOS; gait reaches 20-25 at toe-off with the pelvis tilting forward)
  hip: { flex: [-30, 125], abd: [-30, 45], twist: [-45, 40] },
  knee: { flex: [-2, 140] },
  ankle: { flex: [-50, 20], dev: [-15, 30], turn: 35 },
  spine: { flex: [-25, 75], lat: 35, twist: 35 },
  neck: { flex: [-65, 55], lat: 45, twist: 80 },
  fingers: { mcp: [-20, 90], pip: [0, 105], dip: [-5, 80], spread: [-20, 20], tcmc: [-40, 50], tmcp: [-10, 60], tip: [-15, 80], tspread: [-35, 35] },
  stretch: 0.015,
  bands: bandsOf("male"),
};
/** Women: a few degrees more almost everywhere, more elbow and knee hyperextension (Soucie 2011). */
const ADULT_FEMALE: LimbRom = {
  ...ADULT_MALE, profile: "adult-female",
  shoulder: { cone: ADULT_MALE.shoulder.cone.map(([p, e]) => [p, Math.min(178, e + 5)] as const), twist: [-95, 100] },
  elbow: { flex: [-8, 150], pron: [-(90.6 + 2 * sdOfCI(89.2, 92.0)), 82.0 + 2 * sdOfCI(81.0, 83.0)], twistPerBone: 60 },
  wrist: { flex: [-85, 75], dev: [-22, 35] },
  hip: { flex: [-32, 128], abd: [-32, 48], twist: [-48, 44] },
  knee: { flex: [-5, 145] },
  ankle: { flex: [-55, 22], dev: [-15, 35], turn: 38 },
  spine: { flex: [-32, 83], lat: 40, twist: 37 },
  neck: { flex: [-70, 60], lat: 47, twist: 85 },
  fingers: { mcp: [-30, 90], pip: [0, 110], dip: [-8, 85], spread: [-22, 22], tcmc: [-45, 50], tmcp: [-15, 65], tip: [-20, 85], tspread: [-35, 35] },
  bands: bandsOf("female"),
};

/** What a body recipe says about its range: sex, age (years) or band, and a flexibility scalar (-1 stiff .. +1
 *  supple, 0 typical: about +-12 %). */
export interface RomRecipe {
  readonly sex?: "female" | "male";
  readonly age?: number;
  readonly flexibility?: number;
  /** A recipe's own per-joint overrides, merged last. */
  readonly overrides?: Partial<Omit<LimbRom, "profile">>;
}
/** The age band's share of the adult range (Soucie 2011 / Boone & Azen: children a little more, a steady loss after 45). */
export function ageScale(age: number | undefined): number {
  if (age === undefined || !Number.isFinite(age)) return 1;
  if (age < 13) return 1.08;
  if (age < 20) return lerp(1.08, 1.03, (age - 13) / 7);
  if (age < 45) return lerp(1.03, 1, sstep(20, 30, age));
  if (age < 70) return lerp(1, 0.9, (age - 45) / 25);
  return Math.max(0.78, lerp(0.9, 0.82, (age - 70) / 20));
}
const scaleRange = (r: Range, k: number): Range => [r[0] * k, r[1] * k];
/** The range of motion for a body. Pure: the same recipe always gives the same numbers. */
export function romFor(recipe: RomRecipe = {}): LimbRom {
  const base = recipe.sex === "female" ? ADULT_FEMALE : ADULT_MALE;
  const k = ageScale(recipe.age) * (1 + 0.12 * clamp(recipe.flexibility ?? 0, -1, 1));
  const age = recipe.age === undefined ? "" : `-${Math.round(recipe.age)}y`, flex = recipe.flexibility ? `-f${recipe.flexibility}` : "";
  const scaled: LimbRom = k === 1 ? base : {
    ...base, profile: base.profile + age + flex,
    // (the cone scales its reach above the hanging arm; the over-the-head end never passes 178)
    shoulder: { cone: base.shoulder.cone.map(([p, e]) => [p, Math.min(178, e * k)] as const), twist: scaleRange(base.shoulder.twist, k) },
    elbow: { ...base.elbow, flex: [base.elbow.flex[0] * k, Math.min(160, base.elbow.flex[1] * Math.sqrt(k))], pron: scaleRange(base.elbow.pron, k) },
    wrist: { flex: scaleRange(base.wrist.flex, k), dev: scaleRange(base.wrist.dev, k) },
    hip: { flex: scaleRange(base.hip.flex, k), abd: scaleRange(base.hip.abd, k), twist: scaleRange(base.hip.twist, k) },
    knee: { flex: [base.knee.flex[0] * k, Math.min(160, base.knee.flex[1] * Math.sqrt(k))] },
    ankle: { flex: scaleRange(base.ankle.flex, k), dev: scaleRange(base.ankle.dev, k), turn: base.ankle.turn * k },
    spine: { flex: scaleRange(base.spine.flex, k), lat: base.spine.lat * k, twist: base.spine.twist * k },
    neck: { flex: scaleRange(base.neck.flex, k), lat: base.neck.lat * k, twist: base.neck.twist * k },
  };
  return recipe.overrides ? { ...scaled, ...recipe.overrides, profile: scaled.profile + "+recipe" } as LimbRom : scaled;
}
/** The shoulder cone's most elevation in a plane (degrees; cyclic linear interpolation over the table). */
export function shoulderMaxElevation(rom: LimbRom, plane: number): number {
  const c = rom.shoulder.cone, n = c.length;
  let p = plane; while (p < -180) p += 360; while (p > 180) p -= 360;
  for (let i = 0; i < n; i++) {
    const a = c[i]!, b = c[(i + 1) % n]!, pa = a[0], pb = i + 1 < n ? b[0] : b[0] + 360;
    const q = p < pa ? p + 360 : p;
    if (q >= pa && q <= pb) return lerp(a[1], b[1], (q - pa) / (pb - pa));
  }
  return c[0]![1];
}

// ======================================================================================== measuring a pose

export interface ArmIn {
  readonly shoulder: V3; readonly elbow: V3; readonly wrist: V3;
  /** The hand: `fwd` along the fingers, `dorsal` out of the back of the hand (world). */
  readonly hand?: { readonly fwd: V3; readonly dorsal: V3 };
  /** A rig's own exact decomposition (degrees), used instead of the hand-frame estimate. */
  readonly pron?: number; readonly wristFlex?: number; readonly wristDev?: number; readonly twistPerBone?: number;
  /** A rig's own humeral rotation (degrees, + internal) in the clinical convention (the forearm against the torso's
   *  forward made perpendicular to the humerus: 0 with the forearm forward at the side and at 90 abduction), NaN where it
   *  has none. The range check reads it instead of the swing-twist, which overstates rotation between the flexion and
   *  abduction planes (Codman: a forward-and-out arm with the forearm down reads ~130 swing-twist, ~90 clinically). */
  readonly rotation?: number;
  /** Finger joint angles (degrees) per chain [MCP/CMC, PIP/MCP, DIP/IP, spread]; the fifth is the thumb. */
  readonly fingers?: readonly (readonly number[])[];
}
export interface LegIn {
  readonly hip: V3; readonly knee: V3; readonly ankle: V3;
  /** The foot: `fwd` heel to toe, `up` out of the instep (world). */
  readonly foot?: { readonly fwd: V3; readonly up: V3 };
}
export interface PoseIn {
  /** The pelvis (hips): the frame the legs and the trunk are measured in. */
  readonly pelvis: BodyAxes;
  /** The chest: the frame the arms and the neck are measured in (default: the pelvis). */
  readonly torso?: BodyAxes;
  readonly head?: BodyAxes;
  readonly arms?: Partial<Record<Side, ArmIn>>;
  readonly legs?: Partial<Record<Side, LegIn>>;
  /** The pelvis's tilt is not known (a seated body whose pelvis is the seat's frame): the trunk's flexion isn't judged. */
  readonly pelvisTiltUnknown?: boolean;
}
export interface ArmAngles {
  elevation: number; plane: number; twist: number; elbow: number;
  /** the rig's clinical humeral rotation, when it gave one (ArmIn.rotation) */
  rotation?: number;
  pron?: number; wristFlex?: number; wristDev?: number; twistPerBone?: number;
  /** the bend plane's normal (outward coordinates of the torso), when the elbow is bent enough to have one */
  normal?: M3;
  /** humerus and forearm lengths */
  upper: number; lower: number;
  fingers?: readonly (readonly number[])[];
}
export interface LegAngles {
  flex: number; abd: number; twist: number; knee: number;
  ankleFlex?: number; ankleDev?: number; footTurn?: number;
  normal?: M3; upper: number; lower: number;
}
export interface PoseAngles {
  arms: Partial<Record<Side, ArmAngles>>;
  legs: Partial<Record<Side, LegAngles>>;
  spine?: { flex: number; lat: number; twist: number; flexKnown: boolean };
  neck?: { flex: number; lat: number; twist: number };
  /** the pose's pelvis tilt is unknown (seated): hip flexion and trunk flexion are read against the upright body */
  pelvisTiltUnknown?: boolean;
}

/** The bend has a plane when the middle joint is bent past this (degrees). */
export const BEND_DEFINED = 12;

/** Swing-twist of a limb's long axis from hanging straight down: the swing as a rotation vector (outward coordinates,
 *  radians) and the twist (degrees) of `perp` (the distal bone's direction off the axis) from the hanging limb's
 *  reference `ref0` carried along the swing. */
function swingTwist(axis: V3, perp: V3 | undefined, ref0: V3) {
  const r0: V3 = [0, -1, 0];
  const k = cross(r0, axis), s = len(k), c = dot(r0, axis), ang = datan2(s, c);
  const w: M3 = s > 1e-9 ? scl(k, ang / s) : [0, 0, 0];
  if (!perp) return { w, twist: undefined as number | undefined };
  // (overhead, within 2 deg of straight up, the carried reference is undefined: no twist reading)
  if (ang > Math.PI - 2 * D2R) return { w, twist: undefined };
  const ref = swingApply(r0, axis, ref0);
  return { w, twist: signed(ref, perp, axis) };
}

export function measureArm(side: Side, torso: BodyAxes, a: ArmIn): ArmAngles {
  const o = (v: V3) => outward(torso, side, v);
  const U = sub(a.elbow, a.shoulder), F = sub(a.wrist, a.elbow);
  const u = unit(o(U)), f = unit(o(F));
  const elevation = acosD(-u[1]), plane = datan2(u[0], u[2]) * R2D;
  const elbow = acosD(dot(u, f));
  const fp = unit(sub(f, scl(u, dot(f, u))));
  // (forearm flexing forward off a hanging humerus is twist 0; + internal: the forearm toward the belly)
  const st = swingTwist(u, elbow > BEND_DEFINED ? fp : undefined, [0, 0, 1]);
  const out: ArmAngles = { elevation, plane, twist: st.twist ?? NaN, elbow, upper: len(U), lower: len(F) };
  if (elbow > BEND_DEFINED) out.normal = unit(cross(u, f));
  if (a.fingers) out.fingers = a.fingers;
  if (a.pron !== undefined) out.pron = a.pron;
  if (a.rotation !== undefined && Number.isFinite(a.rotation)) out.rotation = a.rotation;
  if (a.wristFlex !== undefined) out.wristFlex = a.wristFlex;
  if (a.wristDev !== undefined) out.wristDev = a.wristDev;
  if (a.twistPerBone !== undefined) out.twistPerBone = a.twistPerBone;
  if (a.hand && (a.pron === undefined || a.wristFlex === undefined)) {
    // the hinge axis (medial for a forward-flexed elbow); straight, the one the humerus's swing carries
    let h = elbow > BEND_DEFINED ? unit(cross(u, f)) : unit(cross(u, swingApply([0, -1, 0], u, [0, 0, 1])));
    if (len(h) < .5) h = [-1, 0, 0];
    const neutral = unit(sub(scl(h, -1), scl(f, dot(scl(h, -1), f))));   // thumb-up dorsal: out of the elbow's side
    const hd = o(a.hand.dorsal), hf = unit(o(a.hand.fwd));
    const dp = unit(sub(hd, scl(f, dot(hd, f))));
    if (len(dp) > .5 && out.pron === undefined) out.pron = signed(neutral, dp, f);
    const d = len(dp) > .5 ? dp : neutral, radial = cross(f, d);
    if (out.wristFlex === undefined) out.wristFlex = datan2(dot(hf, d), dot(hf, f)) * R2D;
    if (out.wristDev === undefined) out.wristDev = -dasin(clamp(dot(hf, radial), -1, 1)) * R2D;
  }
  return out;
}

export function measureLeg(side: Side, pelvis: BodyAxes, l: LegIn): LegAngles {
  const o = (v: V3) => outward(pelvis, side, v);
  const T = sub(l.knee, l.hip), S = sub(l.ankle, l.knee);
  const t = unit(o(T)), sh = unit(o(S));
  const knee = acosD(dot(t, sh));
  const sp = unit(sub(sh, scl(t, dot(sh, t))));
  // (the shin folding back behind a hanging thigh is twist 0; + internal: the knee turning in)
  const st = swingTwist(t, knee > BEND_DEFINED ? sp : undefined, [0, 0, -1]);
  const out: LegAngles = { flex: -st.w[0] * R2D, abd: st.w[2] * R2D, twist: st.twist ?? NaN, knee, upper: len(T), lower: len(S) };
  if (knee > BEND_DEFINED) out.normal = unit(cross(t, sh));
  if (l.foot) {
    const ff = unit(o(l.foot.fwd)), fu = unit(o(l.foot.up)), shinUp = scl(sh, -1);
    out.ankleFlex = dasin(clamp(dot(ff, shinUp), -1, 1)) * R2D;
    const u1 = unit(sub(shinUp, scl(ff, dot(shinUp, ff))));
    // (inversion turns the sole toward the midline: the instep's up rolls out, about the foot's forward)
    if (len(u1) > .5) out.ankleDev = signed(u1, fu, ff) * -1;
    // the foot's yaw off the knee's plane (the plane of the thigh and the shin; straight legs: the pelvis forward)
    const kneeFwd = knee > BEND_DEFINED ? unit(sub(scl(t, -1), scl(sh, dot(scl(t, -1), sh)))) : [0, 0, 1] as M3;
    const kf = unit(sub(kneeFwd, scl(sh, dot(kneeFwd, sh)))), fh = unit(sub(ff, scl(sh, dot(ff, sh))));
    if (len(kf) > .5 && len(fh) > .5) out.footTurn = signed(kf, fh, scl(sh, -1));
  }
  return out;
}

/** One frame against another as flexion / lateral bend / twist (degrees): the swing of `b.up` off `a.up`, and the
 *  twist of `b.fwd` about it. */
function relative(a: BodyAxes, b: BodyAxes) {
  const up = bodyLocal(a, b.up), fw = bodyLocal(a, b.fwd);
  const k = cross([0, 1, 0], up), s = len(k), ang = datan2(s, up[1]);
  const w = s > 1e-9 ? scl(k, ang / s) : [0, 0, 0] as M3;
  const ref = swingApply([0, 1, 0], up, [0, 0, 1]);
  return { flex: w[0] * R2D, lat: -w[2] * R2D, twist: signed(ref, unit(sub(fw, scl(up, dot(fw, up)))), up) };
}

export function measurePose(p: PoseIn): PoseAngles {
  const torso = p.torso ?? p.pelvis;
  const out: PoseAngles = { arms: {}, legs: {} };
  for (const side of ["left", "right"] as const) {
    const a = p.arms?.[side]; if (a) out.arms[side] = measureArm(side, torso, a);
    const l = p.legs?.[side]; if (l) out.legs[side] = measureLeg(side, p.pelvis, l);
  }
  if (p.torso) out.spine = { ...relative(p.pelvis, p.torso), flexKnown: !p.pelvisTiltUnknown };
  if (p.pelvisTiltUnknown) out.pelvisTiltUnknown = true;
  if (p.head) out.neck = relative(torso, p.head);
  return out;
}

// ======================================================================================== checking a pose

export type Severity = "red" | "amber";
export interface LimbFinding {
  /** e.g. "arm.left.shoulder", "leg.right.knee", "spine", "neck", "arm.left.finger.index.PIP" */
  readonly joint: string;
  /** what: cone, twist, flex, reverse-bend, pole-flip, swivel-jump, pop, stretch, inside-body, swept-through-body */
  readonly kind: string;
  readonly severity: Severity;
  readonly value: number;
  readonly limit: Range;
  /** how far past the hard limit (degrees, or metres for the geometric kinds); for amber, how deep in the soft band */
  readonly excess: number;
  readonly note?: string;
}
const NAMES = ["index", "middle", "ring", "little", "thumb"];

/** Every joint past a hard limit (red), and with `amber`, inside its soft band. */
export function checkPose(a: PoseAngles, rom: LimbRom, { amber = false }: { amber?: boolean } = {}): LimbFinding[] {
  const out: LimbFinding[] = [];
  const S = rom.soft;
  const range = (joint: string, kind: string, v: number | undefined, r: Range, note?: string, band?: string) => {
    if (v === undefined || !Number.isFinite(v)) return;
    const over = v > r[1] ? v - r[1] : v < r[0] ? r[0] - v : 0;
    const B = band ? rom.bands?.[`${band}.${v >= 0 ? "hi" : "lo"}`] : undefined;
    if (over > 0.05) out.push({ joint, kind, severity: "red", value: v, limit: r, excess: over, ...(note ? { note } : {}) });
    else if (B) {
      // (a population band: amber past mean + 1 SD, for the share of healthy adults beyond it)
      const past = Math.abs(v) - (B.mean + B.sd);
      if (amber && past > 0) out.push({ joint, kind, severity: "amber", value: v, limit: r, excess: past, note: `past the ${B.sex} mean + 1 SD (${(B.mean + B.sd).toFixed(1)}): ${B.source}` });
    } else if (amber) {
      const inner = Math.min(v - r[0], r[1] - v);
      if (inner < S) out.push({ joint, kind, severity: "amber", value: v, limit: r, excess: S - inner, ...(note ? { note } : {}) });
    }
  };
  for (const side of ["left", "right"] as const) {
    const A = a.arms[side];
    if (A) {
      const j = `arm.${side}`;
      const emax = shoulderMaxElevation(rom, A.plane);
      // (near hanging the plane is meaningless: the cone is judged from 20 deg of elevation)
      if (A.elevation > 20 || emax < 20) range(`${j}.shoulder`, "cone", A.elevation, [0, emax], `plane ${A.plane.toFixed(0)}`);
      if (A.elbow > BEND_DEFINED && Math.abs(A.twist) > 135) {
        out.push({ joint: `${j}.elbow`, kind: "reverse-bend", severity: "red", value: A.twist, limit: rom.shoulder.twist, excess: Math.abs(A.twist) - 135, note: "the forearm folds toward the back of the upper arm" });
      } else range(`${j}.shoulder`, "twist", A.rotation ?? A.twist, rom.shoulder.twist);
      range(`${j}.elbow`, "flex", A.elbow, [0, rom.elbow.flex[1]]);
      range(`${j}.forearm`, "pronation", A.pron, rom.elbow.pron, undefined, "elbow.pron");
      range(`${j}.forearm`, "twist-per-bone", A.twistPerBone, [0, rom.elbow.twistPerBone]);
      range(`${j}.wrist`, "extension", A.wristFlex, rom.wrist.flex);
      range(`${j}.wrist`, "deviation", A.wristDev, rom.wrist.dev);
      A.fingers?.forEach((f, ci) => {
        const F = rom.fingers, n = `${j}.finger.${NAMES[ci] ?? ci}`;
        if (ci === 4) { range(`${n}.CMC`, "flex", f[0], F.tcmc); range(`${n}.MCP`, "flex", f[1], F.tmcp); range(`${n}.IP`, "flex", f[2], F.tip); range(`${n}`, "spread", f[3], F.tspread); }
        else { range(`${n}.MCP`, "flex", f[0], F.mcp); range(`${n}.PIP`, "flex", f[1], F.pip); range(`${n}.DIP`, "flex", f[2], F.dip); range(`${n}`, "spread", f[3], F.spread); }
      });
    }
    const L = a.legs[side];
    if (L) {
      const j = `leg.${side}`;
      // the hip's cone: an ellipse per quadrant in (flexion, abduction)
      // (a seated pelvis tilts back in the seat by up to ~25 deg; with its tilt unknown the thigh is read against the
      // upright body, so flexion gets that much more room)
      const fr = L.flex >= 0 ? rom.hip.flex[1] + (a.pelvisTiltUnknown ? 25 : 0) : -rom.hip.flex[0], ar = L.abd >= 0 ? rom.hip.abd[1] : -rom.hip.abd[0];
      const r = Math.hypot(L.flex / fr, L.abd / ar), sw = Math.hypot(L.flex, L.abd);
      if (r > 1.0005) out.push({ joint: `${j}.hip`, kind: "cone", severity: "red", value: r * 100, limit: [0, 100], excess: sw * (1 - 1 / r), note: `flex ${L.flex.toFixed(0)} abd ${L.abd.toFixed(0)}` });
      else if (amber && sw * (1 / r - 1) < S) out.push({ joint: `${j}.hip`, kind: "cone", severity: "amber", value: r * 100, limit: [0, 100], excess: S - sw * (1 / r - 1) });
      if (L.knee > BEND_DEFINED && Math.abs(L.twist) > 120) {
        out.push({ joint: `${j}.knee`, kind: "reverse-bend", severity: "red", value: L.twist, limit: rom.hip.twist, excess: Math.abs(L.twist) - 120, note: "the shin folds forward of the thigh" });
      } else range(`${j}.hip`, "twist", L.twist, rom.hip.twist);
      range(`${j}.knee`, "flex", L.knee, [0, rom.knee.flex[1]]);
      range(`${j}.ankle`, "flex", L.ankleFlex, rom.ankle.flex);
      range(`${j}.ankle`, "dev", L.ankleDev, rom.ankle.dev);
      if (L.footTurn !== undefined) { const t = rom.ankle.turn * (0.35 + 0.65 * sstep(0, 90, L.knee)); range(`${j}.ankle`, "turn", L.footTurn, [-t, t]); }
    }
  }
  if (a.spine) {
    if (a.spine.flexKnown) range("spine", "flex", a.spine.flex, rom.spine.flex);
    range("spine", "lateral", a.spine.lat, [-rom.spine.lat, rom.spine.lat]);
    range("spine", "twist", a.spine.twist, [-rom.spine.twist, rom.spine.twist]);
  }
  if (a.neck) {
    range("neck", "flex", a.neck.flex, rom.neck.flex);
    range("neck", "lateral", a.neck.lat, [-rom.neck.lat, rom.neck.lat]);
    range("neck", "twist", a.neck.twist, [-rom.neck.twist, rom.neck.twist]);
  }
  return out;
}

/** A soft cost for how near the edges a pose is (0 well inside; rises over the soft band; large past a hard limit):
 *  what the solver and the planner minimise. */
export function poseCost(a: PoseAngles, rom: LimbRom): number {
  let c = 0;
  for (const f of checkPose(a, rom, { amber: true })) c += f.severity === "red" ? 10 + f.excess * f.excess : (f.excess / rom.soft) ** 2;
  return c;
}

// ======================================================================================== body cores (proxies)

/** A capsule (segment a-b, radius r). `owner` names whose body it is ("self", another actor, a car part). */
export interface Capsule { readonly a: V3; readonly b: V3; readonly r: number; readonly name: string; readonly owner?: string }
/** The inner cores of a body (well inside the skin: touching the surface is the contact gate's business, being in a
 *  core is through the body). Built from the pose's own joints, so it fits any body. */
export function bodyCores(p: PoseIn, owner = "self"): Capsule[] {
  const P = p.pelvis, T = p.torso ?? p.pelvis, out: Capsule[] = [];
  const hipsMid = p.legs?.left && p.legs?.right ? scl(add(p.legs.left.hip, p.legs.right.hip), 0.5) : P.o;
  const sh = p.arms?.left && p.arms?.right ? scl(add(p.arms.left.shoulder, p.arms.right.shoulder), 0.5) : add(T.o, scl(T.up, 0.4));
  const halfW = p.arms?.left && p.arms?.right ? len(sub(p.arms.left.shoulder, p.arms.right.shoulder)) / 2 : 0.15;
  // the trunk: two capsules side by side from the waist to under the collarbones (the chest is wider than deep)
  const top = sub(sh, scl(T.up, 0.07)), bot = add(hipsMid, scl(P.up, 0.1)), off = 0.3 * halfW, r = 0.36 * halfW;
  for (const s of [1, -1]) out.push({ a: add(bot, scl(P.left, s * off)), b: add(top, scl(T.left, s * off)), r, name: `trunk.${s > 0 ? "left" : "right"}`, owner });
  // the pelvis between the hip joints
  if (p.legs?.left && p.legs?.right) {
    const l = p.legs.left.hip, rr = p.legs.right.hip, c = scl(add(l, rr), 0.5);
    out.push({ a: mix3(c, l, 0.45), b: mix3(c, rr, 0.45), r: 0.06, name: "pelvis", owner });
    // the thighs' cores (a hand resting on a thigh stays outside)
    for (const side of ["left", "right"] as const) { const L = p.legs[side]!; out.push({ a: mix3(L.hip, L.knee, 0.2), b: mix3(L.hip, L.knee, 0.85), r: 0.04, name: `thigh.${side}`, owner }); }
  }
  if (p.head) out.push({ a: add(p.head.o, scl(p.head.up, 0.02)), b: add(p.head.o, scl(p.head.up, 0.06)), r: 0.065, name: "head", owner });
  return out;
}
/** The closest points of two segments: distance and the parameter on the first. */
function segSeg(p1: V3, q1: V3, p2: V3, q2: V3): { d: number; s: number } {
  const d1 = sub(q1, p1), d2 = sub(q2, p2), r = sub(p1, p2);
  const a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
  let s = 0, t = 0;
  if (a <= 1e-12 && e <= 1e-12) return { d: len(r), s: 0 };
  if (a <= 1e-12) { t = clamp(f / e, 0, 1); }
  else {
    const c = dot(d1, r);
    if (e <= 1e-12) { s = clamp(-c / a, 0, 1); }
    else {
      const b = dot(d1, d2), den = a * e - b * b;
      s = den > 1e-12 ? clamp((b * f - c * e) / den, 0, 1) : 0;
      t = (b * s + f) / e;
      if (t < 0) { t = 0; s = clamp(-c / a, 0, 1); } else if (t > 1) { t = 1; s = clamp((b - c) / a, 0, 1); }
    }
  }
  return { d: len(sub(add(p1, scl(d1, s)), add(p2, scl(d2, t)))), s };
}
/** How deep a segment goes into a capsule (m; <= 0 outside). */
/** Capsules grown by `by` metres (the inner cores out to the skin, or past it for a hand's own thickness). */
export function inflateCapsules(cs: readonly Capsule[], by: number): Capsule[] { return cs.map((c) => ({ ...c, r: c.r + by })); }
/**
 * A hand / foot target moved just out of every capsule it is inside (to the surface + `margin`, along the shortest way
 * out; a few passes for overlapping capsules). For a hand that rests ON a body (hand on the hip, on a thigh): give the
 * skin-level capsules (inflateCapsules(bodyCores(pose), skin)) and the palm's half thickness as the margin, and the
 * hand sits on the surface instead of sinking through the waist. Continuous in the target; pure.
 */
export function clearPoint(p: V3, cs: readonly Capsule[], margin = 0.01, passes = 4): { point: M3; moved: number } {
  let q: M3 = [p[0], p[1], p[2]];
  for (let k = 0; k < passes; k++) {
    let any = false;
    for (const c of cs) {
      const ab = sub(c.b, c.a), L2 = dot(ab, ab), t = L2 > 0 ? Math.max(0, Math.min(1, dot(sub(q, c.a), ab) / L2)) : 0;
      const o = add(c.a, scl(ab, t)), v = sub(q, o), dist = len(v), need = c.r + margin;
      if (dist >= need) continue;
      const n = dist > 1e-9 ? scl(v, 1 / dist) : unit(Math.abs(ab[1]) < 0.9 * Math.sqrt(L2 || 1) ? cross(ab, [0, 1, 0]) : cross(ab, [1, 0, 0]));
      q = add(o, scl(n, need)); any = true;
    }
    if (!any) break;
  }
  return { point: q, moved: len(sub(q, p)) };
}
export function segmentDepth(a: V3, b: V3, c: Capsule): number { return c.r - segSeg(a, b, c.a, c.b).d; }

// ======================================================================================== a take, frame by frame

export interface LimbSegments { readonly name: string; readonly side: Side; readonly kind: LimbKind; readonly segs: readonly (readonly [V3, V3, string])[] }
/** The parts of a limb that can go through a body (the humerus from a third of the way out: its root is in the
 *  shoulder; the forearm; the hand), and of a leg (the shin; the thigh's far half). */
export function limbSegments(p: PoseIn): LimbSegments[] {
  const out: LimbSegments[] = [];
  for (const side of ["left", "right"] as const) {
    const a = p.arms?.[side];
    if (a) {
      const hand = a.hand ? add(a.wrist, scl(unit(a.hand.fwd), 0.08)) : add(a.wrist, scl(unit(sub(a.wrist, a.elbow)), 0.08));
      out.push({ name: `arm.${side}`, side, kind: "arm", segs: [[mix3(a.shoulder, a.elbow, 0.4), a.elbow, "upper arm"], [a.elbow, a.wrist, "forearm"], [a.wrist, hand, "hand"]] });
    }
    const l = p.legs?.[side];
    if (l) out.push({ name: `leg.${side}`, side, kind: "leg", segs: [[mix3(l.hip, l.knee, 0.5), l.knee, "thigh"], [l.knee, l.ankle, "shin"]] });
  }
  return out;
}
/** Which cores a limb may not enter: an arm none of its own body's (the shoulder's own trunk core is avoided by
 *  starting the humerus a third of the way out); a leg the other thigh, the trunk and the head, not its own thigh. */
const coreApplies = (seg: LimbSegments, c: Capsule) => c.owner !== "self" || (seg.kind === "arm" || (c.name !== `thigh.${seg.side}` && c.name !== "pelvis"));

export interface MonitorOptions {
  readonly rom: LimbRom;
  /** frames per second of the samples (the velocity checks scale by it) */
  readonly fps: number;
  /** extra capsules: other people's cores, the car's boundary cores (default none) */
  readonly obstacles?: (t: number) => readonly Capsule[];
  /** core depth that counts as inside (m, default 0.004) */
  readonly depth?: number;
  /** speed past which a joint "pops" (m/s, relative to its parent frame; default 8: a fast hand in a toss reaches 6-7) */
  readonly popSpeed?: number;
  /** swivel rate past which the bend plane "jumps" (deg/s, default 720) */
  readonly swivelRate?: number;
  /** the body's record bone lengths (m), by bone joint name ("leg.left.thigh", "leg.right.shin", "arm.left.humerus",
   *  "arm.left.forearm"): a bone given here is held to its record within `boneTolerance` (absolute), not to the
   *  fraction `rom.stretch` of its first sampled length */
  readonly boneLengths?: Readonly<Partial<Record<string, number>>>;
  /** absolute tolerance on a record bone length (m, default 0.0005: half a millimetre) */
  readonly boneTolerance?: number;
  readonly amber?: boolean;
}
export interface LimbEvent extends LimbFinding { readonly t: number }
export interface LimbMonitor {
  /** Check one frame (in time order); `t` seconds. Returns its findings. A gap of more than 3 frames (a cut, a seek)
   *  restarts the between-frame checks. */
  push(t: number, pose: PoseIn, angles?: PoseAngles): LimbEvent[];
  readonly events: readonly LimbEvent[];
}
/** A bone off its record length by more than `tol` (m, absolute; default 0.5 mm): a "stretch" finding in mm, or none. */
export function boneLengthFinding(joint: string, length: number, record: number, tol = 0.0005): Omit<LimbEvent, "t"> | undefined {
  const dv = length - record;
  if (Math.abs(dv) <= tol) return undefined;
  return { joint, kind: "stretch", severity: "red", value: dv * 1000, limit: [-tol * 1000, tol * 1000], excess: (Math.abs(dv) - tol) * 1000, note: `mm off its record length ${(record * 1000).toFixed(1)} mm` };
}
/** Every bone of a pose against the record lengths (absolute tolerance, default 0.5 mm): the bone-length gate. */
export function checkBoneLengths(pose: PoseIn, record: Readonly<Partial<Record<string, number>>>, tol = 0.0005): Omit<LimbEvent, "t">[] {
  const A = measurePose(pose), out: Omit<LimbEvent, "t">[] = [];
  for (const side of ["left", "right"] as const) {
    for (const [j, v] of [[`arm.${side}.humerus`, A.arms[side]?.upper], [`arm.${side}.forearm`, A.arms[side]?.lower], [`leg.${side}.thigh`, A.legs[side]?.upper], [`leg.${side}.shin`, A.legs[side]?.lower]] as const) {
      const rec = record[j];
      if (v === undefined || rec === undefined) continue;
      const f = boneLengthFinding(j, v, rec, tol);
      if (f) out.push(f);
    }
  }
  return out;
}
export function createLimbMonitor(o: MonitorOptions): LimbMonitor {
  const events: LimbEvent[] = [];
  const dt = 1 / o.fps, depth = o.depth ?? 0.004, popSpeed = o.popSpeed ?? 8, swivelRate = o.swivelRate ?? 720;
  let prevT = -Infinity, prevPose: PoseIn | undefined;
  const lastNormal = new Map<string, { n: M3; t: number }>(), lastPrevNormal = new Map<string, M3 | undefined>();
  const rest = new Map<string, number>();
  return {
    events,
    push(t, pose, angles) {
      const A = angles ?? measurePose(pose);
      const found: LimbEvent[] = checkPose(A, o.rom, { amber: !!o.amber }).map((f) => ({ ...f, t }));
      const cont = prevPose && t - prevT <= 3.5 * dt && t > prevT;
      // ---- the bend plane: its normal (in the parent's outward coordinates) never changes sign
      const limbs: [string, M3 | undefined, number][] = [];
      for (const side of ["left", "right"] as const) {
        const a = A.arms[side]; if (a) limbs.push([`arm.${side}.elbow`, a.normal, a.elbow]);
        const l = A.legs[side]; if (l) limbs.push([`leg.${side}.knee`, l.normal, l.knee]);
      }
      for (const [j, n, flex] of limbs) {
        const last = lastNormal.get(j), prevN = lastPrevNormal.get(j);
        if (!cont) { lastPrevNormal.set(j, n); if (n) lastNormal.set(j, { n, t }); continue; }
        if (n && last) {
          const ang = acosD(dot(n, last.n)), gap = t - last.t;
          if (ang > 90) {
            found.push({ t, joint: j, kind: "pole-flip", severity: "red", value: ang, limit: [0, 90], excess: ang - 90,
              note: prevN ? `the bend plane turned ${ang.toFixed(0)} deg in one frame (flex ${flex.toFixed(0)})` : `the limb straightened and bent again the other way (${ang.toFixed(0)} deg across ${(gap * 1000).toFixed(0)} ms)` });
          } else if (prevN && flex > 30 && ang / Math.max(gap, dt) > swivelRate) {
            found.push({ t, joint: j, kind: "swivel-jump", severity: ang / gap > 2 * swivelRate ? "red" : "amber", value: ang / gap, limit: [0, swivelRate], excess: ang / gap - swivelRate, note: `the elbow/knee swung ${ang.toFixed(0)} deg round the reach in ${(gap * 1000).toFixed(0)} ms` });
          }
        }
        // (a straight limb keeps its last plane for half a second: bending again the other way is the flip)
        if (n) lastNormal.set(j, { n, t }); else if (last && t - last.t > 0.5) lastNormal.delete(j);
        lastPrevNormal.set(j, n);
      }
      // ---- bone lengths
      for (const side of ["left", "right"] as const) {
        for (const [j, v] of [[`arm.${side}.humerus`, A.arms[side]?.upper], [`arm.${side}.forearm`, A.arms[side]?.lower], [`leg.${side}.thigh`, A.legs[side]?.upper], [`leg.${side}.shin`, A.legs[side]?.lower]] as const) {
          if (v === undefined) continue;
          const rec = o.boneLengths?.[j];
          if (rec !== undefined) {
            const f = boneLengthFinding(j, v, rec, o.boneTolerance);
            if (f) found.push({ ...f, t });
            continue;
          }
          const r0 = rest.get(j) ?? (rest.set(j, v), v), dv = v / r0 - 1;
          if (Math.abs(dv) > o.rom.stretch) found.push({ t, joint: j, kind: "stretch", severity: "red", value: dv * 100, limit: [-o.rom.stretch * 100, o.rom.stretch * 100], excess: (Math.abs(dv) - o.rom.stretch) * 100, note: "% of its first length" });
        }
      }
      // ---- pops: the elbow / wrist / knee / ankle against its parent frame
      if (cont && prevPose) {
        const gap = t - prevT;
        const rel = (ax: BodyAxes, p: V3) => bodyLocal(ax, sub(p, ax.o));
        for (const side of ["left", "right"] as const) {
          const a = pose.arms?.[side], pa = prevPose.arms?.[side], T = pose.torso ?? pose.pelvis, PT = prevPose.torso ?? prevPose.pelvis;
          if (a && pa) for (const [n, p, q] of [["elbow", a.elbow, pa.elbow], ["wrist", a.wrist, pa.wrist]] as const) {
            const v = len(sub(rel(T, p), rel(PT, q))) / gap;
            if (v > popSpeed) found.push({ t, joint: `arm.${side}.${n}`, kind: "pop", severity: "red", value: v, limit: [0, popSpeed], excess: v - popSpeed, note: "m/s against the chest" });
          }
          const l = pose.legs?.[side], pl = prevPose.legs?.[side];
          if (l && pl) for (const [n, p, q] of [["knee", l.knee, pl.knee], ["ankle", l.ankle, pl.ankle]] as const) {
            const v = len(sub(rel(pose.pelvis, p), rel(prevPose.pelvis, q))) / gap;
            if (v > popSpeed) found.push({ t, joint: `leg.${side}.${n}`, kind: "pop", severity: "red", value: v, limit: [0, popSpeed], excess: v - popSpeed, note: "m/s against the pelvis" });
          }
        }
      }
      // ---- limbs in a body, and swept through one between frames
      const cores = [...bodyCores(pose), ...(o.obstacles?.(t) ?? [])];
      const segsNow = limbSegments(pose), segsPrev = cont && prevPose ? limbSegments(prevPose) : undefined;
      for (const L of segsNow) {
        const before = segsPrev?.find((x) => x.name === L.name);
        L.segs.forEach(([p, q, part], i) => {
          for (const c of cores) {
            if (!coreApplies(L, c)) continue;
            const dIn = segmentDepth(p, q, c);
            if (dIn > depth) { found.push({ t, joint: `${L.name}.${part.replace(" ", "-")}`, kind: "inside-body", severity: "red", value: dIn, limit: [0, depth], excess: dIn - depth, note: `${part} ${(dIn * 100).toFixed(1)} cm into ${c.owner && c.owner !== "self" ? c.owner + " " : ""}${c.name}` }); continue; }
            // swept: the distal end's path between frames crosses the core while neither frame is in it
            if (before) {
              const q0 = before.segs[i]![1];
              const sweep = segmentDepth(q0, q, c);
              if (sweep > depth && segmentDepth(before.segs[i]![0], q0, c) <= depth) {
                found.push({ t, joint: `${L.name}.${part.replace(" ", "-")}`, kind: "swept-through-body", severity: "red", value: sweep, limit: [0, depth], excess: sweep - depth, note: `${part} passed ${(sweep * 100).toFixed(1)} cm deep through ${c.owner && c.owner !== "self" ? c.owner + " " : ""}${c.name} between frames` });
              }
            }
          }
        });
      }
      prevT = t; prevPose = pose;
      for (const e of found) events.push(e);
      return found;
    },
  };
}

/** Group a take's events into spans (same joint and kind, frames within `gap` seconds), worst first. */
export interface LimbSpan { joint: string; kind: string; severity: Severity; t0: number; t1: number; frames: number; worst: LimbEvent }
export function spansOf(events: readonly LimbEvent[], gap: number): LimbSpan[] {
  const open = new Map<string, LimbSpan>(), out: LimbSpan[] = [];
  for (const e of events) {
    const k = `${e.joint}|${e.kind}|${e.severity}`, s = open.get(k);
    if (s && e.t - s.t1 <= gap + 1e-9) { s.t1 = e.t; s.frames++; if (e.excess > s.worst.excess) s.worst = e; }
    else { const n = { joint: e.joint, kind: e.kind, severity: e.severity, t0: e.t, t1: e.t, frames: 1, worst: e }; open.set(k, n); out.push(n); }
  }
  return out.sort((a, b) => (a.severity === b.severity ? 0 : a.severity === "red" ? -1 : 1) || b.worst.excess - a.worst.excess);
}

// ======================================================================================== the anatomical pole

/**
 * The elbow's (knee's) direction for a reach, from the anatomy alone. A field over reach directions d (outward
 * coordinates): the rest reach a0 and its pole p0 carried to d by the shortest swing. Its only singular direction is
 * -a0, chosen to point into the body (an arm: medially, back and a little up from the shoulder, through the base of
 * the neck; a leg: up, in and back from the hip, through the trunk), where no hand or foot can be. Everywhere a limb
 * can reach the pole is continuous, so the bend plane can't flip as a target moves. Unit, world space.
 */
export const POLE_FIELD: Readonly<Record<LimbKind, { readonly a0: V3; readonly p0: V3 }>> = Object.freeze({
  // (arm: fitted to the elbow's natural direction over twelve reaches -- hanging (back, a touch out), the hip, the
  // wheel and the lips (down and out), out to the side (back and down), across the chest (down), the back pocket
  // (back and out) -- within ~5 deg for the common ones; -a0 is medial, up and back from the shoulder, behind the base of
  // the neck: even a hand on the nape is ~40 deg from it)
  arm: { a0: unit([0.310, -0.5, 0.809]), p0: unit([0.404, -0.701, -0.588]) },
  // (leg: a0 down, a little out and forward; the knee forward over the toes, up and forward when seated)
  leg: { a0: unit([0.35, -1, 0.25]), p0: unit(sub([0.05, 0.25, 1], scl(unit([0.35, -1, 0.25]), dot([0.05, 0.25, 1], unit([0.35, -1, 0.25]))))) },
});
export function anatomicalPole(kind: LimbKind, side: Side, axes: BodyAxes, reach: V3): M3 {
  const F = POLE_FIELD[kind];
  const d = unit(outward(axes, side, reach));
  let p = swingApply(F.a0, d, F.p0);
  // (an arm reaching across the body -- a hand on the belly, the other hip, across the chest -- takes its elbow out to
  // the side: the swing field alone leaves it straight back. The bias grows smoothly with the medial reach and only
  // adds the outward axis, which the field's pole already leans toward there, so the sum never vanishes)
  if (kind === "arm" && d[0] < 0) p = add(p, [-d[0], 0, 0]);
  const pp = unit(sub(p, scl(d, dot(p, d))));
  return fromOutward(axes, side, pp);
}
/**
 * An authored pole kept: exactly the author's pole at the author's rest reach (and its swivel within `near` deg of it),
 * the anatomical field's beyond `far`, eased between. Evolves a rig's fixed pole (which flips as the
 * target passes its pole line) without changing its rest pose. `rest`, `authored` and `reach` are world directions
 * (rest: shoulder to the authored rest hand). Continuous wherever the field is (all reaches outside the body).
 */
export function carriedPole(kind: LimbKind, side: Side, axes: BodyAxes, rest: V3, authored: V3, reach: V3, near = 20, far = 60): M3 {
  const r = unit(rest), d = unit(reach);
  const f0 = anatomicalPole(kind, side, axes, r);
  const a0 = sub(authored, scl(r, dot(authored, r)));
  const off = len(a0) < 1e-6 ? 0 : datan2(dot(cross(f0, unit(a0)), r), dot(f0, unit(a0)));
  // (the author's swivel holds near the rest reach and hands over to the anatomy's away from it: a hand at the belly
  // takes the elbow out to the side, not wherever the hip-rest pole happened to point)
  const u = Math.max(0, Math.min(1, (acosD(dot(r, d)) - near) / (far - near))), k = 1 - u * u * (3 - 2 * u);
  return unit(rot(anatomicalPole(kind, side, axes, d), d, off * k));
}
/**
 * How much of a grip a limb can keep (0..1) for a reach: 1 anywhere a hand can hold, easing to 0 as the reach turns
 * toward the field's singular direction (the body's inside: behind the shoulder, medial and up), `hold` to `drop` deg
 * away from it (45..85: a wide ease, so the hand leaves and returns over several frames as the body turns, measured on
 * the Bay transfer and egress). A rig multiplies a grip's weight by it, so a hand lets go of a rim or a rail the body turns away from
 * (the wheel behind her as she turns out of the seat) instead of dragging the arm through the back to reach it.
 */
export function reachWeight(kind: LimbKind, side: Side, axes: BodyAxes, reach: V3, drop = 45, hold = 85): number {
  const a = poleSingularity(kind, side, axes, reach), u = Math.max(0, Math.min(1, (a - drop) / (hold - drop)));
  return u * u * (3 - 2 * u);
}
/**
 * A rig's own pole, kept where it is anatomical and pulled back where it isn't: its swivel about the reach, measured from
 * the anatomical field's pole, passes unchanged within `keep` degrees, then eases back to the field's (0) as it turns
 * toward the reverse side (180: a knee bending backwards, an elbow forwards). Continuous everywhere, the wrap at 180
 * included, so a pole that crosses behind the limb can't turn the bend plane over. Unit, world space.
 */
export function limitSwivel(kind: LimbKind, side: Side, axes: BodyAxes, reach: V3, pole: V3, keep = 60): M3 {
  const d = unit(reach), f = anatomicalPole(kind, side, axes, d);
  const q = sub(pole, scl(d, dot(pole, d)));
  if (len(q) < 1e-9) return f;
  const th = datan2(dot(cross(f, unit(q)), d), dot(f, unit(q))) * R2D, a = Math.abs(th);
  const lim = a <= keep ? th : Math.sign(th) * keep * (180 - a) / (180 - keep);
  return unit(rot(f, d, lim / R2D));
}
/** How close a reach is to the field's singular direction (deg from -a0): a target there is inside the body. */
export function poleSingularity(kind: LimbKind, side: Side, axes: BodyAxes, reach: V3): number {
  return acosD(-dot(unit(outward(axes, side, reach)), POLE_FIELD[kind].a0));
}

// ======================================================================================== the limb solver

export interface LimbSolveInput {
  readonly kind: LimbKind; readonly side: Side;
  /** the shoulder / hip joint (world) */
  readonly root: V3;
  readonly target: V3;
  readonly lengths: readonly [number, number];
  /** the parent frame: the chest for an arm, the pelvis for a leg */
  readonly axes: BodyAxes;
  readonly rom: LimbRom;
  /** An authored pole (world): preferred where it keeps the limb human; the field takes over near its degenerate line. */
  readonly pole?: V3;
  /** The previous frame's swivel (degrees, from solveLimb's `swivel`): live play keeps the elbow where it was. */
  readonly prevSwivel?: number;
  /** Help when the limb can't reach: how far the root may travel toward the target (m: the clavicle's ~4 cm for an
   *  arm, the pelvis's list for a leg). The help used is returned as `rootShift`. */
  readonly assist?: number;
  /** swivel search step (deg, default 15; refined to 0.25) */
  readonly step?: number;
}
export interface LimbSolve {
  readonly mid: M3; readonly end: M3; readonly root: M3;
  /** the root's help (world, m) */
  readonly rootShift: M3;
  /** the swivel used (deg about the reach, from the anatomical pole): feed it back as prevSwivel */
  readonly swivel: number;
  readonly flex: number;
  /** target - end (world, m): what the human pose couldn't reach */
  readonly residual: M3;
  readonly reached: boolean;
  /** what the chosen pose still has near or past a limit (the limb is clamped to the hard limits before this) */
  readonly findings: LimbFinding[];
}

function placeMid(root: V3, end: V3, L1: number, L2: number, poleDir: V3): M3 {
  const d = sub(end, root), D = len(d), n = unit(d);
  const x = (L1 * L1 - L2 * L2 + D * D) / (2 * D), h = Math.sqrt(Math.max(0, L1 * L1 - x * x));
  return add(add(root, scl(n, x)), scl(poleDir, h));
}
/** The limb's joint angles for a placement, against the ROM (the cost the swivel minimises). */
function placementCost(kind: LimbKind, side: Side, axes: BodyAxes, rom: LimbRom, root: V3, mid: V3, end: V3) {
  const pose: PoseIn = kind === "arm"
    ? { pelvis: axes, torso: axes, arms: { [side]: { shoulder: root, elbow: mid, wrist: end } } }
    : { pelvis: axes, legs: { [side]: { hip: root, knee: mid, ankle: end } } };
  const A = measurePose(pose);
  return { A, cost: poseCost(A, rom) };
}

/**
 * Two-bone IK that stays human. The distance sets the middle joint's bend (held to its flexion range: a target too
 * near or too far is fallen short of, never reached by bending backward or stretching a bone). Round the reach, the
 * swivel is chosen from the anatomical pole (and the authored pole, and the previous frame's swivel) for the least
 * ROM cost. If the best is still past a hard limit, the shoulder / hip is held at the cone and the reach falls short.
 * With `assist`, the root moves toward a target out of reach (the clavicle's protraction, the pelvis's list) before
 * the remainder is returned as `residual`.
 */
export function solveLimb(i: LimbSolveInput): LimbSolve {
  const [L1, L2] = i.lengths, rom = i.rom;
  const flexR = i.kind === "arm" ? rom.elbow.flex : rom.knee.flex;
  const thLo = Math.max(0, flexR[0]) * D2R, thHi = Math.min(170, flexR[1]) * D2R;
  const distOf = (th: number) => Math.sqrt(Math.max(0, L1 * L1 + L2 * L2 + 2 * L1 * L2 * dcos(th)));
  const dMax = distOf(thLo), dMin = Math.max(distOf(thHi), Math.abs(L1 - L2) + 1e-6);
  // the root's help: up to `assist` toward a target beyond reach
  let root: M3 = [i.root[0], i.root[1], i.root[2]];
  let rootShift: M3 = [0, 0, 0];
  const raw0 = len(sub(i.target, root));
  if (i.assist && raw0 > dMax) { rootShift = scl(unit(sub(i.target, root)), Math.min(i.assist, raw0 - dMax)); root = add(root, rootShift); }
  const dv = sub(i.target, root), raw = len(dv);
  const n: M3 = raw > 1e-9 ? scl(dv, 1 / raw) : unit(fromOutward(i.axes, i.side, [0, -1, 0]));
  const dist = clamp(raw, dMin, dMax);
  const end0 = add(root, scl(n, dist));
  const field = anatomicalPole(i.kind, i.side, i.axes, n);
  const ortho = cross(n, field);
  // the authored pole's swivel from the field (only where it is well defined off the reach)
  let hintSw: number | undefined, hintW = 0;
  if (i.pole) {
    const hp = sub(i.pole, scl(n, dot(i.pole, n))), hl = len(hp) / Math.max(len(i.pole), 1e-9);
    hintW = sstep(0.12, 0.4, hl);
    if (hintW > 0) hintSw = signed(field, unit(hp), n);
  }
  const poleAt = (sw: number) => unit(add(scl(field, dcos(sw * D2R)), scl(ortho, dsin(sw * D2R))));
  const wrapD = (a: number) => { let x = a; while (x > 180) x -= 360; while (x < -180) x += 360; return x; };
  const evalAt = (sw: number) => {
    const mid = placeMid(root, end0, L1, L2, poleAt(sw));
    const pc = placementCost(i.kind, i.side, i.axes, rom, root, mid, end0);
    // (staying near the authored swivel and the last frame's: soft pulls, a degree's worth each per 10 deg)
    const pull = (hintSw !== undefined ? hintW * (wrapD(sw - hintSw) / 25) ** 2 : 0) + (i.prevSwivel !== undefined ? (wrapD(sw - i.prevSwivel) / 20) ** 2 : 0) + (sw / 90) ** 2 * 0.05;
    return { sw, mid, cost: pc.cost + pull, rom: pc.cost };
  };
  // the search starts where the limb was (or at the hint, or the field) and keeps the nearest of equal minima
  const start = i.prevSwivel ?? hintSw ?? 0, step = i.step ?? 15;
  let best = evalAt(start);
  for (let s = step; s <= 180; s += step) for (const sw of [start + s, start - s]) {
    const c = evalAt(wrapD(sw));
    if (c.cost < best.cost - 1e-9) best = c;
  }
  for (let h = step / 2; h > 0.2; h /= 2) for (const sw of [best.sw + h, best.sw - h]) { const c = evalAt(wrapD(sw)); if (c.cost < best.cost - 1e-9) best = c; }
  let mid = best.mid, end = end0;
  let A = placementCost(i.kind, i.side, i.axes, rom, root, mid, end).A;
  // still past the shoulder's cone: swing the upper bone back onto it (keeping the bend), and fall short
  const reds = checkPose(A, rom).filter((f) => f.kind === "cone" && f.joint.endsWith(i.kind === "arm" ? ".shoulder" : ".hip"));
  if (reds.length && i.kind === "arm") {
    const arm = A.arms[i.side]!;
    const emax = shoulderMaxElevation(rom, arm.plane) - 0.5;
    const u = unit(outward(i.axes, i.side, sub(mid, root)));
    const horiz = unit([u[0], 0, u[2]]);
    const u2: V3 = len(horiz) > .5 ? [horiz[0] * dsin(emax * D2R), -dcos(emax * D2R), horiz[2] * dsin(emax * D2R)] : u;
    const R = (v: V3) => swingApply(u, u2, v);
    const mid2 = add(root, fromOutward(i.axes, i.side, scl(R(outward(i.axes, i.side, unit(sub(mid, root)))), L1)));
    const fdir = R(outward(i.axes, i.side, unit(sub(end, mid))));
    end = add(mid2, fromOutward(i.axes, i.side, scl(unit(fdir), L2)));
    mid = mid2;
    A = placementCost(i.kind, i.side, i.axes, rom, root, mid, end).A;
  }
  const residual = sub(i.target, end);
  return { mid, end, root, rootShift, swivel: best.sw, flex: (i.kind === "arm" ? A.arms[i.side]!.elbow : A.legs[i.side]!.knee), residual, reached: len(residual) < 1e-4, findings: checkPose(A, rom, { amber: true }) };
}

// ======================================================================================== paths between targets

export interface PathInput {
  readonly kind: LimbKind; readonly side: Side;
  readonly root: V3; readonly lengths: readonly [number, number]; readonly axes: BodyAxes; readonly rom: LimbRom;
  readonly from: V3; readonly to: V3;
  /** what the limb must go round (bodyCores of its own body and others', boundary capsules) */
  readonly obstacles: readonly Capsule[];
  /** clearance kept from the cores (m, default 0.03) */
  readonly clearance?: number;
  /** samples checked along the path (default 24) */
  readonly samples?: number;
  /** the ends are contacts themselves (a hand on the hip, on a thigh): the limb's own penetration at an end, eased out
   *  over the first / last `endsTouch` of each leg's samples (default 0: every sample must clear) */
  readonly endsTouch?: number;
}
export interface LimbPath {
  /** the hand / foot target at u (0..1 of the move's time; min-jerk timed along the joint-space arc) */
  at(u: number): M3;
  /** the joint-space key points used (hand targets), from, via..., to */
  readonly keys: readonly M3[];
  /** the least clearance along the path (m, negative = through an obstacle) */
  readonly clearance: number;
  readonly clear: boolean;
  /** a direct move was through a body and was routed round it */
  readonly routed: boolean;
}

/** The limb's joint-space state for a target: the upper bone's direction (outward coordinates) and the middle joint's
 *  flexion (rad), so interpolating it moves the limb as a person would (the shoulder swings, the elbow folds), never
 *  the hand on a straight line through the body. */
interface JState { u: M3; f: M3; flex: number; sw: number }
function jstateOf(i: PathInput, target: V3, prevSwivel?: number): JState {
  const s = solveLimb({ kind: i.kind, side: i.side, root: i.root, target, lengths: i.lengths, axes: i.axes, rom: i.rom, ...(prevSwivel !== undefined ? { prevSwivel } : {}) });
  const u = unit(outward(i.axes, i.side, sub(s.mid, i.root))), f = unit(outward(i.axes, i.side, sub(s.end, s.mid)));
  return { u, f, flex: dacos(clamp(dot(u, f), -1, 1)), sw: s.swivel };
}
/** The limb between two joint states at t: the upper bone slerped, the middle joint's flexion lerped, the bend plane
 *  turned the short way round the upper bone (each state's forearm carried onto the moving upper bone first). */
function endOf(i: PathInput, a: JState, b: JState, t: number): { mid: M3; end: M3 } {
  const [L1, L2] = i.lengths;
  const k = cross(a.u, b.u), ang = datan2(len(k), dot(a.u, b.u));
  const u: M3 = ang < 1e-9 || len(k) < 1e-9 ? a.u : unit(rot(a.u, unit(k), ang * t));
  const pa = unit(sub(swingApply(a.u, u, a.f), scl(u, dot(swingApply(a.u, u, a.f), u))));
  const pb = unit(sub(swingApply(b.u, u, b.f), scl(u, dot(swingApply(b.u, u, b.f), u))));
  let pl: M3;
  if (len(pa) < .5) pl = pb; else if (len(pb) < .5) pl = pa;
  else pl = unit(rot(pa, u, signed(pa, pb, u) * D2R * t));
  const fl = lerp(a.flex, b.flex, t);
  const f: M3 = len(pl) < .5 ? u : add(scl(u, dcos(fl)), scl(pl, dsin(fl)));
  const mid = add(i.root, fromOutward(i.axes, i.side, scl(u, L1)));
  return { mid, end: add(mid, fromOutward(i.axes, i.side, scl(unit(f), L2))) };
}

/** min-jerk timing: 10u^3 - 15u^4 + 6u^5. */
export const minJerk = (u: number) => { const x = clamp(u, 0, 1); return x * x * x * (10 - 15 * x + 6 * x * x); };

/**
 * The hand (foot) from one target to another as a person moves it: in joint space (the upper bone swings on its arc,
 * the middle joint folds and unfolds), checked against the obstacles. When the direct move goes through a body, it is
 * routed through a via state with the upper bone swung out to the side (abducted) and / or forward, the least
 * detour that clears; the timing is min-jerk over the whole move.
 */
export function planLimbPath(i: PathInput): LimbPath {
  const clr = i.clearance ?? 0.03, N = i.samples ?? 24;
  const A = jstateOf(i, i.from), B = jstateOf(i, i.to, A.sw);
  const segClear = (states: JState[], ts: number[]): number => {
    let worst = Infinity;
    const et = Math.max(0, Math.min(0.5, i.endsTouch ?? 0)), last = states.length - 2;
    // (an end that is a contact: its own depth there is allowed, fading to nothing over `et` of the leg)
    const endDepth = (st: JState, c: Capsule) => { const { mid, end } = endOf(i, st, st, 0); return segmentDepth(mid, end, c); };
    for (let k = 0; k + 1 < states.length; k++) for (let s = 0; s <= N; s++) {
      const t = s / N;
      const { mid, end } = endOf(i, states[k]!, states[k + 1]!, t);
      const hand = end;
      const segs: [V3, V3][] = [[mix3(i.root, mid, 0.4), mid], [mid, hand]];
      const wa = et > 0 && k === 0 ? Math.max(0, 1 - t / et) : 0, wb = et > 0 && k === last ? Math.max(0, 1 - (1 - t) / et) : 0;
      for (const c of i.obstacles) {
        const allow = Math.max(wa ? wa * Math.max(0, endDepth(states[0]!, c)) : 0, wb ? wb * Math.max(0, endDepth(states[states.length - 1]!, c)) : 0);
        for (const [p, q] of segs) worst = Math.min(worst, allow - segmentDepth(p, q, c) + (allow > 0 ? clr : 0) * Math.max(wa, wb));
      }
    }
    void ts;
    return worst;
  };
  const direct = segClear([A, B], [0, 1]);
  let states = [A, B], clearance = direct, routed = false;
  if (direct < clr) {
    // candidate via states: the upper bone between A's and B's, swung out (abduction) / forward / up by steps
    const midU = unit(add(A.u, B.u)), base = len(midU) > .5 ? midU : A.u;
    const cands: { s: JState; c: number; cost: number }[] = [];
    for (const out of [0, 20, 35, 50, 65]) for (const fwd of [0, 20, 40]) for (const up of [0, 15, 30]) {
      if (!out && !fwd && !up) continue;
      // swing the base direction: out (toward +x), forward (+z), up (+y), as small rotations in outward coordinates
      let u: M3 = [base[0], base[1], base[2]];
      if (out) u = rot(u, unit(cross([0, -1, 0], [1, 0, 0])), out * D2R);
      if (fwd) u = rot(u, unit(cross([0, -1, 0], [0, 0, 1])), fwd * D2R);
      if (up) u = unit(add(u, [0, dsin(up * D2R), 0]));
      const via: JState = { u: unit(u), f: unit(rot(unit(u), unit(cross(A.u, A.f).some((x) => Math.abs(x) > 1e-6) ? cross(A.u, A.f) : [0, 0, 1]), Math.max(A.flex, B.flex, 40 * D2R))), flex: Math.max(A.flex, B.flex, 40 * D2R), sw: (A.sw + B.sw) / 2 };
      const { end } = endOf(i, via, via, 0);
      const vs = jstateOf(i, end, A.sw);
      const pose = measurePose(i.kind === "arm" ? { pelvis: i.axes, torso: i.axes, arms: { [i.side]: { shoulder: i.root, elbow: endOf(i, vs, vs, 0).mid, wrist: endOf(i, vs, vs, 0).end } } } : { pelvis: i.axes, legs: { [i.side]: { hip: i.root, knee: endOf(i, vs, vs, 0).mid, ankle: endOf(i, vs, vs, 0).end } } });
      if (checkPose(pose, i.rom).length) continue;
      const c = segClear([A, vs, B], [0, .5, 1]);
      cands.push({ s: vs, c, cost: out + fwd + up });
    }
    const ok = cands.filter((x) => x.c >= clr).sort((a, b) => a.cost - b.cost || b.c - a.c);
    const pick = ok[0] ?? cands.sort((a, b) => b.c - a.c)[0];
    if (pick && pick.c > direct) { states = [A, pick.s, B]; clearance = pick.c; routed = true; }
  }
  // arc length in joint space (upper bone angle + flexion), for even min-jerk timing across the keys
  const segLen = states.slice(1).map((s, k) => acosD(dot(states[k]!.u, s.u)) * D2R + Math.abs(s.flex - states[k]!.flex) + 1e-6);
  const total = segLen.reduce((a, b) => a + b, 0);
  const keys = states.map((s, k) => k === 0 ? [i.from[0], i.from[1], i.from[2]] as M3 : k === states.length - 1 ? [i.to[0], i.to[1], i.to[2]] as M3 : endOf(i, s, s, 0).end);
  return {
    keys, clearance, clear: clearance >= clr, routed,
    at(u: number) {
      const x = minJerk(u) * total;
      let acc = 0;
      for (let k = 0; k < segLen.length; k++) {
        const l = segLen[k]!;
        if (x <= acc + l || k === segLen.length - 1) {
          const t = clamp((x - acc) / l, 0, 1);
          // the exact ends: the path starts and lands on the targets themselves
          if (k === 0 && t === 0) return keys[0]!;
          if (k === segLen.length - 1 && t >= 1) return keys[keys.length - 1]!;
          return endOf(i, states[k]!, states[k + 1]!, t).end;
        }
        acc += l;
      }
      return keys[keys.length - 1]!;
    },
  };
}
