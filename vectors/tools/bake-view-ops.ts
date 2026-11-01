// The TypeScript side of bake's views, culling and detail maths: what native/keel/test/vectors/bake_view_ops.cpp is held to.

import { dcos, dsin } from "../../packages/core/src/index.ts";
import { FILTERS, FILTER_OFF, axesOf, boundsOf, boxCorners, createGrid, defaultMeshSun, filterUniforms, frustumOf, fxDropped, fxIndex, orthoDepthRange, packFx, pixelView, projectionOf, shotOfView, unpackFx, visible, shadowView } from "../../packages/bake/src/index.ts";
import type { Projection, Shot } from "../../packages/bake/src/index.ts";
import { partBounds, posedBounds, transformedBounds } from "../../packages/bake/src/draw-bounds.ts";
import { projectedMeshError } from "../../packages/bake/src/mesh-lod.ts";
import { screenBounds } from "../../packages/bake/src/screen-bounds.ts";
import { shaderLodEligible, shaderLodFootprintEligible } from "../../packages/bake/src/shader-lod.ts";
import { shadowMeshError } from "../../packages/bake/src/shadow-mesh-lod.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op } from "./tokens.ts";

type R = () => number;
type T3 = [number, number, number];
const f64 = (a: ArrayLike<number>): Float64Array => Float64Array.from(a as number[]);
const v3 = (r: R, k: number): T3 => { const a = (r() - 0.5) * k, b = (r() - 0.5) * k, c = (r() - 0.5) * k; return [a, b, c]; };

function shotOf(r: R): Shot {
  if (r() < 0.5) { const center = v3(r, 40), yaw = r() * 7, pitch = 0.1 + r() * 1.3, k = 1 + r() * 40; return { kind: "ortho", center, yaw, pitch, k }; }
  const eye = v3(r, 40), target = r() < 0.05 ? eye : (r() < 0.1 ? [eye[0], eye[1] - 5, eye[2]] as T3 : v3(r, 40)), fov = 0.3 + r() * 1.8;
  return { kind: "persp", eye, target, fov };
}
function projectionFrom(r: R): Projection {
  const shot = shotOf(r), w = 64 + Math.floor(r() * 1000), h = 64 + Math.floor(r() * 800), far = 30 + r() * 400, pick = r();
  if (pick < 0.3) return projectionOf(shot, w, h);
  if (pick < 0.6) return projectionOf(shot, w, h, far);
  const focal = 1 + r() * 20, near = 0.1 + r(), hw = 200 + r() * 300;
  return projectionOf(shot, w, h, far, pick < 0.8 ? focal : undefined, pick < 0.9 ? { near, far: hw } : { far: hw });
}
function model(r: R): number[] {
  const pick = r(), s0 = 0.2 + r() * 3, a = r() * 7, t = v3(r, 30);
  const c = dcos(a), n = dsin(a), m = [c * s0, 0, -n * s0, 0, 0, s0, 0, 0, n * s0, 0, c * s0, 0, t[0], t[1], t[2], 1];
  if (pick < 0.3) return m;
  if (pick < 0.5) { m[5] = m[5]! * (1 + (r() - 0.5) * 1e-6); return m; }
  if (pick < 0.65) { m[0] = -m[0]!; m[2] = -m[2]!; return m; }
  if (pick < 0.8) { m[4] = m[4]! + r() * 0.4; m[9] = m[9]! * (1 + r()); return m; }
  return Array.from({ length: 16 }, (_, i) => (i === 15 ? 1 : i === 3 || i === 7 || i === 11 ? 0 : (r() - 0.5) * 6));
}
const box = (r: R): { lo: T3; hi: T3 } => { const c = v3(r, 6), a = r() * 2, b = r() * 2, e = r() * 2; return { lo: [c[0] - a, c[1] - b, c[2] - e], hi: [c[0] + a, c[1] + b, c[2] + e] }; };
const nums = (p: Projection): number[] => [...p.origin, ...p.right, ...p.up, ...p.forward, ...p.clip, p.depthRange, p.clipNear ?? -1, p.clipFar ?? -1, p.k, p.tanHalfFov, p.width, p.height];

export const BAKE_VIEW_OPS: Record<string, Op> = {
  "view.pixel": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const center = v3(r, 50), yaw = r() * 7, pitch = r() < 0.05 ? 0 : r() * 1.5, pixelsPerMetre = 1 + r() * 60, width = 32 + Math.floor(r() * 900), height = 32 + Math.floor(r() * 700);
      const v = pixelView({ center, yaw, pitch, pixelsPerMetre, width, height }), p = v3(r, 80), px = r() * width, py = r() * height, pad = r() * 4;
      out.push(...v.axes.right, ...v.axes.up, ...v.axes.forward, ...v.project(p), ...v.ground(px, py), ...v.groundRect(pad), orthoDepthRange(v, r() * 200), orthoDepthRange(v, -1, 5));
      out.push(...nums(projectionOf(shotOfView(v), width, height)));
    }
    return [sha(f64(out))];
  },
  "bake.host.projection": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const p = projectionFrom(r), q = v3(r, 80), yaw = r() * 7, a = axesOf({ kind: "ortho", center: [0, 0, 0], yaw, pitch: r() } as never);
      out.push(...nums(p), ...p.project(q), ...p.anchorPixel(q), ...defaultMeshSun(p), ...defaultMeshSun(p, yaw), ...a.right, ...a.up, ...a.forward);
    }
    return [sha(f64(out))];
  },
  "bake.host.cull": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const p = projectionFrom(r), planes = frustumOf(p), items: Array<{ lo: T3; hi: T3; m: number[] }> = [];
      out.push(...planes);
      for (let k = 0; k < 6; k += 1) {
        const b = box(r), m = model(r), pad = r() * 3, c = new Float32Array(24);
        out.push(...boxCorners(b.lo, b.hi, m, c), visible(planes, b.lo, b.hi, m, pad) ? 1 : 0, visible(planes, b.lo, b.hi, m) ? 1 : 0, ...screenBounds(p, b.lo, b.hi, m), ...screenBounds(p, b.lo, b.hi, m, pad));
        out.push(...transformedBounds([...b.lo, ...b.hi] as never, m));
        items.push({ ...b, m });
      }
      out.push(...boundsOf(items), ...boundsOf([]));
    }
    return [sha(f64(out))];
  },
  "view.parts": ([seed, count]) => {
    const r = drawer(uOf(seed!)), n = uOf(count!), positions = new Float32Array(n * 3), attrs = new Float32Array(n * 4), parts = 7, matrices = new Float32Array(parts * 16);
    for (let v = 0; v < n; v += 1) {
      const a = v3(r, 8); positions[v * 3] = a[0]; positions[v * 3 + 1] = a[1]; positions[v * 3 + 2] = a[2];
      attrs[v * 4 + 3] = Math.floor(r() * parts);
    }
    for (let p = 0; p < parts; p += 1) matrices.set(model(r), p * 16);
    const b = partBounds({ positions, attrs } as never);
    return [sha(f64([...b].flatMap(([id, x]) => [id, ...x]))), sha(f64(posedBounds(b, matrices)))];
  },
  "bake.host.lod": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const p = projectionFrom(r), b = box(r), m = model(r), pick = r(), error = pick < 0.05 ? -1 : pick < 0.1 ? Infinity : r() * r() * 0.4, maxPx = pick > 0.9 ? 2 + r() * 8 : 24;
      out.push(projectedMeshError(p, b.lo, b.hi, m, error), shaderLodFootprintEligible(p, b.lo, b.hi, m) ? 1 : 0, shaderLodFootprintEligible(p, b.lo, b.hi, m, maxPx) ? 1 : 0, shaderLodEligible(p, b.lo, b.hi, m, error) ? 1 : 0, shaderLodEligible(p, b.lo, b.hi, m, error, maxPx) ? 1 : 0);
      const light = model(r), size = pick > 0.95 ? -1 : 256 + r() * 2000, e = shadowMeshError(light, m, b.lo, b.hi, error, size);
      out.push(e.pixels, e.depth);
    }
    return [sha(f64(out))];
  },
  "view.shadow": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const boxes = (n: number) => Array.from({ length: n }, () => { const b = box(r), m = model(r); return { bounds: [...b.lo, ...b.hi] as never, matrix: m }; });
      const a = boxes(Math.floor(r() * 4)), c = boxes(Math.floor(r() * 8)), sun = r() < 0.05 ? [0, 0, 0] : r() < 0.1 ? [0.01, -1, 0.02] : v3(r, 2), size = 128 + Math.floor(r() * 2048), cull = r() < 0.8;
      const v = shadowView(a, c, sun, size, cull);
      if (!v) { out.push(-1); continue; }
      out.push(...v.matrix, ...v.casters.map((x) => c.indexOf(x)));
    }
    return [sha(f64(out))];
  },
  "view.grid": ([seed, count, cell, capacity]) => {
    const r = drawer(uOf(seed!)), g = createGrid({ cell: Number(sOf(cell!)), capacity: uOf(capacity!) }), n = uOf(capacity!), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const pick = r(), id = Math.floor(r() * n), x = (r() - 0.5) * 200, z = (r() - 0.5) * 200, q = r() * 30;
      if (pick < 0.5) g.set(id, x, z, q * 0.1);
      else if (pick < 0.6) g.remove(id);
      else if (pick < 0.75) out.push(...g.near(x, z, q));
      else if (pick < 0.9) out.push(...g.rect(x, z, x + q, z + q));
      else if (pick < 0.995) out.push(g.nearest(x, z, q), g.nearest(x, z, q * 3, (k) => k % 2 === 0));
      else g.clear();
      out.push(g.size, g.has(id) ? 1 : 0);
    }
    return [sha(f64(out))];
  },
  "view.fx": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const flash = r() * 1.4 - 0.2, dissolve = r() * 1.4 - 0.2, p = packFx(flash, dissolve), x = unpackFx(p), idx = Math.floor(r() * 12), len = 1 + Math.floor(r() * 12), a = Math.floor(r() * 50), b = Math.floor(r() * 50);
      out.push(p, x.flash, x.dissolve, fxIndex(idx, len, flash), fxIndex(idx, len, flash, true), fxDropped(a, b, dissolve) ? 1 : 0);
    }
    return [sha(f64(out))];
  },
  "view.filter": ([text]) => {
    const f = JSON.parse(sOf(text!)), v = typeof f === "string" ? filterUniforms(f === "off" ? undefined : f as never) : filterUniforms(f);
    return [u(v.kind), ...[...v.a, ...v.b, ...v.c].map(d)];
  },
  "view.filter-off": () => [u(FILTER_OFF.kind), ...[...FILTER_OFF.a, ...FILTER_OFF.b, ...FILTER_OFF.c].map(d), s(Object.keys(FILTERS).join(","))],
};
