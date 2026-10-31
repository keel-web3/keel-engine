// The TypeScript side of packages/road: what native/keel/test/vectors/road_ops.cpp is held to.

import { boundsOf, fieldWindowSteps, locate, loopGraph, nearsItself, pathPolyline, pathThrough, pointAt, roadField, roadGraph, straight, tightest, wrapAngle } from "../../packages/road/src/index.ts";
import type { EdgeSpec, FieldWindow, Path, RoadClass, RoadGraph } from "../../packages/road/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

type Line = { xs: number[]; zs: number[]; closed?: boolean; per?: number; smooth?: number };
type Spec = { nodes: Array<{ id: number; x: number; z: number }>; edges: Array<{ a: number; b: number; cls: RoadClass; path: Line; half?: number; lanes?: number; oneWay?: boolean; bridge?: boolean }> };

const pathOf = (l: Line): Path => pathThrough(l.xs, l.zs, { ...(l.closed ? { closed: true } : {}), ...(l.per ? { per: l.per } : {}), ...(l.smooth !== undefined ? { smooth: l.smooth } : {}) });
function graphOf(text: string): RoadGraph {
  const g = JSON.parse(sOf(text)) as Spec;
  // (A loop of one road goes through loopGraph, as a circuit does.)
  if (g.edges.length === 1 && g.edges[0]!.path.closed) return loopGraph(pathOf(g.edges[0]!.path), g.edges[0]!.cls, g.edges[0]!.half);
  const edges: EdgeSpec[] = g.edges.map((e) => ({ a: e.a, b: e.b, cls: e.cls, path: pathOf(e.path), ...(e.half !== undefined ? { half: e.half } : {}), ...(e.lanes !== undefined ? { lanes: e.lanes } : {}), ...(e.oneWay ? { oneWay: true } : {}), ...(e.bridge ? { bridge: true } : {}) }));
  return roadGraph(g.nodes, edges);
}
const f64 = (a: readonly number[]): Float64Array => new Float64Array(a);

export const ROAD_OPS: Record<string, Op> = {
  "road.path": ([line, seed, count]) => {
    const p = pathOf(JSON.parse(sOf(line!)) as Line), r = drawer(uOf(seed!)), out: number[] = [], [x0, z0, x1, z1] = boundsOf(p);
    for (let i = 0; i < uOf(count!); i += 1) {
      const x = x0 + (x1 - x0) * (r() * 1.4 - 0.2), z = z0 + (z1 - z0) * (r() * 1.4 - 0.2), hint = r() < 0.5 ? -1 : Math.floor(r() * p.length), a = locate(p, x, z, hint);
      const s0 = (r() - 0.25) * p.length * 2, off = (r() - 0.5) * 8, q = pointAt(p, s0, off);
      out.push(a.s, a.d, a.i, q.x, q.z, q.yaw, q.curve, wrapAngle(s0));
    }
    const line2 = straight(x0, z0, x1, z1);
    return [u(p.length), sha(p.x), sha(p.z), sha(p.yaw), sha(p.curve), sha(f64(out)), sha(pathPolyline(p, 7)), sha(pathPolyline(p, 5, !p.closed)), sha(f64([x0, z0, x1, z1])), u(nearsItself(p, 6) ? 1 : 0), u(nearsItself(p, 40, 20, 3) ? 1 : 0), d(tightest(p)), sha(line2.yaw), sha(line2.curve)];
  },
  "road.graph": ([text]) => {
    const g = graphOf(text!);
    return [s(g.at.map((a) => a.join(",")).join(";")), sha(f64(g.bounds as number[])), s(g.edges.map((e) => `${e.id}|${e.a}|${e.b}|${e.cls}|${d(e.half)}|${e.lanes}|${e.oneWay ? 1 : 0}|${e.bridge ? 1 : 0}`).join(";"))];
  },
  // The name rule, worked out again here.
  "road.parts": ([text]) => {
    const seen: Record<string, number> = {};
    return graphOf(text!).edges.map((e) => { const n = seen[e.cls] ?? 0; seen[e.cls] = n + 1; return s(`${e.cls}[${n}]|${e.bridge ? "bridge" : "road"}|${e.id}|${e.a}|${e.b}|${e.path.length}`); });
  },
  "road.chunks": ([text, list]) => {
    const f = roadField(graphOf(text!));
    return sOf(list!).split(";").flatMap((pair) => { const [cx, cz] = pair.split(",").map(Number), c = f.chunk(cx!, cz!); return [sha(c.data), sha(new Uint8Array(c.edge.buffer))]; });
  },
  "road.at": ([text, seed, count]) => {
    const g = graphOf(text!), f = roadField(g), r = drawer(uOf(seed!)), out: number[] = [], [x0, z0, x1, z1] = g.bounds;
    for (let i = 0; i < uOf(count!); i += 1) {
      const a = f.at(x0 + (x1 - x0) * (r() * 1.4 - 0.2), z0 + (z1 - z0) * (r() * 1.4 - 0.2));
      if (a) out.push(a.edge, a.d, a.s, a.half, a.curve, a.junction ? 1 : 0); else out.push(-9);
    }
    return [sha(f64(out))];
  },
  "road.window": ([text, x0, z0, w, h, tpm, reach]) => {
    const steps = fieldWindowSteps(graphOf(text!), dOf(x0!), dOf(z0!), uOf(w!), uOf(h!), dOf(tpm!), dOf(reach!)), seen: number[] = [];
    for (;;) {
      const r = steps.next();
      if (r.done) { const v = r.value as FieldWindow; return [sha(f64(seen)), sha(v.data), sha(new Uint8Array(v.edge.buffer))]; }
      seen.push(r.value);
    }
  },
};
