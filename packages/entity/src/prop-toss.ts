// `toss`: a hand lets go of a held prop with a throw. From the release on, the prop is a free object: it flies on a
// short arc, lands on the floor, bounces once, skids to a stop and stays where it stopped. The same action drops a
// cigarette, a weapon or any small prop; only the preset and the release differ.
//
// The motion model is SKYWAY's film flick (flick.ts butt(), the cigarette out of the window at 59.08 s), generalised:
// horizontal velocity bleeding away through linear air drag K, ballistic vertical, one bounce at a restitution, then
// floor friction F. With the `flick` preset and the film's release it reproduces butt() exactly
// (SKYWAY skyway/src/prop-toss.test.ts checks this).
//
// Contact rules (the contact-layers grammar) for the journey gate: the floor BELOW the prop, the prop NOT_INSIDE the
// body and NOT_INSIDE any object listed.
import type { V3 } from "./affordance-actions.ts";

export interface TossPreset {
  /** horizontal air drag (1/s): v_h(t) = v_h0 e^(-K t) */
  readonly drag: number;
  /** launch velocity in the throw frame (m/s): out (along the throw direction) and up; the carrier's own velocity adds */
  readonly out: number; readonly up: number;
  /** the prop's rest height above the floor (its radius), m */
  readonly rest: number;
  readonly gravity: number;
  /** the one bounce: rebound speed = bounce * impact speed */
  readonly bounce: number;
  /** floor friction (1/s) while it skids */
  readonly friction: number;
  /** the wrist flick before the prop leaves the hand (s) */
  readonly release: number;
  /** spin in the air: rotation at release and rate (rad, rad/s), and the resting rotation */
  readonly spin0: V3; readonly spinRate: V3; readonly restRot: V3; readonly restWobble: number;
  /** a burning tip: glow on the floor = max(min, e^(-hit/tau)), then out over `out` s after `outAfter` (Infinity: never) */
  readonly ember?: { readonly tau: number; readonly min: number; readonly outAfter: number; readonly outTau: number };
}

/** The film's flick of a cigarette butt (SKYWAY flick.ts). */
export const TOSS_PRESETS: Readonly<Record<string, TossPreset>> = {
  flick: {
    drag: 3.0, out: 1.4, up: 1.3, rest: 0.012, gravity: 9.8, bounce: 0.3, friction: 6, release: 0.16,
    spin0: [-2.0, 0, -0.25], spinRate: [14, 6, 9], restRot: [Math.PI / 2, 0.4, 0], restWobble: 3,
    ember: { tau: 0.9, min: 0.12, outAfter: Infinity, outTau: 1 },
  },
};

export interface TossRelease {
  /** world point where the prop leaves the hand */
  readonly p: V3;
  /** horizontal unit direction of the throw (out) */
  readonly dir: V3;
  /** the carrier's velocity at the release (a moving car's; zero for a standing person) */
  readonly carry?: V3;
  /** floor height under the arc (a number, or a heightfield) */
  readonly floor: number | ((x: number, z: number) => number);
}

export interface PropState {
  /** world position and velocity */
  readonly p: V3; readonly v: V3;
  /** seconds since the release (negative: still in the hand) */
  readonly s: number;
  /** seconds since the first floor contact (negative: in the air) */
  readonly hit: number;
  readonly hitP: V3;
  readonly rot: V3;
  /** ember glow 0..1 (1 in the air), if the preset burns */
  readonly glow: number;
  readonly phase: "held" | "air" | "bounce" | "skid" | "rest";
}

export interface Toss {
  readonly preset: TossPreset;
  /** air time from the release to the first floor contact (s) */
  readonly airTime: number;
  /** where it comes to rest (the skid's limit) */
  readonly restP: V3;
  /** state at `t` seconds after the action was triggered (the hand lets go at preset.release) */
  at(t: number): PropState;
  /** the gate's rules, filled in for this prop, body and objects */
  readonly rules: readonly string[];
}

const floorAt = (f: TossRelease["floor"], x: number, z: number) => typeof f === "number" ? f : f(x, z);

/** Trigger `toss` on a held prop. */
export function tossProp(release: TossRelease, { preset = TOSS_PRESETS.flick!, prop = "prop", body = "body", objects = [] as readonly string[], floorName = "floor" }: {
  preset?: TossPreset; prop?: string; body?: string; objects?: readonly string[]; floorName?: string;
} = {}): Toss {
  const P = preset, r = release.p, c = release.carry ?? [0, 0, 0];
  const dl = Math.hypot(release.dir[0], release.dir[2]) || 1;
  const d: V3 = [release.dir[0] / dl, 0, release.dir[2] / dl];
  const vh0: [number, number] = [d[0] * P.out + c[0], d[2] * P.out + c[2]];
  const vy0 = P.up + c[1];
  const e = (x: number) => Math.exp(-P.drag * x);
  const air = (x: number): V3 => [r[0] + (vh0[0] * (1 - e(x))) / P.drag, r[1] + vy0 * x - 0.5 * P.gravity * x * x, r[2] + (vh0[1] * (1 - e(x))) / P.drag];
  const airV = (x: number): V3 => [vh0[0] * e(x), vy0 - P.gravity * x, vh0[1] * e(x)];
  // first contact: the arc meets floor + rest (a heightfield: refined at the landing point)
  let floorY = floorAt(release.floor, r[0], r[2]), tHit = 0;
  for (let k = 0; k < 4; k++) {
    const h = r[1] - (floorY + P.rest);
    tHit = (vy0 + Math.sqrt(Math.max(0, vy0 * vy0 + 2 * P.gravity * h))) / P.gravity;
    const q = air(tHit); const f2 = floorAt(release.floor, q[0], q[2]);
    if (Math.abs(f2 - floorY) < 1e-6) break;
    floorY = f2;
  }
  const hit = air(tHit), hp: V3 = [hit[0], floorY + P.rest, hit[2]];
  const vb = P.bounce * (P.gravity * tHit - vy0), tb = (2 * vb) / P.gravity;
  const vx0 = vh0[0] * e(tHit), vz0 = vh0[1] * e(tHit);
  const restP: V3 = [hp[0] + vx0 / P.friction, hp[1], hp[2] + vz0 / P.friction];
  const glow = (hit: number) => {
    const E = P.ember; if (!E) return 0;
    if (hit < 0) return 1;
    const g = Math.max(E.min, Math.exp(-hit / E.tau));
    return hit < E.outAfter ? g : g * Math.exp(-(hit - E.outAfter) / E.outTau);
  };
  const at = (t: number): PropState => {
    const s = t - P.release, u = Math.max(0, s);
    if (u < tHit) {
      const v = s > 0 ? airV(u) : [c[0], c[1], c[2]] as V3;
      return { p: air(u), v, s, hit: u - tHit, hitP: hp, rot: [P.spin0[0] + u * P.spinRate[0], P.spin0[1] + u * P.spinRate[1], P.spin0[2] + u * P.spinRate[2]], glow: glow(u - tHit), phase: s < 0 ? "held" : "air" };
    }
    const h = u - tHit;
    const y = h < tb ? hp[1] + vb * h - 0.5 * P.gravity * h * h : hp[1];
    const sk = (1 - Math.exp(-P.friction * h)) / P.friction, k = Math.exp(-P.friction * h);
    return {
      p: [hp[0] + vx0 * sk, y, hp[2] + vz0 * sk], v: [vx0 * k, h < tb ? vb - P.gravity * h : 0, vz0 * k], s, hit: h, hitP: hp,
      rot: [P.restRot[0], P.restRot[1] + h * P.restWobble * Math.exp(-h * P.friction), P.restRot[2]], glow: glow(h),
      phase: h < tb ? "bounce" : k * Math.hypot(vx0, vz0) > 1e-3 ? "skid" : "rest",
    };
  };
  const rules = [`${floorName} BELOW prop.${prop}`, `prop.${prop} NOT_INSIDE ${body}`, ...objects.map(o => `prop.${prop} NOT_INSIDE ${o}`)];
  return { preset: P, airTime: tHit, restP, at, rules };
}

/**
 * The gate's sweep: the prop's path from the release to rest against signed-distance obstacles (the body, the car; < 0
 * inside). Returns the closest approach and, if any, the first time and obstacle it passes through.
 */
export function tossClearance(toss: Toss, obstacles: Readonly<Record<string, (p: V3) => number>>, { until = toss.preset.release + toss.airTime + 1, dt = 1 / 120 } = {}) {
  let closest = Infinity, closestTo = "", inside: { t: number; obstacle: string; depth: number } | undefined;
  for (let t = toss.preset.release; t <= until; t += dt) {
    const p = toss.at(t).p;
    for (const [name, sdf] of Object.entries(obstacles)) {
      const dist = sdf(p);
      if (dist < closest) { closest = dist; closestTo = name; }
      if (dist < 0 && !inside) inside = { t, obstacle: name, depth: -dist };
    }
  }
  return { closest, closestTo, inside, ok: !inside };
}
