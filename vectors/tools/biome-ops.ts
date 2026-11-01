// The TypeScript side of packages/biome: what native/keel/test/vectors/biome_ops.cpp is held to. The TS has one way in, createBiome, so
// a stage is read off the scene it builds. A part alone is read off a biome whose every other rule grows nowhere: same indices, same
// seeds, nothing else on the land.

import { BIOMES, BIOME_IDS, PLANTER_SOILS, biomeForClimate, createBiome, createBiomePlot, defineBiome, fbm, noise2, reliefHeight } from "../../packages/biome/src/index.ts";
import type { Biome, BiomeOptions, BiomeSpec, PlotSoil, ReliefKind, TreePlace } from "../../packages/biome/src/index.ts";
import { floraMesh, patched } from "./flora-ops.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

type Arr = { readonly array: Float32Array; readonly count: number; readonly itemSize: number };
type Geo = { getAttribute(name: string): Arr };
type Node = { readonly name: string; readonly children: readonly Node[]; readonly geometry: Geo; readonly material: { color: { r: number; g: number; b: number }; opacity: number; metalness: number; transparent: boolean }; readonly position: { y: number }; readonly rotation: { x: number }; readonly receiveShadow: boolean; readonly count: number; readonly instanceMatrix: { array: Float32Array }; readonly castShadow: boolean };

const bytesOf = (a: ArrayBufferView): Uint8Array => new Uint8Array(a.buffer, a.byteOffset, a.byteLength);
function join(parts: readonly Uint8Array[]): Uint8Array {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) { out.set(p, at); at += p.length; }
  return out;
}
const SHAPE = ["position", "normal", "aPart", "aShade", "aOwn"];
const shape = (g: Geo): string => sha(join(SHAPE.map((n) => bytesOf(g.getAttribute(n).array))));

type Case = BiomeOptions & { id: string; tall?: number; part?: number };
function optionsOf({ id: _id, tall, part: _part, ...o }: Case): BiomeOptions {
  return tall === undefined ? o : { ...o, treeHeight: (p: TreePlace) => tall * p.scale };
}

interface Part { layer: string; name: string; index: number }
function partsOf(spec: BiomeSpec, layers: number): Part[] {
  const out: Part[] = spec.ground.map((l, index) => ({ layer: "ground", name: `ground.${l.name}`, index }));
  if (layers > 0 && spec.ground.some((l) => l.shell)) out.push({ layer: "shells", name: "shells", index: 0 });
  (spec.trees ?? []).forEach((t, index) => out.push({ layer: "trees", name: `trees.${t.species}`, index }));
  spec.plants.forEach((p, index) => out.push({ layer: "plants", name: `plants.${p.kind}[${String(index)}]`, index }));
  if (spec.cover) out.push({ layer: "cover", name: "cover", index: 0 });
  if (spec.vines) out.push({ layer: "vines", name: "vines", index: 0 });
  if (spec.water) out.push({ layer: "water", name: "water", index: 0 });
  return out;
}

const child = (b: Biome, name: string): Node | undefined => (b.root.children as unknown as Node[]).find((c) => c.name === name);
const landTokens = (b: Biome): string[] => {
  const g = b.surface.mesh.geometry as unknown as Geo;
  return [s(b.root.name), u(b.surface.grid.width), sha(g.getAttribute("position").array), sha(g.getAttribute("normal").array), sha(b.surface.grid.cells)];
};
const treeTokens = (trees: readonly TreePlace[]): string[] => [u(trees.length), s(trees.length === 0 ? "-" : trees.map((t) => `${t.species},`).join("")), sha(new Float64Array(trees.flatMap((t) => [t.x, t.y, t.z, t.scale, t.yaw])))];
function shellTokens(b: Biome): string[] {
  if (b.shells === null) return [u(0)];
  return [u(1), u(b.shells.mesh.count), sha((b.shells.mesh.geometry as unknown as Geo).getAttribute("aShellLayer").array), ...patched(b.shells.mesh.material)];
}
function plantTokens(meshes: readonly unknown[]): string[] {
  const out = [u(meshes.length)];
  for (const m of meshes as readonly Node[]) {
    const g = m.geometry, n = m.count;
    const count = (name: string): Uint8Array => { const a = g.getAttribute(name); return bytesOf(a.array.subarray(0, n * a.itemSize)); };
    out.push(u(n), sha(join([bytesOf(m.instanceMatrix.array.subarray(0, n * 16)), count("aPlantTint"), count("aPlantBloom"), count("aPlantLife"), count("aPlantBand")])), shape(g), u(m.castShadow ? 1 : 0));
  }
  return out;
}
function coverTokens(b: Biome): string[] {
  const field = child(b, "keel-flora");
  if (field === undefined) return [u(0)];
  return [u(1), ...floraMesh(field.children[0] as never), ...floraMesh((field.children[1] ?? null) as never)];
}
function vineTokens(b: Biome): string[] {
  const field = child(b, "keel-vines");
  if (field === undefined) return [u(0)];
  const mesh = field.children[0]!;
  return [u(1), shape(mesh.geometry), ...patched(mesh.material)];
}
function waterTokens(b: Biome): string[] {
  const w = (b.root.children as unknown as Node[]).find((c) => (c.material as unknown as { customProgramCacheKey?: () => string } | undefined)?.customProgramCacheKey?.() === "keel-biome-water");
  if (w === undefined) return [u(0)];
  const m = w.material;
  return [u(1), d(m.color.r), d(m.color.g), d(m.color.b), d(m.opacity), d(m.metalness), u(m.transparent ? 1 : 0), d(w.position.y), d(w.rotation.x), u(w.receiveShadow ? 1 : 0), sha(w.geometry.getAttribute("position").array), ...patched(m)];
}

/** A rule that grows on no ground there is. */
const nowhere = <T extends object>(rule: T): T => ({ ...rule, on: ["-"] });

export const BIOME_OPS: Record<string, Op> = {
  "biome.ids": () => [s(BIOME_IDS.map((id) => `${id},`).join(""))],
  "biome.noise": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const x = (r() - 0.5) * 80, z = (r() - 0.5) * 80, at = Math.floor(r() * 100000);
      out.push(noise2(x, z, at), fbm(x, z, at), fbm(x, z, at, 2));
    }
    return [sha(new Float64Array(out))];
  },
  "biome.relief": ([kind, amp, scale, seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const x = (r() - 0.5) * 120, z = (r() - 0.5) * 120;
      out.push(reliefHeight({ kind: sOf(kind!) as ReliefKind, amp: dOf(amp!), scale: dOf(scale!) }, x, z, 1 + Math.floor(r() * 1000)));
    }
    return [sha(new Float64Array(out))];
  },
  "biome.spec": ([id]) => {
    const b = BIOMES[sOf(id!)]!;
    return [s(b.label), d(b.climate.temperature), d(b.climate.rain), s(b.relief.kind), d(b.relief.amp), d(b.relief.scale), d(b.wind), s(String(b.light.sun)), d(b.light.power), s(String(b.light.sky)), s(String(b.light.earth)), s(String(b.light.fog)), d(b.light.haze[0]), d(b.light.haze[1]), u(b.ground.length), u(b.plants.length)];
  },
  "biome.climate": ([t, r]) => [s(biomeForClimate(dOf(t!), dOf(r!)).id)],
  "biome.soil": ([m]) => [s(PLANTER_SOILS[sOf(m!)] ?? "-")],
  "biome.parts": ([c]) => {
    const o = JSON.parse(sOf(c!)) as Case;
    return [s(partsOf(BIOMES[o.id]!, o.layers ?? 12).map((p, i) => `${String(i)}:${p.layer}:${p.name}|`).join(""))];
  },
  "biome.whole": ([c]) => {
    const o = JSON.parse(sOf(c!)) as Case, b = createBiome(o.id, optionsOf(o));
    const out = [...landTokens(b), ...treeTokens(b.trees), ...shellTokens(b)];
    b.plants.setView(0, 1, 0);
    const stats = b.stats;
    return [...out, d(stats.plants), d(stats.cards), d(stats.triangles), d(stats.draws), u(stats.levels[0]), u(stats.levels[1]), u(stats.levels[2]), ...plantTokens(b.plants.meshes), ...coverTokens(b), ...vineTokens(b), ...waterTokens(b)];
  },
  "biome.part": ([c]) => {
    const o = JSON.parse(sOf(c!)) as Case, spec = BIOMES[o.id]!, parts = partsOf(spec, o.layers ?? 12);
    const p = parts[o.part! % parts.length]!, opts = optionsOf(o);
    const { cover: _cover, vines: _vines, trees: _trees, ...land } = spec;
    const bare: BiomeSpec = { ...land, plants: [] };
    if (p.layer === "ground") {
      const b = createBiome({ ...bare }, { ...opts, layers: 0 });
      return [s(p.name), sha(Uint8Array.from(b.surface.grid.cells, (v) => (v === p.index ? 255 : 0)))];
    }
    if (p.layer === "trees") {
      const b = createBiome({ ...bare, trees: spec.trees!.map((t, i) => (i === p.index ? t : nowhere(t))) }, { ...opts, layers: 0 });
      return [s(p.name), ...treeTokens(b.trees)];
    }
    if (p.layer === "plants") {
      const hanging = !!spec.plants[p.index]!.hangFrom && !spec.plants[p.index]!.on;
      const b = createBiome({ ...bare, ...(hanging && spec.trees ? { trees: spec.trees } : {}), plants: spec.plants.map((r, i) => (i === p.index || (hanging && i < p.index && r.bears) ? r : nowhere(r))) }, { ...opts, layers: 0 });
      b.plants.setView(0, 1, 0);
      return [s(p.name), ...plantTokens(b.plants.meshes)];
    }
    if (p.layer === "shells") return [s(p.name), ...shellTokens(createBiome(bare, opts))];
    if (p.layer === "cover") return [s(p.name), ...coverTokens(createBiome({ ...bare, cover: spec.cover! }, { ...opts, layers: 0 }))];
    if (p.layer === "vines") return [s(p.name), ...vineTokens(createBiome({ ...bare, vines: spec.vines!, plants: spec.plants.map((r) => (r.kind === spec.vines!.on ? r : nowhere(r))) }, { ...opts, layers: 0 }))];
    return [s(p.name), ...waterTokens(createBiome(bare, { ...opts, layers: 0 }))];
  },
  "biome.steps": ([c]) => {
    const o = JSON.parse(sOf(c!)) as Case, spec = BIOMES[o.id]!;
    const total = 1 + spec.ground.length + (spec.trees?.length ?? 0) + spec.plants.length + 2;
    const seen = Array.from({ length: total + 1 }, (_, i) => i / total);
    return [u(seen.length), sha(new Float64Array(seen))];
  },
  // The TS has no sharing of its own: this is what C++'s rule comes to.
  "biome.shared": () => [u(1), u(0)],
  "biome.update": ([c]) => {
    type Frame = { time: number; dt: number; wind?: number; direction?: number; bodies?: { x: number; z: number; radius: number }[]; view?: [number, number, number]; impact?: { x: number; z: number; radius: number } };
    const o = JSON.parse(sOf(c!)) as Case & { frames: Frame[] }, { frames, ...rest } = o, b = createBiome(o.id, optionsOf(rest));
    for (const { impact, ...frame } of frames) {
      if (impact) b.impact(impact);
      b.update(frame);
    }
    const seen: number[] = [];
    for (let x = -4; x <= 4; x += 0.75) for (let z = -4; z <= 4; z += 0.75) seen.push(...b.motion.at(x, z), b.heightAt(x, z));
    const stats = b.stats;
    return [sha(new Float64Array(seen)), d(stats.triangles), u(stats.levels[0]), u(stats.levels[1]), u(stats.levels[2])];
  },
  "biome.plot": ([c]) => {
    const o = JSON.parse(sOf(c!)) as { id: string; round: number; height: number; soil: PlotSoil; scale?: number; thick?: number; seed?: number; detail?: number };
    const { id, round: r, ...rest } = o;
    const plot = createBiomePlot(id, { ...rest, bounds: [-r, -r, r, r], inside: (x, z) => x * x + z * z < r * r });
    plot.update({ time: 0.5, dt: 0.1, view: [0, 1, 0] });
    const stats = plot.stats, field = plot.root as unknown as { children: readonly Node[] };
    return [d(stats.plants), d(stats.triangles), ...plantTokens(field.children)];
  },
  "biome.define": () => {
    const spec = { ...BIOMES.prairie!, id: "vector-biome", climate: { temperature: -300, rain: 1 } };
    defineBiome(spec);
    const listed = BIOME_IDS.length, id = biomeForClimate(-300, 1).id;
    defineBiome({ ...spec, label: "Again" });
    return [s(id), u(listed), s(BIOMES["vector-biome"]!.label)];
  },
  "biome.errors": () => {
    try { createBiome("no-such-biome"); } catch (e) { return [s((e as Error).message)]; }
    return [s("-")];
  },
};
