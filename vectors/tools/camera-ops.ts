// The TypeScript side of packages/camera: what native/keel/test/vectors/camera_ops.cpp is held to. camera.run and camera.car reload their
// state mid-run in the C++, through JSON text and bytes; the TypeScript runs straight through.

import {
  alongPath, armPath, bonnetCrest, boundsOf, chaseRig, clearance, createCamera, createCarCamera, createCrest, dirOf, fillForTarget, firstRig, fixedRig, fovForTarget, frameRig, frameView, mirrorShot, normalAt, orbitRig, railRig, sphereCast, subjectOf,
} from "../../packages/camera/src/index.ts";
import type { CameraOptions, CameraWorld, CarCameraMode, CarPose, Rig, Subject } from "../../packages/camera/src/index.ts";
import { canonicalJson } from "../../packages/replay/src/run.ts";
import type { Solid, Wedge } from "../../packages/physics/src/index.ts";
import type { Vec3 } from "../../packages/core/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

type WorldSpec = { boxes?: Solid[]; wedges?: Solid[]; floorY?: number; ball?: boolean };
const worldOf = (t: WorldSpec): CameraWorld => ({
  ...(t.boxes ? { boxes: t.boxes } : {}), ...(t.wedges ? { wedges: t.wedges as Wedge[] } : {}), ...(t.floorY !== undefined ? { floorY: t.floorY } : {}),
  ...(t.ball ? { distance: (p) => Math.hypot(p[0] - 10, p[1] - 1, p[2] - 10) - 3 } : {}),
});
type Move = { pos: Vec3; yaw?: number; vel?: Vec3; height?: number; radius?: number; mode?: string; wall?: Vec3; look?: [number, number]; dt: number; to?: string; blend?: number; shake?: number; thud?: number; target?: [number, number] };
const subjectFrom = (m: Move): Subject => ({ pos: m.pos, yaw: m.yaw, vel: m.vel, height: m.height, radius: m.radius, mode: m.mode, wall: m.wall });

const f64 = (a: readonly number[]): Float64Array => new Float64Array(a);
const SOLO: Record<string, (o: CameraOptions) => Rig> = {
  orbit: (o) => orbitRig(o.orbit), chase: (o) => chaseRig(o.chase), first: (o) => firstRig(o.first), frame: (o) => frameRig(o.frame), rail: (o) => railRig(o.rail), fixed: (o) => fixedRig(o.fixed),
};

export const CAMERA_OPS: Record<string, Op> = {
  "camera.pure": ([seed, count]) => {
    const r = drawer(uOf(seed!)), o: number[] = [];
    for (let i = 0, n = uOf(count!); i < n; i += 1) {
      const a = (r() - 0.5) * 9, b = (r() - 0.5) * 3, w = 16 + r() * 300, h = 16 + r() * 300;
      o.push(...dirOf(a, b), fovForTarget(w, h), fovForTarget(w, h, 0.9), fillForTarget(w, h));
      const rig: Vec3[] = [[r() * 4, r() * 4, r() * 4], [r() * 4, r() * 4, r() * 4], [r() * 4, r() * 4, r() * 4]];
      o.push(...alongPath(rig, r() * 7));
    }
    return [sha(f64(o))];
  },
  "camera.world": ([world, seed, count]) => {
    const w = worldOf(JSON.parse(sOf(world!))), r = drawer(uOf(seed!)), o: number[] = [];
    for (let i = 0, n = uOf(count!); i < n; i += 1) {
      const p: Vec3 = [(r() - 0.5) * 24, r() * 6 - 1, (r() - 0.5) * 24], q: Vec3 = [(r() - 0.5) * 24, r() * 6 - 1, (r() - 0.5) * 24], radius = 0.1 + r() * 0.3;
      o.push(clearance(w, p), sphereCast(w, p, q, radius), ...normalAt(w, p));
      const a = armPath(w, p, q, radius);
      o.push(a.reach, a.points.length, ...a.points.flat(), ...alongPath(a.points, a.reach * r()));
    }
    return [sha(f64(o))];
  },
  "camera.frame-view": ([seed, count]) => {
    const r = drawer(uOf(seed!)), o: number[] = [];
    for (let i = 0, n = uOf(count!); i < n; i += 1) {
      const pos: Vec3 = [r() * 8, r() * 3, r() * 8], kind = i % 4;
      const su: Subject = { pos, ...(kind === 0 ? { vel: [r() - 0.5, 0, r() - 0.5] as Vec3 } : kind === 1 ? { yaw: r() * 6 } : {}), ...(kind === 2 ? { bounds: [pos[0] - 1, pos[1], pos[2] - r(), pos[0] + r(), pos[1] + 2, pos[2] + 1] as [number, number, number, number, number, number] } : { height: 0.3 + r() * 2, radius: 0.1 + r() }) };
      const front = i % 3 === 0 ? undefined : i % 3 === 1 ? r() * 6 : ([r() - 0.5, 0, r() - 0.5] as Vec3);
      const v = frameView(su, { front, turn: r() - 0.5, elevation: r() * 0.6, fov: 0.6 + r(), aspect: 0.5 + r() * 2, fill: 0.5 + r() * 0.4, near: 0.1 + r() });
      o.push(...v.eye, ...v.target, v.distance, v.yaw, ...boundsOf(su));
    }
    return [sha(f64(o))];
  },
  "camera.run": ([options, world, script, _saveAt]) => {
    const o = JSON.parse(sOf(options!)) as CameraOptions, cam = createCamera(o), w = worldOf(JSON.parse(sOf(world!))), out: number[] = [];
    for (const m of JSON.parse(sOf(script!)) as Move[]) {
      if (m.to) cam.setMode(m.to, m.blend === undefined ? {} : { blend: m.blend });
      if (m.shake !== undefined) cam.shake(m.shake);
      if (m.thud !== undefined) cam.thud(m.thud);
      if (m.target) cam.setTarget(m.target[0], m.target[1]);
      cam.step(m.dt, subjectFrom(m), w, m.look ? { look: m.look } : {});
      const v = cam.view();
      out.push(...cam.eye, ...cam.target, cam.fov, cam.yaw, cam.pitch, cam.nearSubject, cam.hidesSubject ? 1 : 0, cam.baseFov, cam.aspect, ...v.eye, ...v.target, v.fov, ...cam.move(1, 0.5));
    }
    return [sha(f64(out)), s(canonicalJson(cam.save()))];
  },
  // A rig run by itself, and the same rig inside a camera: the op gives both digests, and the generator refuses a case where they differ.
  "camera.alone": ([name, options, world, script]) => {
    const mode = sOf(name!), o = JSON.parse(sOf(options!)) as CameraOptions, w = worldOf(JSON.parse(sOf(world!))), moves = JSON.parse(sOf(script!)) as Move[];
    const rig = SOLO[mode]!(o), base = o.fov ?? fovForTarget(128, 128);
    const like = { eye: [0, 2, -4] as Vec3, target: [0, 1, 0] as Vec3, yaw: 0, pitch: 0, width: 128, height: 128, aspect: 1, baseFov: base };
    const alone: number[] = [], whole: number[] = [];
    rig.enter?.(like, subjectFrom(moves[0]!), true);
    for (const m of moves) { const v = rig.step(m.dt, subjectFrom(m), w, m.look ? { look: m.look } : {}, like); alone.push(...v.eye, ...v.target); }
    const cam = createCamera({ ...o, mode });
    for (const m of moves) { cam.step(m.dt, subjectFrom(m), w, m.look ? { look: m.look } : {}); whole.push(...cam.eye, ...cam.target); }
    return [sha(f64(alone)), sha(f64(whole))];
  },
  "camera.subject": ([text]) => {
    const b = JSON.parse(sOf(text!)) as { pos: Vec3; vel: Vec3; facing: number; mode: string; wall: Vec3 | null }, q = subjectOf(b), r = subjectOf(b, { height: 2, radius: 0.5 });
    return [s(canonicalJson([q.pos, q.yaw, q.vel, q.height, q.radius, q.mode, q.wall, r.height, r.radius]))];
  },
  "camera.car": ([options, script, _saveAt]) => {
    const o = JSON.parse(sOf(options!)) as { mode?: CarCameraMode; fov?: number; speedFov?: number; follow?: number; cycle?: CarCameraMode[] }, cam = createCarCamera(o), out: number[] = [];
    for (const m of JSON.parse(sOf(script!)) as Array<{ pose: CarPose; dt: number; cycle?: boolean; reset?: boolean; mode?: CarCameraMode }>) {
      if (m.cycle) out.push(cam.cycle().length);
      if (m.reset) cam.reset();
      if (m.mode) cam.mode = m.mode;
      const q = cam.step(m.pose, m.dt);
      out.push(...q.eye, ...q.target, q.fov);
    }
    return [sha(f64(out))];
  },
  "camera.crest": ([seed, count, runs]) => {
    const r = drawer(uOf(seed!)), n = uOf(count!), positions = new Float32Array(n * 9), indices = new Uint32Array(n * 3);
    for (let i = 0; i < n * 9; i += 1) positions[i] = (r() - 0.5) * 3;
    for (let i = 0; i < n * 3; i += 1) indices[i] = i;
    const mesh = { positions, indices }, whole = bonnetCrest([mesh], -0.5);
    const c = createCrest(-0.5), step = Math.ceil(n / uOf(runs!));
    for (let t = 0; t < n; t += step) c.add(mesh, t, t + step);
    return [sha(f64(whole)), sha(f64(c.points())), u(whole.length)];
  },
  "camera.mirror": ([x, y, z, yaw]) => {
    const a = mirrorShot([dOf(x!), dOf(y!), dOf(z!)], dOf(yaw!)), b = mirrorShot([dOf(x!), dOf(y!), dOf(z!)], dOf(yaw!), 0.7, 12, 1);
    return [a, b].flatMap((q) => [...q.eye, ...q.target, q.fov].map(d));
  },
};

// ---- the cases

const WORLD: WorldSpec = {
  boxes: [{ c: [0, -0.5, 0], h: [30, 0.5, 30] }, { c: [3, 1.5, 6], h: [0.5, 1.5, 4], yaw: 0.4 }, { c: [-4, 3.4, 12], h: [3, 0.4, 5] }, { c: [-6, 1, 3], h: [1, 1, 1] }, { kind: "wedge", c: [7, 0.8, -4], h: [2, 0.8, 3], yaw: 1.1, lo: 0.2 }],
  wedges: [{ kind: "wedge", c: [-8, 1, -8], h: [2, 1, 2], yaw: -0.7 }],
  floorY: -3, ball: true,
};
const moves = (seed: number, count: number, modes: string[]): Move[] => {
  const r = drawer(seed), out: Move[] = [];
  let x = 0, z = 0, a = r() * 6, v = 3;
  for (let i = 0; i < count; i += 1) {
    a += (r() - 0.5) * 0.25;
    v = Math.max(0, Math.min(14, v + (r() - 0.5) * 2));
    const dt = i % 3 === 0 ? 1 / 120 : 1 / 60, vx = Math.sin(a) * v, vz = Math.cos(a) * v;
    x = Math.max(-14, Math.min(14, x + vx * dt));
    z = Math.max(-14, Math.min(14, z + vz * dt));
    const wall = i % 90 > 70;
    const m: Move = { pos: [x, 0.5 * Math.abs(Math.sin(i / 30)), z], vel: [vx, 0, vz], dt, height: i % 200 > 150 ? 0.3 : 1.1, radius: 0.26, mode: wall ? "wall" : "ground" };
    if (i % 4 !== 0) m.yaw = a;
    if (wall) m.wall = [Math.cos(a), 0, -Math.sin(a)];
    if (i % 5 !== 0) m.look = [(r() - 0.5) * 0.08, (r() - 0.5) * 0.05];
    if (i && i % 53 === 0) m.to = modes[Math.floor(r() * modes.length)]!;
    if (m.to && r() < 0.3) m.blend = r() < 0.5 ? 0 : 0.2;
    if (i % 71 === 0) m.shake = r() * 0.8;
    if (i % 89 === 0) m.thud = r() * 0.1;
    if (i % 311 === 310) m.target = [32 + Math.floor(r() * 100), 32 + Math.floor(r() * 100)];
    out.push(m);
  }
  return out;
};
const crest = (seed: number): number[] => { const r = drawer(seed), o: number[] = []; for (let i = 0; i < 40; i += 1) { const along = 0.5 + r() * 1.5, side = (r() - 0.5) * 1.6; o.push(along, 0.8 + r() * 0.4 * (2 - along), side, side + r() * 0.3); } return o; };
const carScript = (seed: number, count: number): unknown[] => {
  const r = drawer(seed), out: unknown[] = [], modes: CarCameraMode[] = ["chase", "cockpit", "dash", "first", "hood", "bumper"], top = crest(seed + 1);
  let x = 0, z = 0, yaw = r() * 6, speed = 10;
  for (let i = 0; i < count; i += 1) {
    yaw += (r() - 0.5) * 0.5; speed = Math.max(-5, Math.min(90, speed + (r() - 0.4) * 5));
    const dt = i % 2 ? 1 / 60 : 0.2 * r();
    x += Math.sin(yaw) * speed * dt; z += Math.cos(yaw) * speed * dt;
    const pose: Record<string, unknown> = { x, z, yaw, speed, halfLength: 2.1, height: 1.2, pitch: (r() - 0.5) * 0.06, roll: (r() - 0.5) * 0.08 };
    if (i % 3) pose["y"] = r() * 4;
    if (i % 5 < 3) pose["hood"] = { along: 0.9, up: 0.85, ...(i % 2 ? { noseAlong: 2, noseUp: 0.5 } : {}), ...(i % 7 < 3 ? { crest: i % 7 === 2 ? [] : top } : {}) };
    if (i % 4 === 1) pose["cockpit"] = { along: -0.3, up: 1, side: -0.35 };
    if (i % 4 === 2) pose["dash"] = { along: 0.4, up: 0.95, ...(i % 8 === 2 ? { side: 0.2 } : {}) };
    if (i % 6 === 0) pose["bonnet"] = 0.2 + r() * 0.2;
    if (i % 3 === 0) pose["lens"] = { widen: r() * 0.2, kick: 1 + r() * 0.2, ...(i % 2 ? { aspect: 0.6 + r() } : {}) };
    const m: Record<string, unknown> = { pose, dt };
    if (i % 37 === 36) m["cycle"] = true;
    if (i % 101 === 100) m["reset"] = true;
    if (i % 17 === 16) m["mode"] = modes[Math.floor(r() * 6)];
    out.push(m);
  }
  return out;
};

export function cameraCases(line: (op: string, input: Tokens) => string): string[] {
  const j = (v: unknown): string => s(JSON.stringify(v));
  const out = [line("camera.pure", [u(1), u(400)]), line("camera.world", [j(WORLD), u(2), u(400)]), line("camera.world", [j({ boxes: [{ c: [0, 2, 0], h: [1, 2, 1] }] }), u(3), u(100)]), line("camera.world", [j({}), u(4), u(10)]), line("camera.frame-view", [u(5), u(400)])];
  const all = ["orbit", "chase", "first", "frame", "rail", "fixed"];
  const rail = { keys: [{ at: 0, eye: [0, 3, -6] }, { at: 1, eye: [4, 2, -2], target: [0, 1, 0], fov: 0.9 }, { at: 2.5, eye: [5, 4, 3], fov: 1.1 }, { at: 3, eye: [-3, 2, 4], target: [1, 1, 1] }] };
  const shapes: Array<[number, object, unknown]> = [
    [10, {}, WORLD],
    [11, { width: 64, height: 32, fovKick: 0.2, kickSpeeds: [4, 10], blend: 0.5, hideWithin: 0.5, shake: { max: 0.1, decay: 0.8 }, orbit: { shoulder: 0.4, recenter: 0.3 }, chase: { distance: 4, unblock: 2 }, first: { eyeHeight: 0.7 }, frame: { spin: 1, pixels: 20, rate: 0 }, rail, fixed: { eye: [1, 4, -5] } }, WORLD],
    [12, { mode: "chase", fov: 0.9, frame: { fill: 0.5, front: 1.2, collide: false }, rail: { ...rail, loop: false, speed: 1.5 }, fixed: { eye: [1, 4, -5], target: [0, 0, 0], fov: 1 } }, { boxes: WORLD.boxes!.slice(0, 2) }],
    [13, { mode: "frame", frame: { front: [1, 0, 0.3] }, rail: { ...rail, period: 5 }, fixed: { keys: rail.keys.slice(0, 2), loop: false } }, { floorY: 0 }],
  ];
  for (const [seed, options, world] of shapes) {
    const script = moves(seed, 900, all);
    out.push(line("camera.run", [j(options), j(world), j(script), u(0)]), line("camera.run", [j(options), j(world), j(script), u(137)]), line("camera.run", [j(options), j(world), j(script), u(450)]));
  }
  for (const mode of all) {
    const o = { rail, fixed: { eye: [1, 4, -5] } };
    const l = line("camera.alone", [s(mode), j(o), j(WORLD), j(moves(20, 300, []).map(({ to: _t, blend: _b, shake: _s, thud: _h, target: _g, ...m }) => m))]);
    const [a, b] = l.split(" = ")[1]!.split(" ");
    if (a !== b) throw new Error(`camera.alone: ${mode} alone is not ${mode} in the camera`);
    out.push(l);
  }
  out.push(line("camera.subject", [j({ pos: [1, 2, 3], vel: [4, 5, 6], facing: 0.5, mode: "wall", wall: [1, 0, 0] })]), line("camera.subject", [j({ pos: [1, 2, 3], vel: [4, 5, 6], facing: 0.5, mode: "air", wall: [1, 0, 0] })]));
  for (const [seed, o, n] of [[30, {}, 700], [31, { mode: "dash", fov: 0.9, speedFov: 0.1, follow: 2, cycle: ["dash", "hood", "bumper"] }, 700], [32, { mode: "hood" }, 400]] as const)
    for (const at of [0, Math.floor(n / 2)]) out.push(line("camera.car", [j(o), j(carScript(seed, n)), u(at)]));
  out.push(line("camera.crest", [u(40), u(60), u(7)]), line("camera.crest", [u(41), u(200), u(1)]));
  out.push(line("camera.mirror", [d(1), d(2), d(3), d(0.7)]));
  return out;
}
