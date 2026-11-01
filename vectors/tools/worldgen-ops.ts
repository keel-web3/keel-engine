// The TypeScript side of packages/worldgen: what native/keel/test/vectors/worldgen_ops.cpp is held to.

import { canonicalJson } from "../../packages/replay/src/run.ts";
import { terrainTypes, createTerrain } from "../../packages/terrain/src/index.ts";
import { CELL, CRAWL_ACTS, CRAWL_THEMES, DUNGEON_PROP_RULES, buildDungeonScene, crawlPalette, crawlRamp, createFog, dressDungeon, generateRunner, lightMask, walkableAt, DEFAULT_ACTS, DEFAULT_BIOMES, DUNGEON_TILES, ROOM_TEMPLATES, TEMPLATE_PROPS, THEMES, TOWN_TILES, checkDungeon, distances, dungeonLayers, edgeTiles, generateDungeon, overlappingModel, solveWfc, tiledModel, wfcDungeonCells, wfcTown, wrapYaw, FOLIAGE_LAYERS, ORES, STRUCTURES, blit, createBiomePainter, createBiomeTable, createLayers, createOverworld, cropLayers, drawLayersFor, fbm, foliageProfile, groundTypeAt, hash01, hashLayers, hashU32, noiseField, reskin, rng, scatterIn, seasonPaletteFor, seedOf, simplex2, stampStructure, toTerrain, writeTerrain } from "../../packages/worldgen/src/index.ts";
import { BIOME_TABLE, ROOM_TEMPLATES_SCHEMA, TILESET_RULES, WORLD_RECIPE, chooseTemplates, createWorldBaker, createWorldStream, decodeBiomes, decodeRecipe, decodeRooms, decodeTileset, defineRecipe, defineWorldPack, encodeBiomes, encodeRecipe, encodeRooms, encodeTileset, generateWorldLevel, interiorRecipe, maskBounds, maskFn, runPipeline, stageKinds, stageOf, worldOptions, worldPackManifest, worldSurface } from "../../packages/worldgen/src/index.ts";
import type { FoliageLayer, MaskSpec, NoiseSpec, OverworldParams, TileLayers, WorldBaker, WorldMap, WorldPack } from "../../packages/worldgen/src/index.ts";
import { encodeSchema, schemaId } from "../../packages/codec/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

const text = (v: unknown): Uint8Array => new TextEncoder().encode(canonicalJson(JSON.parse(JSON.stringify(v))));
const digest = (v: unknown): string => sha(text(v));
const parsed = <T>(token: string): T => JSON.parse(sOf(token)) as T;
const f64 = (a: readonly number[]): Float64Array => new Float64Array(a);
function layerBytes(L: TileLayers): Uint8Array {
  const parts = [L.height, L.type, L.water, L.flags, L.dir, L.biome, L.light, L.under, L.ore, L.zone];
  return Buffer.concat(parts.map((a) => Buffer.from(a.buffer, a.byteOffset, a.byteLength)));
}
const layersOut = (L: TileLayers): Tokens => [sha(layerBytes(L)), u(hashLayers(L, L.i0, L.j0, L.i0 + L.w, L.j0 + L.d))];
const placedJson = (st: ReturnType<ReturnType<typeof createOverworld>["structuresIn"]>[number]): unknown => ({ id: st.id, ci: st.ci, cj: st.cj, level: st.level, biome: st.biome, seed: st.seed, rect: st.rect, tiles: st.plan.tiles.length, things: st.things });
const NOISES: NoiseSpec[] = [
  { freq: 0.013 }, { freq: 1 / 70, octaves: 5, gain: 0.45, lacunarity: 1.9 }, { freq: 0.2, octaves: 2, ridged: true }, { freq: 0.05, kind: "value", octaves: 4 },
  { freq: 1 / 320, octaves: 4, warp: { freq: 1 / 200, amp: 60 } }, { freq: 0.02, warp: { freq: 0.01, amp: 9, octaves: 3 } },
];

export const WORLDGEN_OPS: Record<string, Op> = {
  "worldgen.seed": ([seed, label]) => [d(seedOf(sOf(seed!), sOf(label!))), d(seedOf(Number(sOf(seed!)) || 7.5, sOf(label!)))],
  "worldgen.noise": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [], n = uOf(count!);
    for (let k = 0; k < n; k += 1) {
      const x = (r() - 0.5) * 4000, z = (r() - 0.5) * 4000, sd = Math.floor(r() * 4294967296) | 0;
      out.push(hashU32(Math.floor(x), Math.floor(z), sd), simplex2(x, z, sd));
      for (const spec of NOISES) out.push(fbm(spec, x, z, sd), noiseField(sd, spec)(x, z));
    }
    return [sha(f64(out))];
  },
  "worldgen.rng": ([seed, count]) => {
    const R = rng(uOf(seed!) | 0), out: number[] = [], list = Array.from({ length: 20 }, (_, i) => i);
    for (let k = 0; k < uOf(count!); k += 1) out.push(R.f(), R.int(-3, 40), R.between(-1, 9), R.chance(0.4) ? 1 : 0, R.pick(list), R.weighted(list, (x) => (x % 3) - 0.5));
    return [sha(f64(out)), sha(f64(R.shuffle(list)))];
  },
  "worldgen.data": () => {
    const table = createBiomeTable();
    return [digest(DEFAULT_BIOMES), digest(DEFAULT_ACTS), digest(table.surfaceBiomes()), digest(STRUCTURES.map((x) => ({ id: x.id, spacing: x.spacing, separation: x.separation, radius: x.radius, salt: x.salt, biomes: x.biomes ?? null, maxRelief: x.maxRelief, chance: x.chance }))), s(ORES.join(",")), s(FOLIAGE_LAYERS.join(",")), s([0.5, 2.5, 3, 7].map((k) => drawLayersFor(k).join(",")).join(";"))];
  },
  "worldgen.table": ([seed, count, act]) => {
    const table = createBiomeTable(), r = drawer(uOf(seed!)), out: number[] = [];
    const a = sOf(act!), allowed = a ? table.allowedFor(DEFAULT_ACTS.find((x) => x.id === a)!.biomes) : null;
    for (let k = 0; k < uOf(count!); k += 1) {
      const c = { temperature: r() * 2 - 1, humidity: r() * 2 - 1, continentalness: r() * 2 - 1, erosion: r() * 2 - 1, weirdness: r() * 2 - 1 };
      const h = k % 3 === 0 ? null : Math.floor(r() * 14) - 2;
      const n = table.nearest(c, h, allowed);
      out.push(n.first, n.second, n.edge);
      for (const kind of ["ocean", "beach", "shore", "river", "underground"] as const) out.push(table.ofKind(kind, c.temperature, allowed));
    }
    return [sha(f64(out))];
  },
  "worldgen.layers": ([seed, params, i0, j0, w, h]) => {
    const o = createOverworld(sOf(seed!), { params: parsed<OverworldParams>(params!) });
    const L = o.block(uOf(i0!) - 1000, uOf(j0!) - 1000, uOf(w!), uOf(h!));
    const a = createLayers(L.i0 + 3, L.j0 - 2, 12, 9, o.types, { fill: "sand", level: 2 });
    const n = blit(L, a, (k) => k % 3 !== 1);
    const c = cropLayers(L, L.i0 + 2, L.j0 + 1, 7, 6, o.types);
    const t = toTerrain(L, { chunk: 8 });
    const t2 = createTerrain({ width: 20, depth: 16, chunk: 8, types: o.types });
    return [...layersOut(a), u(n), ...layersOut(c), sha(t.height), sha(t.type), sha(t.water), sha(t.flags), sha(t.dir), u(writeTerrain(L, t2)), sha(t2.height), sha(t2.type), sha(t2.water), sha(t2.flags), sha(t2.dir), u(t2.version), u(writeTerrain(L, t2, (k) => k % 2 === 0))];
  },
  "worldgen.column": ([seed, params, n]) => {
    const o = createOverworld(sOf(seed!), { params: parsed<OverworldParams>(params!) }), r = drawer(77), out: number[] = [];
    for (let k = 0; k < uOf(n!); k += 1) {
      const c = o.column(Math.floor(r() * 3000) - 1500, Math.floor(r() * 3000) - 1500);
      out.push(c.climate.temperature, c.climate.humidity, c.climate.continentalness, c.climate.erosion, c.climate.weirdness, c.raw, c.height, c.water, c.biome, c.type, c.river, c.edge);
    }
    return [sha(f64(out))];
  },
  "worldgen.block": ([seed, params, i0, j0, w, h]) => {
    const o = createOverworld(sOf(seed!), { params: parsed<OverworldParams>(params!) });
    const a = uOf(i0!) - 1000, b = uOf(j0!) - 1000, W = uOf(w!), H = uOf(h!);
    return [...layersOut(o.block(a, b, W, H)), digest(o.thingsIn(a, b, a + W, b + H)), digest(o.structuresIn(a, b, a + W, b + H).map(placedJson)), s("columns,smooth,structures,steep,ores,ramps,caves,crop")];
  },
  // Chunks one at a time, each with its own hash: the C++ asks in reverse, so the same bits show order doesn't matter.
  "worldgen.chunks": ([seed, params, list, size]) => {
    const o = createOverworld(sOf(seed!), { params: parsed<OverworldParams>(params!) }), out: string[] = [], n = uOf(size!);
    for (const c of sOf(list!).split(";")) { const [a, b] = c.split(",").map(Number); out.push(...layersOut(o.block(a! * n, b! * n, n, n))); }
    return out;
  },
  // One structure alone is the block round it: the first one standing in the area.
  "worldgen.structure": ([seed, params, kind, i0, j0, i1, j1]) => {
    const o = createOverworld(sOf(seed!), { params: parsed<OverworldParams>(params!) });
    const st = o.structuresIn(uOf(i0!) - 2000, uOf(j0!) - 2000, uOf(i1!) - 2000, uOf(j1!) - 2000).find((x) => x.def.id === sOf(kind!));
    if (!st) return [s("none")];
    const [a, b, c, e] = st.rect, L = o.block(a, b, c - a, e - b);
    const m = createLayers(a, b, c - a, e - b, o.types);
    stampStructure(st, m, o.types, o.table);
    return [s(st.id), digest(placedJson(st)), ...layersOut(L), ...layersOut(m)];
  },
  "worldgen.scatter": ([seed, params, i0, j0, w, h, opts]) => {
    const o = createOverworld(sOf(seed!), { params: parsed<OverworldParams>(params!) });
    const q = parsed<{ layers?: FoliageLayer[]; density?: number; tileSize?: number; swap?: string; exclude?: boolean }>(opts!);
    const a = uOf(i0!) - 1000, b = uOf(j0!) - 1000, W = uOf(w!), H = uOf(h!), ts = q.tileSize ?? 2;
    const L = o.block(a - 4, b - 4, W + 8, H + 8);
    const swap = q.swap ? o.table.index(q.swap) : null;
    return [digest(scatterIn(L, [a * ts, b * ts, (a + W) * ts, (b + H) * ts], { seed: sOf(seed!), table: o.table, types: o.types, tileSize: ts, ...(q.layers ? { layers: q.layers } : {}), ...(q.density !== undefined ? { density: q.density } : {}), ...(q.exclude ? { exclude: (i, j) => (i + j) % 5 === 0 } : {}), ...(swap !== null ? { biomeOf: (i, _j, bm) => (i % 2 ? swap : bm) } : {}) }))];
  },
  "worldgen.reskin": ([seed, i0, j0, w, h, to, keep]) => {
    const o = createOverworld(sOf(seed!)), L = o.block(uOf(i0!) - 1000, uOf(j0!) - 1000, uOf(w!), uOf(h!));
    const n = reskin(L, o.table, o.types, sOf(to!), (i, j) => (i ^ j) % 7 !== 3, { keepPaved: uOf(keep!) === 1 });
    return [u(n), ...layersOut(L), u(groundTypeAt(o.table, o.types, o.table.index(sOf(to!)), 12, -9, 4242))];
  },
  "worldgen.paint": ([seed, biome, steps, rate]) => {
    const o = createOverworld(sOf(seed!), { params: { only: "plains", land: 1, rivers: 0, lakes: 0, structures: false } }), L = o.block(0, 0, 48, 40);
    const t = toTerrain(L, { chunk: 8 }), map = L.biome.slice();
    const p = createBiomePainter({ terrain: t, biome: map, table: o.table, seed: "paint-1" });
    const tiles = Array.from({ length: 30 }, (_, i) => 20 * 48 + 10 + i);
    const c0 = p.paint(tiles, sOf(biome!));
    const taken = p.spread(sOf(biome!), { steps: uOf(steps!), rate: dOf(rate!) });
    const more = p.spread(sOf(biome!), { steps: 2, seeds: [5, 900], limit: 40 });
    return [s(c0.join(",")), s(taken.join(",")), s(more.join(",")), u(p.count(sOf(biome!))), sha(map), sha(t.type)];
  },
  "worldgen.season": ([season]) => {
    const p = seasonPaletteFor(terrainTypes(), createBiomeTable(), sOf(season!));
    return [sha(f64(p.colours.flat() as number[])), s(p.key), u(p.colours.length)];
  },
  "worldgen.profile": ([biome, season]) => [s(foliageProfile(sOf(biome!), sOf(season!)))],
};

type D = ReturnType<typeof generateDungeon>;
const dungeonJson = (x: D): unknown => ({ ...x, cells: Array.from(x.cells) });
const themeOf = (name: string): (typeof THEMES)[string] => THEMES[name]!;
const wfcOut = (r: ReturnType<typeof solveWfc>): Tokens => [sha(r.grid), u(r.ok ? 1 : 0), s(r.reason), u(r.contradictions), u(r.backtracks), u(r.decisions)];

Object.assign(WORLDGEN_OPS, {
  "worldgen.wfc.tiles": () => [digest(DUNGEON_TILES), digest(TOWN_TILES), digest(edgeTiles([{ name: "a", rows: ["ab", "cd"], weight: 2 }, { name: "b", rows: ["aa", "aa"], weight: 3 }]))],
  "worldgen.wfc.tiled": ([seed, w, h, steps, town]) => {
    const tiles = uOf(town!) ? TOWN_TILES : DUNGEON_TILES;
    return wfcOut(solveWfc(tiledModel(tiles), { width: uOf(w!), height: uOf(h!), seed: seedOf(sOf(seed!), "wfc"), ...(uOf(steps!) ? { steps: uOf(steps!) } : {}) }));
  },
  "worldgen.wfc.overlap": ([seed, sample, sw, sh, n, sym, periodic, w, h]) => {
    const list = Uint8Array.from(sOf(sample!).split(",").map(Number));
    const m = overlappingModel(list, uOf(sw!), uOf(sh!), { N: uOf(n!), symmetry: uOf(sym!) as 1 | 2 | 4 | 8, periodic: uOf(periodic!) === 1 });
    return [u(m.count), s(m.names.join(",")), sha(f64(Array.from(m.weights))), digest(m.patterns.map((p) => Array.from(p))), ...wfcOut(solveWfc(m, { width: uOf(w!), height: uOf(h!), seed: seedOf(sOf(seed!), "wfc") }))];
  },
  "worldgen.wfc.fail": ([seed]) => {
    // (Two tiles that can't touch: impossible, and a budget too small to finish.)
    const bad = tiledModel([{ name: "a", weight: 1, edges: ["x", "y", "z", "w"] }, { name: "b", weight: 1, edges: ["p", "q", "r", "s"] }]);
    const tight = solveWfc(tiledModel(TOWN_TILES), { width: 12, height: 9, seed: seedOf(sOf(seed!), "wfc"), steps: 5, constrain: (x, y) => (x === 0 && y === 0 ? [1] : null) });
    return [...wfcOut(solveWfc(bad, { width: 4, height: 4, seed: 3 })), ...wfcOut(tight)];
  },
  "worldgen.wfc.dungeon": ([seed, w, d]) => [sha(wfcDungeonCells(sOf(seed!), uOf(w!), uOf(d!)))],
  "worldgen.wfc.town": ([seed, w, d]) => { const t = wfcTown(sOf(seed!), uOf(w!), uOf(d!)); return [s(t.plan.join("/")), ...wfcOut(t.result)]; },
  "worldgen.data2": () => [digest(ROOM_TEMPLATES), digest(TEMPLATE_PROPS), digest(THEMES)],
  "worldgen.yaw": ([seed, n]) => { const r = drawer(uOf(seed!)), out: number[] = []; for (let k = 0; k < uOf(n!); k += 1) out.push(wrapYaw((r() - 0.5) * 40)); return [sha(f64(out))]; },
  "worldgen.dungeon": ([seed, w, h, params, theme]) => {
    const W = uOf(w!), H = uOf(h!), x = generateDungeon(sOf(seed!), W, H, parsed(params!));
    const dl = dungeonLayers(x, terrainTypes(), { i0: 3, j0: -2, level: 2, theme: themeOf(sOf(theme!)), biome: 4, tileSize: 2 });
    return [digest(dungeonJson(x)), digest(checkDungeon(x)), sha(distances(x.cells, W, H, x.start)), ...layersOut(dl.layers), digest(dl.things), s(String(x.stats["attempt"]))];
  },
  "worldgen.room": ([seed, w, h, params]) => {
    const x = generateDungeon(sOf(seed!), uOf(w!), uOf(h!), parsed(params!)), dl = dungeonLayers(x, terrainTypes());
    return x.rooms.flatMap((r) => [u(r.id), ...layersOut(cropLayers(dl.layers, r.x, r.y, r.w, r.h, terrainTypes()))]);
  },
} as Record<string, Op>);

type Dressed = ReturnType<typeof dressDungeon>;
const dressJson = (S: Dressed): unknown => ({ ...S, cells: Array.from(S.cells), floor: Array.from(S.floor), decor: Array.from(S.decor), variant: Array.from(S.variant), roomOf: Array.from(S.roomOf), blocked: Array.from(S.blocked) });
const dressOf = (seed: string, w: string, h: string, params: string, theme: string, opts: string): Dressed => dressDungeon(generateDungeon(sOf(seed), uOf(w), uOf(h), parsed(params)), sOf(theme), parsed(opts));
const sceneOut = (S: Dressed, all: boolean): Tokens => {
  const c = buildDungeonScene(S, { allFaces: all });
  const walks: number[] = [];
  for (let z = -1; z < c.d * c.tile + 1; z += 0.37) for (let x = -1; x < c.w * c.tile + 1; x += 0.37) walks.push(walkableAt(c, x, z) ? 1 : 0);
  return [sha(c.fine), sha(c.height), sha(c.walk), sha(c.quads), u(c.count), digest(c.flames), digest(c.doors), digest(c.abyss), digest(c.stats), sha(Uint8Array.from(walks))];
};

Object.assign(WORLDGEN_OPS, {
  "worldgen.crawl": () => [digest(CRAWL_THEMES), digest(CRAWL_ACTS), digest(DUNGEON_PROP_RULES), ...CRAWL_ACTS.map((id) => { const p = crawlPalette(CRAWL_THEMES[id]!); return sha(p.rgba); }), digest(crawlRamp({ h: 40, c: 0.1, L: [0.2, 0.8] }, 5))],
  "worldgen.dress": ([seed, w, h, params, theme, opts]) => [digest(dressJson(dressOf(seed!, w!, h!, params!, theme!, opts!)))],
  "worldgen.dress.room": ([seed, w, h, params, theme, opts]) => {
    const S = dressOf(seed!, w!, h!, params!, theme!, opts!);
    return S.rooms.flatMap((r) => [u(r.id), s(`room:${r.id}:${r.kind}`), digest({ room: r, props: S.props.filter((p) => p.room === r.id), lights: S.lights.filter((l) => l.prop >= 0 && S.props[l.prop]!.room === r.id) })]);
  },
  "worldgen.scene": ([seed, w, h, params, theme, opts, all]) => sceneOut(dressOf(seed!, w!, h!, params!, theme!, opts!), uOf(all!) === 1),
  "worldgen.light": ([seed, w, h, params, theme]) => {
    const S = dressOf(seed!, w!, h!, params!, theme!, s("{}")), c = buildDungeonScene(S);
    const out: Tokens = [];
    for (const L of S.lights.slice(0, 6)) { const m = lightMask(c, L.x, L.z, L.radius); out.push(digest([m.size, m.x0, m.z0]), sha(m.data.subarray(0, m.size * m.size))); }
    const hero = lightMask(c, (S.start[0] + 0.5) * S.tile, (S.start[1] + 0.5) * S.tile, 4.6);
    out.push(digest([hero.size, hero.x0, hero.z0]), sha(hero.data));
    return out;
  },
  "worldgen.fog": ([seed, w, h, params, theme, radius, remembered]) => {
    const S = dressOf(seed!, w!, h!, params!, theme!, s("{}"));
    const F = createFog(S, { radius: uOf(radius!), remembered: uOf(remembered!) / 100 });
    const out: Tokens = [];
    const state = () => { out.push(sha(F.shown), sha(F.seen), u(F.counts.seen), u(F.counts.visible)); };
    const middle = (c: readonly [number, number]): [number, number] => [(c[0] + 0.5) * S.tile, (c[1] + 0.5) * S.tile];
    F.look(...middle(S.start)); state();
    for (let t = 0; t < 12; t += 1) out.push(u(F.ease(0.05) ? 1 : 0));
    state();
    F.look(...middle(S.exit), (c) => S.cells[c] === CELL.LOCKED);
    for (let t = 0; t < 6; t += 1) out.push(u(F.ease(0.4) ? 1 : 0));
    state();
    F.look(-5, -5); F.ease(1); state();
    F.revealAll(); state();
    return out;
  },
  "worldgen.runner": ([seed, params, theme]) => {
    const R = generateRunner(sOf(seed!), parsed(params!));
    return [digest({ ...R, dungeon: dungeonJson(R.dungeon) }), ...sceneOut(dressDungeon(R.dungeon, sOf(theme!), { seed: sOf(seed!) }), false)];
  },
} as Record<string, Op>);

const mapOut = (m: WorldMap): Tokens => [...layersOut(m), digest(m.things), digest(m.regions), digest(m.meta)];
const VIEW = (v: { yaw: number; pitch: number; k: number; center: [number, number, number]; width: number; height: number }) => ({ yaw: v.yaw, pitch: v.pitch, pixelsPerMetre: v.k, center: v.center, width: v.width, height: v.height });
const bakedOut = (b: WorldBaker): Tokens => b.layers().flatMap((x) => [s(x.key), sha(x.layer.data as unknown as Uint8Array), d(x.chunk), d(x.k)]);
const bakerStats = (b: WorldBaker): Tokens => { const st = b.stats; return [u(st.generated), u(st.baked), u(st.queued), u(st.layers), u(st.painted)]; };
const failure = (f: () => void): string => { try { f(); return "ok"; } catch (e) { return (e as Error).message; } };

Object.assign(WORLDGEN_OPS, {
  "worldgen.recipe": ([json]) => {
    const r = defineRecipe(parsed(json!));
    const bytes = encodeRecipe(r);
    return [digest(r), sha(bytes), digest(decodeRecipe(bytes))];
  },
  "worldgen.recipe_bad": ([json]) => [s(failure(() => defineRecipe(parsed(json!))))],
  "worldgen.schema": () => [BIOME_TABLE, WORLD_RECIPE, TILESET_RULES, ROOM_TEMPLATES_SCHEMA].flatMap((x) => [sha(encodeSchema(x as never)), s(schemaId(x as never))]),
  "worldgen.codec": ([tileset]) => {
    const a = encodeBiomes(DEFAULT_BIOMES), b = encodeRooms(ROOM_TEMPLATES), c = encodeTileset(parsed(tileset!));
    return [sha(a), digest(decodeBiomes(a)), sha(b), digest(decodeRooms(b)), sha(c), digest(decodeTileset(c))];
  },
  "worldgen.mask": ([recipe, mask, seed, a, b, c, e]) => {
    const m = runPipeline(defineRecipe(parsed(recipe!)));
    const spec = parsed<MaskSpec>(mask!);
    const box = [uOf(a!), uOf(b!), uOf(c!), uOf(e!)].map(Number) as [number, number, number, number];
    const f = maskFn(spec, sOf(seed!), m, createBiomeTable());
    const bits: number[] = [];
    for (let j = box[1]; j < box[3]; j += 1) for (let i = box[0]; i < box[2]; i += 1) bits.push(f(i, j) ? 1 : 0);
    return [sha(Uint8Array.from(bits)), ...maskBounds(spec, box).map((x) => d(x))];
  },
  "worldgen.stages": () => [...stageKinds().map((x) => s(x)), ...stageKinds().map((x) => s(stageOf(x)!.describe)), ...stageKinds().map((x) => u(stageOf(x)!.local ? 1 : 0))],
  "worldgen.templates": ([pick]) => chooseTemplates(ROOM_TEMPLATES, parsed(pick!)).map((t) => s(t.id)),
  "worldgen.pipeline": ([json]) => mapOut(runPipeline(defineRecipe(parsed(json!)))),
  "worldgen.region": ([json]) => {
    const m = runPipeline(defineRecipe(parsed(json!)));
    return m.regions.flatMap((r) => [s(r.id), ...layersOut(cropLayers(m, r.rect[0], r.rect[1], r.rect[2] - r.rect[0], r.rect[3] - r.rect[1], m.types))]);
  },
  "worldgen.stream": ([json, n]) => {
    const st = createWorldStream(defineRecipe(parsed(json!)));
    const out: Tokens = [u(st.chunkSize)];
    for (let k = 0; k < Number(uOf(n!)); k += 1) {
      const c = st.chunk(k - 1, 1 - k);
      out.push(...mapOut(c.layers as WorldMap), digest(c.things));
    }
    return out;
  },
  "worldgen.world_level": ([json, players]) => {
    const r = generateWorldLevel(defineRecipe(parsed(json!)), { players: Number(uOf(players!)) });
    const doc = JSON.parse(JSON.stringify(r.level.toDocument())) as Record<string, unknown>;
    return [...mapOut(r.map), ...Object.keys(doc).flatMap((k) => [s(k), digest(doc[k])])];
  },
  "worldgen.surface": ([json]) => {
    const m = runPipeline(defineRecipe(parsed(json!)));
    const r = worldSurface(m);
    return [s(r.palette.key), s(r.surface.key ?? "")];
  },
  "worldgen.interior": ([id, data, act, size]) => [digest(interiorRecipe({ id: sOf(id!), ...(parsed(data!) === null ? {} : { data: parsed(data!) }) }, { act: parsed(act!), size: dOf(size!) }))],
  "worldgen.pack": ([json]) => {
    const p = parsed<Parameters<typeof defineWorldPack>[0]>(json!);
    let pack: WorldPack;
    try { pack = defineWorldPack(p); } catch (e) { return [s((e as Error).message)]; }
    const m = worldPackManifest(pack, { title: "A title" });
    const o = worldOptions([pack]);
    return [s("ok"), ...pack.contracts().map((x) => s(x)), digest({ id: m.id, version: m.version, kind: m.kind, needs: m.needs, provides: m.provides, title: m.title }), digest(o.biomes.map((b) => b.id)), digest(o.acts.map((a) => a.id)), digest(o.templates.map((t) => t.id)), digest(o.tilesets)];
  },
  "worldgen.baker": ([json, view, floor]) => {
    const v = parsed<{ yaw: number; pitch: number; k: number; center: [number, number, number]; width: number; height: number }>(view!);
    const f = parsed<number | null>(floor!);
    const stream = createWorldStream(defineRecipe(parsed(json!)));
    const b = createWorldBaker({ stream, floor: f, prefetch: 0 });
    const planned = b.plan(VIEW(v));
    const out: Tokens = [digest(planned), ...bakerStats(b), ...bakedOut(b)];
    b.bake(1e9);
    out.push(u(b.ready ? 1 : 0), ...bakerStats(b), ...bakedOut(b));
    const c = planned[0]!, size = stream.chunkSize;
    const tiles: Array<[number, number]> = [];
    for (let q = 0; q < 6; q += 1) tiles.push([c[0] * size + q + 3, c[1] * size + 5]);
    const touched = b.paint(tiles, "desert");
    out.push(digest(touched), d(b.biomeAt(tiles[0]![0], tiles[0]![1])), d(b.biomeAt(c[0] * size + 20, c[1] * size + 20)), u(b.ready ? 1 : 0));
    b.bake(1e9);
    out.push(u(b.ready ? 1 : 0), ...bakerStats(b), ...bakedOut(b));
    const again = b.chunk(c[0], c[1]);
    out.push(u(again.version), u(again.hash), ...layersOut(again.layers), digest(again.things));
    return out;
  },
} as Record<string, Op>);

const RECIPES: unknown[] = [
  { seed: "plain", width: 48, depth: 40, stages: [{ id: "land", use: "overworld@1" }] },
  { seed: "act", width: 48, depth: 40, act: "embers", stages: [{ id: "land", use: "overworld@1", params: { relief: 1.3 } }, { id: "dry", use: "biome@1", params: { biome: "desert" }, mask: { kind: "rect", rect: [4, 4, 30, 30], feather: 3 } }, { id: "lush", use: "foliage@1", params: { density: { between: [0.5, 2] } } }] },
  { seed: "crypt", width: 72, depth: 60, stages: [{ id: "land", use: "overworld@1" }, { id: "deep", use: "dungeon@1", params: { algorithm: "bsp", rooms: { int: [6, 12] }, theme: { pick: ["crypt", "mine"] } }, mask: { kind: "rect", rect: [6, 6, 60, 50] } }], pins: [{ rect: [10, 10, 14, 14], height: 3, type: "rock", water: null, biome: "desert" }, { rect: [0, 0, 3, 3], water: 4 }], locks: "scene/deep.rooms=7" },
  { seed: "pick", width: 64, depth: 64, stages: [{ id: "deep", use: "dungeon@1", params: { templates: ["pillar*", "shrine"] }, mask: { kind: "circle", at: [32, 32], r: 26, feather: 3 } }] },
  { seed: "cave", width: 64, depth: 48, stages: [{ id: "land", use: "overworld@1" }, { id: "hole", use: "cave@1", params: { fill: 0.44, theme: "crypt", biome: "swamp" }, mask: { kind: "and", masks: [{ kind: "rect", rect: [8, 8, 56, 40] }, { kind: "noise", freq: 0.06, threshold: 0.35 }] } }] },
  { seed: "town", width: 60, depth: 60, stages: [{ id: "land", use: "overworld@1" }, { id: "hamlet", use: "town@1", params: { road: "road" }, mask: { kind: "rect", rect: [12, 12, 44, 44] } }] },
  { seed: "level", width: 64, depth: 64, stages: [{ id: "war", use: "level@1", params: { template: "valley", biome: "temperate", players: 2, towns: 2, worldBiome: "plains", lift: 2 } }] },
];
const BAD_RECIPES: unknown[] = [
  { seed: "a", width: 8, depth: 8, stages: [] },
  { seed: "a", width: 8, depth: 8, stages: [{ id: "x", use: "overworld@1" }, { id: "x", use: "biome@1" }] },
  { seed: "a", width: 8, depth: 8, stages: [{ id: "x", use: "overworld" }] },
  { seed: "a", width: 8, depth: 8, stages: [{ id: "x", use: "Over@1" }] },
];
const MASKS: unknown[] = [
  { kind: "all" }, { kind: "rect", rect: [5, 6, 30, 28] }, { kind: "rect", rect: [5, 6, 30, 28], feather: 4 }, { kind: "circle", at: [20, 20], r: 12 }, { kind: "circle", at: [20, 20], r: 12, feather: 3 },
  { kind: "noise", freq: 0.08, threshold: 0.5 }, { kind: "noise", freq: 0.08, threshold: 0.45, seed: "own" }, { kind: "biome", biomes: ["plains", "forest", "nowhere"] }, { kind: "height", min: 2, max: 8 }, { kind: "height", min: 4 },
  { kind: "not", mask: { kind: "rect", rect: [2, 2, 9, 9] } }, { kind: "and", masks: [{ kind: "rect", rect: [0, 0, 30, 30] }, { kind: "circle", at: [28, 28], r: 8.5 }] }, { kind: "or", masks: [{ kind: "rect", rect: [0, 0, 4, 4] }, { kind: "height", max: 1 }] },
];
const PICKS: unknown[] = ["all", "engine", "pillar*", ["shrine", "crypt-row"], null, "nothing-at-all", 7];
const PACKS: unknown[] = [
  { id: "packs/wild", version: "1.2.0", biomes: [{ ...DEFAULT_BIOMES[0], id: "ashland" }, { ...DEFAULT_BIOMES[1] }], tilesets: [{ id: "moss-set", layout: "wang16", tile: 16, materials: [{ type: "grass", at: [0, 0] }] }], rooms: [{ id: "hut", roles: ["room"], rows: ["###", "#.D", "###"] }], acts: [{ ...DEFAULT_ACTS[0], id: "wilds" }] },
  { id: "packs/bad", version: "1.0.0", biomes: [{ ...DEFAULT_BIOMES[0], id: "Bad Id" }] },
  { id: "packs/bad", version: "1.0.0", biomes: [DEFAULT_BIOMES[0], DEFAULT_BIOMES[0]] },
  { id: "packs/bad", version: "1.0.0", biomes: [{ ...DEFAULT_BIOMES[0], ground: [] }] },
  { id: "packs/bad", version: "1.0.0", tilesets: [{ id: "x_y", layout: "wang16", tile: 16, materials: [] }] },
  { id: "packs/bad", version: "1.0.0", rooms: [{ id: "uneven", roles: ["room"], rows: ["###", "#D"] }] },
  { id: "packs/bad", version: "1.0.0", rooms: [{ id: "no-door", roles: ["room"], rows: ["###", "#.#"] }] },
];
export function pipelineCases(line: (name: string, input: Tokens) => string): string[] {
  const str = (v: unknown): string => s(JSON.stringify(v));
  const out: string[] = [line("worldgen.schema", []), line("worldgen.stages", []), line("worldgen.codec", [str({ id: "moss-set", layout: "blob47", tile: 16, materials: [{ type: "grass", at: [0, 0], variants: 2 }, { type: "dirt", at: [8, 0], over: "grass" }] })])];
  for (const r of RECIPES) out.push(line("worldgen.recipe", [str(r)]), line("worldgen.pipeline", [str(r)]), line("worldgen.region", [str(r)]));
  for (const r of BAD_RECIPES) out.push(line("worldgen.recipe_bad", [str(r)]));
  for (const m of MASKS) out.push(line("worldgen.mask", [str(RECIPES[0]), str(m), s("mask-seed"), u(0), u(0), u(44), u(36)]));
  for (const p of PICKS) out.push(line("worldgen.templates", [str(p)]));
  for (const r of [RECIPES[0], RECIPES[1], { seed: "far", width: 0, depth: 0, chunk: 24, stages: [{ id: "land", use: "overworld@1" }, { id: "deep", use: "dungeon@1", mask: { kind: "rect", rect: [-20, -20, 30, 30] } }, { id: "lush", use: "foliage@1" }] }]) out.push(line("worldgen.stream", [str(r), u(3)]));
  for (const [r, n] of [[RECIPES[2], 0], [RECIPES[5], 0], [RECIPES[0], 2], [RECIPES[6], 0]] as const) out.push(line("worldgen.world_level", [str(r), u(n)]));
  out.push(line("worldgen.surface", [str(RECIPES[0])]), line("worldgen.surface", [str(RECIPES[2])]));
  for (const [id, data, act, size] of [["cave-1", null, null, 72], ["cave-2", { seed: "x", rooms: 6 }, "embers", 40], ["cave-3", { seed: 9, rooms: "14" }, null, 33], ["cave-é", { rooms: true }, null, 64]] as const) out.push(line("worldgen.interior", [s(id), str(data), str(act), d(size)]));
  for (const p of PACKS) out.push(line("worldgen.pack", [str(p)]));
  const view = { yaw: 0.78, pitch: 0.6, k: 4, center: [30, 0, 30], width: 40, height: 30 };
  out.push(line("worldgen.baker", [str({ seed: "bake", width: 0, depth: 0, chunk: 16, stages: [{ id: "land", use: "overworld@1" }] }), str(view), str(null)]), line("worldgen.baker", [str({ seed: "bake2", width: 0, depth: 0, chunk: 16, stages: [{ id: "land", use: "overworld@1" }] }), str({ ...view, k: 2.5, yaw: 0 }), str(2)]));
  return out;
}

const PARAMS: OverworldParams[] = [{}, { scale: 0.5, land: 0.3, relief: 1.4 }, { only: "desert", caves: false }, { biomes: DEFAULT_ACTS[2]!.biomes, ores: false, ramps: false }, { rivers: 2.4, lakes: 3, structures: false }];

export function worldgenCases(line: (op: string, tokens: string[]) => string): string[] {
  const out: string[] = [];
  const str = (o: unknown): string => s(JSON.stringify(o));
  for (const [a, b] of [["world-1", "temperature"], ["7", ""], ["日本", "ü"]]) out.push(line("worldgen.seed", [s(a!), s(b!)]));
  out.push(line("worldgen.noise", [u(17), u(800)]), line("worldgen.rng", [u(0), u(300)]), line("worldgen.rng", [u(99), u(300)]), line("worldgen.data", []));
  for (const a of ["", "act1", "act3", "act4"]) out.push(line("worldgen.table", [u(5), u(1500), s(a)]));
  out.push(line("worldgen.layers", [s("w1"), str({}), u(1000), u(1000), u(24), u(20)]));
  PARAMS.forEach((p, i) => {
    out.push(line("worldgen.column", [s(`col-${i}`), str(p), u(1500)]));
    out.push(line("worldgen.block", [s(`blk-${i}`), str(p), u(900 + i * 37), u(1100 - i * 53), u(96), u(80)]));
  });
  for (const list of ["0,0;-1,0;0,-1;2,1", "-3,4;-3,5;-2,4"]) out.push(line("worldgen.chunks", [s("chunky"), str({}), s(list), u(32)]));
  for (const k of ["village", "ruin", "entrance"]) out.push(line("worldgen.structure", [s("structures-1"), str({}), s(k), u(1600), u(1600), u(2600), u(2600)]));
  out.push(line("worldgen.scatter", [s("scat-1"), str({}), u(1000), u(1000), u(40), u(40), str({})]));
  out.push(line("worldgen.scatter", [s("scat-2"), str({ only: "forest" }), u(980), u(1020), u(48), u(32), str({ density: 1.6, exclude: true })]));
  out.push(line("worldgen.scatter", [s("scat-3"), str({ only: "jungle" }), u(1100), u(900), u(30), u(30), str({ layers: ["shrub", "grass"], tileSize: 1.5, swap: "alien" })]));
  out.push(line("worldgen.scatter", [s("scat-4"), str({}), u(1200), u(1200), u(60), u(50), str({ layers: ["canopy"] })]));
  out.push(line("worldgen.reskin", [s("skin-1"), u(1000), u(1000), u(48), u(40), s("corruption"), u(1)]), line("worldgen.reskin", [s("skin-2"), u(900), u(1100), u(48), u(40), s("mountains"), u(0)]));
  out.push(line("worldgen.paint", [s("painter"), s("corruption"), u(6), d(0.5)]), line("worldgen.paint", [s("painter-2"), s("swamp"), u(3), d(0.9)]));
  for (const x of ["spring", "autumn", "winter"]) out.push(line("worldgen.season", [s(x)]));
  for (const [b, x] of [["savanna", "winter"], ["beach", "winter"], ["tundra", "winter"], ["forest", "autumn"], ["forest", "nope"], ["desert", "summer"]]) out.push(line("worldgen.profile", [s(b!), s(x!)]));
  const DP = [{}, { rooms: 14 }, { rooms: 6, boss: false }, { algorithm: "bsp" }, { algorithm: "bsp", rooms: 12, minLeaf: 11, loops: 0.6, boss: false }, { algorithm: "cave" }, { algorithm: "cave", fill: 0.41, steps: 3 }, { algorithm: "drunkard" }, { algorithm: "drunkard", coverage: 0.5, boss: false }, { algorithm: "wfc" }, { algorithm: "wfc", wfcSteps: 40 }, { templates: ROOM_TEMPLATES.filter((t) => t.id !== "pool" && t.id !== "crypt-row"), tries: 2 }];
  out.push(line("worldgen.wfc.tiles", []), line("worldgen.data2", []), line("worldgen.yaw", [u(4), u(400)]), line("worldgen.wfc.fail", [s("f")]));
  for (const [sd, w, h, st, t] of [["a", 12, 9, 0, 0], ["b", 20, 14, 0, 0], ["c", 10, 10, 30, 0], ["d", 14, 12, 0, 1], ["e", 8, 8, 0, 1]] as const) out.push(line("worldgen.wfc.tiled", [s(sd), u(w), u(h), u(st), u(t)]));
  const sample = "0,0,0,0,0,0,1,1,1,0,0,1,0,1,0,0,1,1,1,0,0,0,0,0,0";
  for (const [n, sym, per, seedName] of [[3, 8, 1, "x"], [2, 2, 1, "y"], [2, 4, 0, "z"], [3, 1, 0, "q"]] as const) out.push(line("worldgen.wfc.overlap", [s(seedName), s(sample), u(5), u(5), u(n), u(sym), u(per), u(12), u(10)]));
  for (const [sd, w, h] of [["cells-1", 48, 36], ["cells-2", 72, 54]] as const) out.push(line("worldgen.wfc.dungeon", [s(sd), u(w), u(h)]), line("worldgen.wfc.town", [s(sd), u(w), u(h)]));
  DP.forEach((p, i) => {
    for (const [q, th] of [[0, "crypt"], [1, "hell"], [2, "ice"]] as const) out.push(line("worldgen.dungeon", [s(`dg-${i}-${q}`), u(q === 2 ? 64 : 72), u(q === 2 ? 64 : 54), str(p), s(th)]));
  });
  out.push(line("worldgen.dungeon", [s("tiny"), u(24), u(18), str({}), s("tomb")]), line("worldgen.dungeon", [s("tiny"), u(24), u(18), str({ tries: 1, algorithm: "bsp" }), s("tomb")]));
  const renamed = ["dungeon-library", "crypt-hall", "old-storeroom", "colonnade", "deep-cistern", "forge-floor"];
  const furnished = { id: "furnished", roles: ["room"], rows: ["###########D###########", "#b.s.a.t.w.c.u.x.y.h.i#", "#.....................#", "D.z.l.q.k.n.m.g.f.v...D", "#T...................T#", "###########D###########"], weight: 4 };
  const named = [...ROOM_TEMPLATES.map((t) => (t.roles.includes("room") && t.id !== "pool" ? { ...t, id: renamed[(t.id.length + (t.weight ?? 1)) % renamed.length]! } : t)), furnished];
  const CASES: Array<[Record<string, unknown>, string]> = [[{}, "{}"], [{ algorithm: "bsp" }, "{}"], [{ algorithm: "cave" }, "{}"], [{ algorithm: "drunkard" }, "{}"], [{ algorithm: "wfc" }, "{}"], [{ rooms: 16, templates: named }, "{}"], [{ algorithm: "bsp", boss: false }, str({ density: 2 })], [{ rooms: 14 }, str({ seed: "elsewhere", density: 0.3, tile: 3 })], [{ templates: named, rooms: 14 }, str({ rules: { torch: { radius: 0.2, place: "wall", block: false, destructible: false, openable: false, light: null, back: true }, chest: { radius: 0.5, place: "wall", block: true, destructible: false, openable: true, light: null }, barrel: { radius: 0.4, place: "corner", block: true, destructible: false, openable: false, light: "crystal" } } })]];
  CASES.forEach(([p, o], i) => {
    const opts = o === "{}" ? str({}) : o;
    for (const th of ["crypt", "cave", "forge", "ruin", "nope"]) {
      const sd = `dress-${i}-${th}`;
      out.push(line("worldgen.dress", [s(sd), u(84), u(64), str(p), s(th), opts]));
      if (th !== "nope") out.push(line("worldgen.dress.room", [s(sd), u(84), u(64), str(p), s(th), opts]), line("worldgen.scene", [s(sd), u(84), u(64), str(p), s(th), opts, u(i % 2)]));
    }
  });
  for (const th of ["crypt", "cave", "forge", "ruin"]) {
    out.push(line("worldgen.light", [s(`light-${th}`), u(72), u(54), str({}), s(th)]), line("worldgen.fog", [s(`fog-${th}`), u(72), u(54), str({}), s(th), u(12), u(42)]), line("worldgen.fog", [s(`fog2-${th}`), u(60), u(50), str({ algorithm: "cave" }), s(th), u(7), u(30)]));
  }
  const RP = [{}, { legs: 20 }, { width: 3, hallReach: 3 }, { legs: 8, length: [6, 10], halls: 0.8, forks: 1 }, { legs: 14, loops: 0.6 }, { legs: 10, loops: 1, loop: { out: 7, length: [14, 16] }, width: 1 }, { size: [80, 80], legs: 30, hallReach: 1 }];
  RP.forEach((p, i) => { for (const th of ["crypt", "ruin"]) out.push(line("worldgen.runner", [s(`run-${i}-${th}`), str(p), s(th)])); });
  out.push(...pipelineCases(line));
  out.push(line("worldgen.room", [s("rooms-alone"), u(72), u(54), str({})]), line("worldgen.room", [s("rooms-bsp"), u(72), u(54), str({ algorithm: "bsp" })]));
  return out;
}
