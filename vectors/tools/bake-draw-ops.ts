// The TypeScript side of bake's draw plan: what native/keel/test/vectors/bake_draw_ops.cpp is held to. The real mesh pass runs here
// against a GL that only records, so the plan is compared with the calls the pass truly makes.

import { capsuleShaderMesh, lookMesh, meshMatrix, pixelView, projectionOf, shotOfView } from "../../packages/bake/src/index.ts";
import type { MeshDraw, Projection } from "../../packages/bake/src/index.ts";
import { createBloomPass, hasBloom } from "../../packages/bake/src/bloom.ts";
import { createMeshPass } from "../../packages/bake/src/draw-mesh.ts";
import { compatibleMeshInstances } from "../../packages/bake/src/mesh-instances.ts";
import { createSizeCache } from "../../packages/bake/src/size-cache.ts";
import { createTargetCache } from "../../packages/bake/src/target-cache.ts";
import { drawWorld } from "./bake-mesh-ops.ts";
import { drawer, sha } from "./maths-ops.ts";
import { s, u, uOf, type Op } from "./tokens.ts";
import { createHash } from "node:crypto";

const f64 = (a: ArrayLike<number>): Float64Array => Float64Array.from(a as number[]);
const int = (r: () => number, n: number): number => Math.floor(r() * n);
const text = (t: string): string => s(createHash("sha256").update(t).digest("hex"));
type Rec = Record<string, number[]>;

function recordingGl(out: number[]) {
  const state: Rec = {}, vao = new Map<object, number>(), order = new Map<object, number>();
  let bound: object | null = null, program: { what: string } | null = null, batch: number[] = [], made = 0;
  const ordinal = (x: object): number => { let o = order.get(x); if (o === undefined) { o = order.size; order.set(x, o); } return o; };
  const set = (loc: { name: string } | null, v: ArrayLike<number>): void => { if (loc) state[loc.name] = Array.from(v); };
  const push = (...names: string[]): void => { for (const n of names) { const v = state[n]; if (!v) throw new Error(`no ${n}`); out.push(...v); } };
  const record = (n: number, offset: number, instances: number): void => {
    const what = program!.what;
    if (what === "Mesh shadow") { out.push(0, ordinal(bound!), n, offset / 4); push("uModel", "uPosed"); return; }
    const analytic = what.toLowerCase().includes("capsule");
    out.push(1, ordinal(bound!), n, offset / 4, instances, analytic ? 1 : 0);
    if (instances === 1) push("uModel", "uSnap", "uAnchor", "uLook", "uDraw");
    else out.push(...batch);
    push("uOwner", "uChunk", "uMarked", "uSnowK", "uWipe", "uFx", "uSlotGlow", "uPosed");
    if (analytic) push("uBodyLo", "uBodySpan");
  };
  const gl = new Proxy({} as Record<string, unknown>, {
    get(_, key: string) {
      if (key[0]! >= "A" && key[0]! <= "Z") return 1;
      switch (key) {
        case "createVertexArray": return () => { const x = {}; made += 1; vao.set(x, made); return x; };
        case "bindVertexArray": return (x: object | null) => { bound = x; };
        case "useProgram": return (x: { what: string }) => { program = x; };
        case "getUniformLocation": return (_p: unknown, name: string) => ({ name });
        case "uniform1i": case "uniform1f": return (l: { name: string } | null, a: number) => set(l, [a]);
        case "uniform2i": case "uniform2f": return (l: { name: string } | null, a: number, b: number) => set(l, [a, b]);
        case "uniform3f": return (l: { name: string } | null, a: number, b: number, c: number) => set(l, [a, b, c]);
        case "uniform4f": return (l: { name: string } | null, a: number, b: number, c: number, d: number) => set(l, [a, b, c, d]);
        case "uniform1fv": return (l: { name: string } | null, v: ArrayLike<number>) => set(l, v);
        case "uniformMatrix4fv": return (l: { name: string } | null, _t: boolean, v: ArrayLike<number>) => set(l, v);
        case "texSubImage2D": return (_t: number, _l: number, _x: number, _y: number, w: number, _h: number, _f: number, _ty: number, data: Float32Array) => { if (w === 6) batch = Array.from(data); };
        case "drawElements": return (_m: number, n: number, _t: number, off: number) => record(n, off, 1);
        case "drawElementsInstanced": return (_m: number, n: number, _t: number, off: number, count: number) => record(n, off, count);
        case "getParameter": return () => null;
        case "createTexture": case "createBuffer": case "createFramebuffer": case "createRenderbuffer": case "createProgram": case "createShader": return () => ({});
        default: return () => undefined;
      }
    },
  });
  return { gl: gl as unknown as WebGL2RenderingContext, state };
}

/** The scene: bake_draw_ops.cpp draws the same one. */
function drawsOf(r: () => number, n: number, spread: number, runs: boolean): MeshDraw[] {
  const draws: Record<string, unknown>[] = [];
  const matrix = (): Float32Array => {
    const x = r() * spread * 2 - spread, y = r() * 4, z = r() * spread * 2 - spread, yaw = r() * 6, scale = r() < 0.5 ? 1 : 0.5 + r();
    return meshMatrix({ x, y, z, yaw, scale }) as Float32Array;
  };
  for (let i = 0; draws.length < n; i += 1) {
    const m = int(r, 6), k = runs ? 0.7 : r();
    if (k < 0.3) {
      const shader = r() < 0.3, sw = r() < 0.5;
      draws.push({ mesh: `m${m}`, matrix: matrix(), look: int(r, 40), lod: { mesh: `c${m}`, error: 0.05, ...(shader ? { shader: { mesh: `s${m}`, error: 0.3, maxPixels: 24 } } : {}) }, ...(sw ? { owner: 1 } : {}) });
    } else if (k < 0.4) {
      const a = [matrix()], parts = new Float32Array(16 * 40);
      for (let p = 0; p < 40; p += 1) parts.set(meshMatrix({ yaw: p * 0.1 }), p * 16);
      draws.push({ mesh: `m${m}`, matrix: a[0], look: 3, parts });
    } else if (k < 0.55) {
      const shared = matrix(), seam = 7 + i, bloom = r() < 0.5 ? new Float64Array(128).fill(0.5) : undefined, count = 2 + int(r, 4), hasBounds = r() < 0.5;
      for (let j = 0; j < count; j += 1) draws.push({ mesh: `m${m}`, matrix: shared, look: 5, seam, regionLandBatch: true, range: [j * 300, 300], ...(hasBounds ? { rangeBounds: [-1, -1, -1, 1, 1, 1] } : {}), ...(bloom ? { bloom } : {}) });
    } else if (k < 0.8) {
      const count = (runs ? 9 : 3) + int(r, 14), owner = int(r, 3), chunk = 1 + int(r, 3);
      for (let j = 0; j < count; j += 1) draws.push({ mesh: `m${m}`, matrix: matrix(), look: j, owner, chunk });
    } else {
      const fade = r(), flash = r(), light = r() * 2, chunk = r() * 40, wiped = r() < 0.5, w0 = r(), w1 = r(), snow = r() * 2 - 0.5, marked = r() < 0.5, inverted = r() < 0.5, withGlow = r() < 0.5, withBloom = r() < 0.5, anchored = r() < 0.5, ax = r() * 10, ay = r() * 10, az = r() * 10, seam = r() < 0.2 ? 3 : 0;
      const glow = withGlow ? new Float64Array(40).fill(0.25) : undefined, bloom = withBloom ? new Float64Array(128).fill(0.001) : undefined;
      if (bloom) bloom[7] = 0.8;
      draws.push({ mesh: `m${m}`, matrix: matrix(), look: 9, fade, flash, light, chunk, snow, marked, fadeInvert: inverted, ...(seam ? { seam } : {}), ...(wiped ? { wipe: [w0, w1] } : {}), ...(glow ? { glow } : {}), ...(bloom ? { bloom } : {}), ...(anchored ? { anchor: [ax, ay, az] } : {}) });
    }
  }
  return draws as unknown as MeshDraw[];
}

/** Every scissor and picked program of the real bloom pass, and its row table. */
function bloomCalls(rows: readonly (ArrayLike<number> | undefined)[], w: number, h: number, reach: number, rect: readonly [number, number, number, number] | undefined, clip: readonly number[] | undefined, cache: boolean | undefined, separable: boolean | undefined): { numbers: number[]; table: Uint8Array; programs: string } {
  const numbers: number[] = [], programs: string[] = [];
  let table = new Uint8Array(0), scissor = !!clip;
  const gl = new Proxy({} as Record<string, unknown>, { get(_, k: string) {
    if (k[0]! >= "A" && k[0]! <= "Z") return k;
    switch (k) {
      case "getParameter": return (p: string) => (p === "SCISSOR_BOX" ? clip : null);
      case "isEnabled": return () => scissor;
      case "enable": return (x: string) => { if (x === "SCISSOR_TEST") scissor = true; };
      case "disable": return (x: string) => { if (x === "SCISSOR_TEST") scissor = false; };
      case "scissor": return (a: number, b: number, c: number, d: number) => numbers.push(a, b, c, d);
      case "uniform1i": return (l: { name: string }, v: number) => { if (l.name === "uReach") numbers.push(v); };
      case "getUniformLocation": return (_p: unknown, name: string) => ({ name });
      case "useProgram": return (p: { what: string }) => programs.push(p.what);
      case "texImage2D": return (...a: unknown[]) => { if (a[8] instanceof Uint8Array) table = a[8].slice(); };
      default: return () => ({});
    }
  } }) as unknown as WebGL2RenderingContext;
  createBloomPass(gl, (_v, _f, what) => ({ what }) as unknown as WebGLProgram).draw({}, {}, rows, w, h, reach, rect, cache, separable);
  return { numbers, table, programs: programs.join(",") };
}

export const BAKE_DRAW_OPS: Record<string, Op> = {
  "bake.host.draw.bloom": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [], names: string[] = [], bytes: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const n = 1 + int(r, 4), rows: (Float64Array | undefined)[] = [];
      for (let q = 0; q < n; q += 1) {
        const none = r() < 0.2, lit = r() < 0.7, size = int(r, 170), row = new Float64Array(size);
        for (let k = 0; k < size; k += 1) row[k] = (k & 3) === 3 && !lit ? r() * 0.001 : r() * 1.4 - 0.2;
        rows.push(none ? undefined : row);
      }
      const w = 32 + int(r, 400), h = 32 + int(r, 300), reach = r() * 8 - 0.5, hasRect = r() < 0.7, x = int(r, w), y = int(r, h), rw = int(r, w), rh = int(r, h), hasClip = r() < 0.3, cx = int(r, w), cy = int(r, h), cw = int(r, w), ch = int(r, h), cacheOff = r() < 0.2, sep = r() < 0.5;
      const c = bloomCalls(rows, w, h, reach, hasRect ? [x, y, rw, rh] : undefined, hasClip ? [cx, cy, cw, ch] : undefined, cacheOff ? false : undefined, sep);
      out.push(c.numbers.length, ...c.numbers);
      bytes.push(...c.table);
      names.push(c.programs);
    }
    return [sha(f64(out)), sha(Uint8Array.from(bytes)), text(names.join("|"))];
  },
  "bake.host.draw.caches": ([seed, count]) => {
    const r = drawer(uOf(seed!)), log: number[] = [];
    let made = 0;
    const create = (w: number, h: number): number => { made += 1; log.push(1, w, h, made); return made; }, dispose = (v: number): void => { log.push(2, v); };
    const a = createSizeCache(2, create, dispose), b = createTargetCache(2, create, dispose);
    for (let i = 0; i < uOf(count!); i += 1) {
      const w = 10 + int(r, 3), h = 10 + int(r, 3), pw = 10 + int(r, 2), ph = 10 + int(r, 2);
      log.push(a(w, h), b.get(w, h, pw, ph));
      const st = b.stats();
      log.push(st.workspaces, st.pixels);
    }
    return [sha(f64(log))];
  },

  "bake.host.draw.plan": ([seed, flags, count]) => {
    const r = drawer(uOf(seed!)), bits = uOf(flags!), out: number[] = [], W = 640, H = 360;
    const { gl, state } = recordingGl(out);
    const pass = createMeshPass({ gl, link: (_v, _f, what) => ({ what }) as unknown as WebGLProgram, looks: () => ({ palette: {}, looks: {}, paints: {}, places: {}, decals: {} }) as never, size: () => [W, H], pages: () => [null, null] });
    if (bits & 1) pass.prepareInstances();
    for (let i = 0; i < 6; i += 1) {
      const b = 1 + int(r, 3), w = int(r, 2), c = 4 + int(r, 10), world = drawWorld(r, b, w, c), o = { around: 16, rings: 4 };
      pass.setMesh(`m${i}`, lookMesh(world, o));
      pass.setMesh(`c${i}`, lookMesh(world, { ...o, chordError: 0.05, shaderLod: false }));
      pass.setMesh(`s${i}`, capsuleShaderMesh(world, 0.3, o));
    }
    if (bits & 2) pass.prepareInstances();
    const persp = bits & 4, ppm = 1 + int(r, 3) * 4, spread = 6 + r() * 60, cx = r() * 10, cz = r() * 10, yaw = r() * 6, eye: [number, number, number] = [r() * 60 - 30, 10 + r() * 30, r() * 60 - 30], fov = 0.5 + r();
    const view = persp ? projectionOf({ kind: "persp", eye, target: [0, 0, 0], fov }, W, H) as Projection : pixelView({ center: [cx, 0, cz], yaw, pitch: 0.7, pixelsPerMetre: ppm, width: W, height: H });
    const draws = drawsOf(r, uOf(count!), spread, !!(bits & 32768));
    const mode = (bits >> 3) & 3, shadows = (bits >> 5) & 3;
    pass.draw(view, draws, {
      lod: !(bits & 128), cull: !(bits & 256), meshInstances: !!(bits & 512), shadowLod: !!(bits & 1024), regionLandBatch: !(bits & 2048), bloomScissor: !(bits & 4096),
      ...(mode === 1 ? { shaderLod: true } : mode === 2 ? { shaderLod: false } : {}),
      ...(shadows === 1 ? { shadows: false } : shadows === 2 ? { shadows: { strength: 0.5, size: 2048, cull: false } } : {}),
      ...(bits & 8192 ? { weather: {} } : {}), ...(bits & 16384 ? { bloom: 0 } : {}),
    });
    const x = pass.stats;
    out.push(x.drawn, x.culled, x.reduced, x.shaderReduced, x.submissions, x.instanced, x.triangles, x.shadowReduced, x.shadowDrawn, x.shadowTriangles, x.bloomPixels, x.meshes, x.meshBytes);
    if (x.submissions) out.push(...state.uChunkMax!, ...state.uSun!, ...state.uShadowK!);
    return [sha(f64(out)), u(x.submissions), u(x.shaderReduced), u(x.instanced), u(x.reduced)];
  },
  "bake.host.draw.rules": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [], glow = new Float64Array(1);
    for (let i = 0; i < uOf(count!); i += 1) {
      const row = Array.from({ length: 4 + int(r, 140) }, () => (r() < 0.9 ? 0 : r() * 0.006));
      out.push(hasBloom(row) ? 1 : 0);
      const pick = (): MeshDraw => {
        const o: Record<string, unknown> = { mesh: "a", matrix: [], look: 0 };
        const k = int(r, 13), v = int(r, 2);
        if (k === 0 && v) o.parts = new Float32Array(16);
        if (k === 1 && v) o.range = [0, 1];
        if (k === 2 && v) o.regionLandBatch = true;
        if (k === 3 && v) o.glow = glow;
        if (k === 4) o.owner = v;
        if (k === 5) o.light = v;
        if (k === 6) o.flash = v;
        if (k === 7) o.fade = v;
        if (k === 8) o.fadeInvert = !!v;
        if (k === 9) o.chunk = v;
        if (k === 10) o.marked = !!v;
        if (k === 11) o.snow = v;
        if (k === 12 && v) o.wipe = [v, v];
        return o as unknown as MeshDraw;
      };
      out.push(compatibleMeshInstances(pick(), pick()) ? 1 : 0);
    }
    out.push(hasBloom(undefined) ? 1 : 0);
    return [sha(f64(out))];
  },
};
