// Idle acts: what a person standing about does with themselves -- on their
// phone, on a call, arms crossed, hands on their hips or in their pockets,
// checking the time, looking up and down the street, stretching, waving,
// tapping a foot, shifting their weight. Each is built on the idle clip
// (clips.ts), so the breathing carries on underneath, and played by time: a
// loop of `period` seconds (phase 0..1), with the moves in it eased in and out
// so any moment of it is a pose a person would hold.
//
// The idle clip and the body contract stay as they are: an act is looked up
// here, like an action (actions.ts).
//
//   const pose = idleActPose(spec, "phone", t / IDLE_PERIOD.phone % 1, t);
//   const skeleton = posedIdle(spec, "phone", t);

import { clamp, dsin, fract, TAU } from "@keel-engine/core";
import type { Vec3Like } from "@keel-engine/core";
import { trigger } from "./affordance-actions.ts";
import type { ActionOverride, ActionPlay, ActionSocket } from "./affordance-actions.ts";
import { HUMANOID_CLIPS } from "./clips.ts";
import type { ClipPose } from "./clips.ts";
import { poseSkeleton } from "./rig.ts";
import type { IkGoal, Skeleton } from "./rig.ts";
import type { HumanoidSpec } from "./species.ts";

/** What a person can be doing, standing about. */
export const IDLE_ACTS = ["stand", "shift", "phone", "call", "arms", "hips", "pockets", "watch", "look", "stretch", "wave", "tap"] as const;
export type IdleAct = (typeof IDLE_ACTS)[number];

/** How long one loop of each act takes, seconds. */
export const IDLE_PERIOD: Readonly<Record<IdleAct, number>> = {
  stand: 6.8, shift: 7.6, phone: 9.5, call: 8.2, arms: 8.8, hips: 7.4, pockets: 8.4, watch: 6.2, look: 7.2, stretch: 7.8, wave: 3.6, tap: 2.4,
};

// (A smooth 0..1 between two phases; up then back down over [a, b] .. [c, d].)
const ramp = (x: number, a: number, b: number): number => { const t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
const hold = (x: number, a: number, b: number, c: number, d: number): number => Math.min(ramp(x, a, b), 1 - ramp(x, c, d));
const SIDES = [["L", -1], ["R", 1]] as const;

/** Where a person's parts are over their feet (the root frame: +x right, +y up, +z front). */
function frame(spec: HumanoidSpec) {
  const b = spec.body;
  const shoulder = b.hipH + b.torso * 0.92;
  return {
    b, shoulder, chest: b.hipH + b.torso * 0.62, waist: b.hipH + b.torso * 0.12,
    ear: shoulder + b.neck + b.headR * 1.1, front: b.torsoR,
  };
}
const hand = (at: Vec3Like, pole?: Vec3Like): IkGoal => ({ at: [at[0], at[1], at[2]], w: 1, ...(pole ? { pole: [pole[0], pole[1], pole[2]] } : {}) });
const turn = (p: ClipPose, bone: string, dx: number, dy: number, dz = 0): void => {
  const [x, y, z] = p.rot[bone] ?? [0, 0, 0];
  p.rot[bone] = [x + dx, y + dy, z + dz];
};

/** One idle act's pose at a phase (0..1) of its loop; `t` seconds drives the breathing under it. */
export function idleActPose(spec: HumanoidSpec, act: IdleAct, phase: number, t = 0): ClipPose {
  const p = HUMANOID_CLIPS.idle(spec, t, { phase: 0, landT: 99 });
  const f = frame(spec), b = f.b, u = fract(phase);
  const reach = b.hipH - b.ankleH, w = b.hipW;
  // (The idle clip looks about slowly on its own: an act that looks somewhere says where instead.)
  const head = (pitch: number, yaw: number): void => { p.rot["head"] = [pitch, yaw, 0]; };
  switch (act) {
    case "stand": break;
    case "shift": {
      // Weight onto one leg, the other knee easing, the hips dropping to that side; over to the other and back.
      const s = dsin(TAU * u);
      p.root.off = [p.root.off[0] + s * w * 0.35, p.root.off[1] - Math.abs(s) * reach * 0.015, p.root.off[2]];
      p.root.roll = -s * 0.05;
      for (const [side, x] of SIDES) {
        const soft = Math.max(0, -s * x);
        p.ik[`leg.${side}`] = { at: [x * w * 1.2, b.ankleH + soft * reach * 0.04, soft * reach * 0.06], w: 1, yaw: x * 0.15 };
      }
      turn(p, "chest", 0, 0, s * 0.04);
      break;
    }
    case "phone": {
      // Both hands in front of the chest, the head bowed over it; now and then a glance up.
      const up = hold(u, 0.55, 0.62, 0.7, 0.78);
      p.ik["arm.R"] = hand([b.shoulderW * 0.2, f.chest - b.torso * 0.12, f.front + reach * 0.17], [0.4, -1, -0.2]);
      p.ik["arm.L"] = hand([-b.shoulderW * 0.05, f.chest - b.torso * 0.15, f.front + reach * 0.15], [-0.4, -1, -0.2]);
      turn(p, "neck", 0.25 * (1 - up), 0);
      head(0.45 * (1 - up) - 0.05, 0.25 * up * dsin(TAU * u * 3));
      break;
    }
    case "call": {
      // A phone to the right ear, the other hand on the hip or hanging; pacing the talk with a nod and a turn.
      const talk = dsin(TAU * u * 2);
      p.ik["arm.R"] = hand([b.headR * 1.05, f.ear - b.headR * 0.35, b.headR * 0.35], [0.35, -1, 0.25]);
      if (u < 0.5) p.ik["arm.L"] = hand([-w * 1.35, f.waist + b.torso * 0.05, -f.front * 0.1], [-1, 0, -0.4]);
      head(0.08 + 0.05 * talk, -0.25 * dsin(TAU * u));
      turn(p, "chest", 0, 0.12 * dsin(TAU * u));
      break;
    }
    case "arms": {
      // Arms folded across the chest, the weight back on the heels.
      p.ik["arm.L"] = hand([b.shoulderW * 0.45, f.chest - b.torso * 0.02, f.front * 1.25], [-0.6, -0.5, 0.2]);
      p.ik["arm.R"] = hand([-b.shoulderW * 0.45, f.chest + b.torso * 0.04, f.front * 1.35], [0.6, -0.5, 0.2]);
      p.root.pitch = -0.03;
      head(-0.05, 0.3 * dsin(TAU * u) * ramp(Math.abs(dsin(TAU * u)), 0.3, 0.9));
      break;
    }
    case "hips": {
      // Hands on the hips, elbows out; a look one way down the street, and the other.
      for (const [side, x] of SIDES) p.ik[`arm.${side}`] = hand([x * b.shoulderW * 0.95, f.waist, -f.front * 0.1], [x, 0, -0.35]);
      turn(p, "chest", -0.03, 0);
      head(0, 0.45 * (hold(u, 0.15, 0.25, 0.4, 0.5) - hold(u, 0.6, 0.7, 0.85, 0.95)));
      break;
    }
    case "pockets": {
      // Hands in the front pockets, the shoulders up a little; a shift from foot to foot.
      for (const [side, x] of SIDES) p.ik[`arm.${side}`] = hand([x * w * 1.15, b.hipH - reach * 0.02, f.front * 0.55], [x * 0.6, 0, -1]);
      turn(p, "chest", 0.05, 0);
      const s = dsin(TAU * u);
      p.root.off = [p.root.off[0] + s * w * 0.18, p.root.off[1], p.root.off[2]];
      head(0.08, 0.2 * dsin(TAU * u * 0.5 + 1));
      break;
    }
    case "watch": {
      // The left wrist up in front, a look at it, down again; a glance up the road in between.
      const k = hold(u, 0.1, 0.22, 0.45, 0.58), glance = hold(u, 0.62, 0.72, 0.84, 0.94);
      p.ik["arm.L"] = { ...hand([-b.shoulderW * 0.05, f.chest - b.torso * 0.02, f.front + reach * 0.3], [-1, -0.3, -0.2]), w: k };
      head(0.4 * k - 0.02, 0.15 * k - 0.5 * glance);
      break;
    }
    case "look": {
      // Up and down the street: the head leading, the shoulders following, a pause each way.
      const s = hold(u, 0.05, 0.18, 0.36, 0.48) - hold(u, 0.55, 0.68, 0.86, 0.98);
      head(-0.02, 0.8 * s);
      turn(p, "chest", 0, 0.25 * s);
      turn(p, "spine", 0, 0.1 * s);
      break;
    }
    case "stretch": {
      // Arms up over the head by the sides, up on the toes a little, held, and down the way they went; then just standing.
      const k = hold(u, 0.08, 0.28, 0.42, 0.6);
      for (const [side, x] of SIDES) {
        turn(p, `upperArm.${side}`, -0.35 * k, 0, x * 2.75 * k);
        turn(p, `forearm.${side}`, 0.2 * k, 0);
      }
      turn(p, "spine", -0.08 * k, 0);
      head(-0.25 * k, 0);
      p.root.off = [p.root.off[0], p.root.off[1] + reach * 0.03 * k, p.root.off[2]];
      break;
    }
    case "wave": {
      // The right hand up, waving from the elbow; then down.
      const k = hold(u, 0.02, 0.14, 0.72, 0.88), wag = dsin(TAU * u * 5);
      p.rot["upperArm.R"] = [-0.5 * k + 0.04, 0, 0.1 + 1.9 * k];
      p.rot["forearm.R"] = [-0.25 - 0.3 * k, 0, 0.9 * k + 0.35 * wag * k];
      head(-0.05, 0.1 * k);
      break;
    }
    case "tap": {
      // The right foot tapping, heel down, toe up and down: impatient.
      const tap = Math.max(0, dsin(TAU * u * 2));
      p.ik["leg.R"] = { at: [w * 1.2, b.ankleH + tap * reach * 0.035, reach * 0.08], w: 1, yaw: 0.2, pitch: -0.35 * tap };
      for (const [side, x] of SIDES) p.ik[`arm.${side}`] = hand([x * w * 1.15, b.hipH - reach * 0.02, f.front * 0.55], [x * 0.6, 0, -1]);
      head(-0.04, 0.2 * dsin(TAU * u * 0.5));
      break;
    }
  }
  return p;
}

/** An act at `t` seconds into it, posed: a skeleton the skin (skin.ts) dresses. */
export function posedIdle(spec: HumanoidSpec, act: IdleAct, t: number, { pos = [0, 0, 0], yaw = 0 }: { pos?: Vec3Like; yaw?: number } = {}): Skeleton<"humanoid"> {
  return poseSkeleton(spec.rig, idleActPose(spec, act, t / IDLE_PERIOD[act], t), { pos, yaw }) as Skeleton<"humanoid">;
}

/**
 * Which act a person is doing: a pick for someone (their id, and which stop this is -- `visit` -- so the same person
 * stood somewhere else may do something else), weighted the way people stand about: most look at their phone, stand,
 * shift their weight or fold their arms; a few call, stretch or wave. `waiting` for something (a crossing, a bus): more
 * looking up the road and tapping a foot.
 */
export function idleActFor(seed: number, visit = 0, waiting = false): IdleAct {
  let h = Math.imul((seed ^ Math.imul(visit + 1, 0x9e3779b1)) >>> 0, 0x85ebca6b) >>> 0;
  h ^= h >>> 13; h = Math.imul(h, 0xc2b2ae35) >>> 0; h ^= h >>> 16;
  const table: ReadonlyArray<readonly [IdleAct, number]> = waiting
    ? [["look", 5], ["tap", 3], ["phone", 4], ["stand", 2], ["arms", 2], ["pockets", 2], ["watch", 2], ["shift", 2], ["hips", 1]]
    : [["phone", 6], ["stand", 4], ["shift", 4], ["arms", 3], ["pockets", 3], ["hips", 2], ["call", 2], ["look", 2], ["watch", 2], ["stretch", 1], ["tap", 1], ["wave", 1]];
  const total = table.reduce((a, [, n]) => a + n, 0);
  let r = ((h >>> 0) / 0x1_0000_0000) * total;
  for (const [act, n] of table) { r -= n; if (r < 0) return act; }
  return "stand";
}

// ---------------------------------------------------------------------------------------------------------------------
// Idle layers: what keeps a held body alive between performances -- standing about, leaning on something, sat in a
// chair, sat at a wheel, a hand-off. The acts above are whole loops; these are layers over whatever pose the body holds:
//
//   breath   chest and shoulders, 12-16 a minute, inhale quicker than exhale
//   shift    the weight from foot to foot every 4-10 s (standing, leaning): the pelvis moves, the feet stay planted
//   settle   a seated posture settling now and then (lean, recline, yaw): the pelvis stays on the seat
//   gaze     fixations held, saccades between them (the eyes jump, the head follows part of the way), blinks
//   fidget   now and then: a hand to the hair, the glasses, a sleeve; the phone or keys; at a wheel the fingers tap and
//            the eyes go to the mirror. A fidget that touches an object is an affordance action on that object's socket
//            (affordance-actions.ts `trigger`), so the object's own overrides and the residual check apply to it.
//   hands    a seated driver's hands on the rim: the tap lifts the fingers, never the palm off its grip
//
// Every layer is an offset from the held pose, scaled by one blend weight, so at weight 0 the held pose is untouched
// (an idle starting or ending never pops) and a layer the performance itself animates (`authored`) is simply off:
// authored motion always wins. Everything is drawn from the seed, by layer, so a capture with the same seed and scene
// time is the same frame, and changing one layer's style does not move another's schedule.
//
//   const idle = idleLayers("standing", { seed: sceneSeed, style: idleStyle({ breathsPerMin: 13 }), enter: 4.2 });
//   const s = idle.at(t);              // s.breath, s.hips, s.gaze, s.blink, s.fidget, s.fingers; all * s.weight
//   const pose = layerIdle(spec, HUMANOID_CLIPS.idle(spec, t, ph), s, "standing");   // or map s onto your own rig

/** The held states that have an idle set. */
export const IDLE_STATES = ["standing", "leaning", "seated-chair", "seated-car", "handoff"] as const;
export type IdleState = (typeof IDLE_STATES)[number];
export const IDLE_LAYERS = ["breath", "shift", "settle", "gaze", "blink", "fidget", "hands"] as const;
export type IdleLayer = (typeof IDLE_LAYERS)[number];
export const IDLE_FIDGETS = ["hair", "glasses", "sleeve", "phone", "keys", "tap", "mirror"] as const;
export type IdleFidget = (typeof IDLE_FIDGETS)[number];

export interface IdleFidgetDef {
  /** which hand does it ("none": the eyes only) */
  readonly hand: "left" | "right" | "either" | "none";
  /** how long it takes (s, before the style's tempo) */
  readonly dur: readonly [number, number];
  /** the reach ends and the release starts at these fractions of it */
  readonly reach: number; readonly release: number;
  /** a point on the person's own body the hand comes to */
  readonly body?: "head.side" | "wrist.other";
  /** an object it acts on: an affordance action at that object's socket (`{side}` is the hand's side) */
  readonly action?: { readonly name: "grip" | "brace" | "look-at"; readonly socket: string };
  /** where the eyes go while it lasts (rad, + pitch down, + yaw to the body's left) */
  readonly gaze?: { readonly yaw: number; readonly pitch: number };
  /** the hand stays where it is (on its grip): only the fingers move */
  readonly inPlace?: boolean;
}

export const IDLE_FIDGET_DEFS: Readonly<Record<IdleFidget, IdleFidgetDef>> = {
  hair: { hand: "either", dur: [1.6, 2.6], reach: 0.3, release: 0.68, body: "head.side" },
  glasses: { hand: "either", dur: [1.1, 1.7], reach: 0.35, release: 0.62, action: { name: "grip", socket: "glasses.bridge" } },
  sleeve: { hand: "either", dur: [1.4, 2.2], reach: 0.3, release: 0.7, body: "wrist.other", gaze: { yaw: 0, pitch: 0.3 } },
  phone: { hand: "right", dur: [3, 5.5], reach: 0.18, release: 0.82, action: { name: "grip", socket: "phone" }, gaze: { yaw: 0, pitch: 0.45 } },
  keys: { hand: "right", dur: [1.6, 2.4], reach: 0.25, release: 0.75, action: { name: "grip", socket: "keys" }, gaze: { yaw: 0, pitch: 0.32 } },
  tap: { hand: "either", dur: [1.4, 2.8], reach: 0.25, release: 0.75, action: { name: "grip", socket: "grip.{side}" }, inPlace: true },
  mirror: { hand: "none", dur: [1.0, 1.6], reach: 0.35, release: 0.65, action: { name: "look-at", socket: "mirror.rear" }, gaze: { yaw: -0.35, pitch: -0.12 } },
};

export interface IdleSet {
  readonly layers: readonly IdleLayer[];
  readonly fidgets: readonly IdleFidget[];
  /** what an idle in this state must keep (contact-layers grammar; the gate checks them with the idle on) */
  readonly contacts: readonly string[];
  /** the share of the style's weight shift this state allows (leaning: the hips are against something) */
  readonly shiftShare?: number;
}
const FEET = ["floor BELOW foot.L", "floor BELOW foot.R", "foot.L NO_SLIDE floor", "foot.R NO_SLIDE floor"];
const SEAT = ["seat BELOW hips.pelvis", "seat MUST_TOUCH hips.pelvis"];

/** One idle set per held state. */
export const IDLE_SETS: Readonly<Record<IdleState, IdleSet>> = {
  standing: { layers: ["breath", "shift", "gaze", "blink", "fidget"], fidgets: ["hair", "glasses", "sleeve", "phone", "keys"], contacts: FEET },
  leaning: { layers: ["breath", "shift", "gaze", "blink", "fidget"], fidgets: ["hair", "glasses", "sleeve", "phone", "keys"], contacts: [...FEET, "support MUST_TOUCH hips.pelvis"], shiftShare: 0.4 },
  "seated-chair": { layers: ["breath", "settle", "gaze", "blink", "fidget"], fidgets: ["hair", "glasses", "sleeve", "phone"], contacts: [...SEAT, "floor BELOW foot.L", "floor BELOW foot.R"] },
  "seated-car": { layers: ["breath", "settle", "gaze", "blink", "fidget", "hands"], fidgets: ["tap", "mirror", "glasses"], contacts: [...SEAT, "wheel MUST_TOUCH hand.L.palm", "wheel MUST_TOUCH hand.R.palm"] },
  handoff: { layers: ["breath", "shift", "gaze", "blink"], fidgets: [], contacts: FEET, shiftShare: 0.5 },
};

/** How a character idles: rates, sizes and which fidgets they reach for. */
export interface IdleStyle {
  readonly breathsPerMin: number;
  /** chest rise and shoulder lift at the top of a breath (m) */
  readonly chest: number; readonly shoulder: number;
  readonly shiftEvery: readonly [number, number];
  /** hip travel at a full shift (m) and how long a shift takes (s) */
  readonly shiftTravel: number; readonly shiftTime: readonly [number, number];
  readonly settleEvery: readonly [number, number];
  /** a settle's size (rad) */
  readonly settle: number;
  /** a fixation's length (s), the gaze's range (rad) and how much of a gaze shift the head takes */
  readonly fixation: readonly [number, number];
  readonly gazeYaw: number; readonly gazePitch: number; readonly headShare: number;
  readonly blinkEvery: readonly [number, number];
  readonly fidgetEvery: readonly [number, number];
  /** how likely each fidget is (0: never) */
  readonly fidgets: Readonly<Partial<Record<IdleFidget, number>>>;
  /** finger lift at a tap (m; under the grip's 12 mm tip tolerance) and taps per second */
  readonly tapLift: number; readonly tapRate: number;
  /** > 1 quicker, < 1 slower: every move's length divides by it */
  readonly tempo: number;
}

export const IDLE_STYLE: IdleStyle = {
  breathsPerMin: 14, chest: 0.006, shoulder: 0.003,
  shiftEvery: [4, 10], shiftTravel: 0.03, shiftTime: [0.9, 1.5],
  settleEvery: [6, 14], settle: 0.025,
  fixation: [0.5, 3], gazeYaw: 0.45, gazePitch: 0.12, headShare: 0.55,
  blinkEvery: [2, 6],
  fidgetEvery: [6, 16], fidgets: { hair: 1, glasses: 1, sleeve: 1, phone: 1, keys: 0.6, tap: 2, mirror: 1.2 },
  tapLift: 0.006, tapRate: 4, tempo: 1,
};

/** The default style with some of it changed. */
export const idleStyle = (over: Partial<IdleStyle> = {}): IdleStyle => ({ ...IDLE_STYLE, ...over, fidgets: { ...IDLE_STYLE.fidgets, ...over.fidgets } });

export interface IdleFidgetNow {
  readonly name: IdleFidget;
  readonly side: "left" | "right";
  readonly start: number; readonly dur: number;
  /** 0..1 through it, and its weight (in over the reach, out over the release; times the blend) */
  readonly u: number; readonly weight: number;
  readonly body?: IdleFidgetDef["body"];
  /** the affordance action and the socket it acts on, `{side}` filled in */
  readonly action?: { readonly name: string; readonly socket: string };
  readonly inPlace: boolean;
}

export interface IdleSample {
  readonly t: number;
  /** the blend: 0 the held pose untouched .. 1 the idle at full */
  readonly weight: number;
  /** -1..1 (exhaled .. inhaled) and the chest rise and shoulder lift it makes (m) */
  readonly breath: { readonly value: number; readonly chest: number; readonly shoulder: number };
  /** -1 the weight on the left foot .. +1 on the right; the pelvis offset (root frame, m) and roll (rad) it makes */
  readonly shift: number; readonly hips: Vec3Like; readonly hipRoll: number;
  /** a seated settle (rad): lean (+ left), recline (+ back), yaw (+ left) */
  readonly settle: { readonly lean: number; readonly recline: number; readonly yaw: number };
  /** where the eyes look (rad, + pitch down, + yaw left) and the head's part of it */
  readonly gaze: { readonly yaw: number; readonly pitch: number };
  readonly head: { readonly yaw: number; readonly pitch: number };
  /** 0 open .. 1 shut */
  readonly blink: number;
  readonly fidget?: IdleFidgetNow;
  /** finger lift (m): index, middle, ring, little, thumb, on the tapping hand */
  readonly fingers: readonly [number, number, number, number, number];
}

export interface IdleEvent { readonly layer: IdleLayer; readonly t: number; readonly dur: number; readonly what: string }

export interface IdlePlayer {
  readonly state: IdleState;
  readonly set: IdleSet;
  readonly style: IdleStyle;
  readonly seed: number;
  /** the sample at scene time t; `exit`: when the idle starts handing back to the next performance */
  at(t: number, exit?: number): IdleSample;
  /** what starts in [t0, t1): for a timeline */
  events(t0: number, t1: number): IdleEvent[];
  /** the contact rules the gate checks with the idle on */
  readonly rules: readonly string[];
}

// (A seeded stream per layer: mulberry32 over the seed and the layer's salt.)
function stream(seed: number, salt: string): () => number {
  let h = (seed ^ 0x2545f491) >>> 0;
  for (let i = 0; i < salt.length; i += 1) h = Math.imul(h ^ salt.charCodeAt(i), 0x01000193) >>> 0;
  let a = h || 0x9e3779b9;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let x = Math.imul(a ^ (a >>> 15), 1 | a);
    x = (x + Math.imul(x ^ (x >>> 7), 61 | x)) ^ x;
    return ((x ^ (x >>> 14)) >>> 0) / 4294967296;
  };
}
const smoother = (x: number): number => { const t = clamp(x, 0, 1); return t * t * t * (t * (t * 6 - 15) + 10); };
const between = (r: () => number, [a, b]: readonly [number, number]): number => a + (b - a) * r();
const tri = (r: () => number): number => r() + r() - 1;

/** A held value moving between targets: each segment starts at `t`, takes `d` to go from `from` to `to`. */
interface Seg<V> { t: number; d: number; from: V; to: V }
function lastAt<T extends { t: number }>(list: readonly T[], t: number): number {
  let lo = 0, hi = list.length - 1, k = -1;
  while (lo <= hi) { const m = (lo + hi) >> 1; if (list[m]!.t <= t) { k = m; lo = m + 1; } else hi = m - 1; }
  return k;
}

/** The idle layers for a held state. */
export function idleLayers(state: IdleState, { seed = 0, style = IDLE_STYLE, authored = [], enter = 0, blendIn = 0.8, blendOut = 0.8, set = IDLE_SETS[state] }: {
  seed?: number; style?: IdleStyle;
  /** layers the performance animates itself: off */
  authored?: readonly IdleLayer[];
  /** when the body takes the held state (the blend starts) */
  enter?: number; blendIn?: number; blendOut?: number;
  set?: IdleSet;
} = {}): IdlePlayer {
  const S = style, k = 1 / S.tempo;
  const on = (l: IdleLayer) => set.layers.includes(l) && !authored.includes(l);
  // The schedules grow as far as they are asked for, in order, so any t is the same frame however it was reached.
  const shifts: Seg<number>[] = [], settles: Seg<[number, number, number]>[] = [];
  const fix: (Seg<[number, number]> & { h0: [number, number]; hd: number })[] = [];
  const blinks: number[] = [];
  const fidgets: { t: number; d: number; name: IdleFidget; side: "left" | "right" }[] = [];
  const rS = stream(seed, `shift:${state}`), rT = stream(seed, `settle:${state}`), rG = stream(seed, `gaze:${state}`);
  const rB = stream(seed, `blink:${state}`), rF = stream(seed, `fidget:${state}`);
  let shiftTo = enter, settleTo = enter, gazeTo = enter, blinkTo = enter, fidgetTo = enter;
  const pool = set.fidgets.filter((f) => (S.fidgets[f] ?? 0) > 0);
  const grow = (t: number) => {
    while (shiftTo <= t + 12) {
      const last = shifts.at(-1), prev = last?.to ?? 0;
      // start to start every shiftEvery (the first a little sooner), never before the last one has landed
      const gap = between(rS, S.shiftEvery) * k;
      const at = last ? Math.max(last.t + gap, last.t + last.d + 0.25) : enter + 0.4 * gap;
      const mag = 0.45 + 0.55 * rS();
      const side = prev === 0 ? (rS() < 0.5 ? -1 : 1) : rS() < 0.82 ? -Math.sign(prev) : Math.sign(prev);
      const d = between(rS, S.shiftTime) * k;
      shifts.push({ t: at, d, from: prev, to: side * mag });
      shiftTo = at + d;
    }
    while (settleTo <= t + 12) {
      const prev = settles.at(-1)?.to ?? [0, 0, 0];
      const at = settles.length ? settles.at(-1)!.t + settles.at(-1)!.d + between(rT, S.settleEvery) * k : enter + 0.5 * between(rT, S.settleEvery) * k;
      const d = (1.2 + rT()) * k;
      settles.push({ t: at, d, from: prev, to: [tri(rT) * S.settle, tri(rT) * S.settle * 0.8, tri(rT) * S.settle * 1.2] });
      settleTo = at + d;
    }
    while (gazeTo <= t + 12) {
      const last = fix.at(-1);
      const prev: [number, number] = last?.to ?? [0, 0];
      // the head where the last segment left it at this one's start (it may not have arrived)
      const at = last ? last.t + between(rG, S.fixation) * k : enter;
      const headAt = (f: (typeof fix)[number], tt: number): [number, number] => {
        const u = smoother((tt - f.t - 0.04) / f.hd);
        return [f.h0[0] + (f.to[0] * S.headShare - f.h0[0]) * u, f.h0[1] + (f.to[1] * S.headShare - f.h0[1]) * u];
      };
      const home = rG() < 0.35;
      const to: [number, number] = home ? [tri(rG) * 0.05, tri(rG) * 0.03] : [tri(rG) * S.gazeYaw, tri(rG) * S.gazePitch + 0.02];
      const amp = Math.hypot(to[0] - prev[0], to[1] - prev[1]);
      // the main sequence: a saccade's length grows with its size (about 25 ms + 2.2 ms a degree)
      const d = 0.025 + 0.0022 * (amp * 180) / Math.PI;
      fix.push({ t: at, d, from: prev, to, h0: last ? headAt(last, at) : [0, 0], hd: (0.3 + 0.6 * amp) * k });
      // a big jump takes a blink with it, most of the time
      if (amp > 0.3 && rG() < 0.6) blinks.push(at);
      gazeTo = at;
    }
    while (blinkTo <= t + 12) {
      blinkTo += between(rB, S.blinkEvery);
      blinks.push(blinkTo);
      // now and then a double
      if (rB() < 0.12) blinks.push(blinkTo + 0.32);
    }
    blinks.sort((a, b) => a - b);
    while (fidgetTo <= t + 30 && pool.length) {
      const at = fidgetTo + between(rF, S.fidgetEvery) * k;
      const total = pool.reduce((a, f) => a + (S.fidgets[f] ?? 0), 0);
      let r = rF() * total, name = pool[0]!;
      for (const f of pool) { r -= S.fidgets[f] ?? 0; if (r < 0) { name = f; break; } }
      const def = IDLE_FIDGET_DEFS[name];
      const side = def.hand === "left" || def.hand === "right" ? def.hand : rF() < 0.5 ? "left" : "right";
      const d = between(rF, def.dur) * k;
      fidgets.push({ t: at, d, name, side });
      fidgetTo = at + d;
    }
    if (!pool.length) fidgetTo = Infinity;
  };
  const blendAt = (t: number, exit?: number) => smoother((t - enter) / blendIn) * (exit === undefined ? 1 : 1 - smoother((t - exit) / blendOut));
  const rules = [...set.contacts];

  const at = (t: number, exit?: number): IdleSample => {
    grow(t);
    const w = blendAt(t, exit);
    // breath: the phase drifts a little (people do not breathe like a metronome); inhale ~40% of the cycle
    const f = S.breathsPerMin / 60, wob = 0.07;
    const ph = fract(f * (t + (wob / (TAU * 0.05)) * Math.sin(TAU * 0.05 * t + seed * 0.001)) + (seed % 997) / 997);
    const inhale = 0.4, bv = ph < inhale ? -Math.cos((Math.PI * ph) / inhale) : Math.cos((Math.PI * (ph - inhale)) / (1 - inhale));
    const bw = on("breath") ? w : 0;
    const breath = { value: bv * bw, chest: ((bv + 1) / 2) * S.chest * bw, shoulder: ((bv + 1) / 2) * S.shoulder * bw };

    let shift = 0;
    if (on("shift")) {
      const i = lastAt(shifts, t);
      if (i >= 0) { const s = shifts[i]!; shift = (s.from + (s.to - s.from) * smoother((t - s.t) / s.d)) * w; }
    }
    const travel = S.shiftTravel * (set.shiftShare ?? 1);
    const hips: Vec3Like = [shift * travel, -Math.abs(shift) * travel * 0.15, 0];
    const hipRoll = -shift * travel * 1.2;

    let settle = { lean: 0, recline: 0, yaw: 0 };
    if (on("settle")) {
      const i = lastAt(settles, t);
      if (i >= 0) {
        const s = settles[i]!, u = smoother((t - s.t) / s.d);
        settle = { lean: (s.from[0] + (s.to[0] - s.from[0]) * u) * w, recline: (s.from[1] + (s.to[1] - s.from[1]) * u) * w, yaw: (s.from[2] + (s.to[2] - s.from[2]) * u) * w };
      }
    }

    // fidget
    let fidget: IdleFidgetNow | undefined;
    if (on("fidget")) {
      const i = lastAt(fidgets, t), g = i >= 0 ? fidgets[i]! : undefined;
      if (g && t < g.t + g.d) {
        const def = IDLE_FIDGET_DEFS[g.name], u = (t - g.t) / g.d;
        const env = u < def.reach ? smoother(u / def.reach) : u > def.release ? 1 - smoother((u - def.release) / (1 - def.release)) : 1;
        fidget = {
          name: g.name, side: g.side, start: g.t, dur: g.d, u, weight: env * w, inPlace: !!def.inPlace,
          ...(def.body ? { body: def.body } : {}),
          ...(def.action ? { action: { name: def.action.name, socket: def.action.socket.replace("{side}", g.side) } } : {}),
        };
      }
    }

    let gaze = { yaw: 0, pitch: 0 }, head = { yaw: 0, pitch: 0 };
    if (on("gaze")) {
      const i = lastAt(fix, t);
      if (i >= 0) {
        const s = fix[i]!, u = smoother((t - s.t) / s.d), hu = smoother((t - s.t - 0.04) / s.hd);
        gaze = { yaw: s.from[0] + (s.to[0] - s.from[0]) * u, pitch: s.from[1] + (s.to[1] - s.from[1]) * u };
        head = { yaw: s.h0[0] + (s.to[0] * S.headShare - s.h0[0]) * hu, pitch: s.h0[1] + (s.to[1] * S.headShare - s.h0[1]) * hu };
      }
      const fg = fidget && IDLE_FIDGET_DEFS[fidget.name].gaze;
      if (fidget && fg) {
        const fw = fidget.weight / Math.max(w, 1e-9);
        gaze = { yaw: gaze.yaw + (fg.yaw - gaze.yaw) * fw, pitch: gaze.pitch + (fg.pitch - gaze.pitch) * fw };
        // (the eyes go all the way, the head about half: a glance, not a turn)
        head = { yaw: head.yaw + (fg.yaw * 0.5 - head.yaw) * fw, pitch: head.pitch + (fg.pitch * 0.5 - head.pitch) * fw };
      }
      gaze = { yaw: gaze.yaw * w, pitch: gaze.pitch * w };
      head = { yaw: head.yaw * w, pitch: head.pitch * w };
    }

    let blink = 0;
    if (on("blink")) {
      let lo = 0, hi = blinks.length - 1, i = -1;
      while (lo <= hi) { const m = (lo + hi) >> 1; if (blinks[m]! <= t) { i = m; lo = m + 1; } else hi = m - 1; }
      if (i >= 0) {
        const r = t - blinks[i]!;
        // down in 60 ms, shut 20 ms, up in 120 ms
        blink = r < 0.06 ? smoother(r / 0.06) : r < 0.08 ? 1 : r < 0.2 ? 1 - smoother((r - 0.08) / 0.12) : 0;
        blink *= w;
      }
    }

    let fingers: [number, number, number, number, number] = [0, 0, 0, 0, 0];
    if (fidget?.name === "tap" && on("hands")) {
      const s = t - fidget.start;
      fingers = [0, 1, 2, 3].map((i) => S.tapLift * Math.max(0, Math.sin(TAU * (S.tapRate * s * S.tempo - i * 0.16))) ** 2 * fidget!.weight).concat(0) as typeof fingers;
    }
    return { t, weight: w, breath, shift, hips, hipRoll, settle, gaze, head, blink, ...(fidget ? { fidget } : {}), fingers };
  };

  const events = (t0: number, t1: number): IdleEvent[] => {
    grow(t1);
    const out: IdleEvent[] = [];
    if (on("shift")) for (const s of shifts) if (s.t >= t0 && s.t < t1) out.push({ layer: "shift", t: s.t, dur: s.d, what: `weight to the ${s.to > 0 ? "right" : "left"} foot (${Math.abs(s.to).toFixed(2)})` });
    if (on("settle")) for (const s of settles) if (s.t >= t0 && s.t < t1) out.push({ layer: "settle", t: s.t, dur: s.d, what: `settle lean ${s.to[0].toFixed(3)} recline ${s.to[1].toFixed(3)} yaw ${s.to[2].toFixed(3)}` });
    if (on("gaze")) for (const s of fix) if (s.t >= t0 && s.t < t1) out.push({ layer: "gaze", t: s.t, dur: s.d, what: `saccade to yaw ${s.to[0].toFixed(2)} pitch ${s.to[1].toFixed(2)}` });
    if (on("blink")) for (const b of blinks) if (b >= t0 && b < t1) out.push({ layer: "blink", t: b, dur: 0.2, what: "blink" });
    if (on("fidget")) for (const g of fidgets) if (g.t >= t0 && g.t < t1) {
      const def = IDLE_FIDGET_DEFS[g.name];
      out.push({ layer: g.name === "tap" ? "hands" : "fidget", t: g.t, dur: g.d, what: `${g.name} (${g.side}${def.action ? `, ${def.action.name} ${def.action.socket.replace("{side}", g.side)}` : def.body ? `, to ${def.body}` : ""})` });
    }
    return out.sort((a, b) => a.t - b.t);
  };
  return { state, set, style, seed, at, events, rules };
}

/**
 * A fidget that touches an object, as its affordance action (affordance-actions.ts `trigger`) at the object's socket,
 * timed to the fidget (reach and release where the fidget's are), so the object's overrides and `actionResidual`
 * apply to it as to any action. Play it with `play.at(sample.t - fidget.start)`. Undefined for a fidget on the body.
 */
export function idleFidgetAction(f: IdleFidgetNow, socket: ActionSocket, override: ActionOverride = {}): ActionPlay | undefined {
  if (!f.action) return undefined;
  const def = IDLE_FIDGET_DEFS[f.name];
  return trigger(f.action.name, { side: f.side, socket, override: { ...override, timing: { duration: f.dur, contact: def.reach, release: def.release } } });
}

/**
 * The layers on a KEEL humanoid's held pose (a clip's ClipPose): the breath in the chest and shoulders, the weight shift
 * in the pelvis (the leg IK goals stay where they are, so the feet stay planted), a seated settle in the spine (the
 * pelvis stays where the seat put it), the gaze in the head, and a fidget's hand to its body point. Returns a new pose.
 */
export function layerIdle(spec: HumanoidSpec, base: ClipPose, s: IdleSample, state: IdleState): ClipPose {
  const p: ClipPose = { ...base, root: { ...base.root, off: [...base.root.off] as Vec3Like as ClipPose["root"]["off"] }, rot: { ...base.rot }, ik: { ...base.ik } };
  const f = frame(spec), b = f.b;
  turn(p, "chest", -s.breath.chest / (b.torso * 0.3), 0);
  for (const [side, x] of SIDES) turn(p, `upperArm.${side}`, 0, 0, x * (s.breath.shoulder / (b.upperArm || 0.3)));
  if (state !== "seated-chair" && state !== "seated-car") {
    p.root.off = [p.root.off[0] + s.hips[0], p.root.off[1] + s.hips[1], p.root.off[2] + s.hips[2]] as ClipPose["root"]["off"];
    // (the list rolls the pelvis bone, not the root: the root's frame carries the leg goals, which stay planted)
    turn(p, "hips", 0, 0, s.hipRoll);
    turn(p, "spine", 0, 0, -s.hipRoll * 0.7);
  } else {
    turn(p, "spine", -s.settle.recline, s.settle.yaw, s.settle.lean);
  }
  turn(p, "head", s.head.pitch, s.head.yaw);
  const g = s.fidget;
  if (g && !g.inPlace && g.body) {
    const x = g.side === "left" ? -1 : 1, S = g.side === "left" ? "L" : "R";
    const to: Vec3Like = g.body === "head.side"
      ? [x * b.headR * 1.15, f.ear - b.headR * 0.1, -b.headR * 0.2]
      : [-x * b.shoulderW * 0.1, f.waist + b.torso * 0.1, f.front * 1.4];
    // (over a held arm goal the hand travels from it; over a free arm the goal fades in)
    const was = p.ik[`arm.${S}`], k = g.weight;
    p.ik[`arm.${S}`] = was && (was.w ?? 1) > 0
      ? { ...was, at: [was.at[0] + (to[0] - was.at[0]) * k, was.at[1] + (to[1] - was.at[1]) * k, was.at[2] + (to[2] - was.at[2]) * k] }
      : { at: [to[0], to[1], to[2]], w: k, pole: [x * 0.6, -0.6, -0.4] };
  }
  return p;
}
