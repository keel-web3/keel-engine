// `molten import` for models: one GLB, glTF, OBJ, STL or .vox through this package's pipeline (parse, voxelise,
// segment, rig), at each voxel resolution the classes asked for. molten (compiler/src/import.cpp) runs it as
//
//   node --no-use-std-math-pow --import packages/recipes/tools/engine-resolve.mjs packages/import/tools/molten-model.ts \
//     FILE OUT_DIR '{"voxels":[12,24,64],"scale":1,"up":"y","as":"voxels","skin":true,"name":"crate"}'
//
// and reads back, from OUT_DIR:
//   facts.json          the source: format, nodes, meshes, materials, triangles, skinned, skins, animations, warnings
//   voxels-N.json       keel-voxels@1: the model at N cells along its longest side, cells as [x, y, z, role index]
//   parts-N.json        the part graph and split (the pipeline's proposal), when "as" is "parts"
//   rig-N.json          the rig's bones and joints, when the model reads as a creature and "skin" is on
//   thumbnail.png       the largest resolution's voxels, drawn iso at 96 px
// Everything is plain data in a fixed order, so the same file and settings write the same bytes. Animation channels
// are counted, not imported (M25).
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { GLTF_AXES, Z_UP_AXES, encodePng, importModel, isGlb, linearToSrgb, readGlb } from "../src/index.ts";
import type { ImportResult } from "../src/index.ts";

const [file, out, raw] = process.argv.slice(2);
if (!file || !out || !raw) {
  process.stderr.write("usage: molten-model.ts FILE OUT_DIR SETTINGS_JSON\n");
  process.exit(2);
}
const settings = JSON.parse(raw) as { voxels: number[]; scale: number; up: "y" | "z"; as: "voxels" | "parts"; skin: boolean; name: string };
const bytes = new Uint8Array(readFileSync(file));
mkdirSync(out, { recursive: true });

const round = (v: number, places = 6): number => {
  const k = 10 ** places;
  const r = Math.round(v * k) / k;
  return Object.is(r, -0) ? 0 : r;
};
// Plain JSON: Maps as objects, Sets as arrays, typed arrays as arrays, numbers to 6 places.
const plain = (v: unknown): unknown => {
  if (typeof v === "number") return Number.isFinite(v) ? round(v) : null;
  if (Array.isArray(v) || ArrayBuffer.isView(v)) return Array.from(v as ArrayLike<unknown>, plain);
  if (v instanceof Map) return Object.fromEntries([...v.entries()].map(([k, x]) => [String(k), plain(x)]));
  if (v instanceof Set) return [...v].map(plain);
  if (v && typeof v === "object") return Object.fromEntries(Object.entries(v).filter(([, x]) => typeof x !== "function").map(([k, x]) => [k, plain(x)]));
  return v;
};
const write = (name: string, value: unknown): void => writeFileSync(join(out, name), JSON.stringify(plain(value)));

// glTF's own counts, from its JSON: skins and animation channels (the pipeline reads skins; animations wait for M25).
let skins = 0, animations = 0, channels = 0;
try {
  const json = (isGlb(bytes) ? readGlb(bytes).json : JSON.parse(new TextDecoder().decode(bytes))) as Record<string, unknown>;
  skins = Array.isArray(json["skins"]) ? json["skins"].length : 0;
  const anims = Array.isArray(json["animations"]) ? (json["animations"] as Array<Record<string, unknown>>) : [];
  animations = anims.length;
  channels = anims.reduce((n, a) => n + (Array.isArray(a["channels"]) ? a["channels"].length : 0), 0);
} catch {
  // Not glTF: OBJ, STL or .vox have neither.
}

const axes = settings.up === "z" ? Z_UP_AXES : GLTF_AXES;
const results = new Map<number, ImportResult>();
for (const n of [...new Set(settings.voxels)].sort((a, b) => a - b)) {
  results.set(n, importModel(bytes, { name: settings.name, voxels: n, scale: settings.scale, axes, as: "auto" }));
}
const first = results.values().next().value as ImportResult;
const p = first.proposal;
write("facts.json", { format: p.source.format, nodes: p.source.nodes, meshes: p.source.meshes, materials: p.source.materials, triangles: p.source.triangles, skinned: p.source.skinned, skins, animations, channels, kind: p.kind, warnings: p.source.warnings });

for (const [n, r] of results) {
  const cells: number[] = [];
  r.model.forEach((x, y, z, index) => { cells.push(x, y, z, index); });
  const groups: Record<string, number> = {};
  for (const name of [...r.model.groups.keys()].sort()) groups[name] = 0;
  r.model.forEach((x, y, z) => { const g = r.model.groupAt(x, y, z); if (g !== null) groups[g] = (groups[g] ?? 0) + 1; });
  write(`voxels-${n}.json`, {
    schema: "keel-voxels@1", name: r.model.name, voxels: n, kind: r.proposal.kind, unit: r.model.unit, size: r.grid.size, pivot: r.model.pivot(),
    roles: r.model.roles, look: r.proposal.look.colours, groups, count: r.model.count, columns: ["x", "y", "z", "role"], cells,
  });
  if (settings.as === "parts") write(`parts-${n}.json`, { schema: "keel-import@1", parts: r.proposal.parts, edges: r.proposal.edges, attributes: r.proposal.attributes, object: r.proposal.object ?? null, generative: r.proposal.generative });
  if (settings.skin && r.rig && r.proposal.creature) write(`rig-${n}.json`, { schema: "keel-rig@1", plan: r.proposal.creature.plan, source: r.proposal.creature.source, bones: r.proposal.creature.bones, missing: r.proposal.creature.missing, joints: r.creature?.joints ?? {} });
}

// The thumbnail: the finest grid's cells, iso, lit by face, back to front.
const finest = results.get(Math.max(...results.keys()))!;
const g = finest.grid;
const [sx, sy, sz] = g.size;
const S = 96;
const img = { width: S, height: S, data: new Uint8Array(S * S * 4) };
const span = sx + sz + 2 * sy;
const k = Math.max(1, Math.floor((S - 4) / Math.max(1, span)) * 2) / 2;
const ox = S / 2 + ((sz - sx) * k) / 2, oy = (S + (sx + sz) * k * 0.5 + sy * k) / 2;
const cells: Array<[number, number, number]> = [];
for (let z = 0; z < sz; z += 1) for (let y = 0; y < sy; y += 1) for (let x = 0; x < sx; x += 1) if (g.occ[x + sx * (y + sy * z)] === 1) cells.push([x, y, z]);
cells.sort((a, b) => a[0] + a[2] - a[1] - (b[0] + b[2] - b[1]) || a[1] - b[1] || a[0] - b[0] || a[2] - b[2]);
const plot = (px: number, py: number, rgb: [number, number, number]): void => {
  if (px < 0 || py < 0 || px >= S || py >= S) return;
  const i = (py * S + px) * 4;
  img.data[i] = rgb[0]; img.data[i + 1] = rgb[1]; img.data[i + 2] = rgb[2]; img.data[i + 3] = 255;
};
for (const [x, y, z] of cells) {
  const i = x + sx * (y + sy * z);
  const c = [0, 1, 2].map((j) => Math.round(Math.min(1, Math.max(0, linearToSrgb(g.colour[i * 3 + j]!))) * 255)) as [number, number, number];
  const shade = (f: number): [number, number, number] => [Math.round(c[0] * f), Math.round(c[1] * f), Math.round(c[2] * f)];
  const cx = ox + (x - z) * k, cy = oy - (x + z) * k * 0.5 - y * k;
  const w = Math.max(1, Math.ceil(k));
  for (let dy = 0; dy < w; dy += 1) for (let dx = -w; dx < w; dx += 1) plot(Math.floor(cx + dx), Math.floor(cy - w + dy), shade(1));
  for (let dy = 0; dy < w; dy += 1) for (let dx = -w; dx < 0; dx += 1) plot(Math.floor(cx + dx), Math.floor(cy + dy), shade(0.75));
  for (let dy = 0; dy < w; dy += 1) for (let dx = 0; dx < w; dx += 1) plot(Math.floor(cx + dx), Math.floor(cy + dy), shade(0.55));
}
writeFileSync(join(out, "thumbnail.png"), encodePng(img));
