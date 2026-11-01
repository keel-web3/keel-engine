// The TypeScript side of packages/terrain: what native/keel/test/vectors/terrain_ops.cpp is held to.

import { hash2, vnoise2 } from "../../packages/core/src/index.ts";
import type { Vec3Like } from "../../packages/core/src/index.ts";
import { GPU_TEXTURES, SEASONS, a2Quarter, bakeChunk, chunkBakeJob, chunksIn, composeGround, createGroundBaker, createSurfaceShader, depthRefOf, depthStepOf, extrasHash, footprintToward, globalPixel, gpuChunkData, gpuTileData, groundDepth, groundJob, groundKey, groundPalette, groundPriority, groundRectFor, groundStyleKey, groundSurface, hashBiome, hashText, importTileset, layerOfSprite, seasonPalette, spriteOfLayer, spritePosition, surfaceChunkKey, surfaceKey, surfaceLayoutKey, surfacePalette, tierPriority, tileVariant, tilesetPalette, tilesetStyle, viewAxes, wangIndex } from "../../packages/terrain/src/index.ts";
import type { GroundExtra, GroundLayer, GroundPalette, GroundPaletteOptions, GroundStyle, GroundSurface, GroundView, SurfaceBiome, Tileset, TilesetLayout } from "../../packages/terrain/src/index.ts";
import { AUTOTILE_RULES, BLOB47, FLAG, GOAL, MOVE_CLASSES, RAMP_YAW, TERRAIN_TYPES, UNREACHED, applyBridge, autoTile, blobIndex, buildPathGrid, buildSectors, clearance, createFlowCache, flowField, followField, pathGridOf, regions, steer, bridgePlacement, bridgeSpans, canRamp, cardinalIndex, carveRiver, chunkColliders, cliffFace, cliffFaces, collidersNear, cornerLevels, createTerrain, drain, edgeLevels, floodWater, hashTiles, layRamp, meets, neighbour, rampSites, reduceBlob, removeBridge, spanTiles, terrainColliders, terrainTypes, waterBodies, waterClass } from "../../packages/terrain/src/index.ts";
import type { AutoRule, AutoTiles, BridgeSpan, ChunkColliders, CliffFace, MoveClass, PathGrid, Terrain, TerrainSpec } from "../../packages/terrain/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op } from "./tokens.ts";

const f64 = (a: readonly number[]): Float64Array => new Float64Array(a);
const int = (r: () => number, n: number): number => Math.floor(r() * n);
const bytes = (a: Int16Array | Uint8Array | Uint32Array | Int32Array | Float32Array): Uint8Array => new Uint8Array(a.buffer, a.byteOffset, a.byteLength);
const text = (t: string): Uint8Array => new TextEncoder().encode(t);
const tiles = (t: Terrain): string[] => [sha(bytes(t.height)), sha(t.type), sha(t.flags), sha(t.dir), sha(bytes(t.water)), sha(bytes(t.deck)), sha(bytes(t.chunkVersion))];
const types = terrainTypes();
const NAMES = TERRAIN_TYPES.map((x) => x.name);

type Map = { width: number; depth: number; chunk: number; tileSize?: number; stepHeight?: number; seed: number };
const parse = (token: string): Map => JSON.parse(sOf(token)) as Map;
function hills(m: Map): Terrain {
  const t = createTerrain({ width: m.width, depth: m.depth, chunk: m.chunk, id: `m${m.seed}`, ...(m.tileSize ? { tileSize: m.tileSize } : {}), ...(m.stepHeight ? { stepHeight: m.stepHeight } : {}) });
  for (let j = 0; j < t.depth; j += 1) for (let i = 0; i < t.width; i += 1) {
    t.setHeight(i, j, Math.floor(vnoise2(i * 0.13, j * 0.13, m.seed) * 7));
    t.setType(i, j, Math.floor(vnoise2(i * 0.09 + 9, j * 0.09, m.seed + 1) * 20));
  }
  return t;
}
function sprinkle(t: Terrain, m: Map): void {
  for (const r of rampSites(t)) if (hash2(r.i, r.j, m.seed + 2) < 0.35) layRamp(t, r.i, r.j, r.dir, 1 + (r.i & 1) * 2);
  for (let k = 0; k < t.height.length; k += 1) if (hash2(k, 0, m.seed + 3) < 0.02) t.setFlag(k % t.width, Math.floor(k / t.width), FLAG.BLOCKED);
}
function soak(t: Terrain, m: Map): void {
  let low = 0;
  for (let k = 1; k < t.height.length; k += 1) if (t.height[k]! < t.height[low]!) low = k;
  floodWater(t, low % t.width, Math.floor(low / t.width), t.height[low]! + 2, { max: t.height.length / 3 });
  const path: Array<[number, number]> = [];
  for (let n = 0; n < t.depth; n += 1) path.push([Math.floor(t.width / 3 + vnoise2(n * 0.2, 0, m.seed + 4) * 8), t.depth - 1 - n]);
  carveRiver(t, path, { width: 2 + (m.seed & 1), depth: 2 });
}
function span(t: Terrain): void {
  let n = 0;
  for (const b of bridgeSpans(t, { maxSpan: 7 })) {
    if (n >= 4) break;
    if (spanTiles(b).some(([i, j]) => t.isBridge(i, j))) continue;
    applyBridge(t, b);
    n += 1;
  }
}
/** A map with everything on it. */
function world(m: Map): Terrain {
  const t = hills(m);
  sprinkle(t, m);
  soak(t, m);
  span(t);
  return t;
}
const faceRow = (f: CliffFace): number[] => [f.i, f.j, f.dir, f.low[0], f.low[1], f.high[0], f.high[1], f.drop];
const autoRow = (a: AutoTiles): string[] => [...a.masks.map(sha), ...a.applies.map(sha), sha(a.overlay), sha(a.variant)];
const RULES: readonly AutoRule[] = [
  { name: "a", shape: "blob47", self: "any", other: "same" },
  { name: "b", shape: "blob47", self: "shallow", other: "deep", edges: true },
  { name: "c", shape: "cardinal16", self: "water", other: "higher" },
  { name: "d", shape: "blob47", self: ["grass", "dirt", "nope"], other: ["rock", "road", "nope"] },
  { name: "e", shape: "cardinal16", self: "any", other: "land", edges: true },
  { name: "f", shape: "blob47", self: "land", other: "overlay" },
];
const spanRow = (b: BridgeSpan): number[] => [...b.from, ...b.to, b.axis, b.length, b.level, b.over === "water" ? 1 : 0, b.deep, b.joins ? 1 : 0, b.score];
const solidRow = (c: { c: Vec3Like; h: Vec3Like; yaw?: number | undefined; mat?: number | string | undefined; lo?: number | undefined }): number[] => [c.c[0], c.c[1], c.c[2], c.h[0], c.h[1], c.h[2], c.yaw ?? 0, c.lo ?? 0, c.mat === "deck" ? -1 : c.mat as number];
const collidersRow = (c: ChunkColliders): number[] => [c.chunk, c.version, ...c.boxes.flatMap(solidRow), -7, ...c.wedges.flatMap(solidRow), -8];

const MATERIALS = { reed: { L: [0.3, 0.7], C: 0.1, h: 100 }, wood: { L: [0.2, 0.6], C: 0.05, h: 40 } } as const;
const PALETTES: readonly GroundPaletteOptions[] = [{}, { rampLength: 6, biome: { hue: 12, chroma: 0.9, light: 1.05 } }, { water: { hue: 190, chroma: 0.06 } }, { materials: MATERIALS }];
const BIOMES: readonly SurfaceBiome[] = [
  { name: "meadow" },
  { name: "savanna", tint: { hue: -14, chroma: 0.8, light: 1.03 }, colours: { grass: { C: 0.09, h: 95 } }, decals: { flowers: 0, tufts: 1.4 }, petals: [30, 70] },
  { name: "bog", tint: { light: 0.85 }, decals: { pebbles: 0.2 } },
];
const HOUSE: readonly GroundExtra[] = [{ c: [9, 3, 8], h: [2, 1.5, 3], yaw: 0.3, mat: "plaster" }, { c: [9, 5.2, 8], h: [2.2, 0.7, 3.2], yaw: 0.3, kind: "wedge", lo: 0.2, mat: "roof" }, { c: [14, 1, 5], h: [1, 1, 1], kind: "wedge", mat: "stone" }];
const biomeOf = (t: Terrain, m: Map): Uint8Array => { const b = new Uint8Array(t.width * t.depth); for (let k = 0; k < b.length; k += 1) b[k] = Math.floor(vnoise2((k % t.width) * 0.07, Math.floor(k / t.width) * 0.07, m.seed + 9) * 3); return b; };
const lightOf = (t: Terrain, m: Map): Uint8Array => { const b = new Uint8Array(t.width * t.depth); for (let k = 0; k < b.length; k += 1) b[k] = Math.floor(vnoise2((k % t.width) * 0.2, Math.floor(k / t.width) * 0.2, m.seed + 10) * 255); return b; };
const surfaces = (t: Terrain, m: Map): GroundSurface[] => {
  const biome = biomeOf(t, m);
  return [
    groundSurface({ biomes: BIOMES, biome }),
    groundSurface({ biomes: BIOMES, biome, light: lightOf(t, m), blend: { jitter: 0.4, precedence: 0.12, dither: 2, warp: 0.3, rim: 0.2, biomeJitter: 0.6, biomeDither: 3 }, macro: { size: 40, amount: 0.25, lush: 0.4 }, ao: 0.4, aoReach: 0.35, heightShade: 0.03, decals: true, variants: 3 }),
    groundSurface({ biomes: [{ name: "plain" }], biome: null, decals: false, variants: 1, ao: 0 }),
    groundSurface({ biomes: [], biome: null, blend: { dither: 0, warp: 0, rim: 0 } }),
  ];
};
const paletteRow = (p: GroundPalette): string[] => [sha(f64(p.colours.flat())), sha(text(Object.entries(p.ramps).sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0)).map(([n, r]) => `${n}:${r[0]},${r[1]}`).join(";"))), s(p.cycles.map((c) => `${c.name},${c.base},${c.length},${c.speed}`).join(";")), s(p.key)];

const atlas = (w: number, h: number, wide: boolean): Uint8Array => {
  const rgba = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; y += 1) for (let x = 0; x < w; x += 1) {
    const o = (y * w + x) * 4;
    rgba[o] = Math.floor(hash2(x, y, 5) * (wide ? 32 : 6)) * (wide ? 8 : 40);
    rgba[o + 1] = Math.floor(hash2(x, y, 6) * (wide ? 32 : 5)) * (wide ? 8 : 50);
    rgba[o + 2] = 30;
    rgba[o + 3] = hash2(x, y, 7) < 0.1 ? 0 : 255;
  }
  return rgba;
};
const tileset = (layout: TilesetLayout, wide: boolean): Tileset => importTileset({ width: 256, height: 128, rgba: atlas(256, 128, wide) }, { id: `t${layout}`, layout, tile: 8, materials: [{ type: "grass", at: [0, 0], variants: 2 }, { type: "dirt", at: [0, 6], over: "grass" }] });

interface Config { style: GroundStyle; surface: GroundSurface | null; palette: GroundPalette; view: GroundView; extras: readonly GroundExtra[]; origin?: readonly [number, number]; rect?: readonly [number, number, number, number] }
const configs = (t: Terrain, m: Map): Config[] => {
  const S = surfaces(t, m), plain = groundPalette(t.types), full = surfacePalette(t.types, BIOMES), one = surfacePalette(t.types, [{ name: "plain" }]), none = surfacePalette(t.types, []), ts = tileset("blob47", false);
  const paint: GroundStyle["paint"] = (x) => (x.kind === "top" && x.tile % 3 === 0 ? { ramp: "glass", t: (x.tile % 7) / 7 } : x.kind === "extra" ? { ramp: "stone", t: 0.5 } : null);
  return [
    { style: { name: "pixel" }, surface: null, palette: plain, view: { yaw: 0.6, pitch: 0.7, pixelsPerMetre: 6 }, extras: [] },
    { style: { name: "pixel" }, surface: S[0]!, palette: full, view: { yaw: -0.4, pitch: 0.6, pixelsPerMetre: 8 }, extras: HOUSE },
    { style: { name: "voxel", voxels: 3 }, surface: S[1]!, palette: full, view: { yaw: 0, pitch: 0.9, pixelsPerMetre: 4 }, extras: [] },
    { style: { name: "pixel", screen: 2, dither: 0.5, outline: 1, gap: 0.3, decks: false }, surface: S[2]!, palette: one, view: { yaw: 1.2, pitch: 0.5, pixelsPerMetre: 5 }, extras: [] },
    { style: { name: "voxel" }, surface: null, palette: plain, view: { yaw: 2.2, pitch: 0.65, pixelsPerMetre: 5 }, extras: HOUSE },
    { style: { name: "pixel", screen: 8 }, surface: null, palette: plain, view: { yaw: 0.6, pitch: 0.7, pixelsPerMetre: 3 }, extras: [] },
    { style: { name: "custom", id: "paint", paint }, surface: null, palette: plain, view: { yaw: 0.1, pitch: 0.8, pixelsPerMetre: 4 }, extras: HOUSE },
    { style: tilesetStyle(ts, t), surface: null, palette: tilesetPalette(plain, ts), view: { yaw: 0.3, pitch: 0.7, pixelsPerMetre: 8 }, extras: [] },
    { style: { name: "pixel" }, surface: S[3]!, palette: none, view: { yaw: 0.6, pitch: 0.7, pixelsPerMetre: 6 }, extras: [], origin: [5, 7], rect: [2, 3, 10, 9] },
  ];
};
const layerRow = (L: GroundLayer): string[] => [u(L.w), u(L.h), d(L.gx0), d(L.gy0), d(L.depthRef), d(L.depthStep), sha(L.data), u(L.stats.faces), u(L.stats.texels), u(L.stats.covered)];
const axesRow = (v: GroundView, t: Terrain, c: number): number[] => {
  const a = viewAxes(v);
  return [...a.right, ...a.up, ...a.forward, a.k, a.sy, a.cy, a.sp, a.cp, ...globalPixel(a, [3.5, 2.25, -7]), groundDepth(a, 3.5, -7), ...spritePosition(a, [3.5, 2.25, -7]), ...spritePosition(a, [3.5, 2.25, -7], [0, 0, 0], 1.5), footprintToward(a, 2, 3), footprintToward(a, 2, 3, 0.7), depthRefOf(t, c, a), depthStepOf(t)];
};
const meshPaths = (t: Terrain, c: number, info: Uint32Array, i0: number, j0: number): string => {
  const names = ["n", "e", "s", "w"], out: string[] = [];
  for (let n = 0; n < info.length; n += 2) {
    const kind = info[n]! & 15, dir = (info[n]! >> 4) & 15, i = (info[n + 1]! & 0xffff) + i0, j = (info[n + 1]! >>> 16) + j0;
    if (kind > 4) continue;
    out.push(`chunk[${c}].tile[${i},${j}].${kind === 1 ? "top" : kind === 2 ? `side.${names[dir]}` : kind === 3 ? "water" : `fall.${names[dir]}`}`);
  }
  return sha(text(out.join("\n")));
};

export const TERRAIN_OPS: Record<string, Op> = {
  "terrain.palette": ([map]) => {
    const m = parse(map!), t = world(m), out: string[] = [];
    for (const o of PALETTES) out.push(...paletteRow(groundPalette(t.types, o)));
    for (const o of PALETTES) for (const name of Object.keys(SEASONS)) out.push(...paletteRow(surfacePalette(t.types, BIOMES, { ...o, season: SEASONS[name]! })), s(surfaceLayoutKey(t.types, BIOMES, o)));
    out.push(...paletteRow(seasonPalette(t.types, BIOMES.slice(0, 2), SEASONS["winter"]!, { rampLength: 6 })), s(hashText("kéel \u{1f333} ground")));
    const list = surfaces(t, m);
    for (const x of list) out.push(s(x.key), s(surfaceKey(x)), u(hashBiome(t, x.biome, 3, 2, 30, 20, x.light ?? null)), u(hashBiome(t, x.biome, -4, -4, 900, 900)));
    const rows: number[] = [];
    for (const seed of [0, 7, -41, 2147483000]) for (const n of [1, 2, 3, 4, 5]) for (let j = -3; j < 12; j += 1) for (let i = -3; i < 12; i += 1) rows.push(tileVariant(i, j, seed, n), tileVariant(i, j, seed, n, [3, 1, 0.5]));
    out.push(sha(f64(rows)));
    return out;
  },
  "terrain.tileset": ([kind]) => {
    const out: string[] = [], rows: number[] = [];
    for (let k = 0; k < 256; k += 1) rows.push(wangIndex(k));
    for (let k = 0; k < 64; k += 1) rows.push(...a2Quarter(k & 3, (k & 4) !== 0, (k & 8) !== 0, (k & 16) !== 0));
    out.push(sha(f64(rows)));
    const ts = tileset(sOf(kind!) as TilesetLayout, false), wide = tileset(sOf(kind!) as TilesetLayout, true);
    for (const x of [ts, wide]) {
      out.push(u(x.colours.length), sha(f64(x.colours.flat())), s(x.ramp), s(x.materials.join(",")), ...paletteRow(tilesetPalette(groundPalette(types), x)));
      const list: number[] = [];
      for (const type of x.materials) for (let mask = 0; mask < 256; mask += 5) for (const v of [0, 1, -3]) list.push(...(x.tileFor(type, mask, v) ?? [-1]));
      out.push(sha(f64(list)), u(x.tileFor("nope", 0) === null ? 1 : 0));
    }
    return out;
  },
  "terrain.shader": ([map, seed, count]) => {
    const m = parse(map!), t = world(m), r = drawer(uOf(seed!)), out: number[] = [];
    const top = (i: number, j: number): number => Math.max(...cornerLevels(t, i, j));
    const pals = [surfacePalette(t.types, BIOMES), surfacePalette(t.types, BIOMES), surfacePalette(t.types, [{ name: "plain" }]), surfacePalette(t.types, [])];
    surfaces(t, m).forEach((surface, n) => {
      const origin: [number, number] = n % 2 ? [3, 2] : [0, 0];
      const sh = createSurfaceShader({ terrain: t, surface, palette: pals[n]!, origin, seed: m.seed, k: 6, topOf: top, texture: (tex, x, z, y) => GPU_TEXTURES.indexOf(tex) * 0.01 + (x * 0.1 + z * 0.2 + y * 0.3) % 0.2 });
      const o = { base: 0, len: 1, tv: 0, exact: false, material: 0, biome: 0 };
      for (let q = 0; q < uOf(count!); q += 1) {
        const i = int(r, t.width), j = int(r, t.depth), kk = t.index(i, j);
        const x = (i + origin[0] + r()) * t.tileSize, z = (j + origin[1] + r()) * t.tileSize, y = r() * 8, gx = Math.floor(r() * 4000) - 2000, gy = Math.floor(r() * 4000) - 2000, light = r();
        sh.top(kk, x, y, z, gx, gy, light, o);
        const side = sh.side(kk, t.type[kk]!, x, z, gx, gy), at = sh.materialAt(x, z, gx, gy);
        out.push(o.base, o.len, o.tv, o.exact ? 1 : 0, o.material, o.biome, side[0], side[1], sh.lightAt(x, z), at.type, at.biome);
      }
      const off = sh.materialAt(-500, -500, 1, 1);
      out.push(off.type, off.biome);
    });
    return [sha(f64(out))];
  },
  "terrain.ground": ([map, chunk]) => {
    const m = parse(map!), t = world(m), a = autoTile(t, { seed: m.seed }), out: string[] = [], c = uOf(chunk!);
    for (const g of configs(t, m)) {
      const L = bakeChunk({ terrain: t, auto: a, chunk: c, view: g.view, palette: g.palette, style: g.style, extras: g.extras, seed: m.seed, ...(g.surface ? { surface: g.surface } : {}), ...(g.origin ? { origin: g.origin } : {}), ...(g.rect ? { rect: g.rect } : {}) });
      const P = composeGround([L], g.palette, { width: 300, height: 200, gx: Math.floor(L.gx0) + 10, gy: Math.floor(L.gy0) + 6, time: 1.7, clear: [9, 8, 7] });
      out.push(s(groundStyleKey(g.style)), sha(f64(axesRow(g.view, t, c))), ...layerRow(L), sha(P.rgba), sha(bytes(P.depth)), sha(bytes(P.index)));
    }
    return out;
  },
  "terrain.ground_parts": ([map, chunk]) => {
    const m = parse(map!), t = world(m), g = configs(t, m)[1]!, job = chunkBakeJob({ terrain: t, auto: autoTile(t, { seed: m.seed }), chunk: uOf(chunk!), view: { ...g.view, pixelsPerMetre: 5 }, palette: g.palette, style: g.style, extras: g.extras, seed: m.seed, surface: g.surface! });
    while (!job.step(Infinity));
    return [u(job.done ? 1 : 0), d(job.progress), ...layerRow(job.result())];
  },
  "terrain.baker": ([map]) => {
    const m = parse(map!), t = world(m), surface = surfaces(t, m)[0]!, ts = t.tileSize, palette = surfacePalette(t.types, BIOMES), style: GroundStyle = { name: "pixel" };
    const out: string[] = [], extras = (c: number): readonly GroundExtra[] => (c === 0 ? HOUSE : []), extrasKey = (c: number): string => extrasHash(extras(c));
    const baker = createGroundBaker({ terrain: t, palette, style, surface, seed: m.seed, floor: 2, keepScales: 1, extras, extrasKey });
    const view = (k: number): GroundView & { center: [number, number, number]; width: number; height: number } => ({ yaw: 0.5, pitch: 0.7, pixelsPerMetre: k, center: [(t.width * ts) / 2, 0, (t.depth * ts) / 2], width: 200, height: 150 });
    const row = (): void => {
      const st = baker.stats;
      out.push(u(st.baked), u(st.queued), u(st.layers), d(st.bytes), u(baker.ready ? 1 : 0), u(baker.covered ? 1 : 0), sha(text(baker.layers().map((l) => `${l.key}!${l.chunk}!${l.k}!${l.layer.w}`).join(";"))), sha(f64(baker.layers().flatMap((l) => [...l.layer.data]))));
    };
    out.push(u(baker.bakeFloor(view(2))));
    row();
    out.push(s(baker.plan(view(3)).join(",")));
    row();
    out.push(u(baker.bake(1e9)));
    row();
    baker.plan(view(4));
    row();
    baker.bake(1e9);
    row();
    t.setType(Math.floor(t.width / 2), Math.floor(t.depth / 2), "rock");
    t.setHeight(Math.floor(t.width / 2) + 1, Math.floor(t.depth / 2), 11);
    baker.plan(view(4));
    row();
    baker.bake(1e9);
    baker.plan(view(6));
    row();
    baker.bake(1e9);
    row();
    const v = view(3), c = baker.plan(v)[0]!, S = surfaceChunkKey(t, c, surface), j = groundJob(t, c, v, style, palette.key, "e", S), a = viewAxes(v), rect = groundRectFor(v, -2, 9);
    const L = bakeChunk({ terrain: t, auto: baker.auto, chunk: c, view: v, palette, style, seed: m.seed, surface }), sp = spriteOfLayer("k", L), back = layerOfSprite(t, sp, c, v);
    out.push(s(groundKey(t, c, v, style, palette.key)), s(groundKey(t, c, v, style, palette.key, "e", S)), s(S), s(surfaceChunkKey(t, c, null)), s(j.key), s(j.design), u(j.w), u(j.h), u(j.hash), s(j.style), s(extrasHash(HOUSE)), s(extrasHash([])));
    out.push(sha(f64([...rect, tierPriority("main", 5), tierPriority("foreground", 2e9), tierPriority("background", -2e9), groundPriority(14, 0), groundPriority(14, 2), a.sy, sp.ax, sp.ay, back.gx0, back.gy0, back.depthRef, back.depthStep])), sha(f64(chunksIn(t, rect, 1).flatMap((x) => [x.chunk, x.dist, x.ring]))), sha(f64(chunksIn(t, [0, 0, 30, 40], 0, [3, 4]).flatMap((x) => [x.chunk, x.dist, x.ring]))));
    return out;
  },
  "terrain.gpu": ([map, chunk]) => {
    const m = parse(map!), t = world(m), a = autoTile(t, { seed: m.seed }), S = surfaces(t, m), c = uOf(chunk!), out: string[] = [];
    const list = [{ surface: null, extras: [] as readonly GroundExtra[], seed: 0 }, { surface: S[0]!, extras: HOUSE, seed: m.seed }, { surface: S[1]!, extras: [], seed: m.seed, decks: false }, { surface: S[2]!, extras: HOUSE, seed: 3, origin: [5, 7] as const, rect: [2, 3, 10, 9] as const }, { surface: S[3]!, extras: [], seed: -8, origin: [32, 16] as const }];
    for (const g of list) {
      const x = { terrain: t, auto: a, chunk: c, ...g }, D = gpuChunkData(x), T = gpuTileData(x), [i0, j0] = g.origin ?? [0, 0];
      out.push(sha(bytes(D.vertices)), sha(bytes(D.info)), sha(bytes(D.tiles.texels)), sha(f64([D.tiles.tw, D.tiles.th, D.tiles.dw, D.tiles.dd, D.tiles.i0, D.tiles.j0, D.tiles.hash, T.hash, D.count, ...D.anchor, ...D.size, ...D.origin, ...D.rect, ...D.bounds])), s(D.materials.join(",")), meshPaths(t, c, D.info, D.tiles.i0 + i0, D.tiles.j0 + j0));
    }
    out.push(sha(bytes(gpuTileData({ terrain: t, chunk: c }).texels)));
    return out;
  },
  "terrain.cliffs": ([map, seed, count]) => {
    const m = parse(map!), t = hills(m), r = drawer(uOf(seed!)), out: number[] = [];
    const sites = rampSites(t), rows = sites.flatMap((x) => [x.i, x.j, x.dir, x.from]);
    sprinkle(t, m);
    for (let n = 0; n < uOf(count!); n += 1) {
      const i = int(r, t.width), j = int(r, t.depth), a = int(r, 4), f = int(r, 2) === 0 ? cliffFace(t, i, j, a) : cliffFace(t, i, j, a, -9);
      out.push(...cornerLevels(t, i, j), ...edgeLevels(t, i, j, a), meets(t, i, j, a) ? 1 : 0, canRamp(t, i, j, a) ? 1 : 0, ...(f ? faceRow(f) : [-1]));
    }
    return [sha(f64(rows)), sha(f64(out)), sha(f64(cliffFaces(t).flatMap(faceRow))), sha(f64(cliffFaces(t, [3, 2, 20, 17]).flatMap(faceRow))), sha(f64(rampSites(t, [1, 1, 9, 12]).flatMap((x) => [x.i, x.j, x.dir, x.from]))), ...tiles(t)];
  },
  "terrain.autotile": ([map, seed, count]) => {
    const m = parse(map!), t = world(m), r = drawer(uOf(seed!)), a = autoTile(t, { seed: m.seed }), out: number[] = [];
    for (let n = 0; n < uOf(count!); n += 1) {
      const i = int(r, t.width), j = int(r, t.depth), which = int(r, AUTOTILE_RULES.length), q = n & 1 ? a.at(i, j, which) : a.at(i, j, AUTOTILE_RULES[which]!.name);
      out.push(q.mask, q.index, q.variant, q.applies ? 1 : 0);
    }
    const whole = autoRow(a), custom = autoTile(t, { rules: RULES, rect: [4, 3, 40, 30], seed: 5 }), row = [...Array(256).keys()].flatMap((x) => [reduceBlob(x), blobIndex(x), cardinalIndex(x)]);
    t.setType(5, 5, "road");
    t.setHeight(6, 5, 9);
    autoTile(t, { rect: [3, 3, 9, 8], into: a, seed: m.seed });
    return [...whole, sha(f64(out)), ...autoRow(custom), u(a.rule("shore")), u(a.rule("nope") + 1), ...autoRow(a), sha(f64(row)), s(BLOB47.join(","))];
  },
  "terrain.water": ([map]) => {
    const m = parse(map!), t = hills(m), out: string[] = [];
    let low = 0;
    for (let k = 1; k < t.height.length; k += 1) if (t.height[k]! < t.height[low]!) low = k;
    const i = low % t.width, j = Math.floor(low / t.width), lv = t.height[low]!;
    const rows = (x: Array<[number, number]> | null): string => (x ? sha(f64(x.flat())) : s("null"));
    out.push(rows(floodWater(t, i, j, lv + 3, { max: 3 })), rows(floodWater(t, i, j, lv + 9, { edges: false })), rows(floodWater(t, i, j, lv)), rows(floodWater(t, -1, 0, 5)), rows(floodWater(t, i, j, lv + 2)));
    soak(t, m);
    const levels = carveRiver(t, [[1, 1], [2, 1], [3, 2], [4, 2], [5, 3]], { width: 3, depth: 1 });
    const bodyRows = (): number[] => waterBodies(t).flatMap((b) => [b.level, b.tiles, ...b.rect, b.deep, ...b.at]);
    const classes = t.type.map((_, k) => ["dry", "shallow", "deep"].indexOf(waterClass(t, k % t.width, Math.floor(k / t.width))));
    out.push(s(levels.join(",")), sha(f64(bodyRows())), sha(classes), ...tiles(t), u(t.version));
    out.push(u(drain(t, lv + 2)), sha(f64(bodyRows())), u(drain(t)), sha(bytes(t.water)));
    return out;
  },
  "terrain.bridges": ([map, count]) => {
    const m = parse(map!), t = hills(m);
    sprinkle(t, m);
    soak(t, m);
    const label = new Int32Array(t.width * t.depth);
    for (let k = 0; k < label.length; k += 1) label[k] = Math.floor((k % t.width) / 9);
    const prefer = (i: number, j: number): boolean => hash2(i, j, 11) < 0.5;
    const a = bridgeSpans(t), b = bridgeSpans(t, { maxSpan: 4, minSpan: 2, prefer, regions: label }), c = bridgeSpans(t, { prefer, preferredOnly: true });
    const out = [sha(f64(a.flatMap(spanRow))), sha(f64(b.flatMap(spanRow))), sha(f64(c.flatMap(spanRow)))];
    for (const x of a.slice(0, uOf(count!))) {
      const p = bridgePlacement(t, x), q = bridgePlacement(t, x, { overlap: 1.25, width: 2 });
      out.push(sha(f64([...p.pos, p.yaw, p.length, p.width, p.level, ...q.pos, q.yaw, q.length, q.width, ...spanTiles(x).flat()])));
    }
    if (a[0]) { applyBridge(t, a[0]); out.push(...tiles(t)); removeBridge(t, a[0]); out.push(...tiles(t)); }
    return out;
  },
  "terrain.path": ([map]) => {
    const t = world(parse(map!)), out: string[] = [];
    const blocked = new Uint8Array(t.width * t.depth);
    for (let k = 0; k < blocked.length; k += 1) blocked[k] = hash2(k, 1, 4) < 0.03 ? 1 : 0;
    for (const moveClass of MOVE_CLASSES) {
      const gs = [buildPathGrid(t, { moveClass }), buildPathGrid(t, { moveClass, blocked, ford: 2.5, bridge: 3 }), buildPathGrid(t, { moveClass, blocked: (i, j) => (i ^ j) % 11 === 0, costs: { grass: 1.4, rock: 0, sand: 300 } })];
      for (const g of gs) {
        const c = regions(g);
        out.push(sha(g.cost), sha(g.links), sha(bytes(g.level)), u(g.version), sha(bytes(c.label)), u(c.count), s(c.sizes.join(",")), sha(clearance(g)));
        let n = 0;
        for (let j = -1; j <= t.depth; j += 7) for (let i = -1; i <= t.width; i += 5) n += (g.passable(i, j) ? 1 : 0) + (g.linked(i, j, (i + j + 16) & 7) ? 2 : 0);
        out.push(u(n));
      }
    }
    return out;
  },
  "terrain.flow": ([map, seed, count]) => {
    const t = world(parse(map!)), r = drawer(uOf(seed!)), g = buildPathGrid(t), out: string[] = [], steers: number[] = [];
    const row = (f: { dist: Uint32Array; dir: Uint8Array; goals: readonly number[]; reached: number }): string[] => [sha(bytes(f.dist)), sha(f.dir), s(f.goals.join(",")), u(f.reached)];
    const within = new Uint8Array(g.cost.length);
    for (let k = 0; k < within.length; k += 1) within[k] = k % t.width < t.width - 9 ? 1 : 0;
    let into: ReturnType<typeof flowField> | undefined;
    for (let n = 0; n < 6; n += 1) {
      const a = int(r, t.width), b = int(r, t.depth), c = int(r, t.width), e = int(r, t.depth), goals = n % 2 ? [b * t.width + a, e * t.width + c, -4, g.cost.length + 1, b * t.width + a] : [[a, b], [c, e]] as [number, number][];
      const f = flowField(g, goals, { ...(into ? { into } : {}), ...(n % 3 === 1 ? { within } : {}), ...(n % 3 === 2 ? { maxDist: 200 } : {}) });
      out.push(...row(f));
      const path = followField(f, c, e), cut = followField(f, a, b, 3);
      out.push(sha(f64([...path.flat(), -1, ...cut.flat()])));
      for (let q = 0; q < uOf(count!); q += 1) {
        const x = (r() * 1.2 - 0.1) * t.width * t.tileSize, z = (r() * 1.2 - 0.1) * t.depth * t.tileSize, st = steer(f, x, z, t.tileSize);
        steers.push(st[0], st[1]);
      }
      into = f;
    }
    const cache = createFlowCache({ capacity: 2 }), make = (a: number) => (spare?: ReturnType<typeof flowField>) => flowField(g, [a], spare ? { into: spare } : {}), log: number[] = [];
    for (const key of [1, 2, 1, 3, 2, 3, 3, 4]) { const f = cache.get(`k${key}`, make(key * 7)); log.push(f.reached, cache.has("k1") ? 1 : 0, cache.size, cache.hits, cache.misses); }
    cache.clear();
    out.push(sha(f64(steers)), s(log.join(",")), u(cache.size), u(GOAL), u(UNREACHED));
    return out;
  },
  "terrain.sectors": ([map, seed, count]) => {
    const t = world(parse(map!)), r = drawer(uOf(seed!)), out: string[] = [];
    for (const [size, spacing, moveClass] of [[16, 5, "ground"], [8, 3, "hover"], [32, 7, "large"]] as Array<[number, number, MoveClass]>) {
      const g = buildPathGrid(t, { moveClass }), h = buildSectors(g, { size, spacing });
      const nodes = (): string[] => [u(h.sectorsX), u(h.sectorsZ), sha(f64(h.nodes.flatMap((n) => [n.k, n.sector]))), sha(f64(h.edges.flatMap((e) => [...e.flat(), -1]))), u(h.stats.nodes), u(h.stats.edges)];
      out.push(...nodes());
      const log: number[] = [], rects: number[] = [];
      for (let n = 0; n < uOf(count!); n += 1) {
        const a = int(r, t.width), b = int(r, t.depth), c = int(r, t.width), e = int(r, t.depth), q = h.route([a, b], [c, e]);
        log.push(q ? q.cost : -1, ...(q ? [...q.sectors, -2, ...q.nodes, -3] : []));
        if (q && n % 9 === 0) { const f = flowField(g, [[c, e]], { within: h.corridor(q, 1) }); out.push(sha(h.corridor(q, n % 2)), sha(bytes(f.dist))); }
        rects.push(h.sectorOf(a, b), ...h.sectorRect(h.sectorOf(c, e)));
      }
      out.push(sha(f64(log)), sha(f64(rects)));
      const again = pathGridOf(g.width, g.depth, g.cost.slice().fill(1, 0, 30), g.links, { moveClass, level: g.level });
      h.refresh(again);
      out.push(...nodes(), sha(f64((h.route([0, 0], [t.width - 1, t.depth - 1])?.nodes ?? [-5]).slice())));
    }
    return out;
  },
  "terrain.colliders": ([map, seed, count]) => {
    const t = world(parse(map!)), r = drawer(uOf(seed!)), near: number[] = [];
    const a = terrainColliders(t), b = terrainColliders(t, { decks: false, floor: -4 }), c = terrainColliders(t, { deckThickness: 0.6 });
    const cache = new Map<number, ChunkColliders>();
    for (let n = 0; n < uOf(count!); n += 1) {
      const x = r() * t.width * t.tileSize, z = r() * t.depth * t.tileSize, rad = r() * 30, q = collidersNear(t, x, z, rad, cache);
      near.push(x, z, ...q.boxes.flatMap(solidRow), -7, ...q.wedges.flatMap(solidRow));
      if (n === 3) t.setHeight(2, 2, 40);
    }
    return [...[a, b, c].map((g) => sha(f64(g.chunks.flatMap(collidersRow)))), u(a.boxes.length), u(a.wedges.length), sha(f64(near)), u(cache.size), sha(f64(RAMP_YAW)), sha(f64(collidersRow(chunkColliders(t, 0))))];
  },
  "terrain.grid": ([spec, seed, count]) => {
    const t = createTerrain(JSON.parse(sOf(spec!)) as TerrainSpec), r = drawer(uOf(seed!)), log: string[] = [];
    const off = t.onChange((c) => log.push(`${c.chunks.join(",")}:${c.rect.join(",")}`));
    for (let n = 0; n < uOf(count!); n += 1) {
      const a = int(r, 11), i = int(r, t.width), j = int(r, t.depth), v = int(r, 9) - 3;
      if (a === 0) t.setHeight(i, j, v);
      else if (a === 1) t.setType(i, j, v + 3);
      else if (a === 2) t.setType(i, j, NAMES[v + 3]!);
      else if (a === 3) t.setFlag(i, j, 1 << (v + 3) % 5, (i & 1) === 0);
      else if (a === 4) t.setRamp(i, j, v < 0 ? null : v % 4);
      else if (a === 5) t.setWater(i, j, v < 0 ? null : v);
      else if (a === 6) t.setDeck(i, j, v < 0 ? null : v, (j & 1) as 0 | 1);
      else if (a === 7) t.batch(() => { t.setHeight(i, j, v + 1); t.batch(() => { if (t.inside(i + 1, j)) t.setHeight(i + 1, j, v + 2); }); if (t.inside(i, j + 1)) t.setType(i, j + 1, 1); });
      else if (a === 8) log.push(t.takeDirty().join(","));
      else if (a === 9) { const w = Math.min(4, t.width - i), h = Math.min(3, t.depth - j), p = t.read(i, j, w, h); p.height[0] = v; p.water[p.water.length - 1] = v; t.write(p); log.push(`v${t.version}`); }
      else { const c = t.clone(); c.setHeight(i, j, v + 40); log.push(`${c.version}|${t.version}|${neighbour(t, i, j, n & 3)?.join(",") ?? "x"}`); }
    }
    off();
    t.setHeight(0, 0, 77);
    const out: number[] = [];
    for (let n = 0; n < uOf(count!); n += 1) {
      const x = (r() * 1.2 - 0.1) * t.width * t.tileSize, z = (r() * 1.2 - 0.1) * t.depth * t.tileSize, q = t.surfaceAt(x, z), [i, j] = t.tileAt(x, z), c = t.centre(i, j);
      out.push(t.heightAt(x, z), q.i, q.j, q.ground, q.water ?? -1e9, q.deck ?? -1e9, q.type, ...c, t.waterDepth(i, j), t.isRamp(i, j) ? 1 : 0, t.isBridge(i, j) ? 1 : 0, t.chunkOf(i, j), ...t.chunkRect(t.chunkOf(i, j)));
    }
    return [sha(text(log.join(";"))), ...tiles(t), sha(f64(out)), u(hashTiles(t, 0, 0, t.width, t.depth)), u(hashTiles(t, -2, 3, 9, 9)), u(t.version), s(t.takeDirty().join(",")), u(FLAG.RIVER), s(types.list.map((x) => `${x.name}|${x.id}|${x.buildable}|${x.face}|${d(x.glow)}|${x.cycle}|${x.texture}`).join(";"))];
  },
};

type Line = (op: string, input: string[]) => string;

function grid(line: Line): string[] {
  const out: string[] = [];
  const specs = [{ width: 70, depth: 48, chunk: 16, id: "a" }, { width: 33, depth: 90, tileSize: 1.5, stepHeight: 0.75, chunk: 8, id: "b", fill: "sand", level: 3 }];
  for (const [n, spec] of specs.entries()) out.push(line("terrain.grid", [s(JSON.stringify(spec)), u(n + 1), u(900)]));
  return out;
}

const MAPS: Map[] = [{ width: 64, depth: 48, chunk: 16, seed: 3 }, { width: 40, depth: 70, chunk: 8, tileSize: 1.5, stepHeight: 0.75, seed: 8 }];
const SMALL: Map = { width: 20, depth: 20, chunk: 5, seed: 4 };
const each = (line: Line, op: string, ...rest: string[]): string[] => MAPS.map((m) => line(op, [s(JSON.stringify(m)), ...rest]));

/** The suites, with the cases fixed here: generate.ts writes them. */
export const TERRAIN_SUITES: ReadonlyArray<{ name: string; ts: "any" | "darwin-arm64"; cases: (line: Line) => string[] }> = [
  { name: "terrain", ts: "any", cases: (line) => [...grid(line), ...each(line, "terrain.cliffs", u(2), u(600)), ...each(line, "terrain.autotile", u(3), u(800)), ...each(line, "terrain.water"), ...each(line, "terrain.bridges", u(6)), ...each(line, "terrain.colliders", u(4), u(12)), ...each(line, "terrain.path"), ...each(line, "terrain.flow", u(5), u(200)), ...each(line, "terrain.sectors", u(6), u(60)), ...each(line, "terrain.palette"), ...["blob47", "wang16", "rpgmaker-a2"].map((k) => line("terrain.tileset", [s(k)]))] },
  { name: "terrain-ground", ts: "darwin-arm64", cases: (line) => [...each(line, "terrain.shader", u(7), u(500)), ...each(line, "terrain.ground", u(0)), ...each(line, "terrain.ground", u(1)), ...[0, 1, 5].map((c) => line("terrain.ground_parts", [s(JSON.stringify(SMALL)), u(c)])), ...each(line, "terrain.baker"), ...each(line, "terrain.gpu", u(0)), ...each(line, "terrain.gpu", u(2))] },
];
