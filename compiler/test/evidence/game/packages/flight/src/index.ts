// @keel-space/flight: a ship in six degrees of freedom. A fixed tick, plain
// arithmetic and square roots, so the same inputs make the same flight on every
// machine. The ship is a body of a floating origin: it integrates small numbers
// near the origin, and the origin carries the speed, as KSP does.
//
//   const ship = createShip({ origin, spec: COURIER, gravity, ground });
//   ship.place(position, velocity, attitude);
//   each frame: ship.advance(frameSeconds, stick); ship.view(out) for the camera.
//
// Body axes are the camera's: +x right, +y up, -z forward. (+z forward with those
// two would be a mirror image in this right-handed frame, and no rotation reaches it.)
//
// With flight assist on, the stick asks for rates and the throttle for a speed, and
// the assist spends thrust to get them, holding against gravity. With it off, the
// stick is torque and thrust, and nothing damps anything. Assist flight may use the
// cruise drive above combat speed, because 30 m/s^2 can't turn a ship doing 20 km/s.
// Assist off is only ever the plain thrusters.
//
// Supercruise is a third way to fly: the drive holds the ship outside normal flight,
// so gravity and thrust stop acting, it goes where the nose goes, and its speed follows
// the throttle under a limit set by the distance to the nearest surface. Nothing can
// outrun that limit, so a ship slows by itself as it arrives, and streaming sees the
// same relative approach at every scale.

import { addScaled, clamp, cross, dot, integrateQuat, norm, rotate, unrotate } from "../../engine/body.ts";
import type { Quat, V3 } from "../../engine/body.ts";
import { offset, position, shift } from "../../frames/src/index.ts";
import type { Body, FloatingOrigin, Frame, Position, Vec3 } from "../../frames/src/index.ts";

/** Ticks per second. Fixed, so a flight replays and a server can run the same step. */
export const TICK = 120;
const DT = 1 / TICK;

export interface ShipSpec {
  /** Acceleration limits, m/s^2. */
  readonly forward: number;
  readonly reverse: number;
  readonly lateral: number;
  readonly vertical: number;
  /** Turn rate limits, rad/s, about x (pitch), y (yaw), z (roll). */
  readonly rate: V3;
  /** Angular acceleration limits, rad/s^2. */
  readonly spin: V3;
  /** Assist's speed limit near the ground, m/s. */
  readonly groundSpeed: number;
  /** Assist's speed limit in open space, m/s. */
  readonly topSpeed: number;
  /** Metres of clearance a hull needs. */
  readonly clearance: number;
}

export const COURIER: ShipSpec = {
  forward: 30, reverse: 18, lateral: 14, vertical: 16,
  rate: [1.1, 0.7, 2.2], spin: [3.5, 2.2, 7],
  groundSpeed: 60, topSpeed: 20_000, clearance: 2,
};

/** Assist's speed limit grows with height, so terrain requests stay within what workers can generate (plan decision 10). */
export const SPEED_PER_METRE = 0.4;
/** Supercruise's limit per metre to the nearest surface: the same slope as assist's, so one hands to the other. */
export const CRUISE_PER_METRE = SPEED_PER_METRE;
/** Supercruise's top speed (m/s): 1,000 c. */
export const CRUISE_TOP = 2.998e11;
/** Supercruise lets go at this clearance from the nearest surface (m). */
export const CRUISE_FLOOR = 150_000;
/** How fast supercruise closes on the throttle's speed, per second. */
const CRUISE_RESPONSE = 1.6;
/** Over its limit, assist may spend this much per second of the excess, so a limit that drops can always be met. */
const BRAKE_GAIN = 8;
/** Above this speed the cruise drive answers assist. Below it, only the thrusters do. */
const COMBAT_SPEED = 600;
/** The cruise drive's acceleration per m/s over combat speed. */
const CRUISE_GAIN = 0.8;
/** How fast assist closes a velocity error, per second. */
const ASSIST_GAIN = 2.5;
const RATE_GAIN = 8;

export interface Stick {
  /** -1..1. Positive pitches the nose up, yaws it right, rolls right. */
  pitch: number;
  yaw: number;
  roll: number;
  /** -1..1 forward, right, up. */
  surge: number;
  sway: number;
  heave: number;
  /** 0..1: the speed assist holds, or the main drive's held thrust with assist off. */
  throttle: number;
  assist: boolean;
  /** Asks for supercruise. The ship clears this if it can't stay in it. */
  cruise: boolean;
}

export const stick = (): Stick => ({ pitch: 0, yaw: 0, roll: 0, surge: 0, sway: 0, heave: 0, throttle: 0, assist: true, cruise: false });

/** How fast assist may go at a height over the ground. */
export function speedLimit(spec: ShipSpec, altitude: number): number {
  return clamp(altitude * SPEED_PER_METRE, spec.groundSpeed, spec.topSpeed);
}

/** How fast supercruise may go this far from the nearest surface. */
export function cruiseLimit(clearance: number): number {
  return clamp(clearance * CRUISE_PER_METRE, 1000, CRUISE_TOP);
}

export interface ShipOptions {
  readonly origin: FloatingOrigin;
  readonly spec: ShipSpec;
  /** Acceleration at a place, written into `out`. */
  readonly gravity: (at: Vec3, out: Vec3) => void;
  /** Height over the ground at a place (negative is under it), writing the way up there into `up`. */
  readonly ground: (at: Vec3, up: Vec3) => number;
  /** Metres to the nearest surface of anything, for supercruise's limit. Without one, height over the ground. */
  readonly clearance?: (at: Vec3) => number;
}

/** Where a ship is for a frame between two ticks. */
export interface ShipView {
  /** In the origin's frame. */
  at: Position;
  attitude: Quat;
  /** Velocity in the frame. */
  velocity: Vec3;
}

export interface Ship {
  readonly spec: ShipSpec;
  readonly origin: FloatingOrigin;
  readonly body: Body;
  /** Attitude, body to frame. */
  readonly attitude: Quat;
  /** Angular velocity in body axes, rad/s. */
  readonly spin: V3;
  /** Ticks so far. */
  readonly ticks: number;
  /** How far into the next tick the clock is, 0..1. */
  readonly fraction: number;
  /** Height over the ground at the last tick. */
  readonly altitude: number;
  /** Speed limit at the last tick. */
  readonly limit: number;
  /** True in supercruise. */
  readonly cruising: boolean;
  /** True while resting on or scraping the ground. */
  readonly grounded: boolean;
  /** Hardest closing speed the ground has stopped, m/s. Reading it clears it. */
  readonly impact: number;
  /** A speed limit from outside, m/s: mass lock near hostile ships. While it's finite, supercruise can't run. */
  cap: number;
  /** What damage has left of the drives, 0..1. Effects reach the flight only through here. */
  readonly condition: { thrust: number; turn: number };
  place(at: Position, velocity: Vec3, attitude: Quat): void;
  /** Moves to another frame: the same place and motion in new numbers. `speedChange` is the new frame's numbers minus the old's, for the view. */
  rehome(frame: Frame, at: Position, velocity: Vec3, speedChange: Vec3): void;
  /** Moves to a state someone with authority gave: place, motion, attitude and spin, keeping the clock. Ticks after it are the caller's to run again. */
  restore(at: Position, velocity: Vec3, attitude: Quat, turning: V3): void;
  /** Runs one tick. */
  tick(input: Stick): void;
  /** Spends frame time on whole ticks, returning how many ran. */
  advance(seconds: number, input: Stick): number;
  /** Banks frame time, and says how many whole ticks it paid for, for a caller that runs them itself. */
  owe(seconds: number): number;
  /** Sets how far into the next tick a ship ticked by someone else's clock is drawn, 0..1. */
  carry(fraction: number): void;
  /** The place to draw this frame: between the last two ticks, by the time left over. */
  view(out: ShipView): ShipView;
  /** Velocity in the frame. */
  velocity(out?: Vec3): Vec3;
  /** Place in the frame, as metres from its zero. */
  world(out?: Vec3): Vec3;
}

const ZERO = position();
const dot4 = (a: Quat, b: Quat): number => a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];

export function createShip({ origin, spec, gravity, ground, clearance }: ShipOptions): Ship {
  const body = origin.add() as { p: Vec3; v: Vec3 };
  let attitude: Quat = [0, 0, 0, 1];
  let last: Quat = attitude;
  const spin: V3 = [0, 0, 0];
  // The last tick's move through the frame. It's what a view backs up along, and a rebase can't change it.
  const moved: Vec3 = [0, 0, 0];
  const before = position(), after = position(), vel: Vec3 = [0, 0, 0], place: Vec3 = [0, 0, 0], grav: Vec3 = [0, 0, 0], up: Vec3 = [0, 1, 0];
  let debt = 0, ticks = 0, altitude = 0, limit = spec.groundSpeed, grounded = false, impact = 0, cruising = false, cruiseSpeed = 0, cap = Infinity;
  const condition = { thrust: 1, turn: 1 };

  const worldNow = (out: Vec3): Vec3 => offset(origin.worldOf(body, after), ZERO, out);
  const look = (): void => {
    altitude = ground(worldNow(place), up);
    limit = cruising ? cruiseLimit(clearance ? clearance(place) : altitude) : Math.min(speedLimit(spec, altitude), cap);
  };

  const steer = (input: Stick): void => {
    // Each axis runs to its asked-for rate, or under plain torque with assist off.
    for (let i = 0; i < 3; i += 1) {
      // (Right-handed turns: +x lifts the nose, so yaw right and roll right are negative turns about y and z.)
      const raw = i === 0 ? input.pitch : i === 1 ? -input.yaw : -input.roll;
      const reach = spec.spin[i]! * condition.turn;
      const accel = input.assist ? clamp((raw * spec.rate[i]! - spin[i]!) * RATE_GAIN, -reach, reach) : raw * reach;
      spin[i] = clamp(spin[i]! + accel * DT, -spec.rate[i]!, spec.rate[i]!);
    }
    last = attitude;
    attitude = integrateQuat(attitude, rotate(attitude, spin), DT);
  };

  /** The drive's own motion: along the nose, at a speed under the limit. */
  const cruise = (input: Stick): void => {
    if (limit <= CRUISE_FLOOR * CRUISE_PER_METRE) {
      // Out at the floor, on the thrusters, at what assist can hold here.
      cruising = false; input.cruise = false;
      const nose = rotate(attitude, [0, 0, -1]), v = Math.min(cruiseSpeed, spec.topSpeed);
      for (let i = 0; i < 3; i += 1) body.v[i] = nose[i]! * v - origin.velocity[i]!;
      return;
    }
    const want = Math.min(limit, Math.max(0, input.throttle) * limit);
    cruiseSpeed += (want - cruiseSpeed) * Math.min(1, CRUISE_RESPONSE * DT);
    if (cruiseSpeed > limit) cruiseSpeed = limit;
    const nose = rotate(attitude, [0, 0, -1]);
    for (let i = 0; i < 3; i += 1) body.v[i] = nose[i]! * cruiseSpeed - origin.velocity[i]!;
  };

  const thrust = (input: Stick): void => {
    gravity(place, grav);
    const local = unrotate(attitude, origin.velocityOf(body, vel) as V3), g = unrotate(attitude, grav as V3);
    const a: V3 = [0, 0, 0];
    if (input.assist) {
      const speed = Math.sqrt(dot(local, local)), reach = Math.max(Math.max(0, speed - COMBAT_SPEED) * CRUISE_GAIN, (speed - limit) * BRAKE_GAIN);
      const axis = (want: number, have: number, pull: number, hi: number, lo: number): number =>
        clamp((want - have) * ASSIST_GAIN - pull, -Math.max(lo, reach), Math.max(hi, reach));
      a[0] = axis(input.sway * limit * 0.25, local[0], g[0], spec.lateral, spec.lateral);
      a[1] = axis(input.heave * limit * 0.25, local[1], g[1], spec.vertical, spec.vertical);
      a[2] = -axis(clamp(input.throttle + input.surge, -0.25, 1) * limit, -local[2], -g[2], spec.forward, spec.reverse);
    } else {
      const drive = input.surge < 0 ? input.surge : Math.max(input.throttle, input.surge);
      a[0] = input.sway * spec.lateral;
      a[1] = input.heave * spec.vertical;
      a[2] = -drive * (drive > 0 ? spec.forward : spec.reverse);
    }
    a[0] *= condition.thrust; a[1] *= condition.thrust; a[2] *= condition.thrust;
    const world = rotate(attitude, a);
    for (let i = 0; i < 3; i += 1) body.v[i] = body.v[i]! + (world[i]! + grav[i]!) * DT;
  };

  const land = (): void => {
    grounded = false;
    if (altitude >= spec.clearance) return;
    // The ground holds the ship up: lift it out and stop what was closing.
    grounded = true;
    addScaled(body.p as V3, up as V3, spec.clearance - altitude);
    const closing = dot(origin.velocityOf(body, vel) as V3, up as V3);
    if (closing < 0) {
      impact = Math.max(impact, -closing);
      addScaled(body.v as V3, up as V3, -closing);
    }
    altitude = spec.clearance;
  };

  const ship: Ship = {
    spec, body, origin,
    get attitude() { return attitude; },
    spin,
    get ticks() { return ticks; },
    get fraction() { return debt; },
    get altitude() { return altitude; },
    get limit() { return limit; },
    get cruising() { return cruising; },
    get grounded() { return grounded; },
    get impact() { const i = impact; impact = 0; return i; },
    get cap() { return cap; },
    set cap(v) { cap = v; },
    condition,
    place(at, velocity, q) {
      origin.place(body, at, velocity);
      origin.follow(body);
      attitude = q; last = q;
      spin[0] = 0; spin[1] = 0; spin[2] = 0;
      moved[0] = 0; moved[1] = 0; moved[2] = 0;
      debt = 0; cruising = false;
      look();
    },
    restore(at, velocity, q, turning) {
      origin.place(body, at, velocity);
      origin.follow(body);
      attitude = q; last = q;
      spin[0] = turning[0]; spin[1] = turning[1]; spin[2] = turning[2];
      cruising = false;
      look();
    },
    rehome(frame, at, velocity, speedChange) {
      origin.enter(frame, body, at, velocity);
      for (let i = 0; i < 3; i += 1) moved[i] = moved[i]! + speedChange[i]! * DT;
    },
    tick(input) {
      ticks += 1;
      steer(input);
      // (Mass lock drops a ship out of supercruise, and keeps it out.)
      if (cap !== Infinity) input.cruise = false;
      if (input.cruise && !cruising) {
        // (The floor keeps it out of a ground it could never stop for.)
        if (!grounded && (clearance ? clearance(place) : altitude) > CRUISE_FLOOR * 1.5) { cruising = true; const v = origin.velocityOf(body, vel) as V3; cruiseSpeed = Math.sqrt(dot(v, v)); look(); }
        else input.cruise = false;
      }
      if (cruising && !input.cruise) cruising = false;
      if (cruising) cruise(input); else thrust(input);
      // TRAVEL.md, rule 1. This line and the next two are the only change from the game: this copy is a twin of the new law, and the real game stays as it was.
      { const u = origin.velocityOf(body, vel) as V3, top = cruising ? 2.998e11 : 20000, speed = Math.sqrt(dot(u, u));
        if (speed > top) for (let i = 0; i < 3; i += 1) body.v[i] = u[i]! * (top / speed) - origin.velocity[i]!; }
      origin.worldOf(body, before);
      for (let i = 0; i < 3; i += 1) body.p[i] = body.p[i]! + body.v[i]! * DT;
      origin.advance(DT);
      look();
      land();
      offset(origin.worldOf(body, after), before, moved);
      origin.follow(body);
    },
    advance(seconds, input) {
      debt += seconds * TICK;
      let n = 0;
      while (debt >= 1) { ship.tick(input); debt -= 1; n += 1; }
      return n;
    },
    owe(seconds) {
      debt += seconds * TICK;
      const n = Math.floor(debt);
      debt -= n;
      return n;
    },
    carry(fraction) { debt = fraction; },
    view(out) {
      // Back up from the newest tick by the part of a tick not yet spent.
      const back = 1 - debt, a = debt, q = attitude;
      origin.worldOf(body, out.at);
      shift(out.at, [-moved[0] * back, -moved[1] * back, -moved[2] * back]);
      // (Ticks are small, so a normalised lerp is a slerp here. Sign-corrected, since q and -q are one attitude.)
      const s = dot4(last, q) < 0 ? -back : back;
      const x = last[0] * s + q[0] * a, y = last[1] * s + q[1] * a, z = last[2] * s + q[2] * a, w = last[3] * s + q[3] * a;
      const k = 1 / Math.sqrt(x * x + y * y + z * z + w * w);
      out.attitude = [x * k, y * k, z * k, w * k];
      origin.velocityOf(body, out.velocity);
      return out;
    },
    velocity(out = [0, 0, 0]) { return origin.velocityOf(body, out); },
    world(out = [0, 0, 0]) { return worldNow(out); },
  };
  return ship;
}

/** A fresh view to fill. */
export const shipView = (): ShipView => ({ at: position(), attitude: [0, 0, 0, 1], velocity: [0, 0, 0] });

/** An attitude facing `forward` with `up` as near overhead as it can be. */
export function facing(forward: V3, up: V3): Quat {
  const f = norm(forward), x = norm(cross(f, up)), y = cross(x, f);
  // Shepperd's method, from the rotation matrix with columns x, y, -f.
  const m00 = x[0], m01 = y[0], m02 = -f[0], m10 = x[1], m11 = y[1], m12 = -f[1], m20 = x[2], m21 = y[2], m22 = -f[2];
  const t = m00 + m11 + m22;
  if (t > 0) { const s = Math.sqrt(t + 1) * 2; return [(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25 * s]; }
  if (m00 > m11 && m00 > m22) { const s = Math.sqrt(1 + m00 - m11 - m22) * 2; return [0.25 * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s]; }
  if (m11 > m22) { const s = Math.sqrt(1 + m11 - m00 - m22) * 2; return [(m01 + m10) / s, 0.25 * s, (m12 + m21) / s, (m02 - m20) / s]; }
  const s = Math.sqrt(1 + m22 - m00 - m11) * 2;
  return [(m02 + m20) / s, (m12 + m21) / s, 0.25 * s, (m10 - m01) / s];
}

/** A pilot's hands: the stick that turns a ship to face `forward` with `up` overhead. It needs assist on, and it obeys the same limits as a player. */
export function steerTo(ship: Ship, forward: V3, up: V3, input: Stick): void {
  const f = norm(unrotate(ship.attitude, forward)), u = unrotate(ship.attitude, up);
  const gain = 2.2, behind = f[2] > 0;
  // (The sine of each error is enough: it's small near the aim, and past 90 degrees the turn saturates anyway.)
  const yaw = behind ? (f[0] < 0 ? -1 : 1) : f[0], pitch = behind && Math.abs(f[0]) < 0.2 ? (f[1] < 0 ? -1 : 1) : f[1];
  input.pitch = clamp((pitch * gain) / ship.spec.rate[0]!, -1, 1);
  input.yaw = clamp((yaw * gain) / ship.spec.rate[1]!, -1, 1);
  input.roll = clamp((u[0] * gain) / ship.spec.rate[2]!, -1, 1);
}
