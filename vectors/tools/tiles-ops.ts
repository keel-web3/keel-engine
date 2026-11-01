// The TypeScript side of packages/tiles: what native/keel/test/vectors/tiles_ops.cpp is held to. A surface's patch is read by calling
// its material's onCompile on the lit program's own text.

import { BLOB47, BLOB_LUT, a2Quarter, cardinalIndex, createTileGrid, createTileSurface, dualIndex, importTileAtlas, paintTileAtlas, reduceBlob, tileFor, tileNeighbourhood, wangIndex } from "../../packages/tiles/src/index.ts";
import type { AtlasSystem, PaintOptions, SheetLayout, TileGrid, TileMaterialSpec, TilePattern, TileSystem } from "../../packages/tiles/src/index.ts";
import { LIBRARY } from "../../packages/lit/src/shader/library.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op } from "./tokens.ts";

const bytesOf = (a: ArrayBufferView): Uint8Array => new Uint8Array(a.buffer, a.byteOffset, a.byteLength);
const f64 = (a: number[]): Float64Array => new Float64Array(a);

function cut(rgba: Uint8Array, width: number, x0: number, y0: number, w: number, h: number): Uint8Array {
  const out = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; y += 1) out.set(rgba.subarray(((y0 + y) * width + x0) * 4, ((y0 + y) * width + x0 + w) * 4), y * w * 4);
  return out;
}

type GridSpec = { width: number; depth: number; materials: string[]; seed: number; edits: number };
function gridOf(spec: GridSpec): TileGrid {
  const g = createTileGrid({ width: spec.width, depth: spec.depth, materials: spec.materials, fill: spec.materials.length - 1 }), r = drawer(spec.seed);
  g.fill(0);
  for (let m = 1; m < spec.materials.length; m += 1) {
    const cx = r() * spec.width, cz = r() * spec.depth, rad = 2 + r() * spec.width * 0.4;
    g.paint(m % 2 === 0 ? spec.materials[m]! : m, (x, z) => (x - cx) * (x - cx) + (z - cz) * (z - cz) < rad * rad);
  }
  for (let i = 0; i < spec.edits; i += 1) {
    const x = Math.floor(r() * (spec.width + 4)) - 2, z = Math.floor(r() * (spec.depth + 4)) - 2, m = Math.floor(r() * spec.materials.length);
    g.set(x, z, m);
  }
  return g;
}

type MaterialJson = { ramp: [string, string, string, string]; system?: TileSystem; atlas?: PaintOptions; pattern?: TilePattern; scale?: number; rough?: number; rim?: boolean; shadow?: number };
type SurfaceJson = { grid: GridSpec; materials: Record<string, MaterialJson>; cell?: number; origin?: [number, number]; texels?: number; height?: number | "drawn"; clip?: number; roughness?: number };

// (By shape: the surface takes its classes through the package's own path, not this file's.)
function uniformText(v: unknown): string {
  if (typeof v === "number") return d(v);
  const o = v as { x: number; y: number; z: number; w: number; image?: { data: Uint8Array; width: number; height: number } };
  if (o.image !== undefined) return `${o.image.width}x${o.image.height}:${sha(o.image.data)}`;
  if (!Array.isArray(v)) return [o.x, o.y, o.z, o.w].map(d).join(",");
  const list = v as { x: number; y: number; z: number; w: number; r: number; g: number; b: number }[];
  return list.flatMap((c) => (c.r !== undefined ? [c.r, c.g, c.b] : [c.x, c.y, c.z, c.w])).map(d).join(",");
}

export const TILES_OPS: Record<string, Op> = {
  "tiles.systems": () => {
    const out: number[] = [];
    for (let m = 0; m < 256; m += 1) out.push(reduceBlob(m), wangIndex(m), cardinalIndex(m), tileFor("blob47", m), tileFor("wang16", m), tileFor("cardinal16", m));
    for (let i = 0; i < 16; i += 1) out.push(dualIndex((i & 1) !== 0, (i & 2) !== 0, (i & 4) !== 0, (i & 8) !== 0));
    const hoods: number[] = [];
    for (const system of ["blob47", "wang16", "cardinal16", "dual16"] as const) for (let i = 0; i < (system === "blob47" ? 48 : 16); i += 1) hoods.push(...tileNeighbourhood(system, i).map(Number));
    return [sha(BLOB_LUT), s(BLOB47.join(",")), sha(f64(out)), sha(f64(hoods))];
  },
  "tiles.grid": ([text]) => {
    const spec = JSON.parse(sOf(text!)) as GridSpec, g = gridOf(spec), out: number[] = [];
    for (let z = -2; z < g.depth + 2; z += 1) for (let x = -2; x < g.width + 2; x += 1) {
      out.push(g.at(x, z));
      for (let l = 0; l < g.materials.length; l += 1) {
        out.push(g.has(x, z, l) ? 1 : 0, g.mask(x, z, l));
        for (const sys of ["blob47", "wang16", "cardinal16", "dual16"] as const) out.push(g.tile(sys, x, z, l));
      }
    }
    return [sha(g.cells), u(g.version), sha(f64(out)), u(g.index(spec.materials[spec.materials.length - 1]!))];
  },
  "tiles.atlas": ([system, options]) => {
    const a = paintTileAtlas(sOf(system!) as AtlasSystem, JSON.parse(sOf(options!)) as PaintOptions);
    return [s(a.system), u(a.tile), u(a.cols), u(a.rows), u(a.variants), u(a.width), u(a.height), s(a.mode), sha(a.rgba)];
  },
  // One tile alone is held to the same tile read out of the whole atlas.
  "tiles.tile": ([system, index, options]) => {
    const a = paintTileAtlas(sOf(system!) as AtlasSystem, JSON.parse(sOf(options!)) as PaintOptions), i = uOf(index!);
    return [sha(cut(a.rgba, a.width, (i % a.cols) * a.tile, Math.floor(i / a.cols) * a.tile, a.tile, a.tile))];
  },
  "tiles.steps": ([system, options]) => {
    const a = paintTileAtlas(sOf(system!) as AtlasSystem, JSON.parse(sOf(options!)) as PaintOptions), n = sOf(system!) === "blob47" ? 47 : 16;
    return [u(n), d((n - 1) / n), sha(a.rgba)];
  },
  "tiles.shared": ([system, options]) => [sha(paintTileAtlas(sOf(system!) as AtlasSystem, JSON.parse(sOf(options!)) as PaintOptions).rgba), u(1)],
  "tiles.parts": ([system]) => {
    const n = sOf(system!) === "blob47" ? 47 : 16;
    return Array.from({ length: n }, (_, i) => s(`${sOf(system!)}.tile[${i}]|tile|${i}`));
  },
  "tiles.a2": () => {
    const out: string[] = [];
    for (let q = 0; q < 4; q += 1) for (let m = 0; m < 8; m += 1) out.push(a2Quarter(q, (m & 1) !== 0, (m & 2) !== 0, (m & 4) !== 0).join(","));
    return [s(out.join(";"))];
  },
  "tiles.import": ([seed, width, height, layout, tile, ax, ay, variants, order]) => {
    const r = drawer(uOf(seed!)), w = uOf(width!), h = uOf(height!), rgba = new Uint8Array(w * h * 4);
    for (let i = 0; i < rgba.length; i += 1) rgba[i] = Math.floor(r() * 256);
    const list = sOf(order!);
    const a = importTileAtlas({ width: w, height: h, rgba }, { layout: sOf(layout!) as SheetLayout, tile: uOf(tile!), at: [uOf(ax!), uOf(ay!)], variants: uOf(variants!), ...(list === "" ? {} : { order: list.split(",").map(Number) }) });
    return [s(a.system), u(a.tile), u(a.cols), u(a.rows), u(a.variants), u(a.width), u(a.height), s(a.mode), sha(a.rgba)];
  },
  "tiles.surface": ([text]) => {
    const spec = JSON.parse(sOf(text!)) as SurfaceJson, grid = gridOf(spec.grid), materials: Record<string, TileMaterialSpec> = {};
    for (const [name, m] of Object.entries(spec.materials)) {
      const { atlas, ...rest } = m;
      materials[name] = { ...rest, ...(atlas === undefined ? {} : { atlas: paintTileAtlas(m.system as AtlasSystem, atlas) }) };
    }
    const W = spec.grid.width, D = spec.grid.depth, r = drawer(spec.grid.seed + 1), radius = spec.clip;
    let height: number | Float32Array | undefined = typeof spec.height === "number" ? spec.height : undefined;
    if (spec.height === "drawn") { height = new Float32Array((W + 1) * (D + 1)); for (let i = 0; i < height.length; i += 1) height[i] = r() * 3; }
    const c = spec.cell ?? 1, o: [number, number] = spec.origin ?? [0, 0];
    const clip = radius === undefined ? undefined : (x: number, z: number): boolean => { const dx = x - o[0] - (W * c) / 2, dz = z - o[1] - (D * c) / 2; return dx * dx + dz * dz < radius * radius; };
    const surface = createTileSurface(grid, { materials, ...(spec.cell === undefined ? {} : { cell: spec.cell }), ...(spec.origin === undefined ? {} : { origin: spec.origin }), ...(spec.texels === undefined ? {} : { texels: spec.texels }), ...(height === undefined ? {} : { height }), ...(clip === undefined ? {} : { clip }), ...(spec.roughness === undefined ? {} : { roughness: spec.roughness }) });
    surface.setTime(12.5);
    const last = spec.grid.materials[spec.grid.materials.length - 1]!;
    surface.setRamp(last, ["#102030", "#405060", "#708090", "#a0b0c0"]);
    grid.set(0, 0, last); grid.set(1, 0, last);
    surface.update();
    const shader = { uniforms: {} as Record<string, { value: unknown }>, vertexShader: LIBRARY.lit.vertexShader, fragmentShader: LIBRARY.lit.fragmentShader };
    (surface.material.onCompile as (x: typeof shader) => void)(shader);
    const probe: string[] = [];
    for (let i = 0; i < 400; i += 1) {
      const x = o[0] + (r() * 1.2 - 0.1) * W * c, z = o[1] + (r() * 1.2 - 0.1) * D * c, at = surface.cellAt(x, z);
      probe.push(`${surface.materialAt(x, z) ?? "-"}/${at === null ? "-" : at.join(":")}/${surface.covers(x, z) ? 1 : 0}`);
    }
    const g = surface.mesh.geometry;
    return [sha(bytesOf(g.getAttribute("position")!.array)), sha(bytesOf(g.getAttribute("normal")!.array)), sha(bytesOf(g.getIndex()!.array)), s(Object.entries(shader.uniforms).map(([k, v]) => `${k}=${uniformText(v.value)}`).join("|")), sha(new TextEncoder().encode(shader.vertexShader)), sha(new TextEncoder().encode(shader.fragmentShader)), s((surface.material.customProgramCacheKey as () => string)()), d(surface.material.roughness), s(surface.mesh.name), s(probe.join(";"))];
  },
};
