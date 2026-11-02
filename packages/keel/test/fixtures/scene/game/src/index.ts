// A whole scene, the same with parts and without. It's a test scene, not a game: start-up builds what a racing level builds, then every frame
// drives the cars, follows one with a camera, runs effects, checks the state in, and draws with WebGL2 and waits for the GPU. Everything is seeded,
// so a page with parts and a page without must end on the same hash. Calls reach parts through the modules' exports, as any game's would.

import { generateCity, generateCityWorld } from "@keel-engine/city";
import { pathThrough, locate } from "@keel-engine/road";
import { createVehicle, stepVehicle, DEFAULT_SPEC } from "@keel-engine/vehicle";
import { drive, generateDriver } from "@keel-engine/driver";
import { armPath } from "@keel-engine/camera";
import { lookMesh, poseMatrices } from "@keel-engine/bake";
import { autoTile, buildPathGrid, createTerrain, flowField, layRamp, rampSites, FLAG } from "@keel-engine/terrain";
import { paintProceduralAtlas, quantize, resampleArea } from "@keel-engine/materials";
import { createVoxels, greedyBoxes } from "@keel-engine/builder";
import { rasterize as rasterizeDecal, toGlyphs, imageTexels } from "@keel-engine/decal";
import { ellipse, rasterize, crisp } from "@keel-engine/ui";
import { slabRings, loft, roundedRect, transformMesh, identity } from "@keel-engine/studio";
import { namedStream, worldSeed } from "@keel-engine/world";
import { createHasher, transcriptNext } from "@keel-engine/replay";
import { keccak256 } from "@keel-engine/proof";
import { createOverworld, generateDungeon } from "@keel-engine/worldgen";
import { createParticles } from "@keel-engine/particles";
import { vnoise2 } from "@keel-engine/core";

type Path = any;
type Vehicle = any;
const CARS = 16, WARM = 180, MEASURE = 600, DT = 1 / 60;
const lcg = (seed: number) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };

/** FNV over bytes: the scene's own hash, so it owes nothing to any part. */
class Fnv {
  value = 0x811c9dc5;
  bytes(b: Uint8Array) { let h = this.value; for (let i = 0; i < b.length; i += 1) h = Math.imul(h ^ b[i]!, 0x01000193); this.value = h >>> 0; }
  view(v: ArrayBufferView) { this.bytes(new Uint8Array(v.buffer, v.byteOffset, v.byteLength)); }
  text(s: string) { this.bytes(new TextEncoder().encode(s)); }
  f64(...list: number[]) { this.view(Float64Array.from(list)); }
}

function look(seed: number) {
  const r = lcg(seed), far = 2.4;
  const box = () => ({ c: [r() * far * 2 - far, r() * 1.4, r() * far * 2 - far], h: [0.1 + r(), 0.1 + r() * 0.6, 0.1 + r()], yaw: r() < 0.3 ? 0 : r() * 6.3 - 3.1, mat: Math.floor(r() * 8), lo: r() < 0.5 ? 0 : r() * 0.5 });
  return { boxes: Array.from({ length: 30 }, box), wedges: Array.from({ length: 8 }, box), capsules: Array.from({ length: 60 }, () => { const a = [r() * far * 2 - far, r() * 1.4, r() * far * 2 - far]; return { a, b: [a[0]! + r() - 0.5, a[1]! + r() - 0.5, a[2]! + r() - 0.5], r: 0.02 + r() * 0.2, mat: Math.floor(r() * 8) }; }) };
}

function map() {
  const t = createTerrain({ width: 256, depth: 256, chunk: 32, id: "scene" });
  for (let j = 0; j < t.depth; j += 1) for (let i = 0; i < t.width; i += 1) {
    t.setHeight(i, j, Math.floor(vnoise2(i * 0.13, j * 0.13, 4) * 7));
    t.setType(i, j, Math.floor(vnoise2(i * 0.09 + 9, j * 0.09, 5) * 20));
  }
  for (const s of rampSites(t)) if ((s.i * 7 + s.j * 13) % 3 === 0) layRamp(t, s.i, s.j, s.dir, 1 + (s.i & 1) * 2);
  for (let k = 0; k < t.height.length; k += 97) t.setFlag(k % t.width, Math.floor(k / t.width), FLAG.BLOCKED);
  return t;
}

function yard(n: number, seed: number) {
  const m = createVoxels({ roles: ["primary", "secondary", "trim", "dark"] }), r = lcg(seed);
  for (let z = 0; z < n; z += 1) for (let x = 0; x < n; x += 1) {
    const h = 2 + Math.floor(2 + 1.5 * Math.sin(x * 0.3) + 1.5 * Math.cos(z * 0.2));
    for (let y = 0; y < h; y += 1) m.setIndex(x - (n >> 1), y, z - (n >> 1), y === h - 1 ? 1 : 2);
    if (x < 3 || z < 3 || x >= n - 3 || z >= n - 3) for (let y = h; y < 16; y += 1) if (r() > 0.04) m.setIndex(x - (n >> 1), y, z - (n >> 1), y % 5 === 0 ? 3 : 4);
  }
  return m;
}

/** What a level builds before its first frame, stage by stage. */
function buildLevel(hash: Fnv) {
  const stages: Record<string, number> = {};
  const stage = <T,>(name: string, work: () => T): T => { const a = performance.now(); const out = work(); stages[name] = performance.now() - a; return out; };
  const city = stage("city", () => { const world = generateCityWorld("neon"), one = generateCity("neon"); return { world, one }; });
  hash.text(`${city.one.roads?.length ?? 0}`);
  const routes = stage("roads", () => {
    const list: Path[] = [];
    for (let k = 0; k < CARS; k += 1) {
      const r = lcg(k + 3), n = 24, xs: number[] = [], zs: number[] = [];
      for (let i = 0; i < n; i += 1) { const a = (i / n) * Math.PI * 2, d = 300 + r() * 180; xs.push(Math.cos(a) * d); zs.push(Math.sin(a) * d); }
      list.push(pathThrough(xs, zs, { closed: true }));
    }
    return list;
  });
  for (const p of routes) hash.f64(p.length);
  const paths = stage("terrain", () => {
    const t = map(), grid = buildPathGrid(t), tiles = autoTile(t);
    const fields = [];
    for (let k = 0; k < 8; k += 1) { let at = (64 + k * 16) * 256 + 64 + k * 16; while (grid.cost[at] === 0) at += 1; fields.push(flowField(grid, [at])); }
    return { tiles, fields };
  });
  for (const f of paths.fields) hash.view(f.dist);
  for (const m of paths.tiles.masks) hash.view(m);
  const looks = stage("bake", () => Array.from({ length: CARS }, (_, k) => lookMesh(look(k + 1))));
  for (const l of looks) hash.view(l.positions);
  const art = stage("materials", () => {
    const a = paintProceduralAtlas({ size: 512, pixels: 16, seed: 7 });
    const small = resampleArea({ width: a.width, height: a.height, rgba: a.rgba }, 128, 128);
    const palette = quantize(a.art.rgba, 16);
    return { small, palette };
  });
  hash.view(art.small.rgba); hash.view(art.palette.indices);
  const blocks = stage("builder", () => [yard(64, 3), yard(64, 4), yard(64, 5)].map((m) => greedyBoxes(m)));
  hash.text(`${blocks[0]!.length}`);
  stage("decals", () => {
    const inks = [{ light: 0.95, chroma: 0.02, hue: 90 }, { light: 0.6, chroma: 0.2, hue: 25 }, { light: 0.35, chroma: 0.12, hue: 260 }, { light: 0.15, chroma: 0.02, hue: 300 }];
    for (let k = 0; k < CARS; k += 1) {
      const out = rasterizeDecal({ kind: "text", inks, font: 0, style: 15, glyphs: toGlyphs(`CAR ${k}\nKEEL RACING TEAM`).glyphs } as never, { scale: 4 });
      hash.text(JSON.stringify(out).length.toString());
    }
    const pic = new Uint8Array(256 * 256 * 4).map((_, i) => (i * 31) & 255);
    hash.view(imageTexels(pic, 256, 256, inks as never).texels ?? new Uint8Array(0));
  });
  stage("icons", () => {
    const icon = [ellipse(32, 32, 30, 28, 64), ellipse(32, 32, 24, 22, 64).reverse().flatMap((_: number, i: number, a: number[]) => (i % 2 ? [] : [a[a.length - 2 - i]!, a[a.length - 1 - i]!]))];
    for (let k = 0; k < 24; k += 1) hash.view(crisp(rasterize(icon, 64, 64), 64, 64));
  });
  stage("shells", () => {
    const bevel = { size: 1.5, steps: 7 }, rings = slabRings(roundedRect(0, 0, 76, 131.7, [3.2, 10, 3.2, 3.2]), -10.6, 0, bevel, bevel, 14);
    for (let k = 0; k < 8; k += 1) hash.view(transformMesh(loft(rings, { capStart: true, capEnd: true }), identity()).normals);
  });
  stage("overworld", () => {
    const o = createOverworld("scene");
    for (let k = 0; k < 4; k += 1) o.block(k * 64, 0, 64, 64);
    generateDungeon("scene-d", 84, 64);
  });
  return { routes, looks, city, stages };
}

const VS = `#version 300 es
layout(location=0) in vec3 p; layout(location=1) in vec4 i;
uniform mat4 vp, model; uniform float inst; out float h;
void main(){ vec3 w = inst > .5 ? vec3(p.x * i.w, (p.y + .5) * i.y, p.z * i.w) + vec3(i.x, 0., i.z) : p; h = fract(w.y * .13 + w.x * .001); gl_Position = vp * model * vec4(w, 1.); }`;
const FS = `#version 300 es
precision highp float; in float h; out vec4 c; uniform vec3 tint;
void main(){ vec3 n = normalize(cross(dFdx(gl_FragCoord.xyz), dFdy(gl_FragCoord.xyz))); c = vec4(tint * (.5 + .5 * h) * (.7 + .3 * abs(n.y)), 1.); }`;

function view(eye: number[], at: number[], aspect: number): Float32Array {
  const f = 1.0 / Math.tan(0.6), n = 0.3, r = 4000;
  const z = [eye[0]! - at[0]!, eye[1]! - at[1]!, eye[2]! - at[2]!], zl = Math.hypot(...z) || 1; z[0]! /= zl;
  const zz = [z[0]!, z[1]! / zl, z[2]! / zl], x = [zz[2]!, 0, -zz[0]!], xl = Math.hypot(...x) || 1; x[0]! /= xl; x[2]! /= xl;
  const y = [zz[1]! * x[2]!, zz[2]! * x[0]! - zz[0]! * x[2]!, -zz[1]! * x[0]!];
  const dot = (a: number[]) => a[0]! * eye[0]! + a[1]! * eye[1]! + a[2]! * eye[2]!;
  const a = f / aspect, c = (r + n) / (n - r), d = (2 * r * n) / (n - r);
  const V = [x[0]!, y[0]!, zz[0]!, 0, x[1]!, y[1]!, zz[1]!, 0, x[2]!, y[2]!, zz[2]!, 0, -dot(x), -dot(y), -dot(zz), 1];
  const P = [a, 0, 0, 0, 0, f, 0, 0, 0, 0, c, -1, 0, 0, d, 0];
  const M = new Float32Array(16);
  for (let i = 0; i < 4; i += 1) for (let j = 0; j < 4; j += 1) { let s = 0; for (let k = 0; k < 4; k += 1) s += P[i + k * 4]! * V[k + j * 4]!; M[i + j * 4] = s; }
  return M;
}

function gpu(canvas: HTMLCanvasElement, level: ReturnType<typeof buildLevel>) {
  const gl = canvas.getContext("webgl2", { antialias: false, powerPreference: "high-performance" });
  if (!gl) throw new Error("no WebGL2");
  const shader = (type: number, text: string) => { const s = gl.createShader(type)!; gl.shaderSource(s, text); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s) ?? "shader"); return s; };
  const program = gl.createProgram()!;
  gl.attachShader(program, shader(gl.VERTEX_SHADER, VS)); gl.attachShader(program, shader(gl.FRAGMENT_SHADER, FS)); gl.linkProgram(program); gl.useProgram(program);
  const u = (n: string) => gl.getUniformLocation(program, n);
  const uVp = u("vp"), uModel = u("model"), uInst = u("inst"), uTint = u("tint");
  gl.enable(gl.DEPTH_TEST); gl.clearColor(0.05, 0.05, 0.09, 1);
  const cars = level.looks.map((m) => {
    const vao = gl.createVertexArray()!; gl.bindVertexArray(vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, m.positions, gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, m.indices, gl.STATIC_DRAW);
    return { vao, count: m.indices.length, type: m.indices instanceof Uint32Array ? gl.UNSIGNED_INT : gl.UNSIGNED_SHORT };
  });
  // A city of towers: one cube, 6,400 instances, on the lot grid.
  const cube = new Float32Array([-1,-.5,-1, 1,-.5,-1, 1,.5,-1, -1,.5,-1, -1,-.5,1, 1,-.5,1, 1,.5,1, -1,.5,1]), idx = new Uint16Array([0,2,1,0,3,2, 4,5,6,4,6,7, 0,1,5,0,5,4, 3,6,2,3,7,6, 0,4,7,0,7,3, 1,2,6,1,6,5]);
  const r = lcg(9), towers = new Float32Array(6400 * 4);
  for (let i = 0; i < 6400; i += 1) { towers[i * 4] = ((i % 80) - 40) * 28 + r() * 8; towers[i * 4 + 1] = 6 + r() * r() * 90; towers[i * 4 + 2] = (Math.floor(i / 80) - 40) * 28 + r() * 8; towers[i * 4 + 3] = 6 + r() * 6; }
  const city = gl.createVertexArray()!; gl.bindVertexArray(city);
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, cube, gl.STATIC_DRAW);
  gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0);
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, towers, gl.STATIC_DRAW);
  gl.enableVertexAttribArray(1); gl.vertexAttribPointer(1, 4, gl.FLOAT, false, 0, 0); gl.vertexAttribDivisor(1, 1);
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, idx, gl.STATIC_DRAW);
  const info = gl.getExtension("WEBGL_debug_renderer_info");
  const renderer = String(info ? gl.getParameter(info.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER));
  const px = new Uint8Array(4), model = new Float32Array(16);
  return {
    renderer,
    draw(vp: Float32Array, list: Vehicle[]) {
      gl.viewport(0, 0, canvas.width, canvas.height);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      gl.uniformMatrix4fv(uVp, false, vp);
      model.fill(0); model[0] = model[5] = model[10] = model[15] = 1;
      gl.uniformMatrix4fv(uModel, false, model); gl.uniform1f(uInst, 1); gl.uniform3f(uTint, 0.5, 0.55, 0.7);
      gl.bindVertexArray(city); gl.drawElementsInstanced(gl.TRIANGLES, 36, gl.UNSIGNED_SHORT, 0, 6400);
      gl.uniform1f(uInst, 0); gl.uniform3f(uTint, 0.9, 0.3, 0.2);
      list.forEach((car, k) => {
        const m = cars[k]!;
        model[12] = car.p[0]; model[13] = car.p[1]; model[14] = car.p[2];
        gl.uniformMatrix4fv(uModel, false, model);
        gl.bindVertexArray(m.vao); gl.drawElements(gl.TRIANGLES, m.count, m.type, 0);
      });
      // Wait for the GPU, so a frame's time holds its draw.
      gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, px);
    },
  };
}

export interface SceneResult {
  frames: number; hash: string; marks: string[]; still: string; ended: string[][]; trail: string[][]; renderer: string;
  stages: Record<string, number>; levelMs: number;
  sim: { mean: number; p50: number; p95: number }; work: { mean: number; p50: number; p95: number }; interval: { mean: number; p50: number; p95: number };
  startedAt: number; firstFrameAt: number; firstFrameEpoch: number; parts: unknown;
}

const stats = (l: number[]) => { const s = [...l].sort((a, b) => a - b), n = s.length; return { mean: s.reduce((a, b) => a + b, 0) / n, p50: s[n >> 1]!, p95: s[Math.floor(n * 0.95)]! }; };

export async function main(host: HTMLElement): Promise<void> {
  const page = globalThis as { __KEEL_PARTS__?: unknown; __SCENE__?: SceneResult };
  const startedAt = performance.now();
  const canvas = document.createElement("canvas");
  canvas.width = 1280; canvas.height = 720;
  canvas.style.cssText = "width:100vw;height:100vh;display:block;background:#000";
  host.style.margin = "0"; host.append(canvas);
  const hash = new Fnv();
  const a = performance.now();
  const level = buildLevel(hash);
  const levelMs = performance.now() - a;
  const marks = [hash.value.toString(16)], trail: string[][] = [];
  const screen = gpu(canvas, level);

  const cars = level.routes.map((route, k) => createVehicle(DEFAULT_SPEC, route.x[k * 20]!, route.z[k * 20]!, route.yaw[k * 20]!));
  const minds = cars.map((_, k) => { const g = generateDriver(k + 11); return { seed: g.seed, skills: g.skills, rate: 1.5, mistakes: g.mistakes, size: g.size }; });
  const hints = cars.map((_, k) => k * 20);
  const solids = Array.from({ length: 64 }, (_, i) => ({ c: [(i % 8) * 3 - 10, 1, (i >> 3) * 3 - 10], h: [0.9, 1 + (i % 3) * 0.4, 0.9], yaw: i * 0.13 }));
  const fx = createParticles(2000), S = (() => { const s = lcg(5); return { f: s }; })();
  const dust = namedStream(worldSeed("scene"), "dust");
  const poseA = look(1), poseB = look(2);
  let link: Uint8Array = new Uint8Array(32);
  const words = new Array<number>(120).fill(0);
  const sims: number[] = [], works: number[] = [], gaps: number[] = [];

  const step = (f: number) => {
    cars.forEach((car, k) => {
      const route = level.routes[k]!, here = locate(route, car.p[0], car.p[2], hints[k]!);
      hints[k] = Math.max(0, here.i ?? hints[k]!);
      const yaw = Math.atan2(2 * (car.q[0] * car.q[2] + car.q[1] * car.q[3]), 1 - 2 * (car.q[1] * car.q[1] + car.q[2] * car.q[2]));
      const speed = Math.hypot(car.v[0], car.v[2]);
      const traffic = [{ gap: 6, d: 0.5 }, { gap: -4, d: -1 }, { gap: 30, d: 2 }];
      const pedals = drive({ x: car.p[0], z: car.p[2], yaw, speed, yawRate: 0, spec: car.spec }, route, here.s ?? 0, { skill: 0.92, line: 0.1, look: 1 }, traffic, { half: 6, arcade: 0.6, mind: minds[k]! });
      stepVehicle(car, { ...pedals, handbrake: 0, traction: 1, stability: 1 }, DT);
    });
    const lead = cars[0]!;
    const camera = armPath({ boxes: solids.map((s, i) => (i ? s : { ...s, c: [lead.p[0], 1, lead.p[2]] })), floorY: 0 } as never, [lead.p[0], 2.4, lead.p[2]], [lead.p[0] - 7, 3.2, lead.p[2] - 7], 0.2);
    for (let k = 0; k < 4; k += 1) poseMatrices(poseA as never, poseB as never);
    fx.emit("dust", [lead.p[0], 1, lead.p[2]], { count: 12, S, vel: [0.5, 0, -0.25] });
    fx.emit("spark", [lead.p[0], 0, lead.p[2]], { count: 8, S, spread: 1.5, ramp: "water" });
    fx.step(DT);
    const live = fx.list();
    let sum = 0;
    for (let k = 0; k < 240; k += 1) sum += dust.f();
    const check = createHasher().f64s(cars.flatMap((c) => [...c.p, ...c.v])).value;
    words.fill(check >>> 0);
    link = transcriptNext(link, f, check >>> 0, words);
    if (f % 60 === 0) hash.view(keccak256(link));
    hash.f64(sum, live.length, typeof camera === "number" ? camera : 0);
  };

  let f = 0, last = performance.now(), firstFrameAt = 0, firstFrameEpoch = 0;
  const lead = cars[0]!;
  await new Promise<void>((done) => {
    const frame = () => {
      const a = performance.now();
      step(f);
      const b = performance.now();
      screen.draw(view([lead.p[0] - 9, 5, lead.p[2] - 9], [lead.p[0], 1, lead.p[2]], 16 / 9), cars);
      const c = performance.now();
      if (f === 0) { firstFrameAt = c; firstFrameEpoch = Date.now(); }
      if (f >= WARM) { sims.push(b - a); works.push(c - a); gaps.push(a - last); }
      last = a; f += 1;
      if (f % 60 === 0) { marks.push(hash.value.toString(16)); trail.push(cars.map((c) => [c.p[0], c.p[2], Math.hypot(c.v[0], c.v[2])].map((v) => Math.round(v * 100) / 100).join(","))); }
      if (f < WARM + MEASURE) requestAnimationFrame(frame); else done();
    };
    requestAnimationFrame(frame);
  });
  for (const car of cars) hash.f64(...car.p, ...car.v);
  // A frame to look at, and where the cars ended up. Both come after the measuring stops.
  screen.draw(view([lead.p[0] - 9, 5, lead.p[2] - 9], [lead.p[0], 1, lead.p[2]], 16 / 9), cars);
  const still = canvas.toDataURL("image/png"), ended = cars.map((c) => [...c.p, ...c.v]);
  page.__SCENE__ = { frames: f, hash: hash.value.toString(16), marks, still, ended: ended.map((l) => l.map(String)), trail, renderer: screen.renderer, stages: level.stages, levelMs, sim: stats(sims), work: stats(works), interval: stats(gaps), startedAt, firstFrameAt, firstFrameEpoch, parts: page.__KEEL_PARTS__ };
}
