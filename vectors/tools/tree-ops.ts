// The TypeScript side of packages/tree-mechanics: what native/keel/test/vectors/tree_ops.cpp is held to. A scene is a tree grown
// from a seed here and there alike, and a script of steps; every step's output goes into one digest.

import { createTreeMechanics, gustAt } from "../../packages/tree-mechanics/src/index.ts";
import type { MechanicsOptions, TreeBreak, TreeForces, TreePose, TreeShape } from "../../packages/tree-mechanics/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, type Op } from "./tokens.ts";

type Grown = { seed: number; trunk: number; limbs: number; twigs: number; leaves?: boolean };
type Entry = { steps?: number; dt?: number; wind?: number; dir?: number; snow?: number; foliage?: number; loads?: Array<{ node: number; mass: number }>; storm?: { gust?: number; seed?: number }; heal?: boolean; frame?: number; at?: number };
type Scene = { tree: Grown; options?: MechanicsOptions; script: Entry[] };

/** A trunk, limbs from each trunk joint, twigs from each limb joint. Plain arithmetic over drawn numbers, so no host maths. */
export function grow(g: Grown): { shape: TreeShape; frame: (age: number) => TreePose } {
  const r = drawer(g.seed);
  const parent: number[] = [], order: number[] = [], bx: number[] = [], by: number[] = [], bz: number[] = [], ex: number[] = [], ey: number[] = [], ez: number[] = [], rad: number[] = [], dead: number[] = [];
  const add = (p: number, o: number, x: number, y: number, z: number, thick: number, gone: number): number => {
    const k = parent.length, fx = p >= 0 ? ex[p]! : 0, fy = p >= 0 ? ey[p]! : 0, fz = p >= 0 ? ez[p]! : 0;
    parent.push(p); order.push(o); bx.push(fx); by.push(fy); bz.push(fz); ex.push(fx + x); ey.push(fy + y); ez.push(fz + z); rad.push(thick); dead.push(gone);
    return k;
  };
  let t = -1;
  for (let i = 0; i < g.trunk; i += 1) {
    const dx = (r() - 0.5) * 0.3, dz = (r() - 0.5) * 0.3;
    t = add(t, 0, dx, 1 + r() * 0.3, dz, 0.3 * (1 - i / (g.trunk + 2)), 0);
    for (let l = 0; l < g.limbs && i > 0; l += 1) {
      const ax = (r() - 0.5) * 2.4, az = (r() - 0.5) * 2.4, up = r() * 0.5, gone = r() < 0.15 ? r() : 0;
      let at = t;
      for (let j = 0; j < 3; j += 1) {
        at = add(at, 1, ax * (1 - j * 0.2), up, az * (1 - j * 0.2), 0.05 * (1 - j * 0.25), gone);
        for (let w = 0; w < g.twigs; w += 1) { const k = add(at, 2, (r() - 0.5) * 0.9, r() * 0.4, (r() - 0.5) * 0.9, 0.009 + r() * 0.006, gone); void k; }
      }
    }
  }
  const n = parent.length, grown = Float32Array.from(parent, () => 0.6 + r() * 0.8), rots = Float32Array.from(parent, () => (r() < 0.1 ? r() * 0.6 : 0));
  const leaves = g.leaves ? { count: n * 2, node: Int32Array.from({ length: n * 2 }, () => Math.floor(r() * (n + 2)) - 1), size: Float32Array.from({ length: n * 2 }, () => 0.5 + r()) } : undefined;
  const shape: TreeShape = { count: n, parent: Int32Array.from(parent), order: Uint8Array.from(order), ...(leaves ? { leaves } : {}) };
  const frame = (age: number): TreePose => {
    const y = 1 + age * 0.05, f32 = (a: number[], by_: number = 1): Float32Array => Float32Array.from(a, (v) => v * by_);
    const fall = new Float32Array(n);
    if (age > 0) for (let k = 3; k < n; k += 11) fall[k] = 0.4;
    return { grow: grown, radius: f32(rad, y), dead: f32(dead), fall, rot: rots, x: f32(ex, y), y: f32(ey, y), z: f32(ez, y), baseX: f32(bx, y), baseY: f32(by, y), baseZ: f32(bz, y) };
  };
  return { shape, frame };
}

const breakText = (b: TreeBreak): string => `${b.node}|${d(b.at)}|${b.cause}|${d(b.radius)}|${b.p.map(d).join(",")}|${b.pieces}`;
const POSE = ["x", "y", "z", "baseX", "baseY", "baseZ", "fall", "rot"] as const;

export const TREE_OPS: Record<string, Op> = {
  "tree.gust": ([e, a]) => [d(gustAt(dOf(e!), dOf(a!)))],
  "tree.scene": ([text]) => {
    const scene = JSON.parse(sOf(text!), (_, v) => (v === "inf" ? Infinity : v)) as Scene;
    const { shape, frame } = grow(scene.tree), m = createTreeMechanics(shape, scene.options);
    const n = shape.count, seen: number[] = [], struck: string[] = [], frames = new Map<number, TreePose>();
    const frameOf = (age: number): TreePose => { if (!frames.has(age)) frames.set(age, frame(age)); return frames.get(age)!; };
    const queries: number[] = [];
    const ask = (): void => {
      for (let k = -1; k <= n; k += 7) queries.push(m.carry(k), m.limbOf(k), m.frequency(k), m.strain(k));
      for (const c of m.capsules(0.012)) queries.push(c.node, c.parent, c.order, ...c.a, ...c.b, c.r, c.carry);
      for (const c of m.capsules()) queries.push(c.node);
      for (const p of m.woodPath(n - 1)) queries.push(...p.p, p.r);
      queries.push(m.woodPath(-1).length, m.woodPath(n).length);
    };
    let elapsed = 0, age = 0;
    ask();
    for (const e of scene.script) {
      if (e.frame !== undefined) age = e.frame;
      if (e.at !== undefined) elapsed = e.at;
      const forces = (): TreeForces => ({ elapsed, dt: e.dt ?? 1 / 60, wind: e.wind ?? 0, ...(e.dir !== undefined ? { dir: e.dir } : {}), ...(e.snow !== undefined ? { snow: e.snow } : {}), ...(e.foliage !== undefined ? { foliage: e.foliage } : {}), ...(e.loads ? { loads: e.loads } : {}) });
      if (e.heal) { m.heal(); ask(); continue; }
      if (e.storm) { for (const b of m.storm(frameOf(age), forces(), e.storm)) struck.push(breakText(b)); ask(); continue; }
      for (let i = 0; i < (e.steps ?? 1); i += 1) {
        const o = m.update(frameOf(age), forces());
        for (const name of POSE) seen.push(...o[name]);
        elapsed += e.dt ?? 1 / 60;
      }
      ask();
    }
    return [s(String(n)), sha(new Float64Array(seen)), sha(new Float64Array(queries)), s(struck.join(";")), s(m.breaks.map(breakText).join(";"))];
  },
};
