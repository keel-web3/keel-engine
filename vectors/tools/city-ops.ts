// The TypeScript side of packages/city: what native/keel/test/vectors/city_ops.cpp is held to. A city goes in as text; what comes
// out is digests of flat doubles and text, the same order on both sides.

import { generateCity, cityRegion, generateCityWorld, worldCity, regionAround, placeAt, calendarAt, weatherOf, plowsOf, roadSurfaceOf, SEASONS, streetsOf, crossingsOf, heightOf, cityHeightSteps, gatesOf, climateAltitude, climateOf, groundAt, citySite, cityReach, portalRadius, layRoads } from "../../packages/city/src/index.ts";
import type { Region, CityWorld } from "../../packages/city/src/index.ts";
import type { City, CellRef, CityOptions, EdgeTrait, Lot, LandmarkWant, DistrictKind } from "../../packages/city/src/index.ts";
import type { RoadClass, RoadAt } from "../../packages/road/src/index.ts";
import { createHash } from "node:crypto";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

export interface CitySpec { seed: string; size?: number; cell?: CellRef; wants?: LandmarkWant[]; bridges?: number; edges?: { trait: EdgeTrait; bearing: number }[]; links?: { bearing: number; bridge: boolean }[] }

const CLASSES: readonly RoadClass[] = ["highway", "arterial", "street", "alley", "ramp", "freeway"];
const USES = ["tower", "block", "shop", "garage", "yard"];
const KINDS: readonly DistrictKind[] = ["core", "midtown", "oldtown", "industrial", "docks", "strip", "suburb"];
const f64 = (a: readonly number[]): Float64Array => new Float64Array(a);
const shaOf = (a: readonly number[]): string => sha(f64(a));
const shaText = (t: string): string => s(createHash("sha256").update(t).digest("hex"));

export const optionsOf = (o: CitySpec): CityOptions => ({ ...(o.bridges !== undefined ? { bridges: o.bridges } : {}), ...(o.edges ? { edges: o.edges } : {}), ...(o.links ? { links: o.links } : {}) });
export const cityOf = (text: string): City => { const o = JSON.parse(sOf(text)) as CitySpec; return generateCity(o.seed, o.size ?? 1500, o.cell ?? null, o.wants ?? [], optionsOf(o)); };

function lotNumbers(l: Lot, out: number[]): void {
  out.push(l.obb.x, l.obb.z, l.obb.hw, l.obb.hd, l.obb.yaw, l.height[0], l.height[1], USES.indexOf(l.use), l.frontage, l.block, l.district, l.fronts.length);
  for (const f of l.fronts) out.push(f.edge, f.face, CLASSES.indexOf(f.cls));
}
const lotText = (l: Lot): string => `${l.key}|${l.left ?? "-"}|${l.right ?? "-"};`;
const lotsOut = (lots: readonly Lot[]): string[] => { const out: number[] = []; for (const l of lots) lotNumbers(l, out); return [u(lots.length), shaOf(out), shaText(lots.map(lotText).join(""))]; };

function cityOut(c: City): string[] {
  const g = c.graph, nodes: number[] = [], edges: number[] = [], lattice: number[] = [], blocks: number[] = [], districts: number[] = [], marks: number[] = [];
  let markText = "";
  for (const n of g.nodes) nodes.push(n.id, n.x, n.z);
  for (const e of g.edges) { edges.push(e.a, e.b, CLASSES.indexOf(e.cls), e.half, e.lanes, e.oneWay ? 1 : 0, e.bridge ? 1 : 0, e.path.length); edges.push(...e.path.x, ...e.path.z, ...e.path.yaw, ...e.path.curve); }
  for (const [k, id] of c.lattice) { const [i, j] = k.split(",").map(Number); lattice.push(i!, j!, id); }
  for (const b of c.blocks) { blocks.push(b.id, b.cell[0], b.cell[1], b.corners.length); for (const q of b.corners) blocks.push(q[0], q[1]); }
  for (const t of c.districts) districts.push(t.id, KINDS.indexOf(t.kind), t.density, t.wealth, t.decay, t.hues.length, ...t.hues, t.blocks.length, ...t.blocks);
  for (const m of c.landmarks) { markText += `${m.kind}|${m.name};`; marks.push(m.obb.x, m.obb.z, m.obb.hw, m.obb.hd, m.obb.yaw, m.block, m.gate.edge, m.gate.x, m.gate.z, m.gate.yaw); }
  return [u(g.nodes.length), u(g.edges.length), shaOf(nodes), shaOf(edges), shaOf(lattice), shaOf(blocks), shaOf(districts), shaOf(marks), shaText(markText), shaOf(c.portals), ...lotsOut(c.lots)];
}

const LANDS = ["plains", "farmland", "hills", "mountains", "valley", "forest", "desert", "ocean", "sprawl"];
const SETTLEMENTS = ["metro", "city", "town", "village", "industrial"];
const ROADS = ["freeway", "road", "rail", "dirt"];
const LINES = ["pylon", "pole", "pipe"];
const PLACES = ["metro", "city", "suburb", "town", "industrial"];
const TRAITS = ["ocean", "mountain", "river", "desert", "forest"];

function regionOut(r: Region, points: number): string[] {
  const nums: number[] = [r.edge, r.reach, r.sprawl, r.airport.x, r.airport.z, r.airport.y, r.airport.yaw, r.airport.length, r.airport.runways, r.airport.spacing, r.airport.tier], roads: number[] = [], lines: number[] = [], venues: number[] = [], sky: number[] = [r.sky.wind[0], r.sky.wind[1], r.sky.cover], at: number[] = [], rally: number[] = [];
  let text = "";
  const w = r.water;
  for (const q of r.sectors) nums.push(q.bearing, LANDS.indexOf(q.land), q.backdrop, q.shore ?? -1);
  nums.push(w.sea ? w.sea.bearing : -1, w.lakes.length);
  for (const l of w.lakes) nums.push(l.x, l.z, l.r, l.level);
  if (w.river) nums.push(w.river.width, w.river.level, ...w.river.x, ...w.river.z);
  const town = (q: Region["settlements"][number]): void => { nums.push(SETTLEMENTS.indexOf(q.kind), q.x, q.z, q.y, q.r, q.top, q.place ?? -1); text += `${q.seed};`; };
  for (const q of r.settlements) town(q);
  if (r.industry) town(r.industry);
  for (const q of r.sites) { nums.push(q.x, q.z, q.y, q.yaw, q.size, q.tier ?? -1); text += `${q.kind}|${q.seed};`; }
  for (const q of r.roads) roads.push(ROADS.indexOf(q.kind), q.half, q.x.length, ...q.x, ...q.z, ...q.y, ...q.pier);
  for (const q of [...r.lines, ...r.pipes]) lines.push(LINES.indexOf(q.kind), q.feed ? 1 : 0, q.x.length, ...q.x, ...q.z, ...q.y);
  const course = (c: { closed: boolean; x: Float64Array; z: Float64Array; half: Float64Array; crest: Float64Array; jumps: readonly { i: number; h: number }[]; length: number }, out: number[]): void => {
    out.push(c.closed ? 1 : 0, c.x.length, ...c.x, ...c.z, ...c.half, ...c.crest, c.length, c.jumps.length);
    for (const j of c.jumps) out.push(j.i, j.h);
  };
  for (const v of [r.venues.dirt, r.venues.drift, r.venues.derby]) {
    venues.push(v.x, v.z, v.y, v.yaw, v.hw, v.hd, v.gate.x, v.gate.z, v.gate.yaw, v.bowl ? v.bowl.v : -1, v.bowl ? v.bowl.hw : -1, v.bowl ? v.bowl.hd : -1, v.courses.length);
    text += `${v.kind}|${v.seed}|${v.surface};`;
    for (const c of v.courses) { course(c, venues); text += `${c.name}|${c.surface};`; }
  }
  course(r.rally, rally);
  rally.push(...r.rally.y, r.rally.road, r.rally.start.x, r.rally.start.z, r.rally.start.yaw, r.rally.finish.x, r.rally.finish.z, r.rally.finish.yaw, ...r.rally.hairpins, r.rally.splashes.length);
  for (const q of r.rally.splashes) rally.push(q.i0, q.i1);
  for (const c of r.sky.clouds) sky.push(c.x, c.z, c.y, c.r, c.seed);
  const draw = drawer(points);
  for (let i = 0; i < points; i += 1) {
    const a = draw(), b = draw(), x = (a - 0.5) * r.reach * 2, z = (b - 0.5) * r.reach * 2, g = r.ground(x, z);
    at.push(r.heightAt(x, z), LANDS.indexOf(g.land), g.water ?? -1000, g.forest, g.rock, g.snow, g.sand, g.field);
  }
  const links: number[] = [...r.exits];
  for (const l of r.links) links.push(l.link, l.road, l.portal);
  return [shaOf(nums), shaText(text), shaOf(roads), shaOf(lines), shaOf(venues), shaOf(rally), shaOf(sky), shaOf(at), shaOf(links)];
}

const worldOf = (seed: string, places: number): CityWorld => generateCityWorld(seed, places > 0 ? { places } : {});
function worldOut(w: CityWorld): string[] {
  const nums: number[] = [], links: number[] = [];
  let text = "";
  for (const p of w.places) {
    nums.push(p.id, PLACES.indexOf(p.kind), p.size, p.x, p.z, p.parent, p.depth, ...p.links, p.options.edges!.length);
    text += `${p.seed};`;
    for (const e of p.options.edges!) nums.push(TRAITS.indexOf(e.trait), e.bearing);
    for (const l of p.options.links!) nums.push(l.bearing, l.bridge ? 1 : 0);
  }
  for (const l of w.links) links.push(l.id, l.kind === "bridge" ? 1 : 0, l.a, l.b, l.at[0], l.at[1], l.path.length, ...l.path.x, ...l.path.z, ...l.path.yaw, ...l.path.curve, ...l.y, l.seam, l.clearance);
  return [u(w.places.length), u(w.links.length), shaOf(nums), shaText(text), shaOf(links)];
}

export const CITY_OPS: Record<string, Op> = {
  "city.site": ([seed, size, world, cx, cz, points]) => {
    const w = sOf(world!), cell = w ? { world: w, x: dOf(cx!), z: dOf(cz!) } : null, site = citySite(sOf(seed!), dOf(size!), cell), r = drawer(uOf(points!)), near: number[] = [], out: string[] = [];
    const nums = [site.size, site.core, site.yaw, site.spacing];
    let traits = "";
    for (const e of site.edges) { traits += `${e.trait};`; nums.push(e.bearing); }
    const gates: number[] = [];
    let sides = "";
    for (const g of cell ? gatesOf(cell, site.size) : []) { gates.push(g.x, g.z); sides += `${g.side};`; }
    for (let i = 0; i < uOf(points!); i += 1) {
      const x = (r() - 0.5) * site.size * 2, z = (r() - 0.5) * site.size * 2, g = groundAt(site, x, z);
      near.push(g.height);
      out.push(g.biome);
    }
    const c = climateOf(site), a = climateAltitude(c);
    return [shaOf(nums), s(traits), shaOf(gates), s(sides), s(c), d(a.conifersAbove), d(a.treeline), shaOf(near), shaText(out.join(";")), d(cityReach(site)), d(portalRadius(site, 1.25))];
  },
  "city.whole": ([text]) => cityOut(cityOf(text!)),
  "city.streets": ([text]) => {
    const o = JSON.parse(sOf(text!)) as CitySpec, net = layRoads(citySite(o.seed, o.size ?? 1500, o.cell ?? null, optionsOf(o)), optionsOf(o)), cells: number[] = [];
    for (const [k, st] of net.streets) { const [i, j] = k.split(",").map(Number); cells.push(i!, j!, st ? (st.along === "i" ? 1 : 2) : 0, st ? st.from : -1, st ? st.to : -1); }
    return [shaOf(cells)];
  },
  // One block's lots, as that block's lots in the whole. C++ cuts each alone, in reverse.
  "city.blocks": ([text, list]) => {
    const c = cityOf(text!);
    return sOf(list!).split(",").map(Number).flatMap((b) => lotsOut(c.lots.filter((l) => l.block === b)));
  },
  "city.lot": ([text, key]) => {
    const c = cityOf(text!), lot = c.lots.filter((l) => l.key === sOf(key!));
    return lotsOut(lot);
  },
  // Junctions as they're built, the crossings, and the streets read at scattered points.
  "city.junctions": ([text, points]) => {
    const c = cityOf(text!), st = streetsOf(c.graph), j: number[] = [], cross: number[] = [], at: number[] = [], [x0, z0, x1, z1] = c.graph.bounds, r = drawer(uOf(points!));
    const arm = (a: { edge: number; atStart: boolean; cls: RoadClass; half: number; dx: number; dz: number; group: number; box: number; crossing: readonly [number, number] | null; stop: number | null; sight: number } | null, out: number[]): void => {
      if (!a) { out.push(-1); return; }
      out.push(a.edge, a.atStart ? 1 : 0, CLASSES.indexOf(a.cls), a.half, a.dx, a.dz, a.group, a.box, a.crossing ? a.crossing[0] : -1, a.crossing ? a.crossing[1] : -1, a.stop ?? -1, a.sight);
    };
    for (const q of st.junctions) { j.push(q.node, q.x, q.z, q.reach, q.arms.length, q.corners.length); for (const a of q.arms) arm(a, j); for (const k of q.corners) j.push(k.a, k.b, k.r); }
    for (const q of crossingsOf(c.graph)) cross.push(q.edge, q.node, q.atStart ? 1 : 0, q.from, q.to);
    for (let i = 0; i < uOf(points!); i += 1) {
      const a = r(), b = r(), x = x0 + (x1 - x0) * a, z = z0 + (z1 - z0) * b, q = st.at(x, z);
      if (!q) { at.push(-1, st.kerbAt(x, z, null)); continue; }
      const f = q as RoadAt;
      at.push(f.edge, f.d, f.s, f.half, f.curve, CLASSES.indexOf(q.cls), q.kerb, q.kerbW, q.slabW, q.box ? 1 : 0, q.crossing ? 1 : 0, q.nearCrossing ? 1 : 0, q.stop ? 1 : 0, q.sight ? 1 : 0, q.node, q.toJunction);
      arm(q.arm, at);
    }
    return [u(st.junctions.length), shaOf(j), shaOf(cross), shaOf(at)];
  },
  // The ground: its grids, the roads' profiles, the pads, and every reading at scattered points. C++ drains it in steps, saves and reloads it.
  "city.height": ([text, cell, points]) => {
    const c = cityOf(text!), h = heightOf(c, dOf(cell!)), [x0, z0, x1, z1] = c.graph.bounds, r = drawer(uOf(points!)), got: number[] = [], prof: number[] = [], pads: number[] = [];
    const steps = cityHeightSteps(c, dOf(cell!));
    for (;;) { if (steps.next().done) break; }
    for (let i = 0; i < uOf(points!); i += 1) {
      const a = r(), b = r(), e = r(), x = x0 + (x1 - x0) * a, z = z0 + (z1 - z0) * b, edge = Math.floor(e * c.graph.edges.length), [lo, hi] = h.under(x, z, 6 + e * 10, 4 + a * 8, b * 6);
      got.push(h.heightAt(x, z), h.natural(x, z), h.pavementAt(x, z), h.pavementAt(x, z, edge), h.roadAt(edge, e * (c.graph.edges[edge]!.path.length - 1)), lo, hi);
    }
    for (let i = 0; i < c.graph.edges.length; i += 1) { const e = c.graph.edges[i]!, L = e.path.length - 1; prof.push(h.roadAt(i, 0), h.roadAt(i, L / 3), h.roadAt(i, L)); }
    for (const l of c.lots) pads.push(h.pad(l));
    return [d(h.grid.x0), d(h.grid.z0), u(h.grid.w), u(h.grid.h), sha(h.grid.data), d(h.elevation.min), d(h.elevation.max), d(h.elevation.slope), shaOf(got), shaOf(prof), shaOf(pads)];
  },
  // The sky, the air and the ground's memory at scattered places and minutes: `years` of minutes either side of the epoch.
  "city.weather": ([text, points, years]) => {
    const c = cityOf(text!), w = weatherOf(c.site), r = drawer(uOf(points!)), nums: number[] = [], [x0, z0, x1, z1] = c.graph.bounds;
    let words = "";
    const span = dOf(years!) * 518400;
    for (let i = 0; i < uOf(points!); i += 1) {
      const a = r(), b = r(), e = r(), t = r(), minute = Math.floor((t - 0.25) * span), x = x0 + (x1 - x0) * a, z = z0 + (z1 - z0) * b, alt = e * 900 - 20;
      const cal = calendarAt(minute), k = w.sky(minute), n = w.now(x, z, alt, minute), h = w.at(x, z, alt, minute);
      nums.push(cal.minute, cal.year, cal.dayOfYear, cal.minuteOfDay, SEASONS.indexOf(cal.season), cal.yearPhase, cal.seasonPhase, cal.sun, k.cover, k.rate, k.windDir, k.wind, k.gust, k.lightning, k.fog, k.temp, n.temp, n.rate, h.temp, h.rate, h.water, h.ice ? 1 : 0, h.snow);
      words += `${cal.season}|${k.kind}|${n.precip}|${n.intensity}|${h.precip}|${h.intensity}|${w.surfaceAt(x, z, alt, minute)}|${roadSurfaceOf(h)};`;
    }
    return [s(w.climate), shaOf(nums), shaText(words)];
  },
  // The first snowy shift of the winters asked for: its legs, the plows on the road through it, passes, what they cleared, the road they left.
  "city.plows": ([text, from, to, points]) => {
    const c = cityOf(text!), p = plowsOf(c), legs: number[] = [], where: number[] = [], got: number[] = [], r = drawer(uOf(points!));
    let words = "", shift = -1;
    for (let k = dOf(from!); k < dOf(to!) && shift < 0; k += 1) if (p.legs(k).length) shift = k;
    if (shift >= 0) {
      for (const l of p.legs(shift)) legs.push(l.plow, l.edge, l.fwd ? 1 : 0, l.t0, l.t1);
      const first = p.legs(shift)[0]!.t0;
      for (let i = 0; i < uOf(points!); i += 1) {
        const a = r(), b = r(), minute = first + a * (shift * 1440 + 1440 - first);
        for (const q of p.at(minute)) where.push(q.plow, q.edge, q.s, q.fwd ? 1 : 0, q.x, q.z, q.yaw);
        const e = Math.floor(b * c.graph.edges.length), path = c.graph.edges[e]!.path, along = a * (path.length - 1), x = path.x[Math.floor(along)]!, z = path.z[Math.floor(along)]!;
        const ps = p.passes(e, along, minute), h = p.road(x, z, 10, minute);
        got.push(ps.length, ...ps, h.water, h.snow, h.ice ? 1 : 0, p.cleared(e, along, x, z, 10, minute));
        words += `${p.surfaceAt(x, z, 10, minute)};`;
      }
    }
    return [u(p.fleet), d(shift), shaOf(legs), shaOf(where), shaOf(got), shaText(words)];
  },
  // The whole region. C++ reads it back through save and load, and asks for it twice, and builds each venue alone against it.
  "city.region": ([text, points]) => regionOut(cityRegion(cityOf(text!)), uOf(points!)),
  // The world's layout. C++ reads it back through save and load.
  "city.world": ([seed, places, points]) => {
    const w = worldOf(sOf(seed!), uOf(places!)), r = drawer(uOf(points!)), at: number[] = [];
    for (let i = 0; i < uOf(points!); i += 1) { const a = r(), b = r(); at.push(placeAt(w, (a - 0.5) * 16000, (b - 0.5) * 16000)); }
    return [...worldOut(w), shaOf(at)];
  },
  // One place alone, and what its region sees of the world: no other place is built.
  "city.place": ([seed, places, place]) => {
    const w = worldOf(sOf(seed!), uOf(places!)), c = worldCity(w, uOf(place!)), a = regionAround(w, uOf(place!)), nums: number[] = [], roads: number[] = [];
    let text = "";
    for (const p of a.places) { nums.push(p.place, SETTLEMENTS.indexOf(p.kind), p.x, p.z, p.r, p.land, p.top); text += `${p.seed};`; }
    for (const q of a.roads) roads.push(q.link, q.portal, q.bridge ? 1 : 0, q.x.length, ...q.x, ...q.z, ...q.y);
    return [...cityOut(c), shaOf(nums), shaText(text), shaOf(roads)];
  },
  "city.place-region": ([seed, places, place, points]) => {
    const w = worldOf(sOf(seed!), uOf(places!));
    return regionOut(cityRegion(worldCity(w, uOf(place!)), regionAround(w, uOf(place!))), uOf(points!));
  },
  // The name rule, worked out again here.
  "city.parts": ([text]) => {
    const c = cityOf(text!), seen: Record<string, number> = {}, lines: string[] = [];
    for (const e of c.graph.edges) { const n = seen[e.cls] ?? 0; seen[e.cls] = n + 1; lines.push(`road.${e.cls}[${n}]|${e.bridge ? "bridge" : "road"}|structure|node[${e.a}],node[${e.b}]|${e.id}`); }
    for (const t of c.districts) lines.push(`district[${t.id}]|${t.kind}|area|city|${3000000 + t.id}`);
    const of = new Map<number, number>();
    for (const t of c.districts) for (const b of t.blocks) of.set(b, t.id);
    for (const b of c.blocks) lines.push(`block[${b.id}]|block|area|district[${of.get(b.id)}]|${1000000 + b.id}`);
    c.lots.forEach((l, i) => lines.push(`block[${l.block}].lot[${l.key}]|${l.use}|lot|block[${l.block}]|${2000000 + i}`));
    c.landmarks.forEach((m, i) => lines.push(`landmark.${m.kind}[${i}]|${m.kind}|landmark|block[${m.block}]|${4000000 + i}`));
    return [u(lines.length), shaText(lines.join("\n"))];
  },
};
