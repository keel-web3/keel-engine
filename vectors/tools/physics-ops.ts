// The TypeScript side of packages/physics: what native/keel/test/vectors/physics_ops.cpp is held to. A run hashes every step: the
// pose and mode as the package's golden trace does, and each event's payload as well.

import { createHash } from "node:crypto";
import { boxDistance, createCharacter, nearestOnRail, slopeOf, solidDistance, wedgeDistance, wedgeSection } from "../../packages/physics/src/index.ts";
import type { BodyInput, Character, Rail, Solid } from "../../packages/physics/src/index.ts";
import { dcos, dsin, cameraBasis, frontOf, localToWorld, moveFromView, rightOf, worldToLocal, wrapAngle, yawOf, yawTo } from "../../packages/core/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { s, sOf, uOf, type Op } from "./tokens.ts";

type Drive = (body: Character, i: number) => BodyInput;

function coursePilot(body: Character, i: number): BodyInput {
  const [x, , z] = body.pos;
  let move: [number, number] = [0, 1];
  let jump = false;
  if (z > 11 && z < 15) move = [-0.55, 1];
  if (z > 13.2 && z < 14 && body.mode === "ground") jump = true;
  if (body.mode === "wall" && body.wallTime > 0.5 && x < 0) jump = true;
  if (body.mode === "wall" && body.wallTime > 0.55 && x > 0) jump = true;
  if (z > 15 && z < 33 && body.mode === "air") move = [Math.sign(body.vel[0]) * 0.8, 1];
  if (z > 36 && z < 40 && body.mode === "ground") { move = [-x * 0.6, 1]; jump = z > 39.2; }
  if (z > 40 && z < 58 && body.mode === "air") move = [-x * 0.6, 1];
  if (z > 66.5 && z < 68 && body.mode === "ground") jump = true;
  if (z > 72 && z < 73 && body.mode === "ground") jump = true;
  if (z > 77 && z < 78 && body.mode === "ground") jump = true;
  if (z > 86) move = [0, 0];
  return { move, jump, hold: !(i % 97 < 6) };
}
function wander(seed: number): () => BodyInput {
  let st = seed >>> 0;
  const r = (): number => { st = (Math.imul(st, 1664525) + 1013904223) >>> 0; return st / 2 ** 32; };
  let a = r() * Math.PI * 2, hold = 0;
  return () => {
    a += (r() - 0.5) * 0.35;
    const jump = r() < 0.02;
    if (jump) hold = Math.floor(r() * 40);
    hold = Math.max(0, hold - 1);
    return { move: r() < 0.05 ? [0, 0] : [dsin(a), dcos(a)], jump, hold: hold > 0 };
  };
}

const run = ([world, drive, seed, steps, tuning]: string[]): string[] => {
  const w = JSON.parse(sOf(world!)), body = createCharacter({ ...w, tuning: JSON.parse(sOf(tuning!)) }), h = createHash("sha256"), buf = new Float64Array(7);
  const walk = wander(uOf(seed!)), DT = 1 / 120;
  const choose: Drive = sOf(drive!) === "course" ? coursePilot : sOf(drive!) === "wander" ? () => walk() : (_b, i) => ({ move: [0, i < 300 ? 1 : 0], jump: false, hold: false });
  for (let i = 0; i < uOf(steps!); i += 1) {
    body.step(DT, choose(body, i));
    buf.set([...body.pos, ...body.vel, body.facing]);
    h.update(Buffer.from(buf.buffer)).update(body.mode);
    for (const e of body.events) {
      h.update(e.type).update(Buffer.from(new Float64Array(e.at).buffer));
      const p = e as { speed?: number; n?: number[]; tan?: number[] };
      h.update(Buffer.from(new Float64Array([p.speed ?? 0, ...(p.n ?? p.tan ?? [0, 0, 0])]).buffer));
    }
  }
  const state = new Float64Array([...body.pos, ...body.vel, body.facing, body.time, body.wallTime, body.railDir, body.coyote, body.buffer, body.sinking, ...body.checkpoint, ...(body.wall ?? [9, 9, 9]), ...(body.wallFace ?? [9, 9, 9]), ...(body.slope ?? [9, 9, 9]), body.rail ?? -1]);
  return [s(h.digest("hex")), s(body.mode), sha(state)];
};

const c = (r: () => number): number => (r() - 0.5) * 8;
const size = (r: () => number): [number, number, number] => [0.1 + r() * 3, 0.1 + r() * 3, 0.1 + r() * 3];
const point = (r: () => number): [number, number, number] => { const x = c(r), y = c(r), z = c(r); return [x, y, z]; };
const sweep = (seed: string, count: string, at: (r: () => number, out: number[]) => void): string[] => {
  const r = drawer(uOf(seed)), out: number[] = [];
  for (let i = 0; i < uOf(count); i += 1) at(r, out);
  return [sha(new Float64Array(out))];
};
const solidOf = (r: () => number, wedge: boolean): Solid => {
  const cc = point(r), h = size(r), yaw = r() < 0.2 ? 0 : (r() - 0.5) * 7, lo = r() < 0.4 ? 0 : r() * 1.2 - 0.1;
  return wedge ? { kind: "wedge", c: cc, h, yaw, lo } : { c: cc, h, yaw };
};

export const PHYSICS_OPS: Record<string, Op> = {
  "physics.run": run as Op,
  "physics.saved": run as Op,
  "physics.box": ([seed, count]) => sweep(seed!, count!, (r, o) => { const p = point(r), b = solidOf(r, false), x = boxDistance(p, b); o.push(x.d, ...x.n); }),
  "physics.wedge": ([seed, count]) => sweep(seed!, count!, (r, o) => {
    const p = point(r), w = solidOf(r, true), x = wedgeDistance(p, w), y = solidDistance(p, w);
    o.push(x.d, ...x.n, y.d, ...wedgeSection({ h: w.h, lo: (w as { lo: number }).lo }).flat(), slopeOf({ h: w.h, lo: (w as { lo: number }).lo }));
  }),
  "physics.rail": ([seed, count]) => sweep(seed!, count!, (r, o) => {
    const p = point(r), n = Math.floor(r() * 7), rail: Rail = Array.from({ length: n }, () => point(r)), x = nearestOnRail(p, rail);
    if (x) o.push(x.d, x.i, x.t, ...x.q, ...x.tan, x.segLen); else o.push(-1);
  }),
  "physics.frame": ([seed, count]) => sweep(seed!, count!, (r, o) => {
    const a = point(r), b = point(r), yaw = (r() - 0.5) * 20, f = r() * 2 - 1, st = r() * 2 - 1, basis = cameraBasis(a, b);
    o.push(wrapAngle(yaw), ...frontOf(yaw), ...rightOf(yaw), yawOf(a), yawTo(a, b), ...localToWorld(a, yaw, b), ...worldToLocal(a, yaw, b), ...basis.forward, ...basis.right, ...basis.up, ...moveFromView(yaw, f, st));
  }),
};
