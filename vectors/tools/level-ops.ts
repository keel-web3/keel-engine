// The TypeScript side of packages/level: what native/keel/test/vectors/level_ops.cpp is held to.

import { appendFileSync } from "node:fs";
import { createSettings } from "../../packages/world/src/index.ts";
import { BIOMES, CONTENT_IDS, LEVEL_OPS, bulkStream, canonical, chooser, clearMask, createLevel, decodeLevel, encodeLevel, expandAll, expandScatter, fairness, generateFair, generateLevel, levelOf, levelOpReference, placeholderContent, poissonDisk, roadNetwork, roadPath, runLevelOps, streamLevelOps, symmetricPositions, validateLevelOps, applyLevelOp, chainContent } from "../../packages/level/src/index.ts";
import type { GenerateOptions, Level, LevelWorld, ScatterInstance } from "../../packages/level/src/index.ts";
import { namedStream } from "../../packages/world/src/index.ts";
import { canonicalJson } from "../../packages/replay/src/run.ts";
import { sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

const text = (v: unknown): Uint8Array => new TextEncoder().encode(canonicalJson(JSON.parse(JSON.stringify(v))));
const digest = (v: unknown): string => sha(text(v));
// (A world generator a level can run: rolling ground and a pond, so the steps after it run over a world's terrain.)
const hills: LevelWorld = {
  key: "hills",
  fill(t, { sea }) {
    for (let j = 0; j < t.depth; j += 1) for (let i = 0; i < t.width; i += 1) {
      const h = ((i >> 3) + (j >> 4)) % 4;
      t.setHeight(i, j, h);
      t.setType(i, j, h >= 3 ? "rock" : h === 0 ? "dirt" : "grass");
      if (h < sea) t.setWater(i, j, sea);
    }
  },
  typeAt: (i, _j, h) => (i % 2 ? (h > 2 ? "rock" : null) : "grass"),
  finish(level) { level.meta = { ...level.meta, finished: true }; level.markers = [...level.markers, { id: "world-mark", kind: "note", pos: [1, 2, 3], tags: [], data: { a: 1 } }]; },
};
interface Spec { seed: string; width: number; depth: number; players?: number; teamSize?: number; tileSize?: number; stepHeight?: number; chunk?: number; locks?: string; settings?: object; id?: string; name?: string; attempt?: number; world?: boolean; content?: string[] }
const optionsOf = (o: Spec): GenerateOptions => {
  const { locks, settings, world, content, ...rest } = o;
  return {
    ...rest,
    ...(locks !== undefined ? { settings: locks } : settings ? { settings: createSettings(settings as never) } : {}),
    ...(world ? { world: hills } : {}),
    ...(content ? { content: chainContent({ resolve: () => null, list: () => content }) } : {}),
  };
};
const instanceJson = (p: ScatterInstance): unknown => p;
const levelOut = (level: Level, warnings: readonly string[]): Tokens => [
  sha(encodeLevel(level.toDocument())), digest(level.toDocument()), digest(expandAll(level).map(instanceJson)), s(canonicalJson(JSON.parse(JSON.stringify(fairness(level), (_k, v) => (v === Infinity ? "Infinity" : v))))), s(JSON.stringify(warnings)),
];

export const LEVEL_OPS_VECTORS: Record<string, Op> = {
  "level.generate": ([spec]) => { const r = generateLevel(optionsOf(JSON.parse(sOf(spec!)) as Spec)); return levelOut(r.level, r.report.warnings); },
  // (Laps: the stages a run goes through, and that the C++ takes them one at a time.)
  "level.steps": ([spec]) => { const o = JSON.parse(sOf(spec!)) as Spec; const r = generateLevel(optionsOf(o)); return [sha(encodeLevel(r.level.toDocument())), s(Object.keys(r.report.ms).join(","))]; },
  "level.fair": ([spec, tries]) => {
    const r = generateFair({ ...optionsOf(JSON.parse(sOf(spec!)) as Spec), tries: uOf(tries!) }, (level) => fairness(level));
    return [sha(encodeLevel(r.level.toDocument())), d(r.attempt), u(r.fair.pass ? 1 : 0), d(r.fair.worst.spread)];
  },
  "level.document": ([spec]) => {
    const r = generateLevel(optionsOf(JSON.parse(sOf(spec!)) as Spec));
    const bytes = encodeLevel(r.level.toDocument());
    const back = levelOf(decodeLevel(bytes));
    return [sha(encodeLevel(back.toDocument())), sha(encodeLevel(r.level.toDocument(), { header: "self" })), sha(encodeLevel(r.level.toDocument(), { header: "none" })), digest(expandAll(back).map(instanceJson)), u(back.version)];
  },
  // One part alone: a scatter region expanded by itself is that region's run of the whole.
  "level.alone": ([spec]) => {
    const { level } = generateLevel(optionsOf(JSON.parse(sOf(spec!)) as Spec));
    const whole = expandAll(level), out: string[] = [];
    for (const region of level.scatter) {
      const alone = expandScatter(level, region);
      if (digest(alone) !== digest(whole.filter((p) => p.region === region.id))) throw new Error(`level.alone: ${region.id} alone isn't its part of the whole`);
      out.push(digest(alone));
    }
    return [s(out.join(","))];
  },
  "level.ops": ([spec, ops, atomic]) => {
    const level = createLevelFrom(JSON.parse(sOf(spec!)) as Spec);
    const log: unknown[] = [];
    level.onChange((c) => log.push(["changed", c]));
    const list = JSON.parse(sOf(ops!)) as unknown[][];
    for (const [cmd, payload] of list) {
      if (cmd === "run") log.push(runLevelOps(level, payload, { atomic: uOf(atomic!) === 1 }));
      else if (cmd === "stream") for (const r of streamLevelOps(level, payload as never)) log.push(r);
      else if (cmd === "one") log.push(applyLevelOp(level, payload as never));
      else if (cmd === "validate") log.push(validateLevelOps(payload));
      else if (cmd === "style") log.push(level.styleOf(level.things.get(payload as string) ?? null));
      else if (cmd === "ref") log.push(level.things.has(payload as string) ? level.refOf(level.things.get(payload as string)!) : null);
      else if (cmd === "blocked") log.push(digest(Array.from(level.blocked())));
      else if (cmd === "mask") log.push(digest(Array.from(clearMask(level, payload as number))));
      else if (cmd === "grid") { const g = level.pathGrid(); log.push(digest([Array.from(g.cost), Array.from(g.links)])); }
    }
    if (process.env["KEEL_WORLD_DUMP"]) appendFileSync(process.env["KEEL_WORLD_DUMP"], `${log.map((v) => canonicalJson(JSON.parse(JSON.stringify(v)))).join("\n")}\n`);
    return [digest(log), sha(encodeLevel(level.toDocument())), d(level.version)];
  },
  "level.reference": () => [sha(new TextEncoder().encode(levelOpReference())), digest(LEVEL_OPS), digest(BIOMES)],
  "level.errors": ([doc]) => { try { levelOf(JSON.parse(sOf(doc!))); return [s("ok")]; } catch (e) { return [s((e as Error).message)]; } },
  "level.poisson": ([seed, name, radius, w, h]) => {
    const S = namedStream(sOf(seed!), sOf(name!));
    const pts = poissonDisk([0, 0, dOf(w!), dOf(h!)], dOf(radius!), S);
    const f = bulkStream(S), more = [f(), f(), f()];
    return [digest(pts), d(more[2]!), u(S.cursor)];
  },
  "level.symmetry": ([sym, n, w, depth, radius, turn]) => {
    const name = sOf(sym!) as never;
    const pts = symmetricPositions(uOf(n!), name, uOf(w!), uOf(depth!), { radius: dOf(radius!), turn: dOf(turn!) });
    const folded: number[] = [];
    for (let j = 0.5; j < uOf(depth!); j += 3) for (let i = 0.5; i < uOf(w!); i += 3) folded.push(...canonical(i, j, uOf(w!) / 2, uOf(depth!) / 2, name, uOf(n!)));
    return [digest(pts), sha(new Uint8Array(Float64Array.from(folded).buffer))];
  },
  "level.roads": ([spec, from, to, span, water]) => {
    const { level } = generateLevel(optionsOf(JSON.parse(sOf(spec!)) as Spec));
    const a = JSON.parse(sOf(from!)), b = JSON.parse(sOf(to!));
    return [digest(roadPath(level.terrain, a, b, { maxSpan: uOf(span!), water: dOf(water!) })), digest(roadNetwork([a, b, [10, 3], [3, 10], [20, 20]], 2))];
  },
  "level.choose": ([seed, attempt]) => {
    const set = createSettings();
    set.lock("scene", "locked", 7);
    const C = chooser(sOf(seed!), set, uOf(attempt!));
    const thing = { id: "lake-0", tags: ["lake"] };
    return [digest([C.choose("a", ["x", "y", "z"]), C.choose("b", [1, 2, 3], { weights: [0, 0, 1], thing }), C.int("c", 1, 99), C.between("d", 0, 1, thing), C.chance("e", 0.5), C.propose("locked", 3), C.propose("free", 3, thing), C.stream("s").f(), set.toJSON()])];
  },
  "level.content": ([pack]) => { const p = sOf(pack!); return [s(JSON.stringify(placeholderContent().list!(p))), s(JSON.stringify(chainContent(placeholderContent(), placeholderContent()).list!(p))), s(JSON.stringify(CONTENT_IDS.houses))]; },
  "level.empty": ([spec]) => {
    const o = JSON.parse(sOf(spec!)) as { width: number; depth: number };
    const L = createLevel(o);
    return [sha(encodeLevel(L.toDocument())), s(L.styleOf()), s(L.name)];
  },
};
function createLevelFrom(o: Spec): Level {
  return generateLevel(optionsOf(o)).level;
}
const SPECS: Spec[] = [
  { seed: "1", width: 64, depth: 64 },
  { seed: "2", width: 80, depth: 72, players: 3 },
  { seed: "3", width: 96, depth: 96, players: 4 },
  { seed: "4", width: 64, depth: 64, players: 1, locks: "scene/level.template=valley;scene/level.rivers=1;scene/level.lakes=2" },
  { seed: "5", width: 72, depth: 72, players: 2, locks: "scene/level.template=island;scene/level.biome=desert;scene/level.symmetry=mirror" },
  { seed: "6", width: 72, depth: 72, players: 2, locks: "scene/level.template=highlands;scene/level.biome=volcanic;scene/level.symmetry=rot2" },
  { seed: "7", width: 96, depth: 96, players: 4, locks: "scene/level.template=archipelago;scene/level.biome=alien;scene/level.symmetry=rot4" },
  { seed: "8", width: 96, depth: 80, players: 4, teamSize: 2, locks: "scene/level.template=archipelago;scene/level.biome=tundra" },
  { seed: "9", width: 72, depth: 72, players: 1, locks: "scene/level.template=island;scene/level.towns=3;scene/level.lakes=3;id:lake-0/radius=5;id:lake-1/at=[20,20];id:town-0/houses=6" },
  { seed: "10", width: 72, depth: 72, players: 3, world: true, locks: "scene/level.sea=1" },
  { seed: "11", width: 64, depth: 64, players: 2, attempt: 2, id: "named", name: "A name", tileSize: 1.5, stepHeight: 0.5, chunk: 16, settings: { project: { style: "voxel" }, scopes: { "tag:x": { style: "pixel" } } } },
  { seed: "12", width: 80, depth: 80, players: 0, content: ["shed", "bridge", "kiosk"], locks: "scene/level.towns=2;scene/level.symmetry=none" },
];
const OPS: unknown[][] = [
  ["validate", [{ op: "height" }, { op: "nope" }, { op: "height", rect: [1, 1, 0, 2], set: 1.5, x: 1 }, { op: "paint", type: "" }, { op: "road", path: [] }, 3, null, { op: "style", style: "lego" }, { op: "set", scope: "a", key: "b", value: null }, { op: "tile" }]],
  ["validate", "nope"],
  ["stream", [{ op: "height", rect: [10, 10, 20, 16], add: 1 }, { op: "height", rect: [40, 40, 44, 44], set: 3 }, { op: "height", rect: [1, 1, 2, 2] }, { op: "paint", type: "sand", rect: [2, 2, 5, 5] }, { op: "paint", type: "rock", at: [30, 30], radius: 2.5 }, { op: "paint", type: "mud" }, { op: "paint", type: "plasma", at: [1, 1] }]],
  ["run", [{ op: "ramp", at: [15, 9], dir: 0, width: 2 }, { op: "unramp", at: [15, 9] }, { op: "water", at: [50, 50], level: -9 }]],
  ["one", { op: "height", rect: [50, 50, 54, 54], set: -2 }],
  ["run", [{ op: "water", at: [51, 51], level: -1, max: 400 }, { op: "drain", rect: [50, 50, 52, 52] }, { op: "road", path: [[5, 5], [6, 5], [7, 5], [7, 6]], kind: "path" }, { op: "road", id: "road-a", path: [[5, 9], [6, 9]] }, { op: "road", path: [[5, 900]] }]],
  ["run", [{ op: "place", id: "tower-1", pack: "packs/buildings", object: "tower", pos: [31, 3, 25], tier: "ground", footprint: [14, 11, 17, 14], tags: ["tall"], pins: { h: 2 }, look: { hue: 3 }, yaw: 1, scale: 2, layer: "buildings" }, { op: "place", pack: "keel/object", object: "crate", pos: [3, 1, 3] }, { op: "move", id: "tower-1", pos: [40, 3, 40], yaw: 2 }, { op: "style", scope: "id:tower-1", style: "voxel", lock: true }, { op: "style", style: "custom" }, { op: "lock", scope: "scene", key: "level.biome", value: "desert" }, { op: "unlock", scope: "scene", key: "level.biome" }]],
  ["run", [{ op: "set", scope: "id:tower-1", key: "style", value: "pixel" }]],
  ["style", "tower-1"], ["ref", "tower-1"], ["blocked"], ["mask", 2], ["mask", 0], ["grid"],
  ["run", [{ op: "scatter", id: "patch", rect: [4, 4, 40, 40], rules: [{ pack: "packs/foliage", object: "tree", on: ["grass", "dirt", "rock"], weight: 2, spacing: 2, scale: [0.8, 1.2], clump: 0.5 }, { pack: "packs/foliage", object: "reeds", on: ["sand"], weight: 1, spacing: 1.5, scale: [1, 1], water: 2 }], density: 1.2, clear: 1 }, { op: "scatter", id: "bad", rect: [0, 0, 2, 2], rules: [{ pack: 1 }] }]],
  ["run", [{ op: "spawn", player: 3, at: [10, 40], natural: [12, 42], team: 1 }, { op: "spawn", player: 2, at: [20, 40] }, { op: "resource", kind: "flux", at: [11, 41], amount: 900, owner: 3 }, { op: "resource", id: "r2", kind: "mass", at: [12, 41] }, { op: "marker", id: "m1", kind: "relic", pos: [1, 2, 3], tags: ["x"], data: { y: 1 } }, { op: "region", id: "r1", kind: "nowalk", rect: [30, 30, 34, 34], tags: ["keep"], script: "go" }]],
  ["blocked"],
  ["run", [{ op: "remove", id: "r2" }, { op: "remove", id: "m1" }, { op: "remove", id: "patch" }, { op: "remove", id: "road-a" }, { op: "remove", id: "spawn-3" }, { op: "remove", id: "r1" }, { op: "remove", id: "tower-1" }]],
  ["one", { op: "undo", steps: 3 }], ["one", { op: "redo" }], ["one", { op: "undo", steps: 400 }], ["one", { op: "redo", steps: 2 }],
  ["run", [{ op: "remove", id: "nobody" }]],
  ["run", [{ op: "height", rect: [0, 0, 8, 8], add: 2 }, { op: "move", id: "ghost", yaw: 1 }, { op: "height", rect: [0, 0, 8, 8], add: 2 }]],
  ["run", [{ op: "height", rect: [20, 20, 26, 24], set: 5 }, { op: "height", rect: [26, 20, 30, 24], set: 1 }, { op: "water", at: [27, 21], level: 2 }, { op: "height", rect: [30, 20, 36, 24], set: 5 }, { op: "water", at: [27, 22], level: 4, max: 9000 }, { op: "bridge", from: [25, 22], to: [30, 22], id: "b1" }]],
  ["run", [{ op: "remove", id: "bridge-0" }, { op: "bridge", from: [0, 0], to: [5, 5] }]],
];
export function levelCases(line: (op: string, tokens: string[]) => string): string[] {
  const out: string[] = [];
  const str = (o: unknown): string => s(JSON.stringify(o));
  for (const spec of SPECS) out.push(line("level.generate", [str(spec)]));
  for (const spec of [SPECS[1]!, SPECS[9]!]) out.push(line("level.steps", [str(spec)]));
  out.push(line("level.fair", [str(SPECS[1]), u(3)]), line("level.fair", [str(SPECS[4]), u(2)]), line("level.fair", [str({ ...SPECS[2]!, settings: { project: { "level.relief": 4 } } }), u(2)]));
  for (const spec of [SPECS[0]!, SPECS[3]!, SPECS[10]!]) out.push(line("level.document", [str(spec)]), line("level.alone", [str(spec)]));
  out.push(line("level.ops", [str(SPECS[0]), str(OPS), u(1)]), line("level.ops", [str(SPECS[0]), str(OPS), u(0)]), line("level.reference", []));
  out.push(line("level.errors", [str({ format: "nope" })]), line("level.errors", [str({ format: "keel-level", version: 9 })]), line("level.errors", [str({ format: "keel-level", version: 1, id: "a", name: "b", seed: "c", terrain: { width: 2, depth: 2, tileSize: 1, stepHeight: 1, chunk: 2, types: ["plasma"], height: [], type: [], flags: [], dir: [], water: [], deck: [] }, settings: { scopes: {} }, things: [], scatter: [], roads: [], water: [], spawns: [], markers: [], regions: [], resources: [], meta: {} })]));
  for (const [r, w, h] of [[1.5, 30, 20], [0.4, 8, 8], [3, 40, 1]] as const) out.push(line("level.poisson", [s("seed"), s(`p:${r}`), d(r), d(w), d(h)]));
  for (const [sym, n, w, h] of [["none", 2, 64, 64], ["mirror", 2, 64, 48], ["mirror", 3, 64, 48], ["rot2", 2, 64, 64], ["rot2", 4, 64, 48], ["rot4", 4, 64, 64], ["rot4", 6, 64, 64], ["wedges", 3, 64, 64], ["wedges", 5, 80, 60], ["wedges", 1, 32, 32]] as const) out.push(line("level.symmetry", [s(sym), u(n), u(w), u(h), d(0.64), d(0.3)]));
  out.push(line("level.roads", [str(SPECS[0]), str([6, 6]), str([50, 50]), u(8), d(6)]), line("level.roads", [str(SPECS[3]), str([10, 30]), str([50, 30]), u(3), d(2)]));
  for (const a of [0, 1, 4]) out.push(line("level.choose", [s("choosy"), u(a)]));
  for (const p of ["packs/foliage", "packs/buildings", "keel/object", "none"]) out.push(line("level.content", [s(p)]));
  out.push(line("level.empty", [str({ width: 16, depth: 8 })]));
  return out;
}
