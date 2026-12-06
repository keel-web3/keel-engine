// Seat fit: a car seat that adjusts like a real one, and the setting that fits a given body.
//
// A seat is an affordance with adjustment ranges: fore/aft travel along its track, cushion height, back recline, and
// optionally the steering column's tilt and reach. A car type declares it (or derives it from its cockpit mesh) in
// cabin space: +y up, +z forward (toward the pedals), x across.
//
// A body brings its measurements: thigh and shin (joint to joint), ankle height and footwear sole, and up the spine
// from the hip joint (the H-point) to the shoulders, the eyes and the crown, plus the arm to the palm's grip. Use
// bodyFromStature() for standard human proportions, or measure your own rig.
//
// fitSeat() chooses the setting that makes the body work in the car:
//   - the hip joint sits on the seat's H-point (by construction: the H-point moves with the seat),
//   - the pedal heel reaches its heel point with the knee bent (not locked, not cramped),
//   - both hands reach ten-and-two on the rim with the elbows bent,
//   - the knees clear the rim, the eyes see over it, and the crown clears the roof.
// If no setting satisfies every check it still returns the closest setting, ok = false, and the residuals by name with
// the shortfall in metres, worst first: "headroom: crown 2.1 cm into the 2.5 cm clearance (roof)". An agent reads
// `line` and knows which limit to move (the seat's range, the roof, the body).
//
//   const fit = fitSeat(WEDGE_SEAT, bodyFromStature(1.62, { sole: 0.05 }));
//   if (!fit.ok) throw new Error(fit.line);
//   seatMesh.position.set(...seatOffset(WEDGE_SEAT, fit.setting));   // the seat visibly moves to the setting
//   driver.seatAt(fit.hpoint, fit.setting.recline);                    // the body sits on the solved H-point

import { dcos, dhypot, dsin } from "@keel-engine/core";

export type V3 = readonly [number, number, number];

/** One adjustment's travel. step: the search grid (defaults per adjustment). preferred: where to rest when free. */
export interface SeatRange { readonly min: number; readonly max: number; readonly step?: number; readonly preferred?: number }

export interface SeatWheel {
  readonly centre: V3;
  /** Rim plane: across (unit), 12 o'clock (unit) and the normal toward the dash (unit). */
  readonly axisX: V3;
  readonly axisY: V3;
  readonly normal: V3;
  readonly radius: number;
  /** Column tilt about axisX through `pivot` (rad; + lifts the rim's top toward the driver). */
  readonly tilt?: SeatRange;
  /** Column reach toward the driver along -normal (m). */
  readonly reach?: SeatRange;
  /** The tilt hinge (defaults to the rim's centre). */
  readonly pivot?: V3;
}

export interface SeatAffordance {
  /** For residual lines ("wedge.driver"). */
  readonly name: string;
  /** The hip joint's seat (H-point) at the neutral setting (fore 0, height 0), cabin space. */
  readonly hpoint: V3;
  /** Direction the seat runs for +fore (unit; default [0, 0, 1]). Real tracks often rise toward the front. */
  readonly track?: V3;
  /** Travel along the track (m), cushion height (m), torso recline from vertical (rad). */
  readonly fore: SeatRange;
  readonly height: SeatRange;
  readonly recline: SeatRange;
  /** Accelerator heel point (the heel's rest on the floor, cabin space). */
  readonly heel: V3;
  /** The other foot's heel rest (footrest or floor); defaults to the heel point mirrored across the seat's centre. */
  readonly restHeel?: V3;
  readonly wheel: SeatWheel;
  /** Inner roof height (headliner) over (x, z), or one height. */
  readonly roof: number | ((x: number, z: number) => number);
  /** How much of the back's recline the neck and head follow (default 0.35: the head comes up to the road). */
  readonly headLean?: number;
  /** Override any limit for this seat. */
  readonly limits?: Partial<FitLimits>;
}

/** A body's seated measurements (m). The hip joint is the H-point. */
export interface SeatedBody {
  readonly stature: number;
  readonly thigh: number;
  readonly shin: number;
  /** Ankle joint above the bare sole, and the footwear's thickness under the heel (adds to it). */
  readonly ankleHeight: number;
  readonly sole: number;
  /** Ankle joint forward of the heel's back. */
  readonly heelToAnkle: number;
  /** Hip joints' half spacing across. */
  readonly hipHalfWidth: number;
  /** Knee radius (the joint to the front of the knee). */
  readonly kneeRadius: number;
  /** Up the spine from the H-point: shoulder joints, eyes, crown (with hair). */
  readonly shoulder: number;
  readonly shoulderHalfWidth: number;
  readonly eye: number;
  readonly crown: number;
  /** Shoulder to elbow, elbow to the palm's grip centre. */
  readonly upperArm: number;
  readonly forearm: number;
}

export interface FitLimits {
  /** Hip joint to ankle joint as a fraction of thigh + shin: below the first the knees are cramped, above the second
   *  the leg is locked straight. */
  readonly legReach: readonly [number, number];
  /** Shoulder to grip as a fraction of upperArm + forearm: elbows bent between these. */
  readonly armReach: readonly [number, number];
  /** Crown below the roof (m). */
  readonly headroom: number;
  /** Front of the knee from the rim (m). */
  readonly kneeClear: number;
  /** Eyes above the rim's top (m). */
  readonly sightline: number;
}

export const DEFAULT_FIT_LIMITS: FitLimits = { legReach: [0.72, 0.965], armReach: [0.55, 0.92], headroom: 0.02, kneeClear: 0.025, sightline: 0.03 };

/** Standard adult proportions (Drillis & Contini segment ratios of stature, barefoot). sole: footwear under the heel;
 *  hair: extra height over the skull. */
export function bodyFromStature(stature: number, opts: { sole?: number; hair?: number } = {}): SeatedBody {
  const H = stature;
  return {
    stature: H,
    thigh: 0.245 * H, shin: 0.246 * H, ankleHeight: 0.039 * H, sole: opts.sole ?? 0, heelToAnkle: 0.03 * H,
    hipHalfWidth: 0.051 * H, kneeRadius: 0.032 * H,
    shoulder: 0.288 * H, shoulderHalfWidth: 0.1 * H, eye: 0.406 * H, crown: 0.47 * H + (opts.hair ?? 0),
    upperArm: 0.186 * H, forearm: 0.2 * H,
  };
}

/** The seated pelvis under the H-point (the law: the H-point IS the hip-joint centre, the midpoint of the femur heads,
 *  SAE J826): the pelvis's seat flat lies `seat` below it, level, its rear (where the ischial tuberosities bear)
 *  `flatBack` behind it, the two tuberosities `ischiumHalfWidth` either side of the midline. Reference body (m), scaled
 *  by k = the body's stature over the reference's. A body's skin, garment bands and seat contact derive from this,
 *  never from a torso or mesh origin that happens to be called an H-point. */
export interface SeatedPelvis {
  readonly seat: number;
  readonly flatBack: number;
  readonly ischiumHalfWidth: number;
}
/** The reference pelvis (the SKYWAY film body's sculpt: flat 9.2 cm under the joints, its rear 8 cm behind them;
 *  tuberosities ~11 cm apart, adult bi-ischial breadth). */
export const REFERENCE_PELVIS: SeatedPelvis = { seat: 0.092, flatBack: 0.08, ischiumHalfWidth: 0.055 };

/** The seat flat's height (cabin y) under an H-point (hip-joint centre), body scale k. */
export function pelvisFlat(hpoint: V3, k = 1, pelvis: SeatedPelvis = REFERENCE_PELVIS): number {
  return hpoint[1] - k * pelvis.seat;
}

/** The ischial tuberosities' bearing points (left, right) on the seat flat under an H-point, body scale k; `yaw`
 *  turns them about the vertical through the H-point (rad, + toward +x from +z); `roll` is the pelvis's posterior roll
 *  (rad, pelvisRoll): the tuberosities turn about the hip axis, so their bearing comes forward under the joints, while
 *  their height stays the flat (the H-point is invariant to pelvis attitude, as on the J826 manikin: the tuberosity's
 *  curvature takes up the roll). */
export function ischia(hpoint: V3, k = 1, pelvis: SeatedPelvis = REFERENCE_PELVIS, yaw = 0, roll = 0): { left: V3; right: V3 } {
  const y = pelvisFlat(hpoint, k, pelvis), half = k * pelvis.ischiumHalfWidth;
  const back = k * (pelvis.flatBack * Math.cos(roll) - pelvis.seat * Math.sin(roll));
  const c = Math.cos(yaw), s = Math.sin(yaw);
  // local: x across (+ left), z forward; the tuberosities sit `back` behind the joints
  const at = (x: number): V3 => [hpoint[0] + c * x - s * back, y, hpoint[2] - s * x - c * back];
  return { left: at(half), right: at(-half) };
}

/** The neutral pelvis axis (sit bones -> hip joints) ahead of vertical (rad): atan2(flatBack, seat), 41.0 deg for the
 *  reference pelvis. */
export function pelvisSag0(pelvis: SeatedPelvis = REFERENCE_PELVIS): number {
  return Math.atan2(pelvis.flatBack, pelvis.seat);
}
/** The most the seated pelvis axis may lead the trunk (rad; seated lumbar flexion, body-diagnostics seated:lumbar is
 *  amber over 50 deg, red over 60). */
export const SEATED_LUMBAR_MAX = 35 * Math.PI / 180;
/** [pelvis law] The seated pelvis's posterior roll (rad, >= 0) for a trunk reclined `recline` rad back from vertical
 *  (+ reclined): a reclined sitter rolls the pelvis back until its axis leads the trunk by at most SEATED_LUMBAR_MAX.
 *  The H-point and the flat do not move (pelvisFlat ignores it); the pelvis frame (pelvisAxes) and the ischia do. */
export function pelvisRoll(recline: number, pelvis: SeatedPelvis = REFERENCE_PELVIS): number {
  return Math.max(0, pelvisSag0(pelvis) + recline - SEATED_LUMBAR_MAX);
}
/** [pelvis law] The seated pelvis frame [x, y, z] (unit axes; host space with y up): x across the hips (left -
 *  right), y the world's up made square to x and rolled back by `roll` about x (forward = x cross up, so a positive
 *  roll takes the pelvis's top backward), z = x cross y. The roll is pelvisRoll(recline); 0 is the neutral pelvis. */
export function pelvisAxes(leftHip: V3, rightHip: V3, roll = 0): [V3, V3, V3] {
  const x = unit3(sub(leftHip, rightHip));
  const y0 = unit3(sub([0, 1, 0], scl(x, x[1])));
  const f = cross(x, y0);   // forward (+z for a level, unyawed pelvis)
  const y = unit3(add(scl(y0, Math.cos(roll)), scl(f, -Math.sin(roll))));
  return [x, y, cross(x, y)];
}

/** The H-point (hip-joint centre) from the two femur heads. */
export function hpointOf(leftHip: V3, rightHip: V3): V3 {
  return [(leftHip[0] + rightHip[0]) / 2, (leftHip[1] + rightHip[1]) / 2, (leftHip[2] + rightHip[2]) / 2];
}

export interface SeatSetting {
  readonly fore: number;
  readonly height: number;
  readonly recline: number;
  readonly wheelTilt: number;
  readonly wheelReach: number;
}

export type FitCheck = "heel-reach" | "leg-cramp" | "rest-heel-reach" | "wheel-reach" | "wheel-crowd" | "knee-wheel" | "sightline" | "headroom";

/** One check at the chosen setting: margin >= 0 passes (m of slack), < 0 fails by that much. */
export interface FitResidual {
  readonly check: FitCheck;
  readonly margin: number;
  readonly ok: boolean;
  readonly line: string;
}

export interface SeatFit {
  readonly ok: boolean;
  readonly seat: string;
  readonly stature: number;
  readonly setting: SeatSetting;
  /** The solved H-point (hip joint), cabin space. */
  readonly hpoint: V3;
  /** Spine direction (unit) at the solved recline. */
  readonly spine: V3;
  /** Pedal leg and rest leg: hip, knee, ankle joints; the ankle sits over the heel point. */
  readonly legs: { readonly pedal: FitLeg; readonly rest: FitLeg };
  readonly shoulders: readonly [V3, V3];
  /** Ten and two (the left hand's, the right hand's). */
  readonly grips: readonly [V3, V3];
  readonly eye: V3;
  readonly crown: V3;
  /** The wheel at the solved tilt and reach. */
  readonly wheel: SeatWheel;
  /** Every check, failing first (most negative margin), then by slack. */
  readonly residuals: readonly FitResidual[];
  /** "FIT wedge.driver 1.62 m: fore +3.0 cm, height -1.0 cm, recline 22 deg" or "NO FIT ...: <worst residual>". */
  readonly line: string;
}

export interface FitLeg { readonly hip: V3; readonly knee: V3; readonly ankle: V3; readonly reach: number }

/* ------------------------------------------------------------------ math */

const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const scl = (a: V3, s: number): V3 => [a[0] * s, a[1] * s, a[2] * s];
const unit3 = (a: V3): V3 => { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const sq = (x: number) => x * x;
const len = (a: V3) => dhypot(a[0], a[1], a[2]);
const norm = (a: V3): V3 => { const l = len(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
const cross = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const cm = (m: number) => `${(m * 100).toFixed(1)} cm`;
const deg = (r: number) => `${(r * 180 / Math.PI).toFixed(0)} deg`;
/** Rotate v about unit axis k by a (Rodrigues). */
function rot(v: V3, k: V3, a: number): V3 {
  const c = dcos(a), s = dsin(a), kv = cross(k, v), kd = dot(k, v) * (1 - c);
  return [v[0] * c + kv[0] * s + k[0] * kd, v[1] * c + kv[1] * s + k[1] * kd, v[2] * c + kv[2] * s + k[2] * kd];
}
function steps(r: SeatRange | undefined, step: number): number[] {
  if (!r) return [0];
  const st = r.step ?? step, n = Math.max(0, Math.round((r.max - r.min) / st)), out: number[] = [];
  for (let i = 0; i <= n; i++) out.push(n ? r.min + (r.max - r.min) * i / n : r.min);
  return out;
}

/** Two-bone IK: knee for hip->ankle with lengths a (thigh), b (shin), bending toward `pole` (direction). */
export function kneeOf(hip: V3, ankle: V3, a: number, b: number, pole: V3): V3 {
  const d = sub(ankle, hip), L = Math.min(len(d), a + b - 1e-6), u = norm(d);
  const x = (a * a - b * b + L * L) / (2 * L), h = Math.sqrt(Math.max(0, a * a - x * x));
  const p = norm(sub(pole, scl(u, dot(pole, u))));
  return add(add(hip, scl(u, x)), scl(p, h));
}

/** Distance from p to the rim circle (centre c, unit axes x, y, radius r). */
function rimDistance(p: V3, w: SeatWheel): number {
  const d = sub(p, w.centre), px = dot(d, w.axisX), py = dot(d, w.axisY), pn = dot(d, w.normal);
  const rr = dhypot(px, py);
  return dhypot(rr - w.radius, pn);
}

/** The wheel at a tilt and reach. */
export function wheelAt(w: SeatWheel, tilt: number, reach: number): SeatWheel {
  const pivot = w.pivot ?? w.centre;
  // + tilt lifts the rim's top toward the driver: the 12 o'clock axis turns toward -normal about axisX
  const k = norm(w.axisX), a = -tilt;
  const axisY = rot(w.axisY, k, a), normal = rot(w.normal, k, a);
  const centre = add(add(pivot, rot(sub(w.centre, pivot), k, a)), scl(normal, -reach));
  return { ...w, centre, axisY, normal };
}

/** Where the seat's H-point is at a setting (the seat mesh moves by seatOffset). */
export function seatOffset(seat: SeatAffordance, s: Pick<SeatSetting, "fore" | "height">): V3 {
  return add(scl(norm(seat.track ?? [0, 0, 1]), s.fore), [0, s.height, 0]);
}

const roofAt = (seat: SeatAffordance, x: number, z: number) => typeof seat.roof === "number" ? seat.roof : seat.roof(x, z);

/* ------------------------------------------------------------------ solve */

interface Eval { setting: SeatSetting; residuals: FitResidual[]; parts: Omit<SeatFit, "ok" | "seat" | "stature" | "setting" | "residuals" | "line">; fail: number; cost: number; roof: number }

function evaluate(seat: SeatAffordance, body: SeatedBody, lim: FitLimits, s: SeatSetting, selectedRoof?: number): Eval {
  const hp = add(seat.hpoint, seatOffset(seat, s));
  const spine: V3 = [0, dcos(s.recline), -dsin(s.recline)];
  const wheel = wheelAt(seat.wheel, s.wheelTilt, s.wheelReach);
  const L = body.thigh + body.shin;
  // which side is the pedal leg: the heel point's side of the seat's centre
  const side = Math.sign(seat.heel[0] - hp[0]) || -1;
  const restHeel = seat.restHeel ?? [2 * hp[0] - seat.heel[0], seat.heel[1], seat.heel[2]];
  const leg = (heel: V3, s1: number): FitLeg => {
    const hip: V3 = [hp[0] + s1 * body.hipHalfWidth, hp[1], hp[2]];
    const ankle: V3 = [heel[0], heel[1] + body.ankleHeight + body.sole, heel[2] + body.heelToAnkle];
    const knee = kneeOf(hip, ankle, body.thigh, body.shin, [s1 * 0.15, 1, 0.3]);
    return { hip, knee, ankle, reach: len(sub(ankle, hip)) / L };
  };
  const pedal = leg(seat.heel, side), rest = leg(restHeel, -side);
  const shoulders: [V3, V3] = [1, -1].map(k => add(add(hp, scl(spine, body.shoulder)), [k * body.shoulderHalfWidth, 0, 0])) as [V3, V3];
  // ten and two: 60 deg either side of 12 o'clock (the left hand on the +x side: the driver's left is +x here only if
  // the seat's x grows to the left; the reach is symmetric so the pairing is by side, nearest shoulder)
  const g = (k: number) => add(wheel.centre, add(scl(wheel.axisY, wheel.radius * dcos(Math.PI / 3)), scl(wheel.axisX, k * wheel.radius * dsin(Math.PI / 3))));
  const grips: [V3, V3] = [g(1), g(-1)];
  const arm = body.upperArm + body.forearm;
  const armReach = [len(sub(grips[0], shoulders[0])) / arm, len(sub(grips[1], shoulders[1])) / arm];
  // the neck and head stay nearer upright than the back (the eyes on the road): above the shoulders they lean back by
  // headLean of the recline
  const neckBase = add(hp, scl(spine, body.shoulder)), hr = s.recline * (seat.headLean ?? 0.35), head: V3 = [0, dcos(hr), -dsin(hr)];
  const eye = add(neckBase, scl(head, body.eye - body.shoulder)), crown = add(neckBase, scl(head, body.crown - body.shoulder));
  const rimTop = add(wheel.centre, scl(wheel.axisY, wheel.radius));
  const kneeGap = Math.min(rimDistance(pedal.knee, wheel), rimDistance(rest.knee, wheel)) - body.kneeRadius;
  const roof = selectedRoof ?? roofAt(seat, crown[0], crown[2]);

  const cramp = Math.min(pedal.reach, rest.reach);
  const aMax = Math.max(...armReach), aMin = Math.min(...armReach);
  const margins = [
    (lim.legReach[1] - pedal.reach) * L,
    (lim.legReach[1] - rest.reach) * L,
    (cramp - lim.legReach[0]) * L,
    (lim.armReach[1] - aMax) * arm,
    (aMin - lim.armReach[0]) * arm,
    kneeGap - lim.kneeClear,
    eye[1] - rimTop[1] - lim.sightline,
    roof - crown[1] - lim.headroom,
  ];
  const fail = margins.reduce((f, margin) => f + sq(Math.max(0, -margin)), 0);

  const R: FitResidual[] = [];
  if (selectedRoof !== undefined) {
    const put = (check: FitCheck, margin: number, line: string) => R.push({ check, margin, ok: margin >= -1e-4, line: `${check}: ${line}` });
    put("heel-reach", margins[0]!, pedal.reach > lim.legReach[1]
      ? `pedal heel ${cm((pedal.reach - lim.legReach[1]) * L)} out of reach (hip to ankle ${(pedal.reach * 100).toFixed(0)}% of the leg; ${(lim.legReach[1] * 100).toFixed(0)}% is straight)`
      : `pedal leg ${(pedal.reach * 100).toFixed(0)}% extended`);
    put("rest-heel-reach", margins[1]!, rest.reach > lim.legReach[1] ? `rest heel ${cm((rest.reach - lim.legReach[1]) * L)} out of reach` : `rest leg ${(rest.reach * 100).toFixed(0)}% extended`);
    put("leg-cramp", margins[2]!, cramp < lim.legReach[0] ? `knees folded ${cm((lim.legReach[0] - cramp) * L)} past ${(lim.legReach[0] * 100).toFixed(0)}% (seat too close to the pedals)` : `legs ${(cramp * 100).toFixed(0)}% at the least`);
    put("wheel-reach", margins[3]!, aMax > lim.armReach[1] ? `ten-and-two ${cm((aMax - lim.armReach[1]) * arm)} beyond bent elbows (arms ${(aMax * 100).toFixed(0)}% straight)` : `arms ${(aMax * 100).toFixed(0)}% extended`);
    put("wheel-crowd", margins[4]!, aMin < lim.armReach[0] ? `rim ${cm((lim.armReach[0] - aMin) * arm)} too close to the shoulders` : `arms ${(aMin * 100).toFixed(0)}% at the least`);
    put("knee-wheel", margins[5]!, kneeGap < lim.kneeClear ? `knee ${cm(lim.kneeClear - kneeGap)} inside the ${cm(lim.kneeClear)} rim clearance` : `knees ${cm(kneeGap)} off the rim`);
    put("sightline", margins[6]!, eye[1] - rimTop[1] < lim.sightline ? `eyes ${cm(lim.sightline - (eye[1] - rimTop[1]))} short of seeing over the rim` : `eyes ${cm(eye[1] - rimTop[1])} over the rim`);
    put("headroom", margins[7]!, roof - crown[1] < lim.headroom ? `crown ${cm(lim.headroom - (roof - crown[1]))} into the ${cm(lim.headroom)} clearance under the roof` : `crown ${cm(roof - crown[1])} under the roof`);
  }

  // preferences when free: legs and arms at their comfortable middle, the recline where the seat likes it, near neutral
  const pref = (r: SeatRange | undefined, v: number) => r?.preferred === undefined ? 0 : sq(v - r.preferred);
  const legMid = 0.88, armMid = 0.76;
  const cost = sq(pedal.reach - legMid) + 0.3 * sq(rest.reach - legMid) + sq((armReach[0]! + armReach[1]!) / 2 - armMid)
    + 0.5 * pref(seat.recline, s.recline) + 0.02 * (sq(s.fore) + sq(s.height)) + 0.01 * (sq(s.wheelTilt) + sq(s.wheelReach));
  return { setting: s, residuals: R, fail, cost, roof, parts: { hpoint: hp, spine, legs: { pedal, rest }, shoulders, grips, eye, crown, wheel } };
}

/** Choose the seat setting for this body: the whole adjustment grid at twice its step, then the full step around the
 *  best of those (a few thousand cheap evaluations). */
export function fitSeat(seat: SeatAffordance, body: SeatedBody, limits: Partial<FitLimits> = {}): SeatFit {
  const search = fitSeatSteps(seat, body, limits);
  for (;;) {
    const step = search.next();
    if (step.done) return step.value;
  }
}

/** The same deterministic search with checkpoints for work scheduled alongside rendering. */
export function* fitSeatSteps(seat: SeatAffordance, body: SeatedBody, limits: Partial<FitLimits> = {}): Generator<string, SeatFit, void> {
  const lim: FitLimits = { ...DEFAULT_FIT_LIMITS, ...seat.limits, ...limits };
  const axes: [SeatRange | undefined, number][] = [[seat.fore, 0.01], [seat.height, 0.005], [seat.recline, 0.025], [seat.wheel.tilt, 0.025], [seat.wheel.reach, 0.01]];
  let best: Eval | undefined;
  const consider = (v: number[]) => {
    const e = evaluate(seat, body, lim, { fore: v[0]!, height: v[1]!, recline: v[2]!, wheelTilt: v[3]!, wheelReach: v[4]! });
    if (!best || e.fail < best.fail - 1e-12 || (Math.abs(e.fail - best.fail) <= 1e-12 && e.cost < best.cost)) best = e;
  };
  let samples = 0;
  function* sweep(lists: number[][], at: number[] = []): Generator<string, void, void> {
    if (at.length === lists.length) {
      consider(at);
      if (++samples % 256 === 0) yield "seat fit";
      return;
    }
    for (const v of lists[at.length]!) yield* sweep(lists, [...at, v]);
  }
  const stepOf = ([r, st]: [SeatRange | undefined, number]) => r?.step ?? st;
  yield* sweep(axes.map(([r, st]) => steps(r, 2 * (r?.step ?? st))));
  const c = best!.setting, centre = [c.fore, c.height, c.recline, c.wheelTilt, c.wheelReach];
  yield* sweep(axes.map((a, i) => {
    const [r] = a, st = stepOf(a);
    if (!r) return [0];
    return [-2, -1, 0, 1, 2].map(k => centre[i]! + k * st).filter(v => v >= r.min - 1e-9 && v <= r.max + 1e-9);
  }));
  // Format diagnostics for the selected fit only. The solver compares numeric margins for the whole sweep.
  const winner = best!;
  const e = evaluate(seat, body, lim, winner.setting, winner.roof);
  const residuals = [...e.residuals].sort((a, b) => a.margin - b.margin);
  const ok = residuals.every(r => r.ok);
  const s = e.setting;
  const set = `fore ${s.fore >= 0 ? "+" : ""}${cm(s.fore)}, height ${s.height >= 0 ? "+" : ""}${cm(s.height)}, recline ${deg(s.recline)}`
    + (seat.wheel.tilt ? `, wheel tilt ${deg(s.wheelTilt)}` : "") + (seat.wheel.reach ? `, reach ${cm(s.wheelReach)}` : "");
  const failing = residuals.filter(r => !r.ok);
  const line = ok
    ? `FIT ${seat.name} ${body.stature.toFixed(2)} m: ${set}`
    : `NO FIT ${seat.name} ${body.stature.toFixed(2)} m: ${failing.map(r => r.line).join("; ")} (closest: ${set})`;
  return { ok, seat: seat.name, stature: body.stature, setting: s, ...e.parts, residuals, line };
}
