// packs/vehicles: anchors. A car body as a PARAMETER SET, its ANCHORS derived from those parameters, and parts that
// attach to anchors by NAME and wear TAGS. Change a parameter (wheelbase, track, ride, wheel size, roof, a global or
// per-axis scale) and the anchors re-derive: the wheels, their arches, the liners and every hardpoint move with them,
// with no hand-placed number in a body's recipe.
//
// It generalises what the generator already does (car.ts generateCar: one set of dials derives the axles, the track
// and the mounts; shapes.ts wellsOf: a well derives from its axle and its wheel) and adds what a hand-modelled body
// needs on top:
//   - steer- and travel-aware arches: archFor sizes an arch so the tyre's whole swept envelope (every steer angle to
//     the lock, every lift between droop and bump or a flight retract) keeps a gap to the arch line;
//   - the tyre's face on the body's real flank (deriveAnchors with a BodyProbe), so the track follows the shell;
//   - named hardpoints a body declares by RULE (from the derived axles and arches), which parts attach to;
//   - a tag vocabulary that is BODY_SLOT's and WHEEL_SLOT's names first, so paint, damage and a build animation find a
//     part by what it is (REDLINE's car-build pieceOf), never by index or position.
// paramsOf(car) reads a generated car as a parameter set, and wellReport(car) measures the generator's own wells
// against that swept envelope.
//
// Pure data and math: no bake, no renderer.
import type { Car } from "./car.ts";
import { BODY_SLOT, WHEEL_SLOT, wellsOf } from "./shapes.ts";
import { springsOf } from "./stance.ts";

export type V3 = readonly [number, number, number];

/* ------------------------------------------------------------------ tags */

/** Tags beyond the slots: assemblies and treatments a hand-made body names (wheel rigs, cladding, flight parts). */
export const PART_TAGS = ["wheel", "clad", "lamp", "led", "canard", "nozzle", "fan", "skirt", "cover", "pod", "flight", "crisp", "glow", "seam", "door", "fender", "quarter", "bumper"] as const;
/** The tag vocabulary: BODY_SLOT's names, then WHEEL_SLOT's, then PART_TAGS. A part may wear several. */
export const ANCHOR_TAGS: readonly string[] = [...new Set([...Object.keys(BODY_SLOT), ...Object.keys(WHEEL_SLOT), ...PART_TAGS])];
export type AnchorTag = (typeof ANCHOR_TAGS)[number];

/* ---------------------------------------------------------------- params */

export interface WheelSize { /** tyre radius */ readonly r: number; /** tyre width */ readonly w: number }

/** A body's numbers (metres, radians; car frame: +z forward, +x right, y up from the road). */
export interface CarParams {
  /** overall length, front face to tail face */
  readonly length: number;
  readonly wheelbase: number;
  /** the front axle's z (the rear's is axleF - wheelbase) */
  readonly axleF: number;
  readonly front: WheelSize;
  readonly rear: WheelSize;
  /** the tyre's outer face against the body side at hub height: + proud, - inset (the generator: +0.06..0.1) */
  readonly flush: number;
  /** the body's half width at the front axle (the flank at hub height) */
  readonly width: number;
  /** ... and at the rear axle, when it differs */
  readonly widthR?: number;
  /** the floor's height */
  readonly ride: number;
  /** the roof's highest point */
  readonly roof: number;
  /** the front wheels' steering lock (rad; the generator's handling.steer) */
  readonly steerLock: number;
  /** spring travel up into the arch and down out of it (stance.ts springsOf travel) */
  readonly travel: { readonly bump: number; readonly droop: number };
  /** how far a wheel rises into its arch when it stows (0: never) */
  readonly retract: number;
  /** tyre-to-arch clearance held at every pose */
  readonly gap: number;
  /** how far an arch lip reaches into the opening (the arch is sized for gap + it) */
  readonly lipInto?: number;
  /** arch form: 0 round .. 1 flat-topped trapezoid */
  readonly angular: number;
  /** the tyre sits this far into the road at rest */
  readonly sink: number;
  /** a global scale and per-axis ones (x across, y up, z along), applied before anything derives */
  readonly scale?: { readonly all?: number; readonly x?: number; readonly y?: number; readonly z?: number; readonly wheel?: number };
}

/** The params with their scales applied (what everything derives from). */
export function scaled(P: CarParams): CarParams {
  const s = P.scale ?? {}, a = s.all ?? 1, sx = a * (s.x ?? 1), sy = a * (s.y ?? 1), sz = a * (s.z ?? 1), sw = a * (s.wheel ?? 1);
  if (sx === 1 && sy === 1 && sz === 1 && sw === 1) return P;
  const wh = (w: WheelSize): WheelSize => ({ r: w.r * sw, w: w.w * sw });
  return {
    ...P, scale: undefined,
    length: P.length * sz, wheelbase: P.wheelbase * sz, axleF: P.axleF * sz,
    front: wh(P.front), rear: wh(P.rear),
    width: P.width * sx, widthR: P.widthR === undefined ? undefined : P.widthR * sx, flush: P.flush * sx,
    ride: P.ride * sy, roof: P.roof * sy,
    travel: { bump: P.travel.bump * sy, droop: P.travel.droop * sy }, retract: P.retract * sy,
  };
}

/** A generated car read as a parameter set (round arches, a 2 cm gap, its springs' travel both ways, no retract). */
export function paramsOf(car: Car, o: { gap?: number; angular?: number } = {}): CarParams {
  const g = car.body, [wf, wr] = car.wheels, travel = springsOf(car).travel;
  const front = { r: wf.radius, w: wf.width }, rear = { r: wr.radius, w: wr.width };
  const W = g.width / 2;
  return {
    length: g.length, wheelbase: g.frontAxle - g.rearAxle, axleF: g.frontAxle, front, rear,
    // (the face where the generator put it: its track is the tyre's centre line)
    flush: g.track[0] + front.w / 2 - W, width: W, widthR: g.track[1] + rear.w / 2 - (g.track[0] + front.w / 2 - W),
    ride: g.ride, roof: g.roof, steerLock: car.handling.steer, travel: { bump: travel, droop: travel },
    retract: 0, gap: o.gap ?? 0.02, lipInto: 0, angular: o.angular ?? 0, sink: 0,
  };
}

/* -------------------------------------------------------------- envelope */

/** Where a wheel can be about its rest hub: along z either way, up, down, and across x (out and in). */
export interface Envelope { readonly zHalf: number; readonly up: number; readonly down: number; readonly out: number; readonly inn: number }

/** A steered cylinder (radius r, half width h) turned by t reaches r cos t + h sin t along z and h cos t + r sin t across. */
export function wheelEnvelope(wh: WheelSize, lock: number, travel: { bump: number; droop: number }, retract = 0): Envelope {
  const h = wh.w / 2, best = Math.min(lock, Math.atan2(h, wh.r));
  const zHalf = wh.r * Math.cos(best) + h * Math.sin(best);
  const across = lock > 0 ? h * Math.cos(lock) + wh.r * Math.sin(lock) : h;
  return { zHalf, up: wh.r + Math.max(travel.bump, retract), down: wh.r + travel.droop, out: Math.max(h, across), inn: Math.max(h, across) };
}

/** The tyre's side silhouette (z, y about the rest hub) at steer t and lift dy: both rims as squashed circles. */
export function tyreOutline(wh: WheelSize, t: number, dy: number, n = 48): [number, number][] {
  const h = wh.w / 2, c = Math.cos(t), s = Math.sin(t), pts: [number, number][] = [];
  for (const e of [-1, 1]) for (let k = 0; k < n; k++) { const a = (k / n) * Math.PI * 2; pts.push([wh.r * Math.cos(a) * c + e * h * s, wh.r * Math.sin(a) + dy]); }
  return pts;
}

/** Every side-view tyre point a wheel reaches: the steer sweep (front) times droop / rest / up. */
export function sweptOutline(wh: WheelSize, lock: number, travel: { bump: number; droop: number }, retract: number, steers: boolean): [number, number][] {
  const up = Math.max(travel.bump, retract), steps = steers && lock > 0 ? 8 : 0, poses: [number, number][] = [];
  for (let i = -steps; i <= steps; i++) for (const dy of [-travel.droop, 0, up]) poses.push([steps ? (lock * i) / steps : 0, dy]);
  return poses.flatMap(([t, dy]) => tyreOutline(wh, t, dy, 36)).filter(([, y]) => y + wh.r > 0.02);
}

/* ----------------------------------------------------------------- arches */

/** An arch: its axle z, hub height r, half-length A, form (0 round .. 1 trapezoid) and the height of its top. */
export interface ArchAnchor { readonly z: number; readonly r: number; readonly A: number; readonly angular: number; readonly top: number }

/** The arch line's height at z (-1 outside): a half circle over the hub, blended toward a flat-topped trapezoid. */
export function archLine(a: ArchAnchor, z: number): number {
  const dz = z - a.z;
  if (Math.abs(dz) >= a.A) return -1;
  const round = a.r + Math.sqrt(a.A * a.A - dz * dz);
  const k = a.angular;
  if (!k) return round;
  const u = Math.abs(dz) / a.A, top = a.r + a.A * 0.93;
  const ang = u < 0.56 ? top : top + (a.r + a.A * 0.12 - top) * ((u - 0.56) / 0.44);
  return round + (ang - round) * k;
}

/** A point's clearance to the arch line, square to it (positive: under the line, inside the opening). */
export function archClear(a: ArchAnchor, z: number, y: number): number {
  let best = Infinity, prev: [number, number] | null = null;
  const N = 96;
  for (let k = 0; k <= N; k++) {
    const zz = a.z - a.A + (2 * a.A * k) / N, yy = k === 0 || k === N ? a.r : archLine(a, Math.max(a.z - a.A + 1e-6, Math.min(a.z + a.A - 1e-6, zz)));
    if (prev) {
      const dz = zz - prev[0], dy = yy - prev[1], l2 = dz * dz + dy * dy || 1;
      const t = Math.max(0, Math.min(1, ((z - prev[0]) * dz + (y - prev[1]) * dy) / l2));
      best = Math.min(best, Math.hypot(z - (prev[0] + t * dz), y - (prev[1] + t * dy)));
    }
    prev = [zz, yy];
  }
  return Math.abs(z - a.z) < a.A && y < archLine(a, z) ? best : -best;
}

/** The smallest arch over an axle that keeps the gap to the wheel's whole swept envelope (a bisection on A). */
export function archFor(z: number, wh: WheelSize, lock: number, travel: { bump: number; droop: number }, retract: number, gap: number, angular: number, steers: boolean): ArchAnchor {
  const pts = sweptOutline(wh, lock, travel, retract, steers);
  const ok = (A: number) => { const a = { z, r: wh.r, A, angular, top: 0 }; return pts.every(([dz, dy]) => archClear(a, z + dz, wh.r + dy) >= gap); };
  let lo = wh.r, hi = wh.r * 3;
  for (let k = 0; k < 40; k += 1) { const m = (lo + hi) / 2; if (ok(m)) hi = m; else lo = m; }
  const A = Math.ceil(hi * 1000) / 1000;
  return { z, r: wh.r, A, angular, top: archLine({ z, r: wh.r, A, angular, top: 0 }, z) };
}

/* ----------------------------------------------------------------- anchors */

export type WheelKey = "FL" | "FR" | "RL" | "RR";
/** A wheel's mount (car.ts WheelMount: side, steers, shape) with its centre, size and arch. */
export interface WheelAnchor { readonly key: WheelKey; readonly side: 1 | -1; readonly front: boolean; readonly steers: boolean; readonly centre: V3; readonly size: WheelSize; readonly arch: ArchAnchor }
/** A named hardpoint: where a part attaches, which way it faces, what it is. */
export interface Hardpoint { readonly pos: V3; readonly dir?: V3; readonly tags?: readonly AnchorTag[] }
/** What a body's shell answers once it exists: the flank's x at (z, y), for the track. */
export interface BodyProbe { flankX(z: number, y: number): number }

export interface Anchors {
  /** the params everything derived from (scales applied) */
  readonly P: CarParams;
  readonly axleF: number;
  readonly axleR: number;
  /** each axle's tyre centre line |x| */
  readonly trackF: number;
  readonly trackR: number;
  readonly wheels: readonly WheelAnchor[];
  readonly arches: { readonly F: ArchAnchor; readonly R: ArchAnchor };
  /** the tyre contacts at rest (|x|, z, the lowest tyre point) */
  readonly contacts: { readonly front: { x: number; z: number; y: number }; readonly rear: { x: number; z: number; y: number } };
  /** the front and tail faces' z */
  readonly zF: number;
  readonly zB: number;
  /** the body's own hardpoints, by its rules */
  readonly hard: Readonly<Record<string, Hardpoint>>;
}

/**
 * Derive a body's anchors from its params. With a probe the track puts the tyre's face on the real flank at hub
 * height; without one the params' width stands in. `hard` is the body's own rules for its hardpoints, run on the
 * derived wheels and arches so they move with them.
 */
export function deriveAnchors(P0: CarParams, body?: BodyProbe, hard?: (a: Omit<Anchors, "hard">) => Record<string, Hardpoint>): Anchors {
  const P = scaled(P0);
  const axleF = P.axleF, axleR = P.axleF - P.wheelbase;
  const side = (z: number, wh: WheelSize) => (body ? body.flankX(z, wh.r) : z < 0 ? P.widthR ?? P.width : P.width);
  const r3 = (x: number) => Math.round(x * 1000) / 1000;
  const trackF = r3(side(axleF, P.front) + P.flush - P.front.w / 2), trackR = r3(side(axleR, P.rear) + P.flush - P.rear.w / 2);
  const g = P.gap + (P.lipInto ?? 0.006);
  const archF = archFor(axleF, P.front, P.steerLock, P.travel, P.retract, g, P.angular, true);
  const archR = archFor(axleR, P.rear, 0, P.travel, P.retract, g, P.angular, false);
  const wheels: WheelAnchor[] = [];
  for (const [front, z, wh, tr, arch] of [[true, axleF, P.front, trackF, archF], [false, axleR, P.rear, trackR, archR]] as const) for (const s of [-1, 1] as const) {
    wheels.push({ key: `${front ? "F" : "R"}${s < 0 ? "L" : "R"}` as WheelKey, side: s, front, steers: front, centre: [s * tr, wh.r, z], size: wh, arch });
  }
  const base = {
    P, axleF, axleR, trackF, trackR, wheels, arches: { F: archF, R: archR },
    contacts: { front: { x: trackF, z: axleF, y: -P.sink }, rear: { x: trackR, z: axleR, y: -P.sink } },
    zF: P.length / 2, zB: -P.length / 2,
  };
  return { ...base, hard: hard ? hard(base) : {} };
}

/** Where a part attached to a hardpoint goes: at it, plus an offset in car axes; `mirror` gives the -x twin. */
export function attachAt(A: Anchors, name: string, o: { offset?: V3; mirror?: boolean } = {}): V3 {
  const h = A.hard[name];
  if (!h) throw new Error(`no hardpoint "${name}"`);
  const off = o.offset ?? [0, 0, 0], sx = o.mirror ? -1 : 1;
  return [sx * (h.pos[0] + off[0]), h.pos[1] + off[1], h.pos[2] + off[2]];
}

/** The wells' inboard wall x: inside the steered wheel's inner corner by the gap, on both axles. */
export function linerOf(A: Anchors): number {
  const P = A.P;
  return Math.min(...([[A.trackF, P.front, P.steerLock], [A.trackR, P.rear, 0]] as const).map(([t, wh, lock]) => t - wheelEnvelope(wh, lock, P.travel, P.retract).inn - P.gap));
}

/* ------------------------------------------------------------ the generator */

/**
 * The generator's wells (shapes.ts wellsOf: z0..z1, a flat top) against the swept tyre: the least room left fore, aft
 * and over it at any steer angle and any lift (m; negative: the tyre would pass the well's edge).
 */
export function wellReport(car: Car): { front: { fore: number; aft: number; over: number }; rear: { fore: number; aft: number; over: number } } {
  const P = paramsOf(car), W = wellsOf(car);
  const one = (z: number, wh: WheelSize, w: { z0: number; z1: number; top: number }, steers: boolean) => {
    const pts = sweptOutline(wh, P.steerLock, P.travel, 0, steers);
    let fore = Infinity, aft = Infinity, over = Infinity;
    for (const [dz, dy] of pts) { fore = Math.min(fore, w.z1 - (z + dz)); aft = Math.min(aft, z + dz - w.z0); over = Math.min(over, w.top - (wh.r + dy)); }
    return { fore, aft, over };
  };
  return { front: one(P.axleF, P.front, W.front, true), rear: one(P.axleF - P.wheelbase, P.rear, W.rear, false) };
}
