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
  /** Half width of the hips/thighs at hand height: the swinging hand stays outside it. */
  readonly hipHalfWidth: number;
  /** Ankle-to-ankle width while walking (centre to centre). Default .10. */
  readonly stepWidth?: number;
}

/** Where each foot stands (x, z) when the walk starts and when it stops, relative to the pelvis. */
export type GaitRest = Readonly<Record<GaitSide, readonly [x: number, z: number]>>;

export interface GaitStyle {
  /** Step length per metre of reach at the reference speed (walk .82, run 1.3). */
  readonly stepPerReach: number;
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
  /** Seconds to reach cruising speed (and to stop). */
  readonly accel: number;
  /** Arm swing as a fraction of full; elbow bend (rad) the host may use. */
  readonly arm: number;
  readonly elbow: number;
}

export const HUMAN_WALK: Readonly<GaitStyle> = {
  stepPerReach: .82, referenceSpeed: 1.25, pelvisYaw: .075, thoraxYaw: .06, sway: .022, crouch: .004, lean: .03,
  clearance: .028, toeOff: .58, heelStrike: .30, accel: .55, arm: 1, elbow: .30,
};
export const HUMAN_RUN: Readonly<GaitStyle> = {
  stepPerReach: 1.3, referenceSpeed: 3, pelvisYaw: .10, thoraxYaw: .13, sway: .01, crouch: .045, lean: .14,
  clearance: .13, toeOff: .62, heelStrike: .10, accel: .6, arm: 1, elbow: 1.35,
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
  readonly bob: number;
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
  let accel = style.accel, speed: number, duration: number;
  if (o.duration !== undefined) {
    duration = Math.max(1e-3, o.duration);
    accel = Math.min(accel, duration / 2);
    speed = distance / Math.max(1e-3, duration - accel);
  } else {
    speed = Math.max(.05, o.speed ?? style.referenceSpeed);
    accel = Math.min(accel, distance / speed);
    duration = distance / speed + accel;
  }
  // Stride length and cadence change together: step ~ sqrt(speed) (Grieve), cadence = speed/step.
  const target = style.stepPerReach * reach * Math.sqrt(Math.max(.1, speed) / style.referenceSpeed);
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
    steps, duty, swing, lead: running ? swing / 2 : .5, accel, bob: 0, knots: [],
  };
  // Each landing happens with the pelvis (1 - lead) of a step behind the landing foot, so the
  // standing pose's forward rest offsets are reached by landing later, not by reaching further.
  // The last landing completes just before the pelvis stops.
  const knots: number[] = [];
  for (let k = 0; k < n; k++) {
    const want = steps[k]!.z - (1 - plan.lead) * step;
    const floor = k ? knots[k - 1]! + .08 * step : .15 * step;
    knots.push(Math.min(Math.max(want, floor), distance - (n - 1 - k) * 1e-3 - .04 * step));
  }
  (plan as { knots: number[] }).knots = knots;
  // Pelvis bob: the drop a straight leg needs at heel strike (lead ankle ~(1 - lead) step ahead),
  // against midstance, at least 3 cm walking.
  const hipY = (body.hips.right[1] + body.hips.left[1]) / 2;
  const ahead = (1 - plan.lead) * step, across = Math.abs(body.hips.right[0]) - width;
  const strikeAnkle = body.ankleHeight - body.heel * Math.sin(style.heelStrike);
  const strikeHip = strikeAnkle + Math.sqrt(Math.max(0, (.985 * reach) ** 2 - ahead * ahead - across * across));
  const need = Math.max(0, hipY - strikeHip - style.crouch);
  (plan as { bob: number }).bob = running ? .055 : clamp(need, .03, .065);
  return plan;
}

/** Pelvis distance along the path at a linear time fraction (trapezoid speed, smooth ramps). */
export function pelvisDistance(plan: WalkPlan, timeFraction: number) {
  const { duration, accel, speed, distance } = plan;
  const t = clamp(timeFraction, 0, 1) * duration;
  if (distance <= 0) return 0;
  const ramp = (tau: number) => { const x = clamp(tau / accel, 0, 1); return speed * accel * (x ** 3 - x ** 4 / 2); };
  if (t <= accel) return ramp(t);
  if (t >= duration - accel) return distance - ramp(duration - t);
  return speed * accel / 2 + speed * (t - accel);
}

/** Phase held after the last landing so its heel-to-flat loading completes before the pose stops. */
const SETTLE = .2;
/** Gait phase in step periods (step k swings over [k + 1 - swing, k + 1]) for a pelvis distance. */
export function gaitPhase(plan: WalkPlan, s: number) {
  const knots = plan.knots, n = plan.steps.length;
  if (plan.distance <= 0) return 0;
  if (s <= knots[0]!) return s / knots[0]!;
  for (let k = 1; k < n; k++) if (s <= knots[k]!) return k + (s - knots[k - 1]!) / (knots[k]! - knots[k - 1]!);
  return n + SETTLE * clamp((s - knots[n - 1]!) / Math.max(1e-6, plan.distance - knots[n - 1]!), 0, 1);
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
}
export interface WalkSample {
  time: number; phase: number; weight: number;
  step: number; stepFraction: number; active: GaitSide;
  pelvis: { x: number; z: number; drop: number; yaw: number };
  thorax: { yaw: number; lean: number };
  head: { yaw: number; pitch: number };
  feet: Record<GaitSide, GaitFoot>;
  arms: Record<GaitSide, GaitArm>;
  speed: number;
}

/** Ankle position of a sole pitched about its toe or heel (path frame, foot pointing +z). */
export function pitchedAnkle(body: GaitBody, foot: { x: number; y: number; z: number; pitch: number }) {
  const p = foot.pitch, pivot = p > 0 ? body.toe : body.heel, a = body.ankleHeight;
  // Rotation about the lateral axis through the pivot: heel up (p > 0) tips +z down.
  const oy = pivot * Math.sin(p), oz = pivot * (1 - Math.cos(p));
  return [foot.x, foot.y + oy + a * Math.cos(p), foot.z + oz + a * Math.sin(p)] as const;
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
      const lift = style.clearance * c.y * (1 - .25 * u);
      const pitch = mix(style.toeOff, -style.heelStrike, smooth(u * 1.15));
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
  const phi = gaitPhase(plan, s);
  const weight = smooth(Math.max(0, Math.min(phi, n - phi) / .9));
  const step = Math.min(n - 1, Math.floor(phi)), stepFraction = phi - step;
  const active = steps[step]?.side ?? "right";
  const rightFirst = steps[0]?.side !== "left";
  // Gait phase of the RIGHT foot's strikes: +1 when the right leg leads (right heel strike).
  const rightLead = Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2)));
  const frac = fract(phi);
  // Walk: lowest just after double support (a fifth into the step), highest at midstance.
  // Run: lowest at midstance (the leg loads), highest in flight.
  const low = plan.running ? 1 - plan.swing / 2 + .5 * (1 - plan.lead) : .12;
  const bobWave = .5 + .5 * Math.cos(2 * Math.PI * (frac - low));
  let drop = style.crouch * smooth(Math.max(0, Math.min(phi, n - phi) / .5)) + plan.bob * weight * bobWave;
  // Over the stance foot: the pelvis shifts toward the foot that carries it.
  const sway = -style.sway * weight * Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2) - (1 - plan.lead)));
  const yaw = style.pelvisYaw * weight * rightLead;
  const feet = { right: footAt(plan, "right", phi), left: footAt(plan, "left", phi) };
  // A leg never reaches further than its bones: lower the pelvis where a long stride needs it.
  for (const side of SIDES) {
    const h = body.hips[side], c = Math.cos(yaw), sn = Math.sin(yaw);
    const hx = sway + h[0] * c + h[2] * sn, hz = s - h[0] * sn + h[2] * c;
    const ankle = pitchedAnkle(body, feet[side]);
    const flat = (ankle[0] - hx) ** 2 + (ankle[2] - hz) ** 2;
    const highest = ankle[1] + Math.sqrt(Math.max(0, (.99 * body.reach[side]) ** 2 - flat));
    drop = Math.max(drop, h[1] - highest);
  }
  // Thorax counter-rotates (right shoulder forward when the left leg leads), head stays on the path.
  const thoraxYaw = -style.thoraxYaw * weight * rightLead;
  // Arms: opposite the same-side leg, lagging the legs slightly; outside the hips.
  const armWave = -Math.cos(Math.PI * (phi - (rightFirst ? 1 : 2) - .08));
  const arms = {} as Record<GaitSide, GaitArm>;
  for (const side of SIDES) {
    const a = clamp(style.arm * weight * (side === "right" ? armWave : -armWave), -1, 1);
    const out = body.hipHalfWidth + (plan.running ? .055 : .065);
    const fore = a > 0 ? .15 * a : .11 * a;
    const rise = plan.running ? .17 + .05 * Math.abs(a) : .035 * a * a + .012 * a;
    arms[side] = {
      swing: a, elbow: style.elbow,
      hand: [sideSign(side) * (out - (a > 0 ? .022 * a : -.012 * a)), rise, .03 + fore],
    };
  }
  return {
    time: clamp(timeFraction, 0, 1) * plan.duration, phase: phi, weight, step, stepFraction, active,
    pelvis: { x: sway, z: s, drop, yaw }, thorax: { yaw: thoraxYaw, lean: style.lean * smooth(Math.max(0, Math.min(phi, n - phi))) },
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
    for (let i = 0; i < 40; i++) { const mid = (lo + hi) / 2; gaitPhase(plan, pelvisDistance(plan, mid)) < k + 1 - 1e-9 ? lo = mid : hi = mid; }
    out.push({ at: hi, side: step.side, step: k });
  });
  return out;
}
