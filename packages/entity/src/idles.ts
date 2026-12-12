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
import { publishedStream } from "./species.ts";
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
//   shift    the weight from foot to foot every 4-10 s (standing, leaning): the pelvis moves over the loaded foot and
//            lists to the free side; the free knee unlocks; the spine curves back against it (contrapposto)
//   stance   now and then, once the weight has landed, the free foot takes a real little step to a new place (forward
//            and turned out, wider, back, or home): heel off over the toe, a low swing, heel down, flat. The loaded
//            foot never moves; a foot is only ever moved while it carries no weight.
//   settle   a seated posture settling now and then (lean, recline, yaw): the pelvis stays on the seat
//   gaze     fixations held, saccades between them (the eyes jump, the head follows part of the way), blinks; a share
//            of the fixations go to points of interest the scene names (the lens, a car, a door), held longer, with
//            more of the head
//   fidget   now and then: a hand to the hair, the glasses, the face, the back of the neck, a sleeve; the phone or keys;
//            a drag on a cigarette in the hand that holds one; at a wheel the fingers tap, a hand re-grips the rim and
//            the eyes go to the mirror. A fidget that touches an object is an affordance action on that object's
//            socket (affordance-actions.ts `trigger`), so the object's own overrides and the residual check apply to it.
//   hold     where a free hand settles and stays for a while (5-20 s): hanging, on the hip, in a front pocket, a back
//            pocket, a thumb hooked in a pocket, the arms folded. A hand holding something (a cigarette) only rests.
//   hands    a seated driver's hands on the rim: the tap lifts the fingers, never the palm off its grip
//   fatigue  over a long hold the posture sinks a little (the chest drops, the head goes forward) and the shifts grow;
//            then a reset: a straighten, a shoulder roll, a neck stretch, and it starts again
//
// Every layer is an offset from the held pose, scaled by one blend weight, so at weight 0 the held pose is untouched
// (an idle starting or ending never pops) and a layer the performance itself animates (`authored`) is simply off:
// authored motion always wins. The feet are the one exception: where a step put a foot is where that foot is until
// it is lifted again, so they come back unweighted (`feet`); the rig hands them to the next performance as that
// performance lifts each foot (`releaseFoot`). Everything is drawn from the seed, by layer, so a capture with the same
// seed and scene time is the same frame, and changing one layer's style does not move another's schedule. Nothing is
// a loop: every interval, target and duration is drawn per event, so no stretch of an idle repeats.
//
// A character's idle personality (how restless, how curious, which stances and hand settles, how quickly they tire)
// comes from their seed on choiceStream(seed, "performance.idle.*") (idlePersonality); a style can pin any of it.
//
//   const idle = idleLayers("standing", { seed: sceneSeed, style: idlePersonality(id, idleStyle({ breathsPerMin: 13 })), enter: 4.2 });
//   const s = idle.at(t, undefined, { pois });   // s.breath, s.hips, s.feet, s.hold, s.gaze, s.fidget, s.fatigue ...
//   const pose = layerIdle(spec, HUMANOID_CLIPS.idle(spec, t, ph), s, "standing");   // or map s onto your own rig

/** The held states that have an idle set. */
export const IDLE_STATES = ["standing", "leaning", "seated-chair", "seated-car", "handoff"] as const;
export type IdleState = (typeof IDLE_STATES)[number];
export const IDLE_LAYERS = ["breath", "shift", "settle", "gaze", "blink", "fidget", "hands", "stance", "hold", "fatigue"] as const;
export type IdleLayer = (typeof IDLE_LAYERS)[number];
export const IDLE_FIDGETS = ["hair", "glasses", "sleeve", "phone", "keys", "tap", "mirror", "face", "neck", "smoke", "regrip"] as const;
export type IdleFidget = (typeof IDLE_FIDGETS)[number];
/** Where a free hand settles for a while. */
export const IDLE_HOLDS = ["rest", "hip", "pocket", "back", "thumb", "fold"] as const;
export type IdleHold = (typeof IDLE_HOLDS)[number];
/** Where a step puts the free foot, from where it stands at rest. */
export const IDLE_STANCES = ["home", "contra", "wide", "back"] as const;
export type IdleStance = (typeof IDLE_STANCES)[number];
/** What ends a stretch of fatigue. */
export const IDLE_RESETS = ["straighten", "shoulders", "neck"] as const;
export type IdleReset = (typeof IDLE_RESETS)[number];
export type IdleSide = "left" | "right";
/** A hand with something in it: it rests and does that thing's fidget, nothing else. */
export type IdleProp = "cigarette";

export interface IdleFidgetDef {
  /** which hand does it ("none": the eyes only; "prop": the hand holding `prop`) */
  readonly hand: "left" | "right" | "either" | "none" | "prop";
  /** how long it takes (s, before the style's tempo) */
  readonly dur: readonly [number, number];
  /** the reach ends and the release starts at these fractions of it */
  readonly reach: number; readonly release: number;
  /** a point on the person's own body the hand comes to */
  readonly body?: "head.side" | "wrist.other" | "chin" | "nape" | "lips";
  /** an object it acts on: an affordance action at that object's socket (`{side}` is the hand's side) */
  readonly action?: { readonly name: "grip" | "brace" | "look-at"; readonly socket: string };
  /** where the eyes go while it lasts (rad, + pitch down, + yaw to the body's left) */
  readonly gaze?: { readonly yaw: number; readonly pitch: number };
  /** the hand stays where it is (on its grip): only the fingers move */
  readonly inPlace?: boolean;
  /** the hand must be holding this */
  readonly prop?: IdleProp;
}

export const IDLE_FIDGET_DEFS: Readonly<Record<IdleFidget, IdleFidgetDef>> = {
  hair: { hand: "either", dur: [1.6, 2.6], reach: 0.3, release: 0.68, body: "head.side" },
  glasses: { hand: "either", dur: [1.1, 1.7], reach: 0.35, release: 0.62, action: { name: "grip", socket: "glasses.bridge" } },
  sleeve: { hand: "either", dur: [1.4, 2.2], reach: 0.3, release: 0.7, body: "wrist.other", gaze: { yaw: 0, pitch: 0.3 } },
  phone: { hand: "right", dur: [3, 5.5], reach: 0.18, release: 0.82, action: { name: "grip", socket: "phone" }, gaze: { yaw: 0, pitch: 0.45 } },
  keys: { hand: "right", dur: [1.6, 2.4], reach: 0.25, release: 0.75, action: { name: "grip", socket: "keys" }, gaze: { yaw: 0, pitch: 0.32 } },
  tap: { hand: "either", dur: [1.4, 2.8], reach: 0.25, release: 0.75, action: { name: "grip", socket: "grip.{side}" }, inPlace: true },
  mirror: { hand: "none", dur: [1.0, 1.6], reach: 0.35, release: 0.65, action: { name: "look-at", socket: "mirror.rear" }, gaze: { yaw: -0.35, pitch: -0.12 } },
  // a hand to the jaw or chin (a scratch, a rub of the beard, the chin in the hand), the eyes going off somewhere
  face: { hand: "either", dur: [1.5, 2.8], reach: 0.28, release: 0.72, body: "chin" },
  // a hand round the back of the neck, the head dropping forward into it
  neck: { hand: "either", dur: [1.9, 3.1], reach: 0.3, release: 0.72, body: "nape", gaze: { yaw: 0, pitch: 0.28 } },
  // a drag on the cigarette in the hand that holds it (the rig plays its own drag on this envelope)
  smoke: { hand: "prop", prop: "cigarette", dur: [3.4, 4.6], reach: 0.22, release: 0.6, body: "lips" },
  // a hand on the rim lets go a little and takes it again a little further round
  regrip: { hand: "either", dur: [0.8, 1.4], reach: 0.4, release: 0.6, action: { name: "grip", socket: "grip.{side}" }, inPlace: true },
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
const STAND_FIDGETS: readonly IdleFidget[] = ["hair", "glasses", "sleeve", "phone", "keys", "face", "neck", "smoke"];

/** One idle set per held state. */
export const IDLE_SETS: Readonly<Record<IdleState, IdleSet>> = {
  standing: { layers: ["breath", "shift", "stance", "gaze", "blink", "fidget", "hold", "fatigue"], fidgets: STAND_FIDGETS, contacts: FEET },
  leaning: { layers: ["breath", "shift", "gaze", "blink", "fidget", "hold", "fatigue"], fidgets: STAND_FIDGETS, contacts: [...FEET, "support MUST_TOUCH hips.pelvis"], shiftShare: 0.4 },
  "seated-chair": { layers: ["breath", "settle", "gaze", "blink", "fidget", "hold", "fatigue"], fidgets: ["hair", "glasses", "sleeve", "phone", "face", "neck", "smoke"], contacts: [...SEAT, "floor BELOW foot.L", "floor BELOW foot.R"] },
  "seated-car": { layers: ["breath", "settle", "gaze", "blink", "fidget", "hands", "fatigue"], fidgets: ["tap", "mirror", "glasses", "smoke", "regrip"], contacts: [...SEAT, "wheel MUST_TOUCH hand.L.palm", "wheel MUST_TOUCH hand.R.palm"] },
  handoff: { layers: ["breath", "shift", "gaze", "blink"], fidgets: [], contacts: FEET, shiftShare: 0.5 },
};

/** How a character idles: rates, sizes and which fidgets, stances and hand settles they reach for. */
export interface IdleStyle {
  readonly breathsPerMin: number;
  /** chest rise and shoulder lift at the top of a breath (m) */
  readonly chest: number; readonly shoulder: number;
  readonly shiftEvery: readonly [number, number];
  /** hip travel at a full shift (m) and how long a shift takes (s) */
  readonly shiftTravel: number; readonly shiftTime: readonly [number, number];
  /** -1..1: the foot they would rather stand on (- left, + right) */
  readonly lead: number;
  /** how likely a landed shift is followed by a step of the free foot, how long a step takes (s), its lift (m) */
  readonly stepChance: number; readonly stepTime: readonly [number, number]; readonly stepLift: number;
  /** where a step puts the free foot (0: never) */
  readonly stances: Readonly<Partial<Record<IdleStance, number>>>;
  readonly settleEvery: readonly [number, number];
  /** a settle's size (rad) */
  readonly settle: number;
  /** a fixation's length (s), the gaze's range (rad) and how much of a gaze shift the head takes */
  readonly fixation: readonly [number, number];
  readonly gazeYaw: number; readonly gazePitch: number; readonly headShare: number;
  /** the share of fixations that go to a point of interest; how much longer they are held; the head's share of them */
  readonly poiShare: number; readonly poiFixation: number; readonly poiHeadShare: number;
  readonly blinkEvery: readonly [number, number];
  readonly fidgetEvery: readonly [number, number];
  /** how likely each fidget is (0: never) */
  readonly fidgets: Readonly<Partial<Record<IdleFidget, number>>>;
  /** time between hand settles (s), how long the hand takes to get there (s), and how likely each settle is */
  readonly holdEvery: readonly [number, number]; readonly holdTime: readonly [number, number];
  readonly holds: Readonly<Partial<Record<IdleHold, number>>>;
  /** time from a reset to the next one (s); the slump's size (0..1.5); the resets; how long one takes (s) */
  readonly fatigueEvery: readonly [number, number]; readonly fatigue: number;
  readonly resets: Readonly<Partial<Record<IdleReset, number>>>; readonly resetTime: readonly [number, number];
  /** finger lift at a tap (m; under the grip's 12 mm tip tolerance) and taps per second */
  readonly tapLift: number; readonly tapRate: number;
  /** > 1 quicker, < 1 slower: every move's length divides by it */
  readonly tempo: number;
  /** 0 calm .. 1 restless (for a rig's own touches: how much its body moves) */
  readonly energy: number;
}

export const IDLE_STYLE: IdleStyle = {
  breathsPerMin: 14, chest: 0.006, shoulder: 0.003,
  shiftEvery: [4, 10], shiftTravel: 0.03, shiftTime: [0.9, 1.5], lead: 0,
  stepChance: 0.3, stepTime: [0.55, 0.8], stepLift: 0.026, stances: { home: 1, contra: 2, wide: 0.7, back: 0.4 },
  settleEvery: [6, 14], settle: 0.025,
  fixation: [0.5, 3], gazeYaw: 0.45, gazePitch: 0.12, headShare: 0.55,
  poiShare: 0.4, poiFixation: 1.7, poiHeadShare: 0.8,
  blinkEvery: [2, 6],
  fidgetEvery: [6, 16], fidgets: { hair: 1, glasses: 1, sleeve: 1, phone: 1, keys: 0.6, tap: 2, mirror: 1.2, face: 0.6, neck: 0.4, smoke: 1, regrip: 1 },
  holdEvery: [5, 16], holdTime: [0.8, 1.3], holds: { rest: 2, hip: 1, pocket: 1, back: 0.4, thumb: 0.6, fold: 0 },
  fatigueEvery: [28, 55], fatigue: 1, resets: { straighten: 1, shoulders: 1, neck: 0.7 }, resetTime: [1.6, 2.6],
  tapLift: 0.006, tapRate: 4, tempo: 1, energy: 0.5,
};

/** The default style with some of it changed. */
export const idleStyle = (over: Partial<IdleStyle> = {}, base: IdleStyle = IDLE_STYLE): IdleStyle => ({
  ...base, ...over,
  fidgets: { ...base.fidgets, ...over.fidgets }, holds: { ...base.holds, ...over.holds },
  stances: { ...base.stances, ...over.stances }, resets: { ...base.resets, ...over.resets },
});

/**
 * A character's idle personality, drawn from their seed (choiceStream(seed, "performance.idle.<name>"), one stream per
 * trait) around a base style: how restless (energy: tempo, shift and step rates), how fidgety, how curious (points of
 * interest, fixations), which foot they favour, which stances and hand settles they lean to, how quickly they tire,
 * how deeply they breathe. Everything stays in the bands the layers are tested in. `pin` fixes any field afterwards.
 */
export function idlePersonality(seed: unknown, base: IdleStyle = IDLE_STYLE, pin: Partial<IdleStyle> = {}): IdleStyle {
  const c = (name: string) => publishedStream(seed, `performance.idle.${name}`);
  const energy = c("energy").f(), fidget = c("fidget").f(), curious = c("curiosity").f(), tire = c("fatigue").f();
  const restless = c("restless").f(), settleRate = c("settle-rate").f(), lead = c("lead").f() * 2 - 1;
  const span = ([a, b]: readonly [number, number], k: number, lo: number, hi: number): [number, number] => [clamp(a * k, lo, hi), clamp(b * k, lo, hi)];
  const wStream = c("holds"), sStream = c("stances");
  const holds = Object.fromEntries(IDLE_HOLDS.map((h) => [h, (base.holds[h] ?? 0) * (0.45 + 1.1 * wStream.f())])) as Record<IdleHold, number>;
  const stances = Object.fromEntries(IDLE_STANCES.map((s) => [s, (base.stances[s] ?? 0) * (0.45 + 1.1 * sStream.f())])) as Record<IdleStance, number>;
  return idleStyle({
    energy,
    breathsPerMin: clamp(base.breathsPerMin + (energy - 0.5) * 2, 12.2, 15.8),
    tempo: base.tempo * (0.9 + 0.2 * energy),
    shiftEvery: span(base.shiftEvery, 1.12 - 0.24 * energy, 4, 10),
    lead: clamp(base.lead + lead * 0.5, -0.8, 0.8),
    stepChance: clamp(base.stepChance * (0.6 + 0.8 * restless), 0, 0.85),
    fidgetEvery: span(base.fidgetEvery, 1.25 - 0.5 * fidget, 3, 40),
    holdEvery: span(base.holdEvery, 1.25 - 0.5 * settleRate, 3, 40),
    fixation: span(base.fixation, 1.15 - 0.3 * curious, 0.35, 5),
    poiShare: clamp(base.poiShare * (0.6 + 0.8 * curious), 0, 0.9),
    fatigue: clamp(base.fatigue * (0.6 + 0.8 * tire), 0, 1.5),
    fatigueEvery: span(base.fatigueEvery, 1.2 - 0.4 * tire, 15, 120),
    holds, stances, ...pin,
  }, base);
}

export interface IdleFidgetNow {
  readonly name: IdleFidget;
  readonly side: IdleSide;
  readonly start: number; readonly dur: number;
  /** 0..1 through it, and its weight (in over the reach, out over the release; times the blend) */
  readonly u: number; readonly weight: number;
  readonly body?: IdleFidgetDef["body"];
  /** the affordance action and the socket it acts on, `{side}` filled in */
  readonly action?: { readonly name: string; readonly socket: string };
  readonly inPlace: boolean;
}

/** A foot, relative to where it stands at rest (m, rad): `out` away from the body's middle, `fwd` ahead, `yaw` the toe
 *  turned out; `lift` the sole off the floor and `pitch` its roll (+ heel up over the toe, - toe up on the heel), while
 *  a step lifts it. `planted`: the sole is not travelling (it may roll on its toe or heel). Unweighted (see above). */
export interface IdleFootNow {
  readonly out: number; readonly fwd: number; readonly yaw: number;
  readonly lift: number; readonly pitch: number;
  readonly planted: boolean;
  /** 0..1 through a step, -1 standing */
  readonly step: number;
}
/** A hand's settle: on its way from one to the other (k 0..1, eased), times the blend (weight). */
export interface IdleHoldNow { readonly from: IdleHold; readonly to: IdleHold; readonly k: number; readonly weight: number }
/** A point of interest in the body's own frame (rad, + yaw to the body's left, + pitch down), and how much it draws
 *  the eye (default 1). */
export interface IdlePoi { readonly yaw: number; readonly pitch: number; readonly weight?: number; readonly name?: string }
export interface IdleContext { readonly pois?: readonly IdlePoi[] }

export interface IdleSample {
  readonly t: number;
  /** the blend: 0 the held pose untouched .. 1 the idle at full */
  readonly weight: number;
  /** -1..1 (exhaled .. inhaled) and the chest rise and shoulder lift it makes (m) */
  readonly breath: { readonly value: number; readonly chest: number; readonly shoulder: number };
  /** -1 the weight on the left foot .. +1 on the right; the pelvis offset (root frame, m) and roll (rad) it makes */
  readonly shift: number; readonly hips: Vec3Like; readonly hipRoll: number;
  /** the feet (unweighted: see the layer notes) */
  readonly feet: { readonly left: IdleFootNow; readonly right: IdleFootNow };
  /** a seated settle (rad): lean (+ left), recline (+ back), yaw (+ left) */
  readonly settle: { readonly lean: number; readonly recline: number; readonly yaw: number };
  /** where the eyes look (rad, + pitch down, + yaw left) and the head's part of it; `poi`: the point of interest looked
   *  at (its index in the context's list) */
  readonly gaze: { readonly yaw: number; readonly pitch: number; readonly poi?: number };
  readonly head: { readonly yaw: number; readonly pitch: number };
  /** 0 open .. 1 shut */
  readonly blink: number;
  readonly fidget?: IdleFidgetNow;
  /** each hand's settle */
  readonly hold: { readonly left: IdleHoldNow; readonly right: IdleHoldNow };
  /** 0 fresh .. ~1 sunk (times the style's fatigue and the blend), and a reset under way */
  readonly fatigue: number;
  readonly reset?: { readonly name: IdleReset; readonly u: number; readonly weight: number };
  /** finger lift (m): index, middle, ring, little, thumb, on the tapping hand */
  readonly fingers: readonly [number, number, number, number, number];
}

export interface IdleEvent { readonly layer: IdleLayer; readonly t: number; readonly dur: number; readonly what: string }

export interface IdlePlayer {
  readonly state: IdleState;
  readonly set: IdleSet;
  readonly style: IdleStyle;
  readonly seed: number;
  /** the sample at scene time t; `exit`: when the idle starts handing back to the next performance; `ctx`: the points
   *  of interest about the body now */
  at(t: number, exit?: number, ctx?: IdleContext): IdleSample;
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
function pickWeighted<T extends string>(r: () => number, pool: readonly T[], w: (x: T) => number): T | undefined {
  const total = pool.reduce((a, x) => a + Math.max(0, w(x)), 0);
  if (total <= 0) return undefined;
  let v = r() * total;
  for (const x of pool) { v -= Math.max(0, w(x)); if (v < 0) return x; }
  return pool.at(-1);
}

/** A held value moving between targets: each segment starts at `t`, takes `d` to go from `from` to `to`. */
interface Seg<V> { t: number; d: number; from: V; to: V }
function lastAt<T extends { t: number }>(list: readonly T[], t: number): number {
  let lo = 0, hi = list.length - 1, k = -1;
  while (lo <= hi) { const m = (lo + hi) >> 1; if (list[m]!.t <= t) { k = m; lo = m + 1; } else hi = m - 1; }
  return k;
}

type FootAt = { out: number; fwd: number; yaw: number };
const HOME: FootAt = { out: 0, fwd: 0, yaw: 0 };
/** Where a stance puts a free foot (m, rad), drawn. */
function stanceFoot(stance: IdleStance, r: () => number): FootAt {
  switch (stance) {
    case "home": return HOME;
    case "contra": return { out: 0.01 + 0.03 * r(), fwd: 0.05 + 0.05 * r(), yaw: 0.12 + 0.18 * r() };
    case "wide": return { out: 0.04 + 0.035 * r(), fwd: -0.01 + 0.03 * r(), yaw: 0.04 + 0.12 * r() };
    case "back": return { out: 0.005 + 0.02 * r(), fwd: -0.045 - 0.03 * r(), yaw: 0.02 + 0.1 * r() };
  }
}
// a step: heel off over the toe to HEEL_OFF, swing to LAND, heel down and flat by the end
const HEEL_OFF = 0.22, LAND = 0.8, TOE_ROLL = 0.32, HEEL_ROLL = -0.14;

/** The idle layers for a held state. */
export function idleLayers(state: IdleState, { seed = 0, style = IDLE_STYLE, authored = [], enter = 0, blendIn = 0.8, blendOut = 0.8, set = IDLE_SETS[state], props = {}, holdsFor = {} }: {
  seed?: number; style?: IdleStyle;
  /** layers the performance animates itself: off */
  authored?: readonly IdleLayer[];
  /** when the body takes the held state (the blend starts) */
  enter?: number; blendIn?: number; blendOut?: number;
  set?: IdleSet;
  /** what each hand is holding: such a hand only rests, and does that thing's fidget */
  props?: Readonly<Partial<Record<IdleSide, IdleProp>>>;
  /** the settles each hand may take (default all the style allows) */
  holdsFor?: Readonly<Partial<Record<IdleSide, readonly IdleHold[]>>>;
} = {}): IdlePlayer {
  const S = style, k = 1 / S.tempo;
  const on = (l: IdleLayer) => set.layers.includes(l) && !authored.includes(l);
  const SIDES2: readonly IdleSide[] = ["left", "right"];
  const free = (s: IdleSide) => !props[s];
  const allowed = (s: IdleSide): readonly IdleHold[] => free(s) ? (holdsFor[s] ?? IDLE_HOLDS).filter((h) => (S.holds[h] ?? 0) > 0 || h === "rest") : ["rest"];
  // The schedules grow as far as they are asked for, in order, so any t is the same frame however it was reached.
  const shifts: Seg<number>[] = [], settles: Seg<[number, number, number]>[] = [];
  const steps: Record<IdleSide, (Seg<FootAt> & { stance: IdleStance })[]> = { left: [], right: [] };
  const allSteps: { t: number; d: number; side: IdleSide; stance: IdleStance; to: FootAt }[] = [];
  const fix: { t: number; to: [number, number]; poi?: number }[] = [];
  const blinks: number[] = [];
  const fidgets: { t: number; d: number; name: IdleFidget; side: IdleSide }[] = [];
  const holds: { t: number; d: number; hands: { side: IdleSide; from: IdleHold; to: IdleHold }[] }[] = [];
  const holdsBy: Record<IdleSide, { t: number; d: number; from: IdleHold; to: IdleHold }[]> = { left: [], right: [] };
  const resets: { t: number; d: number; name: IdleReset; rise: number; from: number }[] = [];
  const rS = stream(seed, `shift:${state}`), rT = stream(seed, `settle:${state}`), rG = stream(seed, `gaze:${state}`);
  const rB = stream(seed, `blink:${state}`), rF = stream(seed, `fidget:${state}`), rP = stream(seed, `stance:${state}`);
  const rH = stream(seed, `hold:${state}`), rR = stream(seed, `fatigue:${state}`);
  let shiftTo = enter, settleTo = enter, gazeTo = enter, blinkTo = enter, fidgetTo = enter, holdTo = enter, resetTo = enter;
  const feetNow: Record<IdleSide, FootAt> = { left: HOME, right: HOME };
  const handNow: Record<IdleSide, IdleHold> = { left: "rest", right: "rest" };
  const propSide = (p: IdleProp): IdleSide | undefined => SIDES2.find((s) => props[s] === p);
  const pool = set.fidgets.filter((f) => {
    const def = IDLE_FIDGET_DEFS[f];
    if ((S.fidgets[f] ?? 0) <= 0) return false;
    if (def.hand === "prop") return !!def.prop && !!propSide(def.prop);
    if (def.hand === "left" || def.hand === "right") return free(def.hand);
    if (def.hand === "either") return SIDES2.some(free);
    return true;
  });
  const holdPool = SIDES2.some((s) => allowed(s).some((h) => h !== "rest")) && on("hold");
  const fatigueOn = on("fatigue") && S.fatigue > 0;
  /** fatigue (0..1, before the style's size) at t, from the reset schedule (grown past t) */
  const fatigueAt = (t: number): number => {
    if (!fatigueOn || t < enter) return 0;
    const i = lastAt(resets, t);
    if (i < 0) return 0;
    const r = resets[i]!;
    if (t < r.t + r.d) return r.from * (1 - smoother((t - r.t) / r.d));
    const next = resets[i + 1];
    return next ? smoother((t - r.t - r.d) / Math.max(1e-6, next.t - r.t - r.d)) : 0;
  };
  const grow = (t: number) => {
    // fatigue first: a tired body steps more
    while (fatigueOn && resetTo <= t + 30) {
      if (!resets.length) {
        // (a zero-length "reset" at enter starts the first stretch: fresh)
        const rise = between(rR, S.fatigueEvery) * k;
        resets.push({ t: enter, d: 1e-6, name: "straighten", rise, from: 0 });
        resetTo = enter;
        const name = pickWeighted(rR, IDLE_RESETS, (n) => S.resets[n] ?? 0) ?? "straighten";
        const d = between(rR, S.resetTime) * k;
        resets.push({ t: enter + rise, d, name, rise, from: 1 });
        resetTo = enter + rise + d;
      } else {
        const last = resets.at(-1)!, rise = between(rR, S.fatigueEvery) * k;
        const name = pickWeighted(rR, IDLE_RESETS, (n) => S.resets[n] ?? 0) ?? "straighten";
        const d = between(rR, S.resetTime) * k;
        resets.push({ t: last.t + last.d + rise, d, name, rise, from: 1 });
        resetTo = last.t + last.d + rise + d;
      }
    }
    while (shiftTo <= t + 12) {
      const last = shifts.at(-1), prev = last?.to ?? 0;
      const lastStep = allSteps.at(-1);
      // start to start every shiftEvery (the first a little sooner), never before the last one (or its step) has landed
      const gap = between(rS, S.shiftEvery) * k;
      const landed = Math.max(last ? last.t + last.d : -Infinity, lastStep ? lastStep.t + lastStep.d : -Infinity);
      const at = last ? Math.max(last.t + gap, landed + 0.25) : enter + 0.4 * gap;
      const mag = 0.45 + 0.55 * rS();
      const side = prev === 0 ? (rS() < 0.5 + 0.25 * S.lead ? 1 : -1) : rS() < 0.82 - 0.12 * S.lead * Math.sign(prev) ? -Math.sign(prev) : Math.sign(prev);
      const d = between(rS, S.shiftTime) * k;
      shifts.push({ t: at, d, from: prev, to: side * mag });
      shiftTo = at + d;
      if (on("stance") && mag >= 0.5) {
        // the weight has landed on one foot: the free foot may step (more often when tired)
        const freeSide: IdleSide = side > 0 ? "left" : "right";
        const chance = S.stepChance * (1 + 0.6 * fatigueAt(at));
        const roll = rP(), pickR = rP(), dR = rP();
        if (roll < chance) {
          const cur = feetNow[freeSide];
          const away = Math.hypot(cur.out, cur.fwd) > 0.02;
          // (a foot out of place tends home; one at home goes somewhere)
          const stance = away && pickR < 0.45 ? "home" : pickWeighted(rP, IDLE_STANCES, (s) => (s === "home" && !away ? 0 : S.stances[s] ?? 0)) ?? "home";
          const to = stanceFoot(stance, rP);
          if (Math.hypot(to.out - cur.out, to.fwd - cur.fwd) > 0.025 || Math.abs(to.yaw - cur.yaw) > 0.12) {
            const sd = (S.stepTime[0] + (S.stepTime[1] - S.stepTime[0]) * dR) * k;
            const st = { t: at + d + 0.08 * k, d: sd, from: cur, to, stance };
            steps[freeSide].push(st);
            allSteps.push({ t: st.t, d: sd, side: freeSide, stance, to });
            feetNow[freeSide] = to;
            shiftTo = Math.max(shiftTo, st.t + sd);
          }
        }
      }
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
      const at = last ? last.t + between(rG, S.fixation) * k * (last.poi !== undefined ? S.poiFixation : 1) : enter;
      const home = rG() < 0.35;
      const to: [number, number] = home ? [tri(rG) * 0.05, tri(rG) * 0.03] : [tri(rG) * S.gazeYaw, tri(rG) * S.gazePitch + 0.02];
      const poi = rG() < S.poiShare ? rG() : undefined;
      const amp = Math.hypot(to[0] - prev[0], to[1] - prev[1]);
      fix.push({ t: at, to, ...(poi !== undefined ? { poi } : {}) });
      // a big jump takes a blink with it, most of the time
      if ((amp > 0.3 || poi !== undefined) && rG() < 0.6) blinks.push(at);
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
      const name = pickWeighted(rF, pool, (f) => S.fidgets[f] ?? 0) ?? pool[0]!;
      const def = IDLE_FIDGET_DEFS[name];
      const sideR = rF();
      const frees = SIDES2.filter(free);
      const side: IdleSide = def.hand === "left" || def.hand === "right" ? def.hand
        : def.hand === "prop" ? propSide(def.prop!)!
        : frees.length === 1 ? frees[0]! : sideR < 0.5 ? "left" : "right";
      const d = between(rF, def.dur) * k;
      fidgets.push({ t: at, d, name, side });
      fidgetTo = at + d;
    }
    if (!pool.length) fidgetTo = Infinity;
    while (holdPool && holdTo <= t + 30) {
      const at = holdTo + between(rH, S.holdEvery) * k * (holds.length ? 1 : 0.5);
      const hands = SIDES2.filter((s) => allowed(s).some((h) => h !== "rest"));
      const side = hands.length === 1 ? hands[0]! : rH() < 0.5 ? "left" : "right";
      const other: IdleSide = side === "left" ? "right" : "left";
      const can = allowed(side).filter((h) => h !== handNow[side] && (h !== "fold" || allowed(other).includes("fold")));
      const to = pickWeighted(rH, can, (h) => S.holds[h] ?? (h === "rest" ? 1 : 0));
      const d = between(rH, S.holdTime) * k;
      if (to) {
        const moves: { side: IdleSide; from: IdleHold; to: IdleHold }[] = [{ side, from: handNow[side], to }];
        // folding takes both arms; leaving a fold lets the other arm down too
        if (to === "fold") moves.push({ side: other, from: handNow[other], to: "fold" });
        else if (handNow[side] === "fold") moves.push({ side: other, from: "fold", to: "rest" });
        for (const m of moves) { handNow[m.side] = m.to; holdsBy[m.side].push({ t: at, d, from: m.from, to: m.to }); }
        holds.push({ t: at, d, hands: moves });
      }
      holdTo = at + d;
    }
  };
  const blendAt = (t: number, exit?: number) => smoother((t - enter) / blendIn) * (exit === undefined ? 1 : 1 - smoother((t - exit) / blendOut));
  const rules = [...set.contacts];

  // (gaze: a fixation's target, resolved against the points of interest about the body now)
  const visible = (p: IdlePoi) => Math.abs(p.yaw) < 1.25 && Math.abs(p.pitch) < 0.7 && (p.weight ?? 1) > 0;
  const target = (i: number, pois: readonly IdlePoi[] | undefined): { to: [number, number]; share: number; poi?: number } => {
    const f = fix[i]!;
    if (f.poi !== undefined && pois?.length) {
      const seen = pois.map((p, j) => [p, j] as const).filter(([p]) => visible(p));
      const total = seen.reduce((a, [p]) => a + (p.weight ?? 1), 0);
      if (total > 0) {
        let v = f.poi * total;
        for (const [p, j] of seen) {
          v -= p.weight ?? 1;
          if (v < 0) return { to: [clamp(p.yaw, -1.05, 1.05), clamp(p.pitch, -0.4, 0.5)], share: S.poiHeadShare, poi: j };
        }
      }
    }
    return { to: f.to, share: S.headShare };
  };
  const ampOf = (a: readonly number[], b: readonly number[]) => Math.hypot(a[0]! - b[0]!, a[1]! - b[1]!);
  /** the head (yaw, pitch) at tt, inside fixation i (tt >= its start) */
  const headIn = (i: number, tt: number, pois: readonly IdlePoi[] | undefined, depth = 0): [number, number] => {
    const g = target(i, pois), from = i > 0 ? target(i - 1, pois).to : [0, 0];
    const hd = (0.3 + 0.6 * ampOf(g.to, from)) * k;
    const u = smoother((tt - fix[i]!.t - 0.04) / hd);
    const goal: [number, number] = [g.to[0] * g.share, g.to[1] * g.share];
    if (u >= 1) return goal;
    const h0: [number, number] = i > 0 && depth < 8 ? headIn(i - 1, fix[i]!.t, pois, depth + 1) : [0, 0];
    return [h0[0] + (goal[0] - h0[0]) * u, h0[1] + (goal[1] - h0[1]) * u];
  };

  const footAt = (side: IdleSide, t: number, exit?: number): IdleFootNow => {
    if (!on("stance")) return { ...HOME, lift: 0, pitch: 0, planted: true, step: -1 };
    const list = steps[side];
    let i = lastAt(list, t);
    // (no new step once the idle hands back; one under way finishes)
    while (i >= 0 && exit !== undefined && list[i]!.t >= exit) i -= 1;
    if (i < 0) return { ...HOME, lift: 0, pitch: 0, planted: true, step: -1 };
    const s = list[i]!, u = (t - s.t) / s.d;
    if (u >= 1) return { ...s.to, lift: 0, pitch: 0, planted: true, step: -1 };
    const h = smoother((u - HEEL_OFF) / (LAND - HEEL_OFF));
    const mixF = (a: number, b: number) => a + (b - a) * h;
    const span = Math.hypot(s.to.out - s.from.out, s.to.fwd - s.from.fwd);
    const lift = u > HEEL_OFF && u < LAND ? S.stepLift * Math.min(1, 0.45 + span / 0.08) * Math.sin(Math.PI * (u - HEEL_OFF) / (LAND - HEEL_OFF)) : 0;
    const pitch = u < HEEL_OFF ? TOE_ROLL * smoother(u / HEEL_OFF)
      : u < LAND ? TOE_ROLL + (HEEL_ROLL - TOE_ROLL) * smoother((u - HEEL_OFF) / (LAND - HEEL_OFF))
        : HEEL_ROLL * (1 - smoother((u - LAND) / (1 - LAND)));
    return { out: mixF(s.from.out, s.to.out), fwd: mixF(s.from.fwd, s.to.fwd), yaw: mixF(s.from.yaw, s.to.yaw), lift, pitch, planted: u <= HEEL_OFF || u >= LAND, step: u };
  };

  const holdAt = (side: IdleSide, t: number, w: number): IdleHoldNow => {
    if (!on("hold")) return { from: "rest", to: "rest", k: 1, weight: w };
    const list = holdsBy[side], i = lastAt(list, t);
    if (i < 0) return { from: "rest", to: "rest", k: 1, weight: w };
    const m = list[i]!;
    return { from: m.from, to: m.to, k: smoother((t - m.t) / m.d), weight: w };
  };

  const at = (t: number, exit?: number, ctx: IdleContext = {}): IdleSample => {
    grow(t);
    const w = blendAt(t, exit);
    // breath: the phase drifts a little (people do not breathe like a metronome); inhale ~40% of the cycle
    const f = S.breathsPerMin / 60, wob = 0.07;
    const ph = fract(f * (t + (wob / (TAU * 0.05)) * Math.sin(TAU * 0.05 * t + seed * 0.001)) + (seed % 997) / 997);
    const inhale = 0.4, bv = ph < inhale ? -Math.cos((Math.PI * ph) / inhale) : Math.cos((Math.PI * (ph - inhale)) / (1 - inhale));
    const bw = on("breath") ? w : 0;
    // (a reset takes a deeper breath)
    const fat = fatigueAt(t), ri = fatigueOn ? lastAt(resets, t) : -1, rs = ri >= 0 ? resets[ri]! : undefined;
    const resetU = rs && rs.d > 1e-3 && t < rs.t + rs.d ? (t - rs.t) / rs.d : -1;
    const deep = resetU >= 0 ? 1 + 0.8 * Math.sin(Math.PI * resetU) : 1;
    const breath = { value: bv * bw, chest: ((bv + 1) / 2) * S.chest * bw * deep, shoulder: ((bv + 1) / 2) * S.shoulder * bw * deep };

    let shift = 0;
    if (on("shift")) {
      const i = lastAt(shifts, t);
      if (i >= 0) { const s = shifts[i]!; shift = (s.from + (s.to - s.from) * smoother((t - s.t) / s.d)) * w; }
    }
    const travel = S.shiftTravel * (set.shiftShare ?? 1) * (1 + 0.3 * fat * S.fatigue);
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

    let gaze: { yaw: number; pitch: number; poi?: number } = { yaw: 0, pitch: 0 }, head = { yaw: 0, pitch: 0 };
    if (on("gaze")) {
      const i = lastAt(fix, t);
      if (i >= 0) {
        const g = target(i, ctx.pois), from = i > 0 ? target(i - 1, ctx.pois).to : [0, 0];
        // the main sequence: a saccade's length grows with its size (about 25 ms + 2.2 ms a degree)
        const d = 0.025 + 0.0022 * (ampOf(g.to, from) * 180) / Math.PI;
        const u = smoother((t - fix[i]!.t) / d);
        gaze = { yaw: from[0]! + (g.to[0] - from[0]!) * u, pitch: from[1]! + (g.to[1] - from[1]!) * u, ...(g.poi !== undefined ? { poi: g.poi } : {}) };
        const h = headIn(i, t, ctx.pois);
        head = { yaw: h[0], pitch: h[1] };
      }
      const fg = fidget && IDLE_FIDGET_DEFS[fidget.name].gaze;
      if (fidget && fg) {
        const fw = fidget.weight / Math.max(w, 1e-9);
        gaze = { yaw: gaze.yaw + (fg.yaw - gaze.yaw) * fw, pitch: gaze.pitch + (fg.pitch - gaze.pitch) * fw };
        // (the eyes go all the way, the head about half: a glance, not a turn)
        head = { yaw: head.yaw + (fg.yaw * 0.5 - head.yaw) * fw, pitch: head.pitch + (fg.pitch * 0.5 - head.pitch) * fw };
      }
      gaze = { ...gaze, yaw: gaze.yaw * w, pitch: gaze.pitch * w };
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
    const feet = { left: footAt("left", t, exit), right: footAt("right", t, exit) };
    const hold = { left: holdAt("left", t, w), right: holdAt("right", t, w) };
    const reset = rs && resetU >= 0 ? { name: rs.name, u: resetU, weight: Math.sin(Math.PI * resetU) * w } : undefined;
    return { t, weight: w, breath, shift, hips, hipRoll, feet, settle, gaze, head, blink, ...(fidget ? { fidget } : {}), hold, fatigue: fat * S.fatigue * w, ...(reset ? { reset } : {}), fingers };
  };

  const events = (t0: number, t1: number): IdleEvent[] => {
    grow(t1);
    const out: IdleEvent[] = [];
    if (on("shift")) for (const s of shifts) if (s.t >= t0 && s.t < t1) out.push({ layer: "shift", t: s.t, dur: s.d, what: `weight to the ${s.to > 0 ? "right" : "left"} foot (${Math.abs(s.to).toFixed(2)})` });
    if (on("stance")) for (const s of allSteps) if (s.t >= t0 && s.t < t1) out.push({ layer: "stance", t: s.t, dur: s.d, what: `${s.side} foot steps ${s.stance} (out ${(s.to.out * 100).toFixed(1)} fwd ${(s.to.fwd * 100).toFixed(1)} cm, toe out ${s.to.yaw.toFixed(2)})` });
    if (on("settle")) for (const s of settles) if (s.t >= t0 && s.t < t1) out.push({ layer: "settle", t: s.t, dur: s.d, what: `settle lean ${s.to[0].toFixed(3)} recline ${s.to[1].toFixed(3)} yaw ${s.to[2].toFixed(3)}` });
    if (on("gaze")) for (const s of fix) if (s.t >= t0 && s.t < t1) out.push({ layer: "gaze", t: s.t, dur: 0.025 + 0.0022 * (Math.hypot(...s.to) * 180) / Math.PI, what: s.poi !== undefined ? "saccade to a point of interest" : `saccade to yaw ${s.to[0].toFixed(2)} pitch ${s.to[1].toFixed(2)}` });
    if (on("blink")) for (const b of blinks) if (b >= t0 && b < t1) out.push({ layer: "blink", t: b, dur: 0.2, what: "blink" });
    if (on("fidget")) for (const g of fidgets) if (g.t >= t0 && g.t < t1) {
      const def = IDLE_FIDGET_DEFS[g.name];
      out.push({ layer: g.name === "tap" ? "hands" : "fidget", t: g.t, dur: g.d, what: `${g.name} (${g.side}${def.action ? `, ${def.action.name} ${def.action.socket.replace("{side}", g.side)}` : def.body ? `, to ${def.body}` : ""})` });
    }
    if (on("hold")) for (const h of holds) if (h.t >= t0 && h.t < t1) out.push({ layer: "hold", t: h.t, dur: h.d, what: h.hands.map((m) => `${m.side} hand ${m.from} -> ${m.to}`).join(", ") });
    if (fatigueOn) for (const r of resets) if (r.t >= t0 && r.t < t1 && r.d > 1e-3) out.push({ layer: "fatigue", t: r.t, dur: r.d, what: `reset: ${r.name} after ${r.rise.toFixed(1)} s` });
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
 * Hand a foot from an idle to the performance after it (the idle's `exit`): `offset` (any units) is what the idle still
 * holds that foot away by. It goes only while the incoming performance moves that foot (`moving`: its pin lifted or
 * travelling this frame), at `rate` (units a second: a swing's speed), so a planted foot never slides; `dt` the frame's seconds.
 * A foot the performance never lifts keeps its place until `patience` seconds after the exit, then eases over `ease`.
 */
export function releaseFoot(offset: number, { moving, dt, sinceExit, rate = 0.5, patience = 2.5, ease = 0.6 }: { moving: boolean; dt: number; sinceExit: number; rate?: number; patience?: number; ease?: number }): number {
  if (offset <= 0) return 0;
  if (moving) return Math.max(0, offset - rate * dt);
  if (sinceExit > patience) return Math.max(0, offset - dt / ease);
  return offset;
}

/**
 * How much an idle repeats itself: the pose signal (`sig(t)`, any numbers, each scaled by its own spread over the run)
 * cut into windows of `window` s, each compared with every later window at least `window` s on, up to `horizon` s. A
 * pair scores the distance between the two windows over the motion inside them (0: the same move again at the same
 * place, an exact repeat; ~1 or more: different moves). Pairs where neither window moves (stillness is not a visible
 * repeat) are skipped. Returns the closest pair. A loop with a period under `horizon` scores ~0 at that lag.
 */
export function idleRepeat(sig: (t: number) => readonly number[], t0: number, t1: number, { window = 4, hz = 15, horizon = 60, step = 0.5, still = 0.05 } = {}) {
  const n = Math.floor((t1 - t0) * hz) + 1, rows = Array.from({ length: n }, (_, i) => sig(t0 + i / hz));
  const dim = rows[0]?.length ?? 0, mean = new Array<number>(dim).fill(0), sd = new Array<number>(dim).fill(0);
  for (const r of rows) for (let j = 0; j < dim; j += 1) mean[j]! += r[j]! / n;
  for (const r of rows) for (let j = 0; j < dim; j += 1) sd[j]! += (r[j]! - mean[j]!) ** 2 / n;
  const scale = sd.map((v) => (v > 1e-12 ? 1 / Math.sqrt(v) : 0));
  const z = rows.map((r) => r.map((v, j) => v * scale[j]!));
  const W = Math.round(window * hz), S2 = Math.max(1, Math.round(step * hz)), H = Math.round(horizon * hz);
  // each window's own motion (its variance about its mean, summed over the numbers)
  const motion = (a: number) => {
    let e = 0;
    for (let j = 0; j < dim; j += 1) {
      let m = 0;
      for (let i = 0; i < W; i += 1) m += z[a + i]![j]! / W;
      for (let i = 0; i < W; i += 1) e += (z[a + i]![j]! - m) ** 2;
    }
    return e / W;
  };
  const starts: number[] = [];
  for (let a = 0; a + W <= n; a += S2) starts.push(a);
  const mo = new Map(starts.map((a) => [a, motion(a)]));
  let best = Infinity, at: [number, number] = [0, 0], pairs = 0;
  for (const a of starts) for (const b of starts) {
    if (b < a + W || b - a > H) continue;
    const m = (mo.get(a)! + mo.get(b)!) / 2;
    if (m < still) continue;
    let s = 0;
    for (let i = 0; i < W; i += 1) for (let j = 0; j < dim; j += 1) s += (z[a + i]![j]! - z[b + i]![j]!) ** 2;
    const d = Math.sqrt(s / W / m);
    pairs += 1;
    if (d < best) { best = d; at = [t0 + a / hz, t0 + b / hz]; }
  }
  return { score: best, at, pairs };
}

/** The leg (hip to ankle, m) the step sizes are for: a grown person's. */
export const IDLE_LEG = 0.82;

/** Where a hand settle puts a KEEL humanoid's wrist (root frame), or undefined for a hanging hand. */
function holdGoal(spec: HumanoidSpec, h: IdleHold, x: number): { at: Vec3Like; pole: Vec3Like } | undefined {
  const f = frame(spec), b = f.b, reach = b.hipH - b.ankleH, w = b.hipW;
  switch (h) {
    case "rest": return undefined;
    case "hip": return { at: [x * b.shoulderW * 0.95, f.waist, -f.front * 0.1], pole: [x, 0, -0.35] };
    case "pocket": return { at: [x * w * 1.15, b.hipH - reach * 0.02, f.front * 0.55], pole: [x * 0.6, 0, -1] };
    case "back": return { at: [x * w * 1.1, b.hipH - reach * 0.02, -f.front * 0.85], pole: [x, 0, 0.3] };
    case "thumb": return { at: [x * w * 1.05, b.hipH + reach * 0.01, f.front * 0.7], pole: [x * 0.7, 0, -1] };
    case "fold": return { at: [-x * b.shoulderW * 0.45, f.chest + (x > 0 ? 0.04 : -0.02) * b.torso, f.front * (x > 0 ? 1.35 : 1.25)], pole: [x * 0.6, -0.5, 0.2] };
  }
}

/**
 * The layers on a KEEL humanoid's held pose (a clip's ClipPose): the breath in the chest and shoulders, the weight shift
 * in the pelvis (over leg IK goals that stay planted), a step moving the free foot's goal, a seated settle in the spine
 * (the pelvis stays where the seat put it), fatigue in the spine and the head, the gaze in the head, each hand's settle,
 * and a fidget's hand to its body point. Returns a new pose.
 */
export function layerIdle(spec: HumanoidSpec, base: ClipPose, s: IdleSample, state: IdleState): ClipPose {
  const p: ClipPose = { ...base, root: { ...base.root, off: [...base.root.off] as Vec3Like as ClipPose["root"]["off"] }, rot: { ...base.rot }, ik: { ...base.ik } };
  const f = frame(spec), b = f.b;
  turn(p, "chest", -s.breath.chest / (b.torso * 0.3), 0);
  for (const [side, x] of SIDES) turn(p, `upperArm.${side}`, 0, 0, x * (s.breath.shoulder / (b.upperArm || 0.3)));
  const seated = state === "seated-chair" || state === "seated-car";
  if (!seated) {
    p.root.off = [p.root.off[0] + s.hips[0], p.root.off[1] + s.hips[1], p.root.off[2] + s.hips[2]] as ClipPose["root"]["off"];
    // (the list rolls the pelvis bone, not the root: the root's frame carries the leg goals, which stay planted)
    turn(p, "hips", 0, 0, s.hipRoll);
    turn(p, "spine", 0, 0, -s.hipRoll * 0.7);
    // a step: the free foot's goal moves; it was planted where it stands (the held pose's goal plus where steps put it).
    // (the sample's step sizes are a grown person's: a shorter leg steps in proportion)
    const legK = Math.min(1, (b.hipH - b.ankleH) / IDLE_LEG);
    for (const [side, x] of SIDES) {
      const ft = side === "L" ? s.feet.left : s.feet.right, g = p.ik[`leg.${side}`];
      if (!g || (!ft.out && !ft.fwd && !ft.lift && !ft.yaw)) continue;
      p.ik[`leg.${side}`] = { ...g, at: [g.at[0] + x * ft.out * legK, g.at[1] + ft.lift * legK, g.at[2] + ft.fwd * legK], yaw: (g.yaw ?? 0) + x * ft.yaw, pitch: (g.pitch ?? 0) - ft.pitch };
    }
  } else {
    turn(p, "spine", -s.settle.recline, s.settle.yaw, s.settle.lean);
  }
  // fatigue: the chest sinks, the head goes forward; a reset straightens it (and the neck stretch tilts the head)
  turn(p, "spine", s.fatigue * 0.05, 0);
  turn(p, "neck", s.fatigue * 0.04, 0);
  if (s.reset?.name === "neck") turn(p, "neck", 0, 0, 0.3 * Math.sin(TAU * s.reset.u) * s.reset.weight);
  turn(p, "head", s.head.pitch, s.head.yaw);
  // each hand's settle: from one goal to the next (a hanging hand has none: its goal fades)
  for (const [side, x] of SIDES) {
    const h = side === "L" ? s.hold.left : s.hold.right;
    if (h.weight <= 0 || (h.from === "rest" && h.to === "rest")) continue;
    const a = holdGoal(spec, h.from, x), c = holdGoal(spec, h.to, x), k2 = h.k;
    const at = a && c ? [a.at[0] + (c.at[0] - a.at[0]) * k2, a.at[1] + (c.at[1] - a.at[1]) * k2, a.at[2] + (c.at[2] - a.at[2]) * k2] as Vec3Like : (c ?? a)!.at;
    const pole = (k2 < 0.5 ? a ?? c : c ?? a)!.pole;
    const w = (a && c ? 1 : c ? k2 : 1 - k2) * h.weight;
    if (w > 0) p.ik[`arm.${side}`] = { ...hand(at, pole), w };
  }
  const g = s.fidget;
  if (g && !g.inPlace && g.body) {
    const x = g.side === "left" ? -1 : 1, S = g.side === "left" ? "L" : "R";
    const to: Vec3Like = g.body === "head.side" ? [x * b.headR * 1.15, f.ear - b.headR * 0.1, -b.headR * 0.2]
      : g.body === "chin" ? [x * b.headR * 0.3, f.ear - b.headR * 1.2, b.headR * 0.9]
        : g.body === "nape" ? [x * b.headR * 0.2, f.ear - b.headR * 0.9, -b.headR * 1.1]
          : g.body === "lips" ? [x * b.headR * 0.25, f.ear - b.headR * 0.8, b.headR * 1.1]
            : [-x * b.shoulderW * 0.1, f.waist + b.torso * 0.1, f.front * 1.4];
    // (over a held arm goal the hand travels from it; over a free arm the goal fades in)
    const was = p.ik[`arm.${S}`], k = g.weight;
    p.ik[`arm.${S}`] = was && (was.w ?? 1) > 0
      ? { ...was, at: [was.at[0] + (to[0] - was.at[0]) * k, was.at[1] + (to[1] - was.at[1]) * k, was.at[2] + (to[2] - was.at[2]) * k] }
      : { at: [to[0], to[1], to[2]], w: k, pole: [x * 0.6, -0.6, -0.4] };
  }
  return p;
}
