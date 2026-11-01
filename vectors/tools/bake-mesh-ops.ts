// The TypeScript side of bake's mesh detail: what native/keel/test/vectors/bake_mesh_ops.cpp is held to.

import { capsuleShaderMesh, capsuleSurfaceError, cardsMesh, cloudLobe, coarseLayerMesh, createMeshPool, layeredMesh, layeredMeshSteps, lookMesh, lookMeshSteps, meshDetailReport, meshMatrix, mergeMeshes, mulMatrix, poseMatrices, prefixMesh, prepareMeshDetail, prepareShaderMeshDetail, solidLodSteps, solidSize, worldError } from "../../packages/bake/src/index.ts";
import { capsuleReferenceError } from "../../packages/bake/src/capsule-shader-mesh.ts";
import type { BakeWorld, LookMesh, LookMeshOptions } from "../../packages/bake/src/index.ts";
import { createHash } from "node:crypto";
import { drawer, sha } from "./maths-ops.ts";
import { dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

const f64 = (a: ArrayLike<number>): Float64Array => Float64Array.from(a as number[]);
const int = (r: () => number, n: number): number => Math.floor(r() * n);
const hex = (a: ArrayBufferView): string => sOf(sha(a));
const text = (t: string): string => s(createHash("sha256").update(t).digest("hex"));

/** A random world; bake_mesh_ops.cpp draws the same one. */
export function drawWorld(r: () => number, boxes: number, wedges: number, capsules: number, far = 8): Required<BakeWorld> {
  const box = (wedge: boolean) => {
    const c = [r() * far * 2 - far, r() * far, r() * far * 2 - far], h = [0.1 + r() * 3, 0.1 + r() * 3, 0.1 + r() * 3], yaw = r() < 0.3 ? 0 : r() * 6.3 - 3.1, mat = int(r, 8), lo = r() < 0.5 ? 0 : r() * 0.5, griddy = r() < 0.3, bay = 1 + r() * 3, storey = 2 + r() * 2, tip = r() < 0.4, t0 = -r(), t1 = r();
    return { c, h, yaw, mat, lo, ...(griddy && !wedge ? { grid: [bay, storey, 0, 0] as never } : {}), ...(wedge && tip ? { top: [t0, t1] as [number, number] } : {}) };
  };
  const B = Array.from({ length: boxes }, () => box(false)), W = Array.from({ length: wedges }, () => box(true));
  const C = Array.from({ length: capsules }, () => {
    const a = [r() * far * 2 - far, r() * far, r() * far * 2 - far], same = r() < 0.15, b = same ? a : [a[0]! + r() * 2 - 1, a[1]! + r() * 2 - 1, a[2]! + r() * 2 - 1], rr = 0.02 + r() * 0.6, mat = int(r, 8);
    return { a, b, r: rr, mat };
  });
  return { boxes: B, wedges: W, capsules: C } as never;
}
const digest = (m: LookMesh): string => {
  const c = m.capsuleShader, d = m.shaderDetail, parts = [hex(m.positions), hex(m.normals), hex(m.attrs), hex(m.bodies), hex(m.indices), m.facade ? hex(m.facade) : "-"];
  parts.push(c ? [hex(c.a), hex(c.b), hex(f64(c.bounds)), String(c.capsules)].join("/") : "-");
  parts.push(d ? [digest(d.mesh), hex(f64([d.error, d.maxPixels]))].join("/") : "-");
  return parts.join(" ");
};
const optionsOf = (around: string, rings: string, chord: string, lod: string): LookMeshOptions => {
  const c = dOf(chord);
  return { around: uOf(around), rings: uOf(rings), ...(c !== 0 ? { chordError: c } : {}), shaderLod: uOf(lod) !== 0 };
};
const counts = ([seed, b, w, c]: string[]) => drawWorld(drawer(uOf(seed!)), uOf(b!), uOf(w!), uOf(c!));
const runsOf = (seed: string, n: string): BakeWorld[] => { const r = drawer(uOf(seed)); return Array.from({ length: uOf(n) }, () => drawWorld(r, 1 + int(r, 6), int(r, 3), int(r, 24))); };
const drive = <T>(g: Generator<void, T, void>): { steps: number; value: T } => { let steps = 0; for (;;) { const n = g.next(); if (n.done) return { steps, value: n.value }; steps += 1; } };
const report = (m: LookMesh): number[] => { const x = meshDetailReport(m), c = x.full, d = x.shader; return [c.triangles, c.vertices, c.geometryBytes, ...(d ? [d.candidate.triangles, d.candidate.vertices, d.candidate.geometryBytes, d.triangleSaving, d.localError, d.maxPixels, d.capsules] : [])]; };

export const BAKE_MESH_OPS: Record<string, Op> = {
  "bake.host.mesh.look": ([seed, b, w, c, around, rings, chord, lod]) => [text(digest(lookMesh(counts([seed!, b!, w!, c!]), optionsOf(around!, rings!, chord!, lod!))))],
  "bake.host.mesh.steps": ([seed, b, w, c, around, rings, chord, lod]) => {
    const o = optionsOf(around!, rings!, chord!, lod!), world = counts([seed!, b!, w!, c!]), { steps, value } = drive(lookMeshSteps(world, o));
    return [u(steps), text(digest(value)), u(digest(value) === digest(lookMesh(world, o)) ? 1 : 0)];
  },
  "bake.host.mesh.merge": ([seed, n]) => { const r = runsOf(seed!, n!).map((w) => lookMesh(w, { shaderLod: false })); return [text(digest(mergeMeshes(r)))]; },
  "bake.host.mesh.merge-refuses": ([seed]) => {
    const m = lookMesh(counts([seed!, u(1), u(0), u(4)]), { shaderLod: false });
    const c = capsuleShaderMesh(drawWorld(drawer(uOf(seed!)), 0, 0, 4), 1);
    let thrown = "none";
    try { mergeMeshes([m, c]); } catch (e) { thrown = (e as Error).message; }
    return [s(thrown)];
  },
  "bake.host.mesh.matrix": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const x = r() * 20 - 10, y = r() * 20 - 10, z = r() * 20 - 10, yaw = r() < 0.3 ? 0 : r() * 13 - 6.5, pitch = r() < 0.3 ? 0 : r() * 13 - 6.5, roll = r() < 0.3 ? 0 : r() * 13 - 6.5, scale = 0.1 + r() * 3;
      const a = meshMatrix({ x, y, z, yaw, pitch, roll, scale }), b = meshMatrix({ x: y, y: z, z: x, yaw: pitch, pitch: roll, roll: yaw });
      out.push(...a, ...mulMatrix(a, b));
    }
    return [sha(f64(out))];
  },
  "bake.host.mesh.pose": ([seed, b, w, c]) => {
    const r = drawer(uOf(seed!)), rest = drawWorld(r, uOf(b!), uOf(w!), uOf(c!)), posed = drawWorld(r, uOf(b!), uOf(w!) > 1 ? uOf(w!) - 1 : 0, uOf(c!));
    return [sha(poseMatrices(rest, posed))];
  },
  "bake.host.mesh.capsule-error": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const scale = 10 ** int(r, 7) * 0.001, v = () => (r() * 2 - 1) * scale, a = [v(), v(), v()], b = [v(), v(), v()], rr = r() * scale, around = 4 + int(r, 30), rings = 1 + int(r, 6);
      out.push(capsuleSurfaceError(rr, around, rings), capsuleReferenceError({ a, b, r: rr, mat: 0 } as never, around, rings));
    }
    out.push(capsuleSurfaceError(-1), capsuleSurfaceError(1, 3), capsuleSurfaceError(1, 12, 0), capsuleSurfaceError(0));
    return [sha(f64(out))];
  },
  "bake.host.mesh.capsule-shader": ([seed, b, w, c, around, rings, error]) => {
    const o = { around: uOf(around!), rings: uOf(rings!) };
    return [text(digest(capsuleShaderMesh(counts([seed!, b!, w!, c!]), dOf(error!), o)))];
  },
  "bake.host.mesh.layered": ([seed, n, keep]) => {
    const runs = runsOf(seed!, n!), m = layeredMesh(runs), o = { around: 16, rings: 4 }, big = layeredMesh(runs, o), coarse = coarseLayerMesh(runs);
    const g = drive(layeredMeshSteps(runs));
    const list = (x: typeof m) => x.layers.map((l) => `${l.indices}:${l.vertices}`).join(",");
    return [text(digest(m)), s(list(m)), text(digest(big)), text(digest(coarse)), s(list(coarse)), text(digest(prefixMesh(m, uOf(keep!)))), text(digest(prefixMesh(m, 0))), u(g.steps), text(digest(g.value)), s(list(g.value))];
  },
  "bake.host.mesh.solids": ([seed, n]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(n!); i += 1) { const w = drawWorld(r, 1 + int(r, 5), int(r, 3), int(r, 5)); out.push(worldError(w), solidSize(w.boxes![0]!)); if (w.capsules![0]) out.push(solidSize(w.capsules![0])); }
    out.push(worldError({}));
    return [sha(f64(out))];
  },
  "bake.host.mesh.solid-lod": ([seed, plans, layer]) => {
    const r = drawer(uOf(seed!)), P: { solids: unknown[] }[] = [];
    for (let i = 0; i < uOf(plans!); i += 1) {
      const solids: unknown[] = [], w = drawWorld(r, 3 + int(r, 30), 0, 3 + int(r, 10), 3);
      for (const b of w.boxes!) { const lod = int(r, 4), l = int(r, 2), up = r() * 12; solids.push({ lod, layer: l, box: { ...b, c: [b.c[0]!, (b.c[1] as number) + up, b.c[2]!] } }); }
      for (const c of w.capsules!) { const lod = int(r, 4), l = int(r, 2), up = r() * 12; solids.push({ lod, layer: l, capsule: { ...c, a: [c.a[0]!, (c.a[1] as number) + up, c.a[2]!] } }); }
      P.push({ solids });
    }
    const out: number[] = [];
    for (const st of solidLodSteps(P as never, uOf(layer!))) for (const t of st.terms) out.push(t.error, t.facing ? 1 : 0, t.roofY ?? 0);
    return [sha(f64(out))];
  },
  "bake.host.mesh.prepare": ([seed, b, w, c, chord]) => {
    const world = counts([seed!, b!, w!, c!]), held = new Map<string, LookMesh>(), calls: string[] = [];
    let worlds = 0;
    const hold = (key: string, make: () => LookMesh): string => { calls.push(key); if (!held.has(key)) held.set(key, make()); return key; };
    const make = () => { worlds += 1; return world; };
    const d = prepareShaderMeshDetail("thing", make, hold, dOf(chord!)), first = worlds;
    worlds = 0;
    const e = prepareMeshDetail("thing", make, hold, dOf(chord!));
    const list = [...held.entries()].map(([k, v]) => `${k} ${digest(v)}`).join("|");
    return [s(calls.join(",")), s(d.mesh), s(d.lod.mesh), sha(f64([d.lod.error, d.lod.shader!.error, d.lod.shader!.maxPixels, first, worlds])), s(d.lod.shader!.mesh), s(e.lod.mesh), text(list)];
  },
  "bake.host.mesh.report": ([seed, b, w, c]) => {
    const m = lookMesh(counts([seed!, b!, w!, c!]), { around: 16, rings: 4 });
    return [sha(f64(report(m))), u(m.shaderDetail ? 1 : 0)];
  },
  "bake.host.mesh.pool": ([seed]) => {
    const log: string[] = [], pool = createMeshPool((k, m) => log.push(`${k}:${m ? 1 : 0}`)), world = counts([seed!, u(2), u(1), u(12)]);
    let makes = 0;
    const make = () => { makes += 1; return lookMesh(world, { around: 16, rings: 4 }); };
    const stat = () => { const x = pool.stats; return [x.meshes, x.references, x.preparedGeometryBytes, x.shaderCandidates]; };
    pool.acquire("a", make); pool.acquire("a", make); pool.acquire("b", () => lookMesh(world, { shaderLod: false }));
    const one = stat();
    pool.release("a");
    const two = stat();
    pool.release("a");
    const three = stat();
    let thrown = "none";
    try { pool.release("a"); } catch (e) { thrown = (e as Error).message; }
    pool.clear();
    return [sha(f64([...one, ...two, ...three, ...stat(), makes])), s(log.join(",")), s(thrown)];
  },
  "bake.host.mesh.cards": ([seed, count, cards]) => {
    const r = drawer(uOf(seed!)), kinds = ["grass", "bush", "leafy", "reed"] as const, spots = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const x = r() * 200 - 100, y = r() * 5, z = r() * 200 - 100, height = 0.2 + r() * 2, width = r() < 0.5 ? undefined : r() * 2, yaw = r() < 0.5 ? undefined : r() * 6, slot = r() < 0.5 ? undefined : int(r, 8), kind = r() < 0.5 ? undefined : kinds[int(r, 4)], seedish = r() < 0.5 ? undefined : r() * 2000 - 100;
      spots.push({ x, y, z, height, ...(width !== undefined ? { width } : {}), ...(yaw !== undefined ? { yaw } : {}), ...(slot !== undefined ? { slot } : {}), ...(kind ? { kind } : {}), ...(seedish !== undefined ? { seed: seedish } : {}) });
    }
    const n = uOf(cards!) as 2 | 3;
    return [text(digest(cardsMesh(spots, { cards: n, slot: 3, kind: "reed", round: 0.4 }))), text(digest(cardsMesh(spots)))];
  },
  "bake.host.mesh.cloud": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const x = r() * 20, y = r() * 20, z = r() * 20, radius = 0.5 + r() * 4, height = 0.5 + r() * 3, top = int(r, 8), under = int(r, 8), turn = r() * 6, squash = 0.5 + r();
      cloudLobe(x, y, z, radius, height, top, under, (p, n, slot) => out.push(...p, ...n, slot), turn, squash);
    }
    cloudLobe(0, 0, 0, 1, 1, 1, 2, (p, n, slot) => out.push(...p, ...n, slot));
    return [sha(f64(out))];
  },
};
