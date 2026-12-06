// Continuous locomotion: goals in, one human walk out.
//
// A scene gives a start pose and a list of waypoints (pass-through points, real stops with an
// optional arrival facing and an action) and obstacle circles. The planner makes, per stop-to-stop
// leg, ONE curvature-continuous path (a clamped cubic B-spline: no heading corners) that leaves along
// the current facing, cuts its pass-through corners like a person does, keeps clear of obstacles
// and arrives along the requested facing. The gait kernel walks the leg's arc length (its own
// start / cruise / stop ramps and foot placement: the last steps land squarely on the stand point)
// and that straight walk is mapped onto the curve, so a planted foot stays planted, steps turn
// with the path (curved steps, step-turns) and the inner and outer steps differ in length on their
// own. Pass-through waypoints never stop the walk. A turn in place happens only for a big change of
// facing at a standstill, and then as one or two turn steps, never a spin.
//
// Coupling: curvature leans the body into the turn (v^2 k / g), slows a tight turn a little, and
// the head looks ~0.5 s ahead along the path. An action at a stop (reach, press, sit) ramps in
// `lead` seconds BEFORE the leg's last foot lands.
//
// Plane convention (as the gait kernel's hosts): points are (x, z); heading `yaw` faces
// (sin yaw, cos yaw); the body's +x (its left, the kernel's x) is (cos yaw, -sin yaw). Turning
// left increases yaw.
import {
  pelvisDistance, planWalk, sampleWalk, walkFootfalls, sideSign,
  type GaitArm, type GaitBody, type GaitRest, type GaitSide, type GaitStyle, type WalkPlan,
} from "./gait-kernel.ts";

export type P2 = readonly [x: number, z: number];
const SIDES: readonly GaitSide[] = ["right", "left"];

export interface RouteWaypoint {
  readonly at: P2;
  /** A real stop (the walk ends here, standing). The last waypoint always is one. Default false. */
  readonly stop?: boolean;
  /** Facing to arrive in at a stop (yaw). Default: the direction of arrival. */
  readonly facing?: number;
  /** Seconds standing at a stop before the next leg (the scene's action time). Default 0. */
  readonly dwell?: number;
  /** An action that starts as the stop is reached: it ramps in `lead` s before the last foot lands. */
  readonly action?: { readonly name?: string; readonly lead?: number; readonly ramp?: number };
}
export interface RouteObstacle { readonly at: P2; readonly radius: number }
export interface RouteGoal {
  readonly from: { readonly at: P2; readonly yaw: number };
  readonly to: readonly RouteWaypoint[];
  readonly obstacles?: readonly RouteObstacle[];
  /** Cruise speed (m/s, default the style's casual speed). */
  readonly speed?: number;
  readonly body: GaitBody;
  readonly rest: GaitRest;
  readonly style?: Partial<GaitStyle>;
  /** Pelvis clearance kept from obstacles (m, default .30). */
  readonly clearance?: number;
}

/** Facing changes bigger than this at a standstill are turned in place first (rad, ~100 deg). */
export const TURN_IN_PLACE = 1.75;
/** Seconds of a step-turn: the lead foot opens onto the new facing, the other pivots on its ball and closes. */
const TURN_STEP_TIME = .62;
/** Most a planted foot swivels on its ball in a step-turn (rad): its forefoot edges stay within ~1 cm. */
const PIVOT_MAX = .2;
/** Comfortable lateral acceleration (m/s^2) and heading rate (rad/s): a tighter turn slows the walk (to at most
 *  SLOW_MIN of its speed) so neither is exceeded. */
const A_LAT = 1.1, YAW_RATE = 1.35, SLOW_MIN = .45;
/** Tightest bend a walking path is drawn with (1/m): about a 0.55 m radius at the pelvis. */
const K_MAX = 1.8;
/** Tighter than this (1/m, a ~40 cm radius) a set-off or an arrival is not walked: she turns on the spot instead. */
const K_WALKABLE = 2.4;
const maxCurvature = (path: RoutePath) => path.k.reduce((m, k) => Math.max(m, Math.abs(k)), 0);
/** A person gets up to speed over ~2 steps and slows over ~2 (the kernel's ramps, in seconds). */
const ROUTE_STYLE: Partial<GaitStyle> = { accel: 1.5 };
/** Head look-ahead (s along the path, plus a fixed reach in m). */
const LOOK_AHEAD = .5, LOOK_REACH = .25;

const wrap = (a: number) => Math.atan2(Math.sin(a), Math.cos(a));
const clamp = (v: number, lo: number, hi: number) => Math.min(hi, Math.max(lo, v));
const smooth = (t: number) => { const u = clamp(t, 0, 1); return u * u * (3 - 2 * u); };
const fwd = (yaw: number): [number, number] => [Math.sin(yaw), Math.cos(yaw)];
const headingOf = (a: P2, b: P2) => Math.atan2(b[0] - a[0], b[1] - a[1]);
const dist = (a: P2, b: P2) => Math.hypot(b[0] - a[0], b[1] - a[1]);
/** World point of a body-frame offset (x: body left, z: forward) at `at` facing `yaw`. */
export function place(at: P2, yaw: number, x: number, z: number): [number, number] {
  return [at[0] + Math.cos(yaw) * x + Math.sin(yaw) * z, at[1] - Math.sin(yaw) * x + Math.cos(yaw) * z];
}

// ---------------------------------------------------------------------------------------------- path

/** A sampled planar curve with an arc-length table: point, heading and curvature at a distance. */
export interface RoutePath {
  readonly length: number;
  readonly control: readonly P2[];
  readonly s: Float64Array; readonly x: Float64Array; readonly z: Float64Array; readonly yaw: Float64Array; readonly k: Float64Array;
}

function bspline(control: readonly P2[], samples: number): [number, number][] {
  // Clamped uniform cubic B-spline (C2: continuous curvature) through the end points.
  const n = control.length, p = 3;
  if (n < 2) return [[control[0]![0], control[0]![1]]];
  if (n < 4) {
    // Too few control points for a cubic: a quadratic/linear Bezier is still smooth.
    const out: [number, number][] = [];
    for (let i = 0; i <= samples; i++) {
      const t = i / samples;
      if (n === 2) out.push([control[0]![0] + (control[1]![0] - control[0]![0]) * t, control[0]![1] + (control[1]![1] - control[0]![1]) * t]);
      else {
        const a = (1 - t) ** 2, b = 2 * t * (1 - t), c = t * t;
        out.push([a * control[0]![0] + b * control[1]![0] + c * control[2]![0], a * control[0]![1] + b * control[1]![1] + c * control[2]![1]]);
      }
    }
    return out;
  }
  const spans = n - p, knots: number[] = [];
  for (let i = 0; i <= p; i++) knots.push(0);
  for (let i = 1; i < spans; i++) knots.push(i);
  for (let i = 0; i <= p; i++) knots.push(spans);
  const out: [number, number][] = [];
  const x = new Float64Array(p + 1), z = new Float64Array(p + 1);
  let span = p;
  for (let i = 0; i <= samples; i++) {
    const u = Math.min(spans - 1e-9, (i / samples) * spans);
    // The sample parameter only advances. Reuse the span and the four
    // interpolation points across the whole route.
    while (span < n - 1 && knots[span + 1]! <= u) span++;
    for (let j = 0; j <= p; j++) {
      const point = control[span - p + j]!;
      x[j] = point[0];
      z[j] = point[1];
    }
    for (let r = 1; r <= p; r++) for (let j = p; j >= r; j--) {
      const lo = knots[j + span - p]!, hi = knots[j + 1 + span - r]!;
      const a = (u - lo) / Math.max(1e-12, hi - lo);
      x[j] = (1 - a) * x[j - 1]! + a * x[j]!;
      z[j] = (1 - a) * z[j - 1]! + a * z[j]!;
    }
    out.push([x[p]!, z[p]!]);
  }
  return out;
}

function tabulate(control: readonly P2[], points: [number, number][]): RoutePath {
  // Resample uniformly in arc length (2 cm), then heading and curvature by finite differences.
  const raw = [0];
  for (let i = 1; i < points.length; i++) raw.push(raw[i - 1]! + dist(points[i - 1]!, points[i]!));
  const length = raw.at(-1)!, step = .02, n = Math.max(2, Math.ceil(length / step) + 1);
  const s = new Float64Array(n), x = new Float64Array(n), z = new Float64Array(n), yaw = new Float64Array(n), k = new Float64Array(n);
  let j = 0;
  for (let i = 0; i < n; i++) {
    const at = length * i / (n - 1);
    while (j < raw.length - 2 && raw[j + 1]! < at) j++;
    const f = (at - raw[j]!) / Math.max(1e-12, raw[j + 1]! - raw[j]!);
    s[i] = at; x[i] = points[j]![0] + (points[j + 1]![0] - points[j]![0]) * f; z[i] = points[j]![1] + (points[j + 1]![1] - points[j]![1]) * f;
  }
  for (let i = 0; i < n; i++) {
    const a = Math.max(0, i - 1), b = Math.min(n - 1, i + 1);
    yaw[i] = Math.atan2(x[b]! - x[a]!, z[b]! - z[a]!);
  }
  for (let i = 1; i < n; i++) yaw[i] = yaw[i - 1]! + wrap(yaw[i]! - yaw[i - 1]!);
  for (let i = 0; i < n; i++) {
    const a = Math.max(0, i - 2), b = Math.min(n - 1, i + 2);
    k[i] = (yaw[b]! - yaw[a]!) / Math.max(1e-9, s[b]! - s[a]!);
  }
  return { length, control, s, x, z, yaw, k };
}

/** Point, heading (unwrapped) and curvature (+ turning left) at arc length `at`; straight past either end. */
export function pathAt(path: RoutePath, at: number): { x: number; z: number; yaw: number; k: number } {
  const n = path.s.length;
  if (at <= 0 || at >= path.length) {
    const i = at <= 0 ? 0 : n - 1, over = at <= 0 ? at : at - path.length, yaw = path.yaw[i]!;
    return { x: path.x[i]! + Math.sin(yaw) * over, z: path.z[i]! + Math.cos(yaw) * over, yaw, k: 0 };
  }
  const f = at / path.length * (n - 1), i = Math.min(n - 2, Math.floor(f)), t = f - i;
  const m = (a: Float64Array) => a[i]! + (a[i + 1]! - a[i]!) * t;
  return { x: m(path.x), z: m(path.z), yaw: m(path.yaw), k: m(path.k) };
}

/** World point of a path-frame point (x: left of the path, z: arc length). */
function onPath(path: RoutePath, x: number, z: number) {
  const p = pathAt(path, z);
  return { x: p.x + Math.cos(p.yaw) * x, z: p.z - Math.sin(p.yaw) * x, yaw: p.yaw, k: p.k };
}

/**
 * One leg's path: leaves `from` along `startYaw`, passes near `via` (corners cut), and ends at `to`
 * (along `endYaw` if given). Obstacle circles push the interior control points outward.
 */
export function planPath(from: P2, startYaw: number, via: readonly P2[], to: P2, endYaw: number | undefined,
  obstacles: readonly RouteObstacle[] = [], clearance = .30, leadIn = 0): RoutePath {
  // A straight lead-in (the standing stance's feet lie on it, so the first steps leave them where they stand), then
  // a curve whose first (and, with an arrival facing, last) three control points are collinear: zero curvature at
  // both joins, so heading, its rate and curvature are all continuous.
  const f0 = fwd(startYaw), start: P2 = [from[0] + f0[0] * leadIn, from[1] + f0[1] * leadIn];
  const firstTarget = via[0] ?? to, lastFrom = via.at(-1) ?? start;
  const d0 = clamp(.25 * dist(start, firstTarget), .08, .5), d1 = clamp(.25 * dist(lastFrom, to), .08, .5);
  const control: [number, number][] = [[start[0], start[1]], [start[0] + f0[0] * d0, start[1] + f0[1] * d0], [start[0] + f0[0] * 2 * d0, start[1] + f0[1] * 2 * d0]];
  for (const p of via) control.push([p[0], p[1]]);
  if (endYaw !== undefined) { const f1 = fwd(endYaw); control.push([to[0] - f1[0] * 2 * d1, to[1] - f1[1] * 2 * d1], [to[0] - f1[0] * d1, to[1] - f1[1] * d1]); }
  control.push([to[0], to[1]]);
  const length = control.slice(1).reduce((t, p, i) => t + dist(control[i]!, p), 0) + leadIn;
  const samples = Math.max(64, Math.ceil(length / .01));
  const lead = (pts: [number, number][]) => leadIn > 0
    ? [...Array.from({ length: Math.max(2, Math.ceil(leadIn / .01)) }, (_, i) => { const m = Math.max(2, Math.ceil(leadIn / .01)); return [from[0] + f0[0] * leadIn * i / m, from[1] + f0[1] * leadIn * i / m] as [number, number]; }), ...pts]
    : pts;
  let path = tabulate(control, lead(bspline(control, samples)));
  // Obstacles: push the interior control points (not the end points or the end tangents' ends) out of
  // each circle the path enters, until it is clear (or nothing more can move).
  const movable = (i: number) => i > 2 && i < control.length - (endYaw !== undefined ? 3 : 1);
  for (let iter = 0; iter < 24 && obstacles.length; iter++) {
    let moved = false;
    for (const o of obstacles) {
      const need = o.radius + clearance;
      let worst = -1, depth = 0;
      for (let i = 0; i < path.s.length; i++) {
        const d = need - Math.hypot(path.x[i]! - o.at[0], path.z[i]! - o.at[1]);
        if (d > depth) { depth = d; worst = i; }
      }
      if (worst < 0) continue;
      // Push the control point nearest to the deepest sample, away from the obstacle centre.
      const px = path.x[worst]!, pz = path.z[worst]!;
      let best = -1, bd = Infinity;
      control.forEach((c, i) => { if (!movable(i)) return; const d = Math.hypot(c[0] - px, c[1] - pz); if (d < bd) { bd = d; best = i; } });
      if (best < 0) continue;
      let ax = px - o.at[0], az = pz - o.at[1];
      const len = Math.hypot(ax, az);
      if (len < 1e-6) { const h = headingOf(from, to); ax = Math.cos(h); az = -Math.sin(h); } else { ax /= len; az /= len; }
      control[best] = [control[best]![0] + ax * (depth + .02) * 1.6, control[best]![1] + az * (depth + .02) * 1.6];
      moved = true;
    }
    if (!moved) break;
    path = tabulate(control, lead(bspline(control, samples)));
  }
  // Curvature limit: relax the control point under the tightest bend toward its neighbours' midpoint (a corner
  // round a pass-through waypoint opens up) while the curve stays clear of every obstacle.
  const clear = (q: RoutePath) => obstacles.every(o => {
    for (let i = 0; i < q.s.length; i++) if (Math.hypot(q.x[i]! - o.at[0], q.z[i]! - o.at[1]) < o.radius + clearance - .005) return false;
    return true;
  });
  const wasClear = clear(path);
  for (let iter = 0; iter < 40; iter++) {
    let worst = -1, peak = K_MAX;
    for (let i = 0; i < path.s.length; i++) if (Math.abs(path.k[i]!) > peak) { peak = Math.abs(path.k[i]!); worst = i; }
    if (worst < 0) break;
    let best = -1, bd = Infinity;
    control.forEach((c, i) => { if (!movable(i)) return; const d = Math.hypot(c[0] - path.x[worst]!, c[1] - path.z[worst]!); if (d < bd) { bd = d; best = i; } });
    if (best < 0) break;
    const was = control[best]!, a = control[best - 1]!, b = control[best + 1]!;
    control[best] = [was[0] + .3 * ((a[0] + b[0]) / 2 - was[0]), was[1] + .3 * ((a[1] + b[1]) / 2 - was[1])];
    const next = tabulate(control, lead(bspline(control, samples)));
    if (wasClear && !clear(next)) { control[best] = was; break; }
    path = next;
  }
  return path;
}

// ---------------------------------------------------------------------------------------------- legs

interface TurnPlan {
  readonly at: P2; readonly from: number; readonly to: number; readonly pairs: number;
  readonly lead: GaitSide; readonly duration: number;
}
interface Leg {
  readonly start: number;
  readonly turnIn?: TurnPlan;
  readonly walk?: { readonly path: RoutePath; readonly plan: WalkPlan; readonly start: number; readonly duration: number;
    /** Time warp (curvature slowdown): leg time -> kernel time fraction. */
    readonly warpT: Float64Array; readonly warpU: Float64Array; readonly lastPlant: number };
  readonly turnOut?: TurnPlan;
  readonly end: { readonly at: P2; readonly yaw: number };
  readonly arrive: number;
  readonly dwell: number;
  readonly action?: { readonly name?: string; readonly onset: number; readonly ramp: number; readonly index: number };
  readonly duration: number;
}
export interface Route {
  readonly goal: RouteGoal;
  readonly legs: readonly Leg[];
  readonly duration: number;
}

function turnPlan(at: P2, from: number, to: number, start: number): TurnPlan | undefined {
  const delta = wrap(to - from);
  if (Math.abs(delta) < 1e-3) return undefined;
  // Two steps for any turn: up to ~180 deg the lead foot lands on the new facing while the planted one pivots on its
  // ball, then that one closes. A bigger share per step for a bigger turn, never a spin on both feet.
  return { at, from, to: from + delta, pairs: 1, lead: delta > 0 ? "left" : "right", duration: TURN_STEP_TIME * (1 + .25 * Math.abs(delta) / Math.PI) + .12 };
}

export function planRoute(goal: RouteGoal): Route {
  const legs: Leg[] = [];
  const wps = goal.to.length ? goal.to : [{ at: goal.from.at, stop: true }];
  let at: P2 = goal.from.at, yaw = goal.from.yaw, t = 0, via: P2[] = [];
  wps.forEach((wp, index) => {
    const last = index === wps.length - 1;
    if (!wp.stop && !last) { via.push(wp.at); return; }
    const start = t;
    // Turn in place only when the way on starts behind a standstill (> ~100 deg).
    const first = via[0] ?? wp.at;
    let turnIn: TurnPlan | undefined;
    if (dist(at, first) > .05) {
      const want = headingOf(at, first), off = wrap(want - yaw);
      // Turn most of the way when the way on starts behind (> ~100 deg); the path curves out of the rest. A way on
      // that cannot be walked off (a target close by and well to the side: the curve would need a sub-30 cm radius)
      // is turned toward on the spot as well, as far as the walk needs.
      const leave = (residual: number) => {
        const y = Math.abs(off) > residual ? yaw + off - Math.sign(off) * residual : yaw;
        const lead = Math.min(.45, Math.max(goal.rest.right[1], goal.rest.left[1], 0) + .08, .5 * dist(at, first));
        return { y, k: maxCurvature(planPath(at, y, via, wp.at, wp.facing, goal.obstacles, goal.clearance, lead)) };
      };
      let residual = Math.abs(off) > TURN_IN_PLACE ? .45 : Math.PI;
      for (const next of [.45, .2, 0]) {
        if (next > residual || leave(residual).k <= K_WALKABLE) break;
        residual = next;
      }
      if (Math.abs(off) > residual + .02) {
        turnIn = turnPlan(at, yaw, yaw + off - Math.sign(off) * residual, t);
        yaw = turnIn!.to; t += turnIn!.duration;
      }
    }
    // Arrival facing: along the path if it is within ~100 deg of the way in, else walk in and turn.
    const approachFrom = via.at(-1) ?? at;
    const inYaw = dist(approachFrom, wp.at) > .05 ? headingOf(approachFrom, wp.at) : yaw;
    let endYaw: number | undefined = wp.facing, turnOutTo: number | undefined;
    if (wp.facing !== undefined && Math.abs(wrap(wp.facing - inYaw)) > TURN_IN_PLACE) { endYaw = undefined; turnOutTo = wp.facing; }
    let walk: Leg["walk"];
    let endAt: P2 = at, endFacing = yaw;
    if (dist(at, wp.at) > .03 || via.length) {
      const leadIn = Math.min(.45, Math.max(goal.rest.right[1], goal.rest.left[1], 0) + .08, .5 * dist(at, first));
      let path = planPath(at, yaw, via, wp.at, endYaw, goal.obstacles, goal.clearance, leadIn);
      // An arrival facing the walk cannot curve into (a short leg, a big change: the path would bulge out and back)
      // is walked in straight and turned on the stance instead.
      if (endYaw !== undefined && maxCurvature(path) > K_WALKABLE) {
        const straight = planPath(at, yaw, via, wp.at, undefined, goal.obstacles, goal.clearance, leadIn);
        if (maxCurvature(straight) < maxCurvature(path)) { path = straight; turnOutTo = endYaw; endYaw = undefined; }
      }
      const plan = planWalk({ distance: path.length, speed: goal.speed, body: goal.body, rest: goal.rest, style: { ...ROUTE_STYLE, ...goal.style } });
      // Curvature slowdown: time runs slower (the walk is slower) where v^2 k passes A_LAT or v k passes YAW_RATE.
      const N = 400, warpT = new Float64Array(N + 1), warpU = new Float64Array(N + 1);
      for (let i = 1; i <= N; i++) {
        const u = i / N, g = sampleWalk(plan, u - .5 / N), k = Math.abs(pathAt(path, g.pelvis.z).k);
        const f = clamp(Math.min(Math.sqrt(A_LAT / Math.max(1e-6, g.speed * g.speed * k)), YAW_RATE / Math.max(1e-6, g.speed * k)), SLOW_MIN, 1);
        warpT[i] = warpT[i - 1]! + plan.duration / N / f; warpU[i] = u;
      }
      const falls = walkFootfalls(plan), lastU = falls.at(-1)?.at ?? 1;
      const lastPlant = t + timeOfU(warpT, warpU, lastU);
      walk = { path, plan, start: t, duration: warpT[N]!, warpT, warpU, lastPlant };
      t += warpT[N]!;
      const end = pathAt(path, path.length);
      endAt = [end.x, end.z]; endFacing = end.yaw;
    }
    let turnOut: TurnPlan | undefined;
    const finalYaw = turnOutTo ?? wp.facing ?? endFacing;
    if (Math.abs(wrap(finalYaw - endFacing)) > .02) {
      turnOut = turnPlan(endAt, endFacing, endFacing + wrap(finalYaw - endFacing), t);
      if (turnOut) t += turnOut.duration;
    }
    const arrive = t;
    const lastPlantAt = turnOut ? arrive - .12 : walk ? walk.lastPlant : arrive;
    const action = wp.action ? { name: wp.action.name, onset: Math.max(start, lastPlantAt - (wp.action.lead ?? .35)), ramp: wp.action.ramp ?? .6, index } : undefined;
    const dwell = Math.max(0, wp.dwell ?? 0);
    t += dwell;
    legs.push({ start, turnIn, walk, turnOut, end: { at: endAt, yaw: endFacing + wrap(finalYaw - endFacing) }, arrive, dwell, action, duration: t - start });
    at = endAt; yaw = endFacing + wrap(finalYaw - endFacing); via = [];
  });
  return { goal, legs, duration: t };
}

function timeOfU(warpT: Float64Array, warpU: Float64Array, u: number) {
  const N = warpU.length - 1, f = clamp(u, 0, 1) * N, i = Math.min(N - 1, Math.floor(f));
  return warpT[i]! + (warpT[i + 1]! - warpT[i]!) * (f - i);
}
function uOfTime(warpT: Float64Array, warpU: Float64Array, t: number) {
  const N = warpU.length - 1;
  if (t <= 0) return 0;
  if (t >= warpT[N]!) return 1;
  let lo = 0, hi = N;
  while (hi - lo > 1) { const m = (lo + hi) >> 1; warpT[m]! <= t ? lo = m : hi = m; }
  return warpU[lo]! + (warpU[hi]! - warpU[lo]!) * (t - warpT[lo]!) / Math.max(1e-12, warpT[hi]! - warpT[lo]!);
}

// ---------------------------------------------------------------------------------------------- samples

export interface RouteFoot {
  /** Sole point under the ankle (world plane), lift above the support, heading of the foot. */
  x: number; z: number; lift: number; yaw: number;
  /** + heel up (rolls about the toe), - toe up (heel); see gait-kernel soleRoll. */
  pitch: number;
  planted: boolean;
  /** Set while a planted foot swivels on its ball in a step-turn: that point stays fixed, the heel moves. */
  pivot?: P2;
}
export interface RouteSample {
  time: number;
  leg: number;
  mode: "turn" | "walk" | "stand";
  /** Pelvis centre (plane), heading; drop below the standing hip height; roll (+ raises the LEFT hip). */
  pelvis: { x: number; z: number; yaw: number; drop: number; roll: number };
  /** Whole-body lean into a turn (rad, + toward the body's left): v^2 k / g. */
  bank: number;
  /** Thorax yaw relative to the pelvis, forward lean; head yaw relative to the thorax (looks ahead). */
  thorax: { yaw: number; lean: number };
  head: { yaw: number; pitch: number };
  feet: Record<GaitSide, RouteFoot>;
  /** Kernel arms (thorax frame, relative to the pelvis centre at rest hip height) and how far they swing. */
  arms: Record<GaitSide, GaitArm>;
  armWeight: number;
  /** 0 standing .. 1 walking (the kernel's weight). */
  weight: number;
  speed: number;
  /** Travel heading and path curvature (+ left). */
  heading: number;
  curvature: number;
  /** The leg's action, once it has started (0..1 ramp). */
  action?: { index: number; name?: string; weight: number };
}

function standFeet(goal: RouteGoal, at: P2, yaw: number): Record<GaitSide, RouteFoot> {
  const out = {} as Record<GaitSide, RouteFoot>;
  for (const side of SIDES) { const p = place(at, yaw, goal.rest[side][0], goal.rest[side][1]); out[side] = { x: p[0], z: p[1], lift: 0, yaw, pitch: 0, planted: true }; }
  return out;
}

const restArmCache = new WeakMap<RouteGoal, Record<GaitSide, GaitArm>>();
function restArms(goal: RouteGoal): Record<GaitSide, GaitArm> {
  // The kernel's arms at zero weight: its standing carriage.
  let arms = restArmCache.get(goal);
  if (!arms) restArmCache.set(goal, arms = sampleWalk(planWalk({ distance: 1, body: goal.body, rest: goal.rest, style: goal.style }), 0).arms);
  return arms;
}

function sampleTurn(goal: RouteGoal, turn: TurnPlan, t: number) {
  // Step-turn: the foot on the turn's side opens first and lands on the rest stance turned by this
  // pair's share; the other foot closes. The pelvis turns between them, the head leads the turn.
  const T = turn.duration - .12, delta = turn.to - turn.from;
  // The trailing foot turns about where its sole meets the floor heel-up: the toe pivot (body.toe ahead of the point
  // under the ankle) less its rocker, the same point the host rolls the boot over (gait-kernel soleRoll). A fixed
  // ball 13 cm ahead dragged the sole round a point it was not standing on (a longer toe slid by the difference).
  const ballAhead = goal.body.toe - Math.min(goal.body.rocker ?? 0, Math.abs(goal.body.toe));
  // How far it swivels on that ball before it steps: a third of the turn, at most PIVOT_MAX. The forefoot is a patch,
  // not a point: its edges, ~5 cm out, sweep that angle times 5 cm across the floor (a 38 deg swivel slid them 3 cm).
  // The rest of the turn is taken by the step, in the air.
  const swivel = Math.sign(delta) * Math.min(.35 * Math.abs(delta), PIVOT_MAX);
  const feet = {} as Record<GaitSide, RouteFoot>;
  const yawFeet = { left: turn.from, right: turn.from } as Record<GaitSide, number>;
  for (const side of SIDES) {
    const lead = side === turn.lead, a = lead ? 0 : .45 * T, span = .52 * T, u = (t - a) / span;
    let yawAt = turn.from, lift = 0, planted = true, pitch = 0, ballAt: P2 | undefined;
    // The trailing foot pivots on its ball (planted, heel up a little) while the lead foot is in the air.
    const pivot = lead ? 0 : swivel * smooth(t / (.5 * T));
    let p = place(turn.at, turn.from, goal.rest[side][0], goal.rest[side][1]);
    if (!lead && u <= 0) {
      const ball = place(turn.at, turn.from, goal.rest[side][0], goal.rest[side][1] + ballAhead);
      const off: [number, number] = [p[0] - ball[0], p[1] - ball[1]], c = Math.cos(pivot), sn = Math.sin(pivot);
      // Rotating the foot about its ball (+ yaw turns left: x' = x cos + z sin, z' = -x sin + z cos).
      p = [ball[0] + off[0] * c + off[1] * sn, ball[1] - off[0] * sn + off[1] * c];
      if (Math.abs(pivot) > 1e-6) ballAt = [ball[0], ball[1]];
      yawAt = turn.from + pivot; pitch = .18 * Math.sin(Math.PI * clamp(t / (.5 * T), 0, 1)) * Math.min(1, Math.abs(delta));
    } else if (u >= 1) { yawAt = turn.to; p = place(turn.at, turn.to, goal.rest[side][0], goal.rest[side][1]); }
    else {
      const e = smooth(u), y0 = turn.from + (lead ? 0 : swivel);
      const from = lead ? place(turn.at, turn.from, goal.rest[side][0], goal.rest[side][1]) : (() => {
        const ball = place(turn.at, turn.from, goal.rest[side][0], goal.rest[side][1] + ballAhead), q = place(turn.at, turn.from, goal.rest[side][0], goal.rest[side][1]);
        const off: [number, number] = [q[0] - ball[0], q[1] - ball[1]], c = Math.cos(swivel), sn = Math.sin(swivel);
        return [ball[0] + off[0] * c + off[1] * sn, ball[1] - off[0] * sn + off[1] * c] as [number, number];
      })();
      const to = place(turn.at, turn.to, goal.rest[side][0], goal.rest[side][1]);
      p = [from[0] + (to[0] - from[0]) * e, from[1] + (to[1] - from[1]) * e];
      yawAt = y0 + (turn.to - y0) * e; lift = .035 * Math.sin(Math.PI * u); planted = false; pitch = .12 * Math.sin(Math.PI * u);
    }
    yawFeet[side] = yawAt;
    feet[side] = { x: p[0], z: p[1], lift, yaw: yawAt, pitch, planted, ...(ballAt ? { pivot: ballAt } : {}) };
  }
  const total = turn.duration;
  const pelvisYaw = turn.from + delta * smooth((t - .08) / (total - .2));
  const headYaw = clamp(wrap(turn.from + delta * smooth((t + .25) / (total - .1)) - pelvisYaw), -.6, .6);
  const swing = Object.values(feet).some(f => !f.planted) ? 1 : 0;
  return { feet, pelvisYaw, headYaw, drop: .008 * swing, yawFeet };
}

export function sampleRoute(route: Route, time: number): RouteSample {
  const { goal } = route;
  const t = clamp(time, 0, route.duration);
  let li = route.legs.findIndex(l => t < l.start + l.duration);
  if (li < 0) li = route.legs.length - 1;
  const leg = route.legs[li]!;
  const lt = t - leg.start;
  const action = leg.action && t >= leg.action.onset
    ? { index: leg.action.index, name: leg.action.name, weight: smooth((t - leg.action.onset) / leg.action.ramp) } : undefined;
  const standing = (at: P2, yaw: number, mode: RouteSample["mode"] = "stand"): RouteSample => ({
    time: t, leg: li, mode, pelvis: { x: at[0], z: at[1], yaw, drop: 0, roll: 0 }, bank: 0,
    thorax: { yaw: 0, lean: 0 }, head: { yaw: 0, pitch: 0 }, feet: standFeet(goal, at, yaw), arms: restArms(goal), armWeight: 0, weight: 0,
    speed: 0, heading: yaw, curvature: 0, ...(action ? { action } : {}),
  });
  let clock = lt;
  if (leg.turnIn) {
    if (clock < leg.turnIn.duration) {
      const s = sampleTurn(goal, leg.turnIn, clock);
      return { ...standing(leg.turnIn.at, s.pelvisYaw, "turn"), feet: s.feet, head: { yaw: s.headYaw, pitch: 0 }, pelvis: { x: leg.turnIn.at[0], z: leg.turnIn.at[1], yaw: s.pelvisYaw, drop: s.drop, roll: 0 } };
    }
    clock -= leg.turnIn.duration;
  }
  if (leg.walk) {
    const w = leg.walk;
    if (clock < w.duration) {
      const u = uOfTime(w.warpT, w.warpU, clock);
      const g = sampleWalk(w.plan, u);
      const p = onPath(w.path, g.pelvis.x, g.pelvis.z);
      // Real speed along the path (the warp slows the kernel's clock in tight turns).
      const du = 1e-3, dt = Math.max(1e-6, timeOfU(w.warpT, w.warpU, Math.min(1, u + du)) - timeOfU(w.warpT, w.warpU, Math.max(0, u - du)));
      const speed = Math.abs((pelvisDistance(w.plan, Math.min(1, u + du)) - pelvisDistance(w.plan, Math.max(0, u - du))) / dt);
      const feet = {} as Record<GaitSide, RouteFoot>;
      for (const side of SIDES) {
        const f = g.feet[side], q = onPath(w.path, f.x, f.z);
        feet[side] = { x: q.x, z: q.z, lift: f.y, yaw: q.yaw, pitch: f.pitch, planted: f.planted };
      }
      const k = p.k, bank = clamp(Math.atan(speed * speed * k / 9.81), -.15, .15);
      const ahead = pathAt(w.path, g.pelvis.z + speed * LOOK_AHEAD + LOOK_REACH * g.weight);
      const headYaw = clamp(.85 * (ahead.yaw - p.yaw) - g.thorax.yaw, -.7, .7);
      return {
        time: t, leg: li, mode: "walk",
        pelvis: { x: p.x, z: p.z, yaw: p.yaw + g.pelvis.yaw, drop: g.pelvis.drop, roll: g.pelvis.roll }, bank,
        thorax: { yaw: g.thorax.yaw, lean: g.thorax.lean }, head: { yaw: headYaw, pitch: g.head.pitch }, feet, arms: g.arms,
        armWeight: g.armWeight, weight: g.weight, speed, heading: p.yaw, curvature: k, ...(action ? { action } : {}),
      };
    }
    clock -= w.duration;
  }
  if (leg.turnOut) {
    if (clock < leg.turnOut.duration) {
      const s = sampleTurn(goal, leg.turnOut, clock);
      return { ...standing(leg.turnOut.at, s.pelvisYaw, "turn"), feet: s.feet, head: { yaw: s.headYaw, pitch: 0 }, pelvis: { x: leg.turnOut.at[0], z: leg.turnOut.at[1], yaw: s.pelvisYaw, drop: s.drop, roll: 0 } };
    }
  }
  return standing(leg.end.at, leg.end.yaw);
}

/** Every foot landing on the route: time (s), side, where, and whether it is a turn step. */
export function routeFootfalls(route: Route) {
  const out: { time: number; side: GaitSide; x: number; z: number; yaw: number; kind: "walk" | "turn"; leg: number }[] = [];
  route.legs.forEach((leg, li) => {
    let t0 = leg.start;
    const turns = (turn: TurnPlan | undefined) => {
      if (!turn) return;
      const T = turn.duration - .12;
      for (const side of [turn.lead, turn.lead === "left" ? "right" : "left"] as GaitSide[]) {
        const time = t0 + (side === turn.lead ? 0 : .45 * T) + .52 * T, q = place(turn.at, turn.to, route.goal.rest[side][0], route.goal.rest[side][1]);
        out.push({ time, side, x: q[0], z: q[1], yaw: turn.to, kind: "turn", leg: li });
      }
      t0 += turn.duration;
    };
    turns(leg.turnIn);
    if (leg.walk) {
      const w = leg.walk;
      for (const f of walkFootfalls(w.plan)) {
        const step = w.plan.steps[f.step]!, q = onPath(w.path, step.x, step.z);
        out.push({ time: t0 + timeOfU(w.warpT, w.warpU, f.at), side: f.side, x: q.x, z: q.z, yaw: q.yaw, kind: "walk", leg: li });
      }
      t0 += w.duration;
    }
    turns(leg.turnOut);
  });
  return out.sort((a, b) => a.time - b.time);
}

/** Where each foot stands at the end of each leg (the arrival stance the planner aimed for). */
export function routeStances(route: Route) {
  return route.legs.map(l => standFeet(route.goal, l.end.at, l.end.yaw));
}

/** The route's stops for locomotionReview (stand point, planned stance, arrival time, action) and the turn steps
 *  it plans (big standstill turns), so a review judges the walk against its own plan. */
export function routeReviewPlan(route: Route) {
  const stances = routeStances(route);
  const stops = route.legs.map((l, i) => ({
    at: l.end.at, time: l.arrive, action: !!l.action,
    stance: { left: [stances[i]!.left.x, stances[i]!.left.z] as P2, right: [stances[i]!.right.x, stances[i]!.right.z] as P2 },
  }));
  const turnsAllowed = route.legs.reduce((n, l) => n + (l.turnIn ? 2 : 0) + (l.turnOut ? 2 : 0), 0);
  return { stops, turnsAllowed };
}

export { sideSign };
