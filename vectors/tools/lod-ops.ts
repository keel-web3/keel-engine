// The TypeScript side of packages/lod: what native/keel/test/vectors/lod_ops.cpp is held to.

import { boxDistance, coarsestUnder, createLodSelector, createWorkQueue, facingVisibility, gridTiles, nearestPoint, pickTriangles, pixelError, pixelErrorAt, pixelsPerMetre, rangesOf, termError, viewOf } from "../../packages/lod/src/index.ts";
import type { LodNode, LodPolicy, LodRange, LodStep, LodTerm, LodView, Vec3 } from "../../packages/lod/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, u, uOf, type Op } from "./tokens.ts";

type R = () => number;
const draw3 = (r: R, scale: number): Vec3 => { const a = r(), b = r(), c = r(); return [(a - 0.5) * scale, (b - 0.5) * scale, (c - 0.5) * scale]; };
function viewFrom(r: R): LodView {
  const ortho = r() < 0.3, origin = draw3(r, 400), fy = r() * 2 - 1, k = 1 + r() * 8, tanHalfFov = 0.2 + r(), height = 300 + Math.floor(r() * 900);
  return { kind: ortho ? "ortho" : "persp", origin, forward: [0, fy, 0], k, tanHalfFov, height };
}
function termFrom(r: R): LodTerm {
  const error = r() * 4, kind = r(), facing = kind < 0.25 ? "roof" as const : kind < 0.5 ? "wall" as const : "free" as const;
  return r() < 0.5 ? { error, facing, roofY: (r() - 0.5) * 200 } : { error, facing };
}
function nodeFrom(r: R, i: number): LodNode {
  const lo = draw3(r, 600), a = r(), b = r(), c = r(), hi: Vec3 = [lo[0] + a * 20, lo[1] + b * 20, lo[2] + c * 20];
  const count = Math.floor(r() * 4) + 1, levels: number[] = [], steps: LodStep[] = [];
  let n = 3000 + Math.floor(r() * 9000);
  for (let l = 0; l < count; l += 1) {
    levels.push(n);
    n = Math.floor(n * 0.4);
    if (l + 1 < count) {
      const terms: LodTerm[] = [], many = Math.floor(r() * 3) + 1;
      for (let k = 0; k < many; k += 1) terms.push(termFrom(r));
      steps.push({ terms });
    }
  }
  return { key: `n${i}`, lo, hi, levels, steps };
}
const pushRanges = (out: number[], ranges: readonly LodRange[]): void => { out.push(ranges.length); for (const x of ranges) out.push(x.offset, x.count, x.fade); };
const f64 = (a: number[]): Float64Array => new Float64Array(a);

export const LOD_OPS: Record<string, Op> = {
  "lod.error": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const v = viewFrom(r), n = nodeFrom(r, 0), p = draw3(r, 600);
      out.push(...nearestPoint(p, n.lo, n.hi), boxDistance(p, n.lo, n.hi));
      const w = viewOf(v, n);
      out.push(w.distance, w.down, pixelsPerMetre(v, w.distance));
      const term = termFrom(r);
      out.push(facingVisibility(term.facing, w.down, v.origin[1], term.roofY), termError(v, term, w.distance, w.down));
      const errors: number[] = [];
      for (const step of n.steps) { out.push(pixelError(v, n, step)); errors.push(pixelErrorAt(v, step, w.distance, w.down)); }
      const limit = r() * 8;
      out.push(coarsestUnder(errors, limit));
      const level = Math.floor(r() * 5) - 1, fades = r() < 0.5, to = Math.floor(r() * 5) - 1, t = r() * 1.4 - 0.2;
      const pick = fades ? { level, fading: { to, t } } : { level };
      pushRanges(out, rangesOf(pick, n));
      out.push(pickTriangles(pick, n));
    }
    return [sha(f64(out))];
  },
  "lod.select": ([seed, count, frames, tau, fade, triangles]) => {
    const r = drawer(uOf(seed!)), policy: LodPolicy = { tau: dOf(tau!), fade: dOf(fade!), ...(uOf(triangles!) > 0 ? { triangles: uOf(triangles!) } : {}) };
    const nodes: LodNode[] = [];
    for (let i = 0; i < uOf(count!); i += 1) nodes.push(nodeFrom(r, i));
    const lod = createLodSelector(policy), out: number[] = [], total = uOf(frames!);
    for (let f = 0; f < total; f += 1) {
      const v = viewFrom(r), a = f / total, dt = 0.016 + r() * 0.05, use = r() < 0.1 ? nodes.length >> 1 : nodes.length;
      const picks = lod.select({ ...v, origin: [a * 500 - 250, 30, 40] }, nodes.slice(0, use), dt);
      picks.forEach((p, i) => { out.push(p.level, p.fading?.to ?? -2, p.fading?.t ?? -2, p.distance); pushRanges(out, rangesOf(p, nodes[i]!)); });
      out.push(lod.triangles);
      if (r() < 0.02) lod.reset();
    }
    return [sha(f64(out))];
  },
  "lod.grid": ([seed, count, n]) => {
    const r = drawer(uOf(seed!)), items: { lo: Vec3; hi: Vec3 }[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const lo = draw3(r, 300), a = r(), b = r(), c = r();
      items.push({ lo, hi: [lo[0] + a * 9, lo[1] + b * 9, lo[2] + c * 9] });
    }
    const out: number[] = [];
    for (const t of gridTiles(items, dOf(n!))) out.push(t.cell, ...t.members, ...t.lo, ...t.hi);
    return [sha(f64(out))];
  },
  "lod.queue": ([seed, jobs, blocking]) => {
    const r = drawer(uOf(seed!)), q = createWorkQueue({ blocking: dOf(blocking!), labels: ["one", "two", "three"] });
    let log = "";
    const bind = (key: string) => (): void => {
      log += `${key},`;
      if (key.endsWith("+")) q.add({ key: `${key}x`, stage: 1, cost: 2, run: bind(`${key}x`) });
    };
    for (let i = 0; i < uOf(jobs!); i += 1) {
      const stage = Math.floor(r() * 4), cost = Math.floor(r() * 9) - 1, prioritised = r() < 0.5, priority = Math.floor(r() * 5), plan = r() < 0.2, repeat = r() < 0.1 && i > 0;
      const key = `j${repeat ? i - 1 : i}${plan ? "+" : ""}`;
      q.add({ key, stage, cost, ...(prioritised ? { priority } : {}), run: bind(key) });
    }
    const out: number[] = [];
    for (let guard = 0; guard < 1000 && q.pending > 0; guard += 1) {
      out.push(q.stage, q.ready ? 1 : 0, q.progress, q.pending);
      log += `${q.label};`;
      out.push(q.run(Math.floor(r() * 12)));
    }
    out.push(q.stage, q.ready ? 1 : 0, q.progress);
    return [sha(f64(out)), s(log)];
  },
};

export const lodCases = (line: (op: string, input: string[]) => string): string[] => [
  line("lod.error", [u(1), u(4000)]),
  ...[[2, 60, 300, 1, 0.25, 0], [3, 60, 300, 2, 0, 0], [4, 40, 200, 1, 0.25, 30000], [5, 80, 200, 0.5, 0.1, 9000]].map(([seed, count, frames, tau, fade, tris]) => line("lod.select", [u(seed!), u(count!), u(frames!), d(tau!), d(fade!), u(tris!)])),
  line("lod.grid", [u(6), u(0), d(4)]), line("lod.grid", [u(7), u(500), d(4)]), line("lod.grid", [u(8), u(1), d(0.5)]), line("lod.grid", [u(9), u(300), d(7.9)]),
  line("lod.queue", [u(10), u(120), d(Infinity)]), line("lod.queue", [u(11), u(120), d(1)]), line("lod.queue", [u(12), u(40), d(-1)]),
];
