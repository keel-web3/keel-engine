// Gait kernel: one human walk (and run) for a body that travels a path, driven by DISTANCE so
// planted feet never skate, with its own start and stop.
//
// It is the entity biped gait (clips.ts bipedGait) for hosts that place feet in the world rather
// than posing a KEEL skeleton: the same footCycle and the same duty (WALK.duty, runCfg) as the
// crowds, so every walker in a scene keeps one timing. What it adds is what a single hero needs:
// a planned number of steps between two standing poses, a speed profile that accelerates over the
// first step and settles over the last, stride length and cadence that change together with speed,
// heel strike -> foot flat -> heel off -> toe off (foot pitch), a pelvis that bobs (lowest just after
// double support), sways over the stance foot and rotates with the swing leg, a thorax that
// counter-rotates, a head that stays level and forward, and arms that swing opposite the same-side
// leg on a path that passes outside the hips.
//
// Frame: a path frame per sample. +z is the direction of travel, +x the body's LEFT, +y up; the
// pelvis starts at z 0 and stops at z = distance. Rotations follow +y right-handed (a positive yaw
// turns +z toward +x: the body turns to its left and its RIGHT hip comes forward).
//
//   const plan = planWalk({ distance, duration, body, rest });
//   const g = sampleWalk(plan, timeFraction);   // timeFraction 0..1 LINEAR in time (no outer ease)
//   g.pelvis / g.feet.right / g.arms.left / g.thorax / g.head
//   walkFootfalls(plan)                          // [{ at, side, step }] for footstep cues
import { clamp, fract } from "@keel-engine/core";
import { WALK, footCycle, runCfg } from "./clips.ts";

export type GaitSide = "right" | "left";
const SIDES: readonly GaitSide[] = ["right", "left"];
/** Side sign in the path frame (+x is the body's left). */
export const sideSign = (side: GaitSide) => side === "left" ? 1 : -1;
const smooth = (v: number) => { const t = clamp(v, 0, 1); return t * t * (3 - 2 * t); };
const mix = (a: number, b: number, t: number) => a + (b - a) * t;
/** Hip-ankle distance as a fraction of the bones: at most (knee ~3 deg), and at midstance (~6 deg). */
const REACH = .999, MIDSTANCE = .996;

/** The body the gait carries: measured from the host's rig, path frame at rest (feet on y 0). */
export interface GaitBody {
  /** Hip joint per side at rest: x (left +), y (height above the soles), z. */
  readonly hips: Readonly<Record<GaitSide, readonly [number, number, number]>>;
  /** Thigh + shin length per side (the most the hip-ankle distance may be). */
  readonly reach: Readonly<Record<GaitSide, number>>;
  /** Ankle joint above the sole, flat foot. */
  readonly ankleHeight: number;
  /** Sole pivots, metres ahead of (+) / behind (-) the point under the ankle. */
  readonly toe: number;
  readonly heel: number;
  /** Radius of a rigid sole's rounded toe and heel (m; a platform boot's rocker). The foot then rolls over that arc
   *  instead of pivoting on a sharp toe tip / heel edge (default 0: the pivots above). */
  readonly rocker?: number;
  /** Half width of the hips/thighs at hand height: the swinging hand stays outside it. */
  readonly hipHalfWidth: number;
  /** Ankle-to-ankle width while walking (centre to centre). Default .10. */
  readonly stepWidth?: number;
  /** The arms, when the host knows them: each shoulder joint relative to the pelvis centre at hip-joint height
   *  (x left +, y up from the hip joints, z forward) and the upper-arm / forearm lengths. The hands then come from a
   *  hanging arm (shoulder swing, elbow bend) instead of a fixed path beside the hips. */
  readonly arm?: { readonly shoulder: Readonly<Record<GaitSide, readonly [number, number, number]>>; readonly upper: number; readonly fore: number };
}

/** Where each foot stands (x, z) when the walk starts and when it stops, relative to the pelvis. */
export type GaitRest = Readonly<Record<GaitSide, readonly [x: number, z: number]>>;

export interface GaitStyle {
  /** Step length per metre of reach at the reference speed (walk .82, run 1.3). */
  readonly stepPerReach: number;
  /** Longest step per metre of reach: past it a hurried walk quickens its cadence instead. */
  readonly maxStepPerReach: number;
  readonly referenceSpeed: number;
  /** Pelvis rotation (rad, half of peak-to-peak), thorax counter-rotation, lateral sway (m). */
  readonly pelvisYaw: number;
  readonly thoraxYaw: number;
  readonly sway: number;
  /** Extra pelvis drop held through the gait (m), forward trunk lean (rad). */
  readonly crouch: number;
  readonly lean: number;
  /** Swing clearance of the leading sole edge (m). */
  readonly clearance: number;
  /** Heel-up pitch at toe off, toe-up pitch at heel strike (rad). */
  readonly toeOff: number;
  readonly heelStrike: number;
  /** Peak heel-up pitch in early swing, as a multiple of toeOff. */
  readonly swingHeel: number;
  /** Seconds to reach cruising speed (and to stop). */
  readonly accel: number;
  /** Seconds the closing step takes after the pelvis has stopped travelling. */
  readonly tail: number;
  /** Pelvic list (rad): the stance hip rides this much higher than the swing hip, each side. */
  readonly list: number;
  /** Arm swing as a fraction of full; elbow bend (rad) the host may use. */
  readonly arm: number;
  readonly elbow: number;
  /** Arm carriage for body.arm (rad): shoulder flexion at the forward peak / extension at the back peak; elbow bend at
   *  neutral, added at the forward peak, taken off at the back peak (human walking: ~+20 / -15 deg, elbow ~15 deg
   *  that rises toward ~30 forward and relaxes to ~10 back). */
  readonly shoulderFore?: number;
  readonly shoulderBack?: number;
  readonly elbowRest?: number;
  readonly elbowFore?: number;
  readonly elbowBack?: number;
  /** Where the arm swing peaks, in steps after the opposite foot lands (default .08, a slight lag).
   *  A run's swing foot passes the stance foot early in the step (short stance, then flight), so its
   *  arms peak ahead of the landing to stay opposite the legs through the whole stride. */
  readonly armLag?: number;
}

export const HUMAN_WALK: Readonly<GaitStyle> = {
  stepPerReach: .78, maxStepPerReach: .9, referenceSpeed: 1.25, pelvisYaw: .06, thoraxYaw: .06, sway: .016, crouch: .004, lean: .03,
  clearance: .028, toeOff: .58, heelStrike: .30, swingHeel: 1.25, accel: .85, tail: .42, list: .052, arm: 1, elbow: .30,
  shoulderFore: .33, shoulderBack: .27, elbowRest: .27, elbowFore: .14, elbowBack: .10,
};
export const HUMAN_RUN: Readonly<GaitStyle> = {
  stepPerReach: 1.3, maxStepPerReach: 1.6, referenceSpeed: 3, pelvisYaw: .10, thoraxYaw: .13, sway: .01, crouch: .045, lean: .14,
  clearance: .13, toeOff: .62, heelStrike: .10, swingHeel: 1.6, accel: .6, tail: .22, list: .03, arm: 1, elbow: 1.35, armLag: -.12,
  shoulderFore: .6, shoulderBack: .45, elbowRest: 1.4, elbowFore: .2, elbowBack: .2,
};

export interface WalkPlan {
  readonly distance: number;
  readonly duration: number;
  readonly running: boolean;
  readonly style: GaitStyle;
  readonly body: GaitBody;
  readonly rest: GaitRest;
  /** Cruising speed (m/s), step length (m), steps per minute at cruise. */
  readonly speed: number;
  readonly stepLength: number;
  readonly cadence: number;
  /** Foot landings in order: step k is taken by `side`, landing at (x, z). */
  readonly steps: readonly { side: GaitSide; x: number; z: number }[];
  /** Swing span per step period (2 x (1 - duty)); duty is the shared footCycle duty. */
  readonly duty: number;
  readonly swing: number;
  /** Pelvis z at a heel strike, as a fraction of the step behind it (walk .5: midway between the feet). */
  readonly lead: number;
  /** Pelvis distance at each landing: a lead foot lands (1 - lead) of a step ahead of the pelvis. */
  readonly knots: readonly number[];
  readonly accel: number;
  /** Seconds of the closing step after the pelvis stops (phase runs on time there). */
  readonly tail: number;
  /** Pelvis roll (rad, + raises the LEFT hip) that levels the standing pose's hips for walking. */
  readonly level: number;
  readonly bob: number;
  /** Pelvis bob below midstance for the leg taking the weight (a longer leg strikes higher). */
  readonly bobSide: Readonly<Record<GaitSide, number>>;
  /** Longest hip-ankle distance per leg: REACH of the bones, or the standing pose's own if longer. */
  readonly limit: Readonly<Record<GaitSide, number>>;
  /** Pelvis drop at midstance over each leg (negative: above the standing pose's hip height). */
  readonly midDrop: Readonly<Record<GaitSide, number>>;
}

export interface PlanOptions {
  distance: number;
  /** Total time; or give `speed` (cruise) and the duration follows. */
  duration?: number;
  speed?: number;
  running?: boolean;
  body: GaitBody;
  rest: GaitRest;
  style?: Partial<GaitStyle>;
  /** Which foot steps first (default: the one further back at rest, right on a tie). */
  first?: GaitSide;
}

/** Duty (fraction of a stride a foot is planted) shared with the crowd gaits in clips.ts. */
function dutyFor(running: boolean, body: GaitBody, speed: number) {
  if (!running) return WALK.duty;
  const hipH = (body.hips.right[1] + body.hips.left[1]) / 2;
  return runCfg({ body: { hipH, ankleH: body.ankleHeight } } as Parameters<typeof runCfg>[0], speed).duty;
}

export function planWalk(o: PlanOptions): WalkPlan {
  const running = !!o.running;
  const style: GaitStyle = { ...(running ? HUMAN_RUN : HUMAN_WALK), ...(o.style ?? {}) };
  const { body, rest } = o;
  const distance = Math.max(0, o.distance);
  const reach = (body.reach.right + body.reach.left) / 2;
  // Speed profile: accelerate over `accel` s, cruise, settle over `accel` s (distance-weighted ramps
  // cover half their time at cruise speed).
  let accel = style.accel, speed: number, duration: number, tail: number;
  if (o.duration !== undefined) {
    duration = Math.max(1e-3, o.duration);
    tail = Math.min(style.tail, duration / 4);
    accel = Math.min(accel, (duration - tail) / 2);
    speed = distance / Math.max(1e-3, duration - accel - tail / 2);
  } else {
    speed = Math.max(.05, o.speed ?? style.referenceSpeed);
    accel = Math.min(accel, distance / speed);
    tail = style.tail;
    duration = distance / speed + accel + tail / 2;
  }
  // Stride length and cadence change together: step ~ sqrt(speed) (Grieve), cadence = speed/step.
  const target = Math.min(style.maxStepPerReach, style.stepPerReach * Math.sqrt(Math.max(.1, speed) / style.referenceSpeed)) * reach;
  const first: GaitSide = o.first ?? (rest.right[1] <= rest.left[1] ? "right" : "left");
  const other: GaitSide = first === "right" ? "left" : "right";
  const restLead = (rest.right[1] + rest.left[1]) / 2;
  const intervals = Math.max(1, Math.round((distance + restLead) / target));
  const n = intervals + 1;
  const step = (distance + restLead) / intervals;
  const width = (body.stepWidth ?? .10) / 2;
  const steps: { side: GaitSide; x: number; z: number }[] = [];
  for (let k = 0; k < n; k++) {
    const side = k % 2 ? other : first;
    // The last two landings are the stopping stance. The two before them blend into it, so the
    // rest offsets of the standing pose are taken over several steps rather than one long one.
    const toRest = k >= n - 2 ? 1 : Math.max(0, 1 - (n - 2 - k) / 3);
    // Feet cover the pelvis travel plus the standing pose's forward rest offset, in even steps.
    const z = k >= n - 2 ? distance + rest[side][1] : (k + 1) * (distance + restLead) / intervals;
    const x = mix(sideSign(side) * width, rest[side][0], toRest);
    steps.push({ side, x, z });
  }
  const duty = dutyFor(running, body, speed);
  const swing = 2 * (1 - duty);
  const plan: WalkPlan = {
    distance, duration, running, style, body, rest, speed, stepLength: step, cadence: 60 * speed / Math.max(1e-3, step),
    steps, duty, swing, lead: running ? swing / 2 : .5, accel, tail, level: 0, bob: 0, limit: { right: 0, left: 0 }, bobSide: { right: 0, left: 0 }, midDrop: { right: 0, left: 0 }, knots: [],
  };
  // Each landing happens with the pelvis (1 - lead) of a step behind the landing foot, so the
  // standing pose's forward rest offsets are reached by landing later, not by reaching further.
  // The last landing completes just before the pelvis stops.
  const knots: number[] = [];
  for (let k = 0; k < n; k++) {
    const want = steps[k]!.z - (1 - plan.lead) * step;
    const floor = k ? knots[k - 1]! + .08 * step : .15 * step;
    // The closing step (the last landing) runs on time after the pelvis stops: see stepPhase.
    knots.push(k === n - 1 ? distance : Math.min(Math.max(want, floor), distance - (n - 1 - k) * 1e-3 - .04 * step));
  }
  (plan as { knots: readonly number[] }).knots = knots;
  // Pelvis height. A standing pose may rest on one leg (contrapposto: the free leg's hip low and its
  // knee bent); walking levels the pelvis first, rolling it so both legs have the same slack, so
  // neither knee stays bent through its stance and alternate steps ride at the same height. At
  // midstance the pelvis rides over a nearly straight leg (knee ~8 deg), higher than a soft-kneed
  // standing pose (a negative drop), and the stance hip lists up by `list`. At heel strike the
  // lead leg is straight with the ankle (1 - lead) of a step ahead: the bob is the difference.
  const slack = (side: GaitSide) => body.ankleHeight + MIDSTANCE * body.reach[side] - body.hips[side][1];
  const level = clamp((slack("left") - slack("right")) / (Math.abs(body.hips.left[0]) + Math.abs(body.hips.right[0])), -.2, .2);
  const hipY = (side: GaitSide, roll: number) => body.hips[side][1] + body.hips[side][0] * roll;
  const listUp = (side: GaitSide) => Math.abs(body.hips[side][0]) * style.list;
  const mid = (side: GaitSide) => {
    const across = Math.abs(body.hips[side][0]) - width;
    return hipY(side, level) + listUp(side) - body.ankleHeight - Math.sqrt(Math.max(0, (MIDSTANCE * body.reach[side]) ** 2 - across * across));
  };
  const even = (mid("right") + mid("left")) / 2;
  const midDrop = { right: even, left: even };
  const ahead = (1 - plan.lead) * step;
  // (A rocker sole lifts the struck heel's ankle by its arc: the rolled pose. Without one, the original estimate.)
  const strikeAnkle = body.rocker ? pitchedAnkle(body, { x: 0, y: 0, z: 0, pitch: -style.heelStrike })[1]
    : body.ankleHeight - body.heel * Math.sin(style.heelStrike);
  const bobFor = (side: GaitSide) => {
    if (running) return .055;
    const across = Math.abs(body.hips[side][0]) - width;
    const strikeHip = strikeAnkle + Math.sqrt(Math.max(0, (REACH * body.reach[side]) ** 2 - ahead * ahead - across * across));
    return clamp(hipY(side, level) - strikeHip - midDrop[side], .03, .055);
  };
  const bobSide = { right: bobFor("right"), left: bobFor("left") };
  const limit = {} as Record<GaitSide, number>;
  for (const side of SIDES) {
    const h = body.hips[side];
    limit[side] = Math.max(REACH * body.reach[side], Math.hypot(rest[side][0] - h[0], body.ankleHeight - h[1], rest[side][1] - h[2]));
  }
  Object.assign(plan, { midDrop, bobSide, level, limit, bob: (bobSide.right + bobSide.left) / 2 });
  return plan;
}

/** Pelvis distance along the path at a linear time fraction (trapezoid speed, smooth ramps). */
export function pelvisDistance(plan: WalkPlan, timeFraction: number) {
  // The stop ramp is longer by the closing step's time: the pelvis creeps into place while it lands.
  const { accel, speed, distance, duration } = plan, stop = accel + plan.tail;
  const t = clamp(timeFraction, 0, 1) * duration;
  if (distance <= 0) return 0;
  const ramp = (tau: number, span: number) => { const x = clamp(tau / span, 0, 1); return speed * span * (x ** 3 - x ** 4 / 2); };
  if (t <= accel) return ramp(t, accel);
  if (t >= duration - stop) return distance - ramp(duration - t, stop);
  return speed * accel / 2 + speed * (t - accel);
}

/** Phase held after the last landing so its heel-to-flat loading completes before the pose stops. */
const SETTLE = .2;
/** Most extra pelvic list (rad) an over-reaching leg may take before the whole pelvis lowers. */
const LIST_CAP = .06;
/** Pelvis distance (m) from either end over which the walk blends from the standing pose. */
const ARRIVE = .06;
/** Share of the closing step taken while the pelvis still travels; the rest runs on time. */
const CLOSING = .3;
/**
 * Gait phase in step periods (step k swings over [k + 1 - swing, k + 1]) at a linear time fraction.
 * Driven by pelvis DISTANCE (planted feet cannot skate) until the pelvis stops; the closing step
 * (the last landing, which brings the feet into the standing pose) then finishes on time.
 */
export function gaitPhase(plan: WalkPlan, timeFraction: number) {
  const knots = plan.knots, n = plan.steps.length;
  if (plan.distance <= 0) return 0;
  const t = clamp(timeFraction, 0, 1) * plan.duration, travel = plan.duration - plan.tail;
  if (t >= travel) return n - 1 + CLOSING + (1 - CLOSING + SETTLE) * clamp((t - travel) / Math.max(1e-6, plan.tail), 0, 1);
  const s = pelvisDistance(plan, timeFraction);
  if (s <= knots[0]!) return s / knots[0]!;
  for (let k = 1; k < n - 1; k++) if (s <= knots[k]!) return k + (s - knots[k - 1]!) / (knots[k]! - knots[k - 1]!);
  const end = pelvisDistance(plan, travel / plan.duration);
  return n - 1 + CLOSING * clamp((s - knots[n - 2]!) / Math.max(1e-6, end - knots[n - 2]!), 0, 1);
}

export interface GaitFoot {
  /** Sole point under the ankle, flat-foot convention (the host pivots the boot by `pitch`). */
  x: number; y: number; z: number;
  /** + heel up (rolls about the toe), - toe up (rolls about the heel). */
  pitch: number;
  planted: boolean;
  /** 0 standing still, else the step index of the current/last swing. */
  step: number;
}
export interface GaitArm {
  /** -1 back .. +1 forward. */
  swing: number;
  /** Suggested wrist target in the THORAX frame, relative to the pelvis centre at rest hip height. */
  hand: [number, number, number];
  elbow: number;
  /** With body.arm: shoulder flexion (+ forward), abduction (out) and elbow flexion of that hand target (rad). */
  shoulderFlex?: number;
  abduction?: number;
  elbowFlex?: number;
}
export interface WalkSample {
  time: number; phase: number; weight: number;
  /** How far the arms have left their standing pose (0..1): blend the host's hand targets by it. */
  armWeight: number;
  step: number; stepFraction: number; active: GaitSide;
  /** roll: + raises the LEFT hip (a hip's height changes by its x times roll). */
  pelvis: { x: number; z: number; drop: number; yaw: number; roll: number };
  thorax: { yaw: number; lean: number };
  head: { yaw: number; pitch: number };
  feet: Record<GaitSide, GaitFoot>;
  arms: Record<GaitSide, GaitArm>;
  speed: number;
}

/**
 * Where the sole's origin (the point under the ankle, flat) goes when the rigid sole is pitched by `pitch` (+ heel up,
 * rolling over the toe; - toe up, over the heel): forward / up offsets in the foot's own frame. `pivot` is the toe tip
 * or heel edge (m ahead / behind the origin) and `rocker` the radius of the rounded toe / heel. The sole rolls without
 * slipping over that arc: the arc's centre moves on by rocker * pitch and stays rocker above the floor, so the sole
 * never sinks into the floor. rocker 0 is a pivot on the sharp tip / edge.
 */
export function soleRoll(pivot: number, rocker: number, pitch: number): { forward: number; up: number } {
  const r = Math.max(0, Math.min(rocker, Math.abs(pivot))), p = pitch;
  const cz = pivot - Math.sign(pivot) * r;
  return { forward: cz + r * p - cz * Math.cos(p) - r * Math.sin(p), up: r + cz * Math.sin(p) - r * Math.cos(p) };
}

/** Ankle position of a sole pitched about its toe or heel (path frame, foot pointing +z). */
export function pitchedAnkle(body: GaitBody, foot: { x: number; y: number; z: number; pitch: number }) {
  const p = foot.pitch, a = body.ankleHeight;
  // Rotation about the lateral axis: heel up (p > 0) tips +z down; the sole rolls over its toe or heel.
  const o = soleRoll(p > 0 ? body.toe : body.heel, body.rocker ?? 0, p);
  return [foot.x, foot.y + o.up + a * Math.cos(p), foot.z + o.forward + a * Math.sin(p)] as const;
}

function footAt(plan: WalkPlan, side: GaitSide, phi: number): GaitFoot {
  const { steps, swing, style } = plan;
  let x = plan.rest[side][0], z = plan.rest[side][1];
  let strike = -Infinity, step = 0;
  for (let k = 0; k < steps.length; k++) {
    const s = steps[k]!;
    if (s.side !== side) continue;
    const start = Math.max(0, k + 1 - swing), end = k + 1;
    if (phi >= end) { x = s.x; z = s.z; strike = end; step = k; continue; }
    if (phi > start) {
      // Shared timing: the same footCycle the crowd gait uses, at duty = 1 - swing/2.
      const u = (phi - start) / (end - start);
      const c = footCycle(plan.duty + u * (1 - plan.duty), plan.duty, 1, 1);
      const along = c.z + .5;
      // The sole leaves the floor at once and clears it through the swing (lowest at mid swing).
      const lift = style.clearance * Math.sin(Math.PI * u) ** .35 * (1 - .3 * Math.sin(Math.PI * u) ** 2);
      // Initial swing: the heel keeps rising behind the body (the knee folds toward ~60 deg), then the
      // shank swings through and the foot dorsiflexes so the heel leads into the next strike.
      // (a foot's first swing leaves from the heel-up its stance reached: that stance's heel rose by
      // `weight`, so the swing starts there, not at the full toe off, or the foot snaps on the lift frame)
      const leave = strike === -Infinity ? style.toeOff * Math.min(1, start / (2 - swing)) : style.toeOff;
      const pitch = u < .18 ? mix(leave, style.toeOff * style.swingHeel, smooth(u / .18))
        : mix(style.toeOff * style.swingHeel, -style.heelStrike, smooth((u - .18) / .7));
      return { x: mix(x, s.x, along), y: lift, z: mix(z, s.z, along), pitch, planted: false, step: k };
    }
    // Planted until this swing: heel rises over the last part of stance before toe off.
    const stance = 2 - swing;
    const off = start - phi;
    const load = strike === -Infinity ? 1 : (phi - strike) / (.12 * stance);
    const heelUp = 1 - clamp(off / (.42 * stance), 0, 1);
    const weight = strike === -Infinity ? Math.min(1, start / stance) : 1;
    let pitch = style.toeOff * heelUp ** 1.6 * weight;
    if (load < 1) pitch -= style.heelStrike * (1 - smooth(load));
    return { x, y: 0, z, pitch, planted: true, step };
  }
  const load = strike === -Infinity ? 1 : (phi - strike) / (.12 * (2 - swing));
  return { x, y: 0, z, pitch: load < 1 ? -style.heelStrike * (1 - smooth(load)) : 0, planted: true, step };
}

export function sampleWalk(plan: WalkPlan, timeFraction: number): WalkSample {
  const { style, body, steps } = plan;
  const n = steps.length;
  const s = pelvisDistance(plan, timeFraction);
  const phi = gaitPhase(plan, timeFraction);
  // Within a few centimetres of either standing pose the pelvis is in that pose: a leg standing
  // straight on its rest spot (a contrapposto's weight leg) is not lowered, rolled or heeled up,
  // so a host's knee never has to bend before the foot has moved off its rest spot.
  const away = smooth(Math.min(s, plan.distance - s) / ARRIVE);
  const weight = smooth(Math.max(0, Math.min(phi, n - phi) / .9)) * away;
  const step = Math.min(n - 1, Math.floor(phi)), stepFraction = phi - step;
  const active = steps[step]?.side ?? "right";
  const rightFirst = steps[0]?.side !== "left";
  // Gait phase of the RIGHT foot's strikes: +1 when the right leg leads (right heel strike).
  const rightLead = Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2)));
  const frac = fract(phi);
  // Walk: lowest as the heel strikes (double support: the knee loads ~20 deg), highest at midstance.
  // Run: lowest at midstance (the leg loads), highest in flight.
  const low = plan.running ? 1 - plan.swing / 2 + .5 * (1 - plan.lead) : .06;
  const bobWave = (.5 + .5 * Math.cos(2 * Math.PI * (frac - low))) ** (plan.running ? 1 : 2);
  const rightStance = .5 + .5 * Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2) - plan.lead));
  const midDrop = mix(plan.midDrop.left, plan.midDrop.right, rightStance);
  // Pelvis roll (+ raises the LEFT hip): level the standing pose, then list the stance hip up.
  let roll = weight * (plan.level + style.list * (1 - 2 * rightStance));
  // The bob belongs to the leg that last struck (it loads at the low point).
  const loading = .5 + .5 * Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2) - low));
  const bob = mix(plan.bobSide.left, plan.bobSide.right, loading);
  let drop = style.crouch * away * smooth(Math.max(0, Math.min(phi, n - phi) / .5)) + weight * (midDrop + bob * bobWave);
  // Over the stance foot: the pelvis shifts toward the foot that carries it.
  const sway = -style.sway * weight * Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2) - (1 - plan.lead)));
  const yaw = style.pelvisYaw * weight * rightLead;
  const feet = { right: footAt(plan, "right", phi), left: footAt(plan, "left", phi) };
  // The first foot's heel rises only once the pelvis is under way (a run's first swing starts at
  // once, from the standing pose).
  for (const side of SIDES) if (feet[side].step === 0 && feet[side].pitch > 0 && steps[0]!.side === side) feet[side].pitch *= away;
  // The stopping stance is set down flat as the pelvis arrives: a heel strike onto the rest spot
  // would have to fold a straight standing leg.
  for (const side of SIDES) if (feet[side].step >= n - 2 && feet[side].pitch < 0) feet[side].pitch *= away;
  // A leg never reaches further than its bones. Each hip is lowered only as far as its own leg
  // needs: an over-reaching leg drops its side of the pelvis (pelvic list toward it), a leg that
  // has room is not bent for the other's sake.
  const over = {} as Record<GaitSide, number>;
  for (const side of SIDES) {
    const h = body.hips[side], c = Math.cos(yaw), sn = Math.sin(yaw);
    const hx = sway + h[0] * c + h[2] * sn, hz = s - h[0] * sn + h[2] * c;
    const ankle = pitchedAnkle(body, feet[side]);
    const flat = (ankle[0] - hx) ** 2 + (ankle[2] - hz) ** 2;
    const highest = ankle[1] + Math.sqrt(Math.max(0, plan.limit[side] ** 2 - flat));
    over[side] = Math.max(0, h[1] + h[0] * roll - drop - highest);
  }
  if (over.left > 0 || over.right > 0) {
    // Up to a few degrees of extra list; past that both hips come down.
    const xl = body.hips.left[0], xr = body.hips.right[0];
    const r = clamp((over.right - over.left) / (xl - xr), -LIST_CAP, LIST_CAP);
    roll += r; drop += Math.max(over.left + xl * r, over.right + xr * r);
  }
  // Thorax counter-rotates (right shoulder forward when the left leg leads), head stays on the path.
  const thoraxYaw = -style.thoraxYaw * weight * rightLead;
  // Arms: opposite the same-side leg (a walk's lag slightly, a run's lead; style.armLag); outside the hips. They keep
  // swinging through the last full step and return to the standing pose during the closing step
  // and settle, so an arm never travels forward with its own leg on the way into the stop.
  const armWeight = smooth(Math.max(0, Math.min(phi / .9, (n + SETTLE - phi) / (1 + SETTLE))));
  const armWave = -Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2) - (style.armLag ?? .08)));
  // The forearm trails the upper arm a little (a loose, not a stiff, pendulum).
  const elbowWave = -Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2) - (style.armLag ?? .08) - .12));
  const arms = {} as Record<GaitSide, GaitArm>;
  const limb = body.arm;
  for (const side of SIDES) {
    if (limb) {
      const a = clamp(style.arm * armWeight * (side === "right" ? armWave : -armWave), -1, 1);
      const ae = clamp(style.arm * armWeight * (side === "right" ? elbowWave : -elbowWave), -1, 1);
      const flex = a > 0 ? (style.shoulderFore ?? .33) * a : (style.shoulderBack ?? .27) * a;
      const elbow = Math.max(0, (style.elbowRest ?? .27) * (plan.running ? 1 : armWeight + (1 - armWeight) * .6)
        + (ae > 0 ? (style.elbowFore ?? .26) * ae : (style.elbowBack ?? .12) * ae));
      const sh = limb.shoulder[side], sgn = sideSign(side);
      // Abduct only as far as the hand needs to pass the hips (the hand's half-thickness, ~2.5 cm, clear of them).
      const drop = limb.upper * Math.cos(flex) + limb.fore * Math.cos(flex + elbow);
      const need = body.hipHalfWidth + .025 - Math.abs(sh[0]);
      const abduction = need > 0 ? Math.asin(clamp(need / Math.max(.2, drop), 0, .35)) : 0;
      const reachZ = limb.upper * Math.sin(flex) + limb.fore * Math.sin(flex + elbow);
      arms[side] = {
        swing: a, elbow: style.elbow, shoulderFlex: flex, abduction, elbowFlex: elbow,
        hand: [sh[0] + sgn * drop * Math.sin(abduction), sh[1] - drop * Math.cos(abduction), sh[2] + reachZ],
      };
      continue;
    }
    const a = clamp(style.arm * armWeight * (side === "right" ? armWave : -armWave), -1, 1);
    const out = body.hipHalfWidth + (plan.running ? .055 : .065);
    const fore = a > 0 ? .15 * a : .11 * a;
    const rise = plan.running ? .17 + .05 * Math.abs(a) : .035 * a * a + .012 * a;
    arms[side] = {
      swing: a, elbow: style.elbow,
      hand: [sideSign(side) * (out - (a > 0 ? .022 * a : -.012 * a)), rise, .03 + fore],
    };
  }
  return {
    time: clamp(timeFraction, 0, 1) * plan.duration, phase: phi, weight, armWeight, step, stepFraction, active,
    pelvis: { x: sway, z: s, drop, yaw, roll }, thorax: { yaw: thoraxYaw, lean: style.lean * smooth(Math.max(0, Math.min(phi, n - phi))) },
    head: { yaw: 0, pitch: 0 }, feet, arms,
    speed: plan.distance > 0 ? (pelvisDistance(plan, timeFraction + 1e-3) - pelvisDistance(plan, timeFraction - 1e-3)) / (2e-3 * plan.duration) : 0,
  };
}

/** Time fractions of each landing (footstep cues), in order. */
export function walkFootfalls(plan: WalkPlan) {
  const out: { at: number; side: GaitSide; step: number }[] = [];
  plan.steps.forEach((step, k) => {
    // Invert phase(s(t)) = k + 1 by bisection (both monotone).
    let lo = 0, hi = 1;
    for (let i = 0; i < 40; i++) { const mid = (lo + hi) / 2; gaitPhase(plan, mid) < k + 1 - 1e-9 ? lo = mid : hi = mid; }
    out.push({ at: hi, side: step.side, step: k });
  });
  return out;
}
