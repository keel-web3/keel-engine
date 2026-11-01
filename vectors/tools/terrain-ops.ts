// The TypeScript side of packages/terrain: what native/keel/test/vectors/terrain_ops.cpp is held to.

import { hash2, vnoise2 } from "../../packages/core/src/index.ts";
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
const solidRow = (c: { c: readonly number[]; h: readonly number[]; yaw?: number; mat: number | string; lo?: number }): number[] => [...c.c, ...c.h, c.yaw ?? 0, c.lo ?? 0, c.mat === "deck" ? -1 : c.mat as number];
const collidersRow = (c: ChunkColliders): number[] => [c.chunk, c.version, ...c.boxes.flatMap(solidRow), -7, ...c.wedges.flatMap(solidRow), -8];

export const TERRAIN_OPS: Record<string, Op> = {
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
const each = (line: Line, op: string, ...rest: string[]): string[] => MAPS.map((m) => line(op, [s(JSON.stringify(m)), ...rest]));

/** The suites, with the cases fixed here: generate.ts writes them. */
export const TERRAIN_SUITES: ReadonlyArray<{ name: string; ts: "any" | "darwin-arm64"; cases: (line: Line) => string[] }> = [
  { name: "terrain", ts: "any", cases: (line) => [...grid(line), ...each(line, "terrain.cliffs", u(2), u(600)), ...each(line, "terrain.autotile", u(3), u(800)), ...each(line, "terrain.water"), ...each(line, "terrain.bridges", u(6)), ...each(line, "terrain.colliders", u(4), u(12)), ...each(line, "terrain.path"), ...each(line, "terrain.flow", u(5), u(200)), ...each(line, "terrain.sectors", u(6), u(60))] },
];
