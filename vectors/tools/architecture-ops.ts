// The TypeScript side of packages/architecture: what native/keel/test/vectors/architecture_ops.cpp is held to. A catalogue is data:
// the suite's first case hands it over as text, and every case after it reads that one. What comes out is digests of flat doubles
// and text, the same order on both sides.

import { blockWorld, districtPaint, lookOf, blockVariant, planCitySteps, planCity, planStreets, planStreetsSteps, planLot, roadGuards, roadProtection, streetPaint, trafficSignSolids } from "../../packages/architecture/src/index.ts";
import type { BlockPlan, BuildingPlan, Catalogue, DistrictLook, Solid, StreetCatalogue, StreetGrid, StreetPlan, TrafficSignKind } from "../../packages/architecture/src/index.ts";
import { withApproaches } from "../../packages/architecture/src/approaches.ts";
import { withSiteAccess } from "../../packages/architecture/src/site-access.ts";
import { heightOf } from "../../packages/city/src/index.ts";
import type { City, CityHeight, Lot } from "../../packages/city/src/index.ts";
import type { LayerPaint } from "../../packages/bake/src/index.ts";
import { createHash } from "node:crypto";
import { cityOf } from "./city-ops.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

const shaOf = (a: readonly number[]): string => sha(new Float64Array(a));
const shaText = (t: string): string => s(createHash("sha256").update(t).digest("hex"));

let cat: Catalogue, sc: StreetCatalogue;
const memoCity = new Map<string, City>(), memoHeight = new Map<string, CityHeight>(), memoPlans = new Map<string, BlockPlan[]>();
const cityFor = (t: string): City => { let c = memoCity.get(t); if (!c) memoCity.set(t, c = cityOf(t)); return c; };
const heightFor = (t: string, cell: string): CityHeight | undefined => {
  if (dOf(cell) === 0) return undefined;
  const k = `${t}|${cell}`;
  let h = memoHeight.get(k);
  if (!h) memoHeight.set(k, h = heightOf(cityFor(t), dOf(cell)));
  return h;
};
const optionsOf = (flags: string) => ({ residentAccessOnly: (uOf(flags) & 1) !== 0, activityAreas: (uOf(flags) & 2) !== 0 });
const plansFor = (t: string, cell: string, flags: string): BlockPlan[] => {
  const k = `${t}|${cell}|${flags}`;
  let p = memoPlans.get(k);
  if (!p) memoPlans.set(k, p = planCity(cat, cityFor(t), heightFor(t, cell), optionsOf(flags)));
  return p;
};

const ROUTE_NONE = -1;
function solidsOut(solids: readonly Solid[], out: number[]): void {
  out.push(solids.length);
  for (const q of solids) {
    out.push(q.lod, q.layer ?? 0);
    if (q.box) {
      const b = q.box, g = b.grid;
      out.push(0, ...Array.from(b.c), ...Array.from(b.h), b.yaw ?? 0, b.mat ?? 0, b.kind === "wedge" ? 1 : 0, b.lo ?? 0, g ? 1 : 0, g?.[0] ?? 0, g?.[1] ?? 0, g?.[2] ?? 0, g?.[3] ?? 0);
    } else {
      const c = q.capsule!;
      out.push(1, ...Array.from(c.a), ...Array.from(c.b), c.r, c.mat ?? 0);
    }
  }
}
function planOut(p: BuildingPlan, n: number[], t: string[]): void {
  t.push(p.key, p.archetype, p.condition, p.wall);
  n.push(p.height, p.base === undefined ? 0 : 1, p.base ?? 0, p.foot === undefined ? 0 : 1, p.foot ?? 0);
  solidsOut(p.solids, n);
  n.push(p.walks?.length ?? 0);
  for (const w of p.walks ?? []) { t.push(w.key, w.activity ?? "none"); n.push(w.width, w.clearance, w.path.length, ...w.path.flat(), w.y === undefined ? 0 : 1, w.y ?? 0); }
  n.push(p.activityAreas?.length ?? 0);
  for (const a of p.activityAreas ?? []) { t.push(a.key, a.kind, a.access.walk); n.push(a.version, a.center[0], a.center[1], a.y, a.heading, a.radius, a.bodyRadius, a.access.path.length, ...a.access.path.flat()); }
  n.push(p.approaches?.length ?? 0);
  for (const a of p.approaches ?? []) n.push(a.x, a.z, a.fx, a.fz, a.length, a.halfWidth);
  n.push(p.surfaces?.length ?? 0);
  for (const a of p.surfaces ?? []) n.push(a.x, a.z, a.yaw, a.hw, a.hd, a.back, a.front);
  n.push(p.barriers?.length ?? 0);
  for (const a of p.barriers ?? []) n.push(a.x, a.z, a.hw, a.hd, a.yaw, a.yMin, a.yMax);
  n.push(p.doors?.length ?? 0);
  for (const a of p.doors ?? []) n.push(a.x, a.z, a.hw, a.h);
  n.push(p.vehicles?.length ?? 0);
  for (const a of p.vehicles ?? []) { t.push(a.key); n.push(a.x, a.y, a.z, a.yaw, a.hw, a.hd); }
  n.push(p.parking?.length ?? 0);
  for (const a of p.parking ?? []) {
    t.push(a.key);
    n.push(a.x, a.y, a.z, a.yaw, a.hw, a.hd, a.occupied ? 1 : 0, a.route.length);
    for (const q of a.route) n.push(q[0], q[1], q[2] === undefined ? ROUTE_NONE : 1, q[2] ?? 0);
  }
  n.push(p.footprint.length);
  for (const o of p.footprint) n.push(o.x, o.z, o.hw, o.hd, o.yaw);
  n.push(p.door ? 1 : 0, p.door?.x ?? 0, p.door?.z ?? 0, p.door?.ground ?? 0, p.door?.pave ?? 0);
  spotsOut(p.lights ?? [], p.props ?? [], p.plants ?? [], p.ads ?? [], n, t);
  n.push(p.water?.length ?? 0);
  for (const w of p.water ?? []) n.push(w.obb.x, w.obb.z, w.obb.hw, w.obb.hd, w.obb.yaw, w.y);
  n.push(p.anchors?.length ?? 0);
  for (const a of p.anchors ?? []) n.push(a.x, a.y, a.z);
}
function spotsOut(lights: NonNullable<BuildingPlan["lights"]>, props: NonNullable<BuildingPlan["props"]>, plants: NonNullable<BuildingPlan["plants"]>, ads: NonNullable<BuildingPlan["ads"]>, n: number[], t: string[]): void {
  n.push(lights.length);
  for (const l of lights) n.push(l.x, l.z, l.r);
  n.push(props.length);
  for (const q of props) {
    t.push(q.kind);
    n.push(q.x, q.z, q.r, q.breaks ? 1 : 0, q.sign ? 1 : 0);
    if (q.sign) { t.push(q.sign.kind); n.push(q.sign.limit, q.sign.variant, q.sign.direction, q.sign.road === undefined ? 0 : 1, q.sign.road ?? 0); }
  }
  n.push(plants.length);
  for (const q of plants) { t.push(q.kind); n.push(q.x, q.y, q.z, q.scale, q.seed); }
  n.push(ads.length);
  for (const a of ads) { t.push(a.id, a.kind); n.push(a.size[0], a.size[1], a.pos[0], a.pos[1], a.pos[2], a.normal[0], a.normal[1]); }
}
const lookOut = (l: DistrictLook, n: number[], t: string[]): void => { t.push(l.key, l.kind); n.push(l.hues.length, ...l.hues, l.share, l.warm, l.dirt, l.wealth); };
const digest = (n: number[], t: string[]): string[] => [u(n.length), shaOf(n), shaText(t.join("\n"))];
function blocksOut(blocks: readonly BlockPlan[]): string[] {
  const n: number[] = [], t: string[] = [];
  for (const b of blocks) {
    t.push(b.key);
    n.push(b.block);
    lookOut(b.look, n, t);
    n.push(b.lake ? 1 : 0, b.lake?.obb.x ?? 0, b.lake?.obb.z ?? 0, b.lake?.obb.hw ?? 0, b.lake?.obb.hd ?? 0, b.lake?.obb.yaw ?? 0, b.lake?.y ?? 0, b.plans.length);
    for (const p of b.plans) planOut(p, n, t);
  }
  return [u(blocks.length), ...digest(n, t)];
}
function streetsOut(p: StreetPlan): string[] {
  const n: number[] = [], t: string[] = [];
  n.push(p.chunks.length);
  for (const c of p.chunks) { t.push(c.key); n.push(c.district); solidsOut(c.solids, n); }
  spotsOut(p.lights, p.props, p.plants, p.ads, n, t);
  n.push(p.parts?.length ?? 0);
  for (const q of p.parts ?? []) { n.push(q ? 1 : 0, q?.from ?? 0, q?.to ?? 0); t.push(q?.chunk ?? "-"); }
  n.push(p.barriers.length);
  for (const b of p.barriers) { const g = b as typeof b & { material?: string; height?: number; mass?: number; y?: number; breaks?: boolean }; t.push(g.material ?? "-"); n.push(b.x, b.z, b.hw, b.hd, b.yaw, b.yMin ?? 0, b.yMax ?? 0, b.strength ?? 0, g.height ?? 0, g.mass ?? 0, g.y ?? 0, g.breaks ? 1 : 0); }
  n.push(p.signs.length);
  for (const q of p.signs) { t.push(q.id, q.text); n.push(q.size[0], q.size[1], q.pos[0], q.pos[1], q.pos[2], q.normal[0], q.normal[1]); }
  return [u(p.chunks.length), u(p.props.length), u(p.plants.length), ...digest(n, t)];
}
function paintOut(p: { paint: LayerPaint; bloom: Float32Array }, n: number[], t: string[]): void {
  n.push(...p.bloom);
  const role = (r: NonNullable<LayerPaint[number]>["look"]): void => {
    t.push(r.finish, r.pattern.kind);
    n.push(r.hue, r.chroma, r.light, r.span, r.pattern.freq, r.pattern.angle, r.pattern.width, r.pattern.shift);
  };
  for (const q of p.paint) {
    n.push(q ? 1 : 0);
    if (!q) continue;
    role(q.look);
    n.push(q.ink ? 1 : 0, q.dither ?? 0, q.mirror === undefined ? 0 : 1, q.mirror ?? 0, q.detail ? 1 : 0);
    if (q.ink) role(q.ink);
    t.push(q.screen ?? "");
    if (q.detail) { t.push(q.detail.material); n.push(q.detail.grime ?? -1, q.detail.foot ?? -1, q.detail.scale ?? -1, q.detail.edge === undefined ? -1 : q.detail.edge ? 1 : 0); }
  }
}
const pathsOf = (blocks: readonly BlockPlan[], streets: StreetPlan | null): string => {
  const out: string[] = [];
  for (const b of blocks) {
    const block = `block[${b.block}]`;
    out.push(`${block}|${b.look.kind}|area|city`);
    for (const p of b.plans) out.push(`${block}.lot[${p.key}]|${p.archetype}|building|${block}`);
  }
  if (streets) {
    const chunk = new Map(streets.chunks.map((c, i) => [c.key, i]));
    streets.chunks.forEach((_, i) => out.push(`street.chunk[${i}]|chunk|street|city`));
    streets.props.forEach((q, i) => { const part = streets.parts?.[i]; out.push(`street.prop[${i}]|${q.kind}|prop|${part ? `street.chunk[${chunk.get(part.chunk)}]` : "city"}`); });
  }
  return out.join("\n");
};
const gridOf = (t: string): StreetGrid => JSON.parse(sOf(t)) as StreetGrid;
const SIGNS: readonly TrafficSignKind[] = ["speed", "stop", "yield", "no-entry", "one-way", "crossing", "bend", "parking", "no-parking", "merge", "chevron"];

export const ARCHITECTURE_OPS: Record<string, Op> = {
  "architecture.catalogues": ([a, b]) => {
    cat = JSON.parse(sOf(a!)) as Catalogue;
    sc = JSON.parse(sOf(b!)) as StreetCatalogue;
    return [s(cat.version), u(cat.archetypes.length), s(sc.version)];
  },
  // A whole city's buildings, walked in steps: C++ also reloads them from bytes, cuts each block and a run of lots alone against them.
  "architecture.city": ([text, cell, flags]) => {
    const steps = planCitySteps(cat, cityFor(text!), heightFor(text!, cell!), optionsOf(flags!)), progress: number[] = [];
    let blocks: BlockPlan[];
    for (;;) { const next = steps.next(); if (next.done) { blocks = next.value; break; } progress.push(next.value); }
    memoPlans.set(`${text}|${cell}|${flags}`, blocks);
    return [u(progress.length), shaOf(progress), ...blocksOut(blocks)];
  },
  // One lot alone, nothing else built.
  "architecture.lot": ([text, cell, flags, key]) => {
    const c = cityFor(text!), h = heightFor(text!, cell!), o = optionsOf(flags!), lot = c.lots.find((l: Lot) => l.key === sOf(key!))!;
    const n: number[] = [], t: string[] = [];
    planOut(withSiteAccess(withApproaches(planLot(cat, c, lot, h, o), c, lot, h, o), c, lot, h, o), n, t);
    return digest(n, t);
  },
  // One block's worlds, at each level of detail and layer: C++ builds the block alone.
  "architecture.block": ([text, cell, flags, block]) => {
    const b = plansFor(text!, cell!, flags!).find((q) => q.block === uOf(block!))!, n: number[] = [];
    for (const lod of [0, 1, 2] as const) for (const layer of [0, 1] as const) {
      const w = blockWorld(b.plans, lod, layer);
      n.push(w.boxes!.length, w.capsules!.length);
      solidsOut(w.boxes!.map((box) => ({ lod: 0, box })), n);
      solidsOut(w.capsules!.map((capsule) => ({ lod: 0, capsule })), n);
    }
    return [u(n.length), shaOf(n), ...blocksOut([b])];
  },
  "architecture.streets": ([text, cell, grid]) => {
    const steps = planStreetsSteps(sc, cityFor(text!), heightFor(text!, cell!), gridOf(grid!)), progress: number[] = [];
    let plan: StreetPlan;
    for (;;) { const next = steps.next(); if (next.done) { plan = next.value; break; } progress.push(next.value); }
    return [u(progress.length), shaOf(progress), ...streetsOut(plan)];
  },
  "architecture.parts": ([text, cell]) => {
    const blocks = plansFor(text!, cell!, u(0)), names = pathsOf(blocks, planStreets(sc, cityFor(text!), heightFor(text!, cell!)));
    return [u(names.split("\n").length), shaText(names)];
  },
  "architecture.paint": ([text]) => {
    const c = cityFor(text!), n: number[] = [], t: string[] = [];
    for (const district of c.districts) for (const block of [0, 1, 7]) {
      const variant = blockVariant(cat, c.site.seed, district, block), look = lookOf(cat, district, variant);
      n.push(variant);
      lookOut(look, n, t);
      for (const night of [true, false]) { paintOut(districtPaint(cat, look, night), n, t); paintOut(streetPaint(sc, look, night), n, t); }
    }
    return digest(n, t);
  },
  "architecture.signs": ([points]) => {
    const r = drawer(uOf(points!)), n: number[] = [];
    for (let i = 0; i < uOf(points!); i += 1) {
      const a = r(), b = r(), c = r(), kind = SIGNS[i % SIGNS.length]!;
      solidsOut(trafficSignSolids(kind, 30 + Math.floor(a * 9) * 10, a * 100, b * 4, c * 100, c * 6, { variant: Math.floor(b * 30) - 3, direction: a < .5 ? 1 : -1 }), n);
    }
    solidsOut(trafficSignSolids("speed"), n);
    return [u(n.length), shaOf(n)];
  },
  "architecture.protection": ([points]) => {
    const r = drawer(uOf(points!)), n: number[] = [], t: string[] = [];
    for (let i = 0; i < uOf(points!); i += 1) {
      const g = roadProtection(r() * 12, r() * .2, i % 2 === 0);
      t.push(g?.material ?? "-");
      n.push(g?.height ?? 0, g?.strength ?? 0, g?.mass ?? 0, g?.breaks ? 1 : 0);
    }
    return digest(n, t);
  },
  // A winding road on a slope, its ground falling off to one side.
  "architecture.guards": ([length, major]) => {
    const L = uOf(length!), x: number[] = [], z: number[] = [], y: number[] = [], half: number[] = [], m = uOf(major!) === 1;
    for (let i = 0; i < L; i += 1) { const t = i * 4; x.push(t + 20 * Math.floor(t / 40) % 7); z.push((t * t) / 400 - t / 3); y.push(6 + i / 9); half.push(5 + i % 3); }
    const guards = roadGuards(x, z, y, half, (a, b) => (a + b > 30 ? -2 : 8) + a * .01, m, (a) => a < 900);
    const n: number[] = [], t: string[] = [];
    for (const g of guards) { t.push(g.material); n.push(g.height, g.strength, g.mass, g.breaks ? 1 : 0, g.x, g.z, g.y, g.yaw, g.hw, g.hd); }
    return digest(n, t);
  },
};
