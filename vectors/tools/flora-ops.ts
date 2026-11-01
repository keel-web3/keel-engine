// The TypeScript side of packages/flora: what native/keel/test/vectors/flora_ops.cpp is held to. A plant's parts are read by watching
// PlantBuilder make them, so the C++ part generated alone is held to the slice of the whole the TS built.

import { FLORA_KINDS, LEAF_ROUND, PLANTS, PLANT_KINDS, PlantBuilder, ROLE_BLOOM, bladeClump, crawl, createFloraField, createFloraMotion, createGroundShells, createPlantField, createVineField, crossCards, definePlant, hash3, paintFoliageAtlas, pickWeighted, plantGeometry, scatter, spriteCell } from "../../packages/flora/src/index.ts";
import type { FloraAtlas, FloraFieldSpec, FloraKind, FloraMotion, FloraMotionSpec, FloraPlacement, PlantDef, PlantPlacement, ShellKind, Surface, V3 } from "../../packages/flora/src/index.ts";
import { LIBRARY } from "../../packages/lit/src/shader/library.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

const f64 = (a: readonly number[]): Float64Array => new Float64Array(a);
const bytesOf = (a: ArrayBufferView): Uint8Array => new Uint8Array(a.buffer, a.byteOffset, a.byteLength);
const text = (t: string): string => sha(new TextEncoder().encode(t));

type Arr = { readonly array: ArrayLike<number> & ArrayBufferView; readonly count: number; readonly itemSize: number };
type Geo = { getAttribute(name: string): unknown; readonly index: unknown; readonly boundingSphere: unknown };
const attr = (g: Geo, name: string): Arr => g.getAttribute(name) as Arr;
const indexOf = (g: Geo): number[] => Array.from((g.index as Arr).array);

function join(parts: readonly Uint8Array[]): Uint8Array {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) { out.set(p, at); at += p.length; }
  return out;
}

/** A geometry's named buffers and its index, whatever type holds it. */
function geometry(g: Geo, names: readonly string[]): string[] {
  const sphere = g.boundingSphere as { center: { x: number; y: number; z: number }; radius: number };
  return [sha(join(names.map((n) => bytesOf(attr(g, n).array)))), sha(f64(indexOf(g))), u(attr(g, "position").count), u(indexOf(g).length), d(sphere.center.x), d(sphere.center.y), d(sphere.center.z), d(sphere.radius)];
}

const PLANT_ATTRIBUTES = ["position", "normal", "aPart", "aShade", "aOwn"];
const CARD_ATTRIBUTES = ["position", "normal", "aCard"];

/** Spans of the attributes and index, part by part, as the builder made them. */
function slice(g: Geo, names: readonly string[], part: Span): string[] {
  const buffers = names.map((n) => {
    const a = attr(g, n), size = a.itemSize, raw = a.array as unknown as Float32Array;
    return bytesOf(raw.subarray(part.vertex * size, (part.vertex + part.vertices) * size));
  });
  const index = indexOf(g).slice(part.index, part.index + part.indices).map((i) => i - part.vertex);
  return [sha(join(buffers)), sha(f64(index)), u(part.vertices), u(index.length)];
}

type Span = { kind: string; vertex: number; vertices: number; index: number; indices: number };
let watching: Span[] = [];
{
  const proto = PlantBuilder.prototype as unknown as Record<string, (this: PlantBuilder, ...a: unknown[]) => void>;
  for (const kind of ["tube", "leaf", "lump"]) {
    const made = proto[kind]!;
    proto[kind] = function watched(this: PlantBuilder, ...a: unknown[]): void {
      const vertex = this.vertices, index = this.triangles * 3;
      made.apply(this, a);
      if (this.vertices !== vertex) watching.push({ kind, vertex, vertices: this.vertices - vertex, index, indices: this.triangles * 3 - index });
    };
  }
}

function plantParts(kind: string, seed: number, detail: number): { g: Geo; parts: Span[] } {
  watching = [];
  const g = plantGeometry(kind, { seed, detail }) as unknown as Geo;
  return { g, parts: watching };
}

const PALETTE = ["#3f7a34", "#6b8f3a", "#a1b04a", "#d9734e", "#c94f7c", "#e8d27a", "#8a5a9c", "#4f9fb0"];
type Grown = { n: number; seed: number; area: number; kinds: string[] };

function plantsOf(c: Grown): PlantPlacement[] {
  const r = drawer(c.seed), out: PlantPlacement[] = [];
  for (let i = 0; i < c.n; i += 1) {
    const x = (r() - 0.5) * c.area, z = (r() - 0.5) * c.area, y = r() * 2, variant = Math.floor(r() * 5) - 1, size = 0.4 + r() * 3, wide = 0.5 + r(), yaw = r() * 6.28, tilt = i % 3 === 0 ? r() * 0.3 : 0;
    const tint = PALETTE[Math.floor(r() * PALETTE.length)]!, bloom = PALETTE[Math.floor(r() * PALETTE.length)]!;
    out.push({ x, y, z, kind: c.kinds[i % c.kinds.length]!, variant, size, wide, yaw, tilt, tint, ...(i % 2 === 0 ? { bloom } : {}) });
  }
  return out;
}

function floraOf(c: Grown): FloraPlacement[] {
  const r = drawer(c.seed), out: FloraPlacement[] = [];
  for (let i = 0; i < c.n; i += 1) {
    const x = (r() - 0.5) * c.area, z = (r() - 0.5) * c.area, y = r() * 2, variant = Math.floor(r() * 9) - 3, scale = 0.2 + r(), yaw = r() * 6.28;
    const tint = PALETTE[Math.floor(r() * PALETTE.length)]!, bloom = PALETTE[Math.floor(r() * PALETTE.length)]!;
    const gx = r() - 0.5, gz = r() - 0.5;
    out.push({ x, y, z, kind: c.kinds[i % c.kinds.length] as FloraKind, variant, tint, ...(i % 2 === 0 ? { bloom, scale, yaw } : {}), ...(i % 3 === 0 ? { ground: [gx, 1, gz] as const } : {}) });
  }
  return out;
}

type Command = ["wind", number, number] | ["time", number] | ["bodies", { x: number; z: number; radius: number; strength?: number; vx?: number; vz?: number }[]] | ["impact", { x: number; z: number; radius: number; strength?: number; direction?: number }] | ["step", number] | ["save"];
type MotionJson = { spec: FloraMotionSpec; script: Command[] };

function drive(m: FloraMotion, script: readonly Command[], probe: (out: number[]) => void): number[] {
  const out: number[] = [];
  for (const c of script) {
    if (c[0] === "wind") m.setWind(c[1], c[2]);
    else if (c[0] === "time") m.setTime(c[1]);
    else if (c[0] === "bodies") m.setBodies(c[1]);
    else if (c[0] === "impact") m.impact(c[1]);
    else if (c[0] === "step") { m.step(c[1]); probe(out); }
  }
  return out;
}

function runMotion(c: MotionJson): { m: FloraMotion; out: number[] } {
  const m = createFloraMotion(c.spec);
  const [x0, z0, x1, z1] = c.spec.bounds;
  const out = drive(m, c.script, (o) => { for (let i = -1; i <= 7; i += 1) o.push(...m.at(x0 + ((x1 - x0) * i) / 6, z0 + ((z1 - z0) * (i * 0.7 + 1)) / 6)); });
  return { m, out };
}

function uniformText(v: unknown): string {
  if (typeof v === "number") return d(v);
  const o = v as { x: number; y: number; z?: number; w?: number; r?: number; g?: number; b?: number; image?: { data: Uint8Array; width: number; height: number } };
  if (o.image !== undefined) return `${String(o.image.width)}x${String(o.image.height)}:${sha(o.image.data)}`;
  if (Array.isArray(v)) return (v as unknown[]).map(uniformText).join(",");
  if (o.r !== undefined) return [o.r, o.g!, o.b!].map(d).join(",");
  return [o.x, o.y, o.z, o.w].filter((c): c is number => c !== undefined).map(d).join(",");
}

export function patched(material: unknown): string[] {
  const m = material as { onCompile: unknown; customProgramCacheKey: () => string; defines: Record<string, string>; roughness: number; side: string; userData: Record<string, unknown> };
  const shader = { uniforms: {} as Record<string, { value: unknown }>, vertexShader: LIBRARY.lit.vertexShader, fragmentShader: LIBRARY.lit.fragmentShader };
  (m.onCompile as (x: typeof shader) => void)(shader);
  const uniforms = Object.entries(shader.uniforms).sort(([a], [b]) => (a < b ? -1 : 1)).map(([k, v]) => `${k}=${uniformText(v.value)}`).join("|");
  return [text(shader.vertexShader), text(shader.fragmentShader), text(uniforms), s(m.customProgramCacheKey()), s(Object.keys(m.defines).join(",")), d(m.roughness), s(m.side), u(m.userData.voxelDitherKeep === true ? 1 : 0)];
}

type PlantFieldJson = Grown & { field: { variants?: number; detail?: number; reach?: number; seed?: number; shadows?: boolean }; motion: FloraMotionSpec; views: [number, number, number][]; grow?: number };

function plantFieldTokens(c: PlantFieldJson): string[] {
  const motion = createFloraMotion(c.motion);
  const field = createPlantField({ motion, ...c.field }, plantsOf(c));
  const seen: number[] = [...field.levels, field.triangles];
  for (const [x, y, z] of c.views) { field.setView(x, y, z); seen.push(...field.levels, field.triangles); }
  if (c.grow !== undefined) field.setGrow(c.grow);
  const out: string[] = [sha(f64(seen)), u(field.meshes.length), ...patched(field.meshes[0]!.material)];
  for (const mesh of field.meshes) {
    const g = mesh.geometry as unknown as Geo, n = mesh.count;
    const count = (name: string): Uint8Array => { const a = attr(g, name); return bytesOf((a.array as unknown as Float32Array).subarray(0, n * a.itemSize)); };
    out.push(u(n), sha(join([bytesOf(mesh.instanceMatrix.array.subarray(0, n * 16)), count("aPlantTint"), count("aPlantBloom"), count("aPlantLife"), count("aPlantBand")])), sha(join(PLANT_ATTRIBUTES.map((a) => bytesOf(attr(g, a).array)))), sha(f64(indexOf(g))), u(mesh.castShadow ? 1 : 0));
  }
  return out;
}

type FloraFieldJson = Grown & { atlas: { kinds?: FloraKind[]; variants?: number; cell?: [number, number]; seed?: number }; field: Omit<FloraFieldSpec, "atlas" | "motion">; motion?: FloraMotionSpec; pushers?: { x: number; z: number; radius: number; strength?: number }[]; wind?: [number, number]; time?: number; grow?: number; again?: Grown };

export function floraMesh(mesh: { geometry: unknown; count: number; instanceMatrix: { array: Float32Array }; material: unknown; castShadow: boolean; name: string } | null): string[] {
  if (mesh === null) return [u(0)];
  const g = mesh.geometry as Geo, n = mesh.count;
  const count = (name: string): Uint8Array => { const a = attr(g, name); return bytesOf((a.array as unknown as Float32Array).subarray(0, n * a.itemSize)); };
  return [u(1), u(n), sha(join([bytesOf(mesh.instanceMatrix.array.subarray(0, n * 16)), count("aFlora"), count("aFloraTint"), count("aFloraBloom"), count("aFloraGround")])), sha(join(CARD_ATTRIBUTES.map((a) => bytesOf(attr(g, a).array)))), sha(f64(indexOf(g))), u(mesh.castShadow ? 1 : 0), ...patched(mesh.material)];
}

const SURFACES: Record<string, Surface> = {
  sphere: (x, y, z) => Math.hypot(x, y, z) - 1,
  wall: (x, y, z) => z - 0.2 * Math.sin(x * 3) - 0.1 * Math.cos(y * 2),
  trunk: (x, y, z) => Math.hypot(x, z) - 0.4 - 0.05 * Math.sin(y * 5),
};

type VineJson = { motion: FloraMotionSpec; crawls: { surface: string; start: V3; toward?: V3; steps?: number; step?: number; wander?: number; gap?: number; seed?: number }[]; tint: string; bloom?: string; stem?: string; leaves?: number; leaf?: [number, number]; blooms?: number; tendrils?: number; seed?: number; far?: number; reach?: number };

function vinesOf(c: VineJson): { field: ReturnType<typeof createVineField>; g: Geo; parts: Span[] } {
  const { motion, crawls, reach, ...rest } = c;
  const paths = crawls.map(({ surface, ...o }) => crawl(SURFACES[surface]!, o));
  watching = [];
  const field = createVineField({ ...rest, motion: createFloraMotion(motion), paths });
  const parts = watching;
  if (reach !== undefined) field.setReach(reach);
  const mesh = field.root.children[0] as unknown as { geometry: Geo };
  return { field, g: mesh.geometry, parts };
}

type ShellJson = { motion: FloraMotionSpec; width: number; depth: number; cell: number; origin: [number, number]; seed: number; looks: ({ kind: ShellKind; scale?: number; height?: number; give?: number; low: string; high: string } | null)[]; layers?: number; height?: number; texels?: number; far?: number };

function tryMessage(run: () => void): string {
  try { run(); return "none"; } catch (e) { return (e as Error).message; }
}

const atlasTokens = (a: FloraAtlas): string[] => [u(a.width), u(a.height), u(a.cols), u(a.variants), s(a.cell.join("x")), s(a.kinds.join(",")), s(a.kinds.map((k) => a.first[k]).join(",")), sha(a.rgba)];

export const FLORA_OPS: Record<string, Op> = {
  "flora.kinds": () => {
    const one = (k: string): string => { const p: PlantDef = PLANTS[k]!; return [k, p.group, p.give ?? "-", p.sway ?? "-", p.round ?? "-", p.hang ?? "-", p.shadow ?? "-"].join(":"); };
    return [s(FLORA_KINDS.join(",")), s(PLANT_KINDS.filter((k) => k !== "vector-plant").map(one).join(";"))];
  },
  "flora.atlas": ([o]) => atlasTokens(paintFoliageAtlas(JSON.parse(sOf(o!)) as Parameters<typeof paintFoliageAtlas>[0])),
  "flora.atlas_steps": ([o]) => atlasTokens(paintFoliageAtlas(JSON.parse(sOf(o!)) as Parameters<typeof paintFoliageAtlas>[0])),
  "flora.atlas_shared": () => [u(1)],
  "flora.sprite": ([o, k, v]) => {
    const a = paintFoliageAtlas(JSON.parse(sOf(o!)) as Parameters<typeof paintFoliageAtlas>[0]), [w, h] = a.cell, index = uOf(k!) * a.variants + uOf(v!);
    const ox = (index % a.cols) * w, oy = Math.floor(index / a.cols) * h, out = new Uint8Array(w * h * 4);
    for (let y = 0; y < h; y += 1) out.set(a.rgba.subarray(((oy + y) * a.width + ox) * 4, ((oy + y) * a.width + ox + w) * 4), y * w * 4);
    return [sha(out)];
  },
  "flora.cells": ([o]) => {
    const a = paintFoliageAtlas(JSON.parse(sOf(o!)) as Parameters<typeof paintFoliageAtlas>[0]), out: number[] = [];
    for (const k of a.kinds) for (const v of [0, 1, 3, 4, -1, -5, 2.5, -0.5, 100]) out.push(spriteCell(a, k, v));
    return [sha(f64(out))];
  },
  "flora.cards": ([planes, o]) => geometry(crossCards(uOf(planes!) as 1, JSON.parse(sOf(o!)) as object) as unknown as Geo, CARD_ATTRIBUTES),
  "flora.blades": ([o]) => geometry(bladeClump(JSON.parse(sOf(o!)) as object) as unknown as Geo, CARD_ATTRIBUTES),
  "flora.card": ([planes, plane, o]) => {
    const g = crossCards(uOf(planes!) as 1, JSON.parse(sOf(o!)) as object) as unknown as Geo, rows = (JSON.parse(sOf(o!)) as { rows?: number }).rows ?? 3, p = uOf(plane!), vertices = (rows + 1) * 2, indices = rows * 6;
    return slice(g, CARD_ATTRIBUTES, { kind: "card", vertex: p * vertices, vertices, index: p * indices, indices });
  },
  "flora.blade": ([o, blade]) => {
    const c = JSON.parse(sOf(o!)) as { segments?: number }, g = bladeClump(c) as unknown as Geo, segments = c.segments ?? 3, b = uOf(blade!), vertices = (segments + 1) * 2, indices = segments * 6;
    return slice(g, CARD_ATTRIBUTES, { kind: "blade", vertex: b * vertices, vertices, index: b * indices, indices });
  },
  "flora.motion": ([c]) => {
    const { m, out } = runMotion(JSON.parse(sOf(c!)) as MotionJson);
    return [sha(f64(out)), u(out.length), sha((m.uniforms.uFloraMotion.value.image as unknown as { data: Uint8Array }).data), s(uniformText(m.uniforms.uFloraWind.value)), s(uniformText(m.uniforms.uFloraFrame.value))];
  },
  "flora.hash3": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [];
    for (let i = uOf(count!); i > 0; i -= 1) { const a = Math.floor((r() - 0.5) * 2e5), b = Math.floor(r() * 1e4), c = (r() - 0.5) * 1e6; out.push(hash3(a, b, c)); }
    return [sha(f64(out))];
  },
  "flora.scatter": ([c]) => {
    const o = JSON.parse(sOf(c!)) as { bounds: [number, number, number, number]; spacing: number; seed?: number; jitter?: number; limit?: number; radius?: number }, { radius, ...rest } = o;
    const out = scatter({ ...rest, ...(radius === undefined ? {} : { density: (x, z) => (x * x + z * z) / (radius * radius) }) });
    return [u(out.length), sha(f64(out.flatMap((p) => [p.x, p.z, p.roll, p.roll2])))];
  },
  "flora.scatter_steps": ([c]) => FLORA_OPS["flora.scatter"]!([c!]),
  "flora.pick": ([c, seed]) => {
    const weights = Object.fromEntries(JSON.parse(sOf(c!)) as [string, number][]), r = drawer(uOf(seed!)), out: string[] = [];
    for (let i = 0; i < 64; i += 1) out.push(pickWeighted(weights, r()) ?? "-");
    out.push(pickWeighted(weights, 1) ?? "-", pickWeighted(weights, 0) ?? "-");
    return [s(out.join(","))];
  },
  "flora.plant": ([kind, seed, detail]) => {
    const { g, parts } = plantParts(sOf(kind!), dOf(seed!), dOf(detail!));
    return [...geometry(g, PLANT_ATTRIBUTES), u(parts.length), text(parts.map((p) => `${p.kind}:${String(p.vertex)}:${String(p.vertices)}:${String(p.index)}:${String(p.indices)}`).join(";"))];
  },
  "flora.plant_shared": () => [u(1)],
  "flora.part": ([kind, seed, detail, part]) => {
    const { g, parts } = plantParts(sOf(kind!), dOf(seed!), dOf(detail!));
    const at = Math.floor(dOf(part!) * (parts.length - 1));
    return [s(parts[at]!.kind), ...slice(g, PLANT_ATTRIBUTES, parts[at]!)];
  },
  "flora.define": () => {
    definePlant("vector-plant", { group: "object", make: (b) => { const h = b.between(0.5, 2); b.tube([[0, 0, 0], [0, h, 0]], 0.1, 0.05, 4, { role: 1, tone: "#336699", along: 0.25 }); b.lump([0, h, 0], [0.2, 0.2, 0.2], 0.1, 1, { role: ROLE_BLOOM }); b.leaf([0, h * 0.5, 0], [1, 0, 0], [0, 1, 0], 0.4, 0.2, { outline: LEAF_ROUND, flutter: b.vertices / 100 }); } });
    return [...geometry(plantGeometry("vector-plant", { seed: 9 }) as unknown as Geo, PLANT_ATTRIBUTES), u(PLANT_KINDS.includes("vector-plant") ? 0 : 1)];
  },
  "flora.plants": ([c]) => plantFieldTokens(JSON.parse(sOf(c!)) as PlantFieldJson),
  "flora.plants_prepared": ([c]) => plantFieldTokens(JSON.parse(sOf(c!)) as PlantFieldJson),
  "flora.instance": ([c, at]) => {
    const o = JSON.parse(sOf(c!)) as PlantFieldJson, field = createPlantField({ motion: createFloraMotion(o.motion), ...o.field }, plantsOf(o));
    field.setView(0, 690, 0);
    const mesh = field.meshes.find((m) => m.count === o.n)!, g = mesh.geometry as unknown as Geo, i = uOf(at!);
    const cut = (name: string): Uint8Array => { const a = attr(g, name), raw = a.array as unknown as Float32Array; return bytesOf(raw.subarray(i * a.itemSize, (i + 1) * a.itemSize)); };
    const band = (attr(g, "aPlantBand").array as unknown as Float32Array).subarray(i * 4, i * 4 + 2);
    return [u(field.levels[2]), sha(join([bytesOf(mesh.instanceMatrix.array.subarray(i * 16, (i + 1) * 16)), cut("aPlantTint"), cut("aPlantBloom"), cut("aPlantLife"), bytesOf(band)]))];
  },
  "flora.field": ([c]) => {
    const o = JSON.parse(sOf(c!)) as FloraFieldJson, atlas = paintFoliageAtlas(o.atlas);
    const f = createFloraField({ ...o.field, atlas, ...(o.motion === undefined ? {} : { motion: createFloraMotion(o.motion) }) }, floraOf(o));
    if (o.pushers !== undefined) f.setPushers(o.pushers);
    if (o.wind !== undefined) f.setWind(o.wind[0], o.wind[1]);
    if (o.time !== undefined) f.setTime(o.time);
    if (o.grow !== undefined) f.setGrow(o.grow);
    if (o.again !== undefined) f.update(floraOf(o.again));
    return [...floraMesh(f.cards as never), ...floraMesh(f.blades as never), s(f.root.name)];
  },
  "flora.shells": ([c]) => {
    const o = JSON.parse(sOf(c!)) as ShellJson, surface = plantGeometry("boulder"), r = drawer(o.seed), cells = new Uint8Array(o.width * o.depth);
    for (let i = 0; i < cells.length; i += 1) cells[i] = Math.floor(r() * o.looks.length);
    const { motion, seed: _seed, ...rest } = o;
    const shells = createGroundShells({ ...rest, geometry: surface, motion: createFloraMotion(motion), cells });
    const g = shells.mesh.geometry as unknown as Geo, plain = surface as unknown as Geo;
    return [u(attr(g, "position") === attr(plain, "position") ? 1 : 0), sha(attr(g, "aShellLayer").array as unknown as Float32Array), u(shells.mesh.count), s(shells.mesh.name), ...patched(shells.mesh.material)];
  },
  "flora.crawl": ([c]) => {
    const { surface, ...o } = JSON.parse(sOf(c!)) as VineJson["crawls"][number];
    const path = crawl(SURFACES[surface]!, o);
    return [u(path.length), sha(f64(path.flat()))];
  },
  "flora.vines": ([c]) => {
    const { field, g, parts } = vinesOf(JSON.parse(sOf(c!)) as VineJson);
    const material = (field.root.children[0] as unknown as { material: unknown }).material;
    return [...geometry(g, PLANT_ATTRIBUTES), u(parts.length), s(field.root.name), ...patched(material)];
  },
  "flora.vine_part": ([c, part]) => {
    const { g, parts } = vinesOf(JSON.parse(sOf(c!)) as VineJson);
    const at = Math.floor(dOf(part!) * (parts.length - 1));
    return slice(g, PLANT_ATTRIBUTES, parts[at]!);
  },
  "flora.errors": () => [s([
    tryMessage(() => { paintFoliageAtlas({ cell: [4, 24] }); }),
    tryMessage(() => { paintFoliageAtlas({ variants: 17 }); }),
    tryMessage(() => { paintFoliageAtlas({ kinds: ["moss" as FloraKind] }); }),
    tryMessage(() => { spriteCell(paintFoliageAtlas({ kinds: ["grass"], variants: 1 }), "reed"); }),
    tryMessage(() => { createFloraMotion({ bounds: [0, 0, 0, 1] }); }),
    tryMessage(() => { createFloraMotion({ bounds: [0, 0, 1, 1], cells: 3 }); }),
    tryMessage(() => { scatter({ bounds: [0, 0, 1, 1], spacing: 0 }); }),
    tryMessage(() => { scatter({ bounds: [0, 0, 1e4, 1e4], spacing: 0.1 }); }),
    tryMessage(() => { plantGeometry("no-such-plant"); }),
  ].join("|"))],
};
