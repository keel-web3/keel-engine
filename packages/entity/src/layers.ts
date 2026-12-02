// Garment layers: what a character wears, as an ordered stack, fitted in bind
// pose so no layer pokes through another on a skinned body -- the way games
// and film dress a character:
//
//   1. masking: a body (or lower-layer) triangle that an opaque upper garment
//      covers is dropped from the drawn index (a region mask per garment);
//   2. ordered push-out: each layer's vertices are pushed out, along the
//      surface below them, to at least that layer's gap above it, and take
//      that surface's skin weights -- so garment and body bend as one;
//   3. a shader guard: the vertex shader moves each layer out along its
//      skinned normal by layerBias(order), which settles depth fighting.
//
//   const fit = fitLayers(body, [
//     { id: "top", layer: "base", positions, indices },
//     { id: "jacket", layer: "outer", positions, indices },
//   ]);
//   fit.surfaces[0].indices          // the body's triangles still drawn
//   fit.surfaces[2].positions        // the jacket, clear of the top; .bones / .weights: the body's
//   layerClearance(fit, posed)       // any pose: how far a covered vertex got past its cover
//
// Everything is bind pose, in one space, with up to 4 bones per vertex
// (matrix-palette skinning: a GPU skin uploads only its bone matrices, so the
// fit is done once and the same weights deform every layer). Plain arithmetic
// and square roots only: the same input gives the same bytes on every platform.

import { datan2 } from "@keel-engine/core";

type Num = ArrayLike<number>;

/** The standard stack, lowest first: the body, then what is worn over it. */
export const GARMENT_LAYERS = Object.freeze(["skin", "base", "mid", "outer", "accessory"] as const);
export type GarmentLayerName = (typeof GARMENT_LAYERS)[number];
/** A layer's name: lowercase, letters, digits and dashes, up to 32 characters. */
export const LAYER_NAME = /^[a-z][a-z0-9-]{0,31}$/;
export const MAX_LAYERS = 16;
/** Pieces per fit (each has a bit in a vertex's cover mask; the body is bit 0). */
export const MAX_PIECES = 31;
/** Each layer's least clearance over the layers below it, in metres (custom layers: DEFAULT_GAP). */
export const LAYER_GAPS: Readonly<Record<GarmentLayerName, number>> = Object.freeze({ skin: 0, base: 0.0015, mid: 0.0025, outer: 0.003, accessory: 0.001 });
export const DEFAULT_GAP = 0.002;
/** The shader guard's step per layer (m): order 3 sits 0.6 mm out. */
export const LAYER_EPSILON = 0.0002;

/** An ordered stack of layer names. order[name] is its rank: 0 is the skin. */
export interface LayerStack {
  readonly names: readonly string[];
  readonly order: Readonly<Record<string, number>>;
}

/**
 * The stack a character wears. No argument: GARMENT_LAYERS. A list: names lowest first. A record: names with
 * explicit order values (any distinct finite numbers; only their order matters), e.g.
 * `{ skin: 0, base: 10, jewellery: 15, outer: 30, accessory: 40 }`. "skin" (the body) is always the lowest.
 */
export function layerStack(input?: readonly string[] | Readonly<Record<string, number>>): LayerStack {
  let names: string[];
  if (input === undefined) names = [...GARMENT_LAYERS];
  else if (Array.isArray(input)) names = [...(input as readonly string[])];
  else {
    const entries = Object.entries(input as Readonly<Record<string, number>>);
    for (const [name, v] of entries) if (typeof v !== "number" || !Number.isFinite(v)) throw new RangeError(`Layer ${name}: its order must be a finite number.`);
    const values = new Set(entries.map(([, v]) => v));
    if (values.size !== entries.length) throw new RangeError("Two layers share an order value; give each its own.");
    names = entries.sort((a, b) => a[1] - b[1]).map(([name]) => name);
  }
  if (names.length < 2 || names.length > MAX_LAYERS) throw new RangeError(`A stack has 2..${MAX_LAYERS} layers (the skin and what is worn over it).`);
  for (const name of names) if (typeof name !== "string" || !LAYER_NAME.test(name)) throw new RangeError(`Layer name ${JSON.stringify(name)}: lowercase letters, digits and dashes, up to 32.`);
  if (new Set(names).size !== names.length) throw new RangeError("Layer names must be unique.");
  if (names[0] !== "skin") throw new RangeError('"skin" (the body) must be the lowest layer.');
  const order: Record<string, number> = {};
  names.forEach((name, i) => { order[name] = i; });
  return { names: Object.freeze(names), order: Object.freeze(order) };
}
export const DEFAULT_STACK: LayerStack = layerStack();

/** A layer's rank in a stack (0 the skin). Throws for a name the stack hasn't got. */
export function layerOrder(stack: LayerStack, name: string): number {
  const o = Object.hasOwn(stack.order, name) ? stack.order[name] : undefined;
  if (o === undefined) throw new RangeError(`No layer "${name}" in this stack (${stack.names.join(" < ")}).`);
  return o;
}
/** The least clearance a layer keeps over everything below it (m). */
export const layerGap = (name: string): number => (Object.hasOwn(LAYER_GAPS, name) ? LAYER_GAPS[name as GarmentLayerName] : DEFAULT_GAP);
/** The shader guard's outward offset for a layer of this order (m). */
export const layerBias = (order: number, epsilon = LAYER_EPSILON): number => order * epsilon;

/**
 * The shader guard, for a skinned vertex shader: declare this, set uLayerBias to the surface's `bias`, and
 * move the skinned position out along the skinned normal: `p = layerGuard(p, normalize(mat3(S) * normal));`
 * (after skinning, before projection). Only the bias is a uniform; the bones stay as they were.
 */
export const LAYER_GUARD_GLSL = /* glsl */ `
uniform float uLayerBias;
vec3 layerGuard(vec3 p, vec3 n) { return p + n * uLayerBias; }
`;

/** A triangle mesh in bind pose: xyz positions, a triangle index, optional normals, optional 4-bone skin. */
export interface LayerSurface {
  readonly positions: Num;
  readonly indices: Num;
  /** Per-vertex normals (outward); computed (area-weighted) if absent. */
  readonly normals?: Num;
  /** 4 bone indices per vertex. */
  readonly bones?: Num;
  /** 4 weights per vertex. */
  readonly weights?: Num;
}
/** A worn piece: a surface on a layer. */
export interface GarmentPiece extends LayerSurface {
  readonly id: string;
  readonly layer: string;
  /** Hides what it covers (default true; a sheer or open-weave piece, a chain: false). */
  readonly opaque?: boolean;
  /** Least clearance over everything below (default layerGap(layer)). */
  readonly gap?: number;
  /** Push its vertices clear of the layers below (default true; false for a piece that pierces, like an earring). */
  readonly push?: boolean;
  /** "transfer" (default): skin weights from the nearest skinned surface below; "keep": its own bones/weights. */
  readonly skin?: "transfer" | "keep";
}
export interface LayerFitOptions {
  readonly stack?: LayerStack;
  /** How far below a garment vertex the surface it rests on may be found (m, default 0.05). */
  readonly reach?: number;
  /** How far along its normal a vertex looks for the layer that covers it (m, default 0.03). */
  readonly cover?: number;
  /** Push only where the garment faces the same way as the surface below (dot of normals >= this, default 0.25):
   *  a hem's end face or a lining is left where it is. */
  readonly facing?: number;
  /** Rings of covered vertices kept drawn at a mask's edge (default 1: a hem never opens onto a hole). */
  readonly margin?: number;
  /** The shader guard's step per layer (default LAYER_EPSILON). */
  readonly epsilon?: number;
  /**
   * Covered vertices of a skinned lower layer take the skin of the opaque piece over them (default true): the hidden
   * body and the garment over it then bend with the same bone blend, so the garment can't be overtaken where blended
   * bones fold (an elbow's crook, a wrist under its cuff). Only hidden vertices and the mask's margin change.
   */
  readonly conform?: boolean;
  /** Smoothing passes over a piece's transferred weights (default 2): no steps from triangle to triangle where the
   *  body's blend changes fast, so a garment triangle bends as a piece. */
  readonly smooth?: number;
}
/** Per vertex: what covers it, and where (for clearance checks in any pose). */
export interface VertexCover {
  /** Bit k set: surfaces[k] covers this vertex (opaque or not). */
  readonly by: Uint32Array;
  /** The nearest covering surface (index into surfaces), -1 if none. */
  readonly surface: Int16Array;
  /** Its triangle and the barycentric point on it (3 per vertex) the vertex looks up at. */
  readonly tri: Uint32Array;
  readonly bary: Float32Array;
  /** Which side of that triangle the vertex is on in bind pose (+1 / -1): crossing over is a poke-through. */
  readonly side: Int8Array;
}
export interface FittedSurface {
  readonly id: string;
  readonly layer: string;
  readonly order: number;
  readonly positions: Float32Array;
  readonly normals: Float32Array;
  /** 4 per vertex, or null for an unskinned surface (rigid, or nothing skinned below it). */
  readonly bones: Uint16Array | null;
  readonly weights: Float32Array | null;
  /** The triangles to draw: the input's, less those an opaque upper layer hides. */
  readonly indices: Uint32Array;
  /** Every input triangle (drawn and hidden), as given. */
  readonly triangles: Uint32Array;
  /** Per input triangle: 1 hidden. */
  readonly hidden: Uint8Array;
  readonly cover: VertexCover;
  /** Vertices moved by the push-out, and the furthest (m). */
  readonly pushed: number;
  /** Covered vertices that took their cover's skin (options.conform). */
  readonly conformed: number;
  readonly maxPush: number;
  /** For the shader guard: layerBias(order). */
  readonly bias: number;
  readonly opaque: boolean;
}
export interface LayerFit {
  readonly stack: LayerStack;
  /** surfaces[0] is the body ("skin"); then the pieces, in the order given. */
  readonly surfaces: readonly FittedSurface[];
  readonly margin: number;
}

// ---------------------------------------------------------------- geometry

interface Mesh { readonly pos: Float32Array; readonly idx: Uint32Array; readonly nor: Float32Array; readonly s: number }

const sqrt = Math.sqrt;
function normalsOf(pos: Float32Array, idx: Uint32Array): Float32Array {
  const nor = new Float32Array(pos.length);
  for (let t = 0; t < idx.length; t += 3) {
    const a = idx[t]! * 3, b = idx[t + 1]! * 3, c = idx[t + 2]! * 3;
    const ux = pos[b]! - pos[a]!, uy = pos[b + 1]! - pos[a + 1]!, uz = pos[b + 2]! - pos[a + 2]!;
    const vx = pos[c]! - pos[a]!, vy = pos[c + 1]! - pos[a + 1]!, vz = pos[c + 2]! - pos[a + 2]!;
    const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    for (const k of [a, b, c]) { nor[k] = nor[k]! + nx; nor[k + 1] = nor[k + 1]! + ny; nor[k + 2] = nor[k + 2]! + nz; }
  }
  return unit3(nor);
}
function unit3(v: Float32Array): Float32Array {
  for (let i = 0; i < v.length; i += 3) {
    const l = sqrt(v[i]! * v[i]! + v[i + 1]! * v[i + 1]! + v[i + 2]! * v[i + 2]!);
    if (l > 0) { v[i] = v[i]! / l; v[i + 1] = v[i + 1]! / l; v[i + 2] = v[i + 2]! / l; }
  }
  return v;
}

/** Closest point on triangle abc to p (Ericson): barycentric weights [u, v, w] of a, b, c. */
function closestBary(px: number, py: number, pz: number, P: Float32Array, a: number, b: number, c: number, out: number[]): void {
  const ax = P[a]!, ay = P[a + 1]!, az = P[a + 2]!;
  const abx = P[b]! - ax, aby = P[b + 1]! - ay, abz = P[b + 2]! - az;
  const acx = P[c]! - ax, acy = P[c + 1]! - ay, acz = P[c + 2]! - az;
  const apx = px - ax, apy = py - ay, apz = pz - az;
  const d1 = abx * apx + aby * apy + abz * apz, d2 = acx * apx + acy * apy + acz * apz;
  if (d1 <= 0 && d2 <= 0) { out[0] = 1; out[1] = 0; out[2] = 0; return; }
  const bpx = px - P[b]!, bpy = py - P[b + 1]!, bpz = pz - P[b + 2]!;
  const d3 = abx * bpx + aby * bpy + abz * bpz, d4 = acx * bpx + acy * bpy + acz * bpz;
  if (d3 >= 0 && d4 <= d3) { out[0] = 0; out[1] = 1; out[2] = 0; return; }
  const vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) { const v = d1 / (d1 - d3); out[0] = 1 - v; out[1] = v; out[2] = 0; return; }
  const cpx = px - P[c]!, cpy = py - P[c + 1]!, cpz = pz - P[c + 2]!;
  const d5 = abx * cpx + aby * cpy + abz * cpz, d6 = acx * cpx + acy * cpy + acz * cpz;
  if (d6 >= 0 && d5 <= d6) { out[0] = 0; out[1] = 0; out[2] = 1; return; }
  const vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) { const w = d2 / (d2 - d6); out[0] = 1 - w; out[1] = 0; out[2] = w; return; }
  const va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const w = (d4 - d3) / (d4 - d3 + (d5 - d6)); out[0] = 0; out[1] = 1 - w; out[2] = w; return; }
  const den = 1 / (va + vb + vc), v = vb * den, w = vc * den;
  out[0] = 1 - v - w; out[1] = v; out[2] = w;
}

interface Hit { s: number; t: number; u: number; v: number; w: number; d: number }

/** Triangles of several meshes in a uniform grid: closest points and short rays. */
class TriGrid {
  private readonly cells = new Map<number, number[]>();
  private readonly stamp: Uint32Array[];
  private readonly aabb: Float32Array[];
  private tick = 0;
  private readonly bc: [number, number, number] = [0, 0, 0];
  private readonly rayStamp: Uint32Array;
  private readonly rayT: Uint32Array;
  private readonly rayU: Float64Array;
  private readonly rayV: Float64Array;
  private readonly rayW: Float64Array;
  private readonly rayD: Float64Array;
  private rayTick = 0;
  readonly meshes: readonly Mesh[];
  readonly cell: number;
  readonly invCell: number;
  constructor(meshes: readonly Mesh[], cell: number, include?: (mi: number) => boolean) {
    this.meshes = meshes; this.cell = cell; this.invCell = 1 / cell;
    const nm = meshes.length;
    this.stamp = new Array(nm);
    this.aabb = new Array(nm);
    this.rayStamp = new Uint32Array(nm);
    this.rayT = new Uint32Array(nm);
    this.rayU = new Float64Array(nm);
    this.rayV = new Float64Array(nm);
    this.rayW = new Float64Array(nm);
    this.rayD = new Float64Array(nm);
    const inv = this.invCell;
    for (let mi = 0; mi < nm; mi += 1) {
      const m = meshes[mi]!;
      const nt = m.idx.length / 3;
      this.stamp[mi] = new Uint32Array(nt);
      if (include && !include(mi)) { this.aabb[mi] = new Float32Array(0); continue; }
      const box = new Float32Array(nt * 6);
      this.aabb[mi] = box;
      const P = m.pos, I = m.idx;
      for (let t = 0; t < nt; t += 1) {
        const a = I[t * 3]! * 3, b = I[t * 3 + 1]! * 3, c = I[t * 3 + 2]! * 3;
        const ax = P[a]!, ay = P[a + 1]!, az = P[a + 2]!;
        const bx = P[b]!, by = P[b + 1]!, bz = P[b + 2]!;
        const cx = P[c]!, cy = P[c + 1]!, cz = P[c + 2]!;
        const lo0 = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx);
        const hi0 = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx);
        const lo1 = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy);
        const hi1 = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);
        const lo2 = az < bz ? (az < cz ? az : cz) : (bz < cz ? bz : cz);
        const hi2 = az > bz ? (az > cz ? az : cz) : (bz > cz ? bz : cz);
        const bo = t * 6;
        box[bo] = lo0; box[bo + 1] = lo1; box[bo + 2] = lo2;
        box[bo + 3] = hi0; box[bo + 4] = hi1; box[bo + 5] = hi2;
        const x0 = this.c(lo0 * inv), x1 = this.c(hi0 * inv);
        const y0 = this.c(lo1 * inv), y1 = this.c(hi1 * inv);
        const z0 = this.c(lo2 * inv), z1 = this.c(hi2 * inv);
        // 51-bit safe integer key (3 x 17-bit signed coords in [-65536, 65535], max 2^51 - 1 < MAX_SAFE_INTEGER)
        for (let x = x0; x <= x1; x += 1) {
          const kx = (x + 65536) * 131072;
          for (let y = y0; y <= y1; y += 1) {
            const kxy = (kx + (y + 65536)) * 131072;
            for (let z = z0; z <= z1; z += 1) {
              const key = kxy + (z + 65536);
              let list = this.cells.get(key);
              if (!list) { list = []; this.cells.set(key, list); }
              list.push(mi, t);
            }
          }
        }
      }
    }
  }
  private c(scaled: number): number {
    const v = Math.floor(scaled);
    return v < -65536 ? -65536 : v > 65535 ? 65535 : v;
  }
  /** The closest point within r of (px, py, pz) on the meshes `accept` allows (ties: the earlier mesh, then triangle). */
  closest(p: readonly number[], r: number, accept: (mi: number) => boolean): Hit | null {
    const px = p[0]!, py = p[1]!, pz = p[2]!;
    const inv = this.invCell;
    const x0 = this.c((px - r) * inv), x1 = this.c((px + r) * inv);
    const y0 = this.c((py - r) * inv), y1 = this.c((py + r) * inv);
    const z0 = this.c((pz - r) * inv), z1 = this.c((pz + r) * inv);
    this.tick += 1;
    if (this.tick === 0xffffffff) { for (const s of this.stamp) s.fill(0); this.tick = 1; }
    const tick = this.tick, bc = this.bc, cells = this.cells, stamps = this.stamp, aabbs = this.aabb, meshes = this.meshes;
    let bestD = r * r, bestS = -1, bestT = 0, bestU = 0, bestV = 0, bestW = 0;
    for (let x = x0; x <= x1; x += 1) {
      const kx = (x + 65536) * 131072;
      for (let y = y0; y <= y1; y += 1) {
        const kxy = (kx + (y + 65536)) * 131072;
        for (let z = z0; z <= z1; z += 1) {
          const list = cells.get(kxy + (z + 65536));
          if (!list) continue;
          for (let i = 0, len = list.length; i < len; i += 2) {
            const mi = list[i]!, t = list[i + 1]!;
            const st = stamps[mi]!;
            if (st[t] === tick) continue;
            st[t] = tick;
            if (!accept(mi)) continue;
            const box = aabbs[mi]!, bo = t * 6;
            const dx = px < box[bo]! ? box[bo]! - px : px > box[bo + 3]! ? px - box[bo + 3]! : 0;
            const dy = py < box[bo + 1]! ? box[bo + 1]! - py : py > box[bo + 4]! ? py - box[bo + 4]! : 0;
            const dz = pz < box[bo + 2]! ? box[bo + 2]! - pz : pz > box[bo + 5]! ? pz - box[bo + 5]! : 0;
            if (dx * dx + dy * dy + dz * dz > bestD) continue;
            const m = meshes[mi]!, P = m.pos, I = m.idx;
            const a = I[t * 3]! * 3, b = I[t * 3 + 1]! * 3, c = I[t * 3 + 2]! * 3;
            closestBary(px, py, pz, P, a, b, c, bc);
            const u = bc[0], v = bc[1], w = bc[2];
            const qx = u * P[a]! + v * P[b]! + w * P[c]!;
            const qy = u * P[a + 1]! + v * P[b + 1]! + w * P[c + 1]!;
            const qz = u * P[a + 2]! + v * P[b + 2]! + w * P[c + 2]!;
            const d = (px - qx) * (px - qx) + (py - qy) * (py - qy) + (pz - qz) * (pz - qz);
            if (d > bestD) continue;
            if (bestS < 0 || d < bestD || (d === bestD && (mi < bestS || (mi === bestS && t < bestT)))) {
              bestS = mi; bestT = t; bestU = u; bestV = v; bestW = w; bestD = d;
            }
          }
        }
      }
    }
    return bestS < 0 ? null : { s: bestS, t: bestT, u: bestU, v: bestV, w: bestW, d: bestD };
  }
  /** Every triangle the segment p .. p + dir * len crosses (either face), nearest first per mesh: f(hit). */
  ray(p: readonly number[], dir: readonly number[], len: number, accept: (mi: number) => boolean, f: (h: Hit) => void): void {
    const px = p[0]!, py = p[1]!, pz = p[2]!;
    const dx = dir[0]!, dy = dir[1]!, dz = dir[2]!;
    const ex = px + dx * len, ey = py + dy * len, ez = pz + dz * len;
    const lx = px < ex ? px : ex, hx = px > ex ? px : ex;
    const ly = py < ey ? py : ey, hy = py > ey ? py : ey;
    const lz = pz < ez ? pz : ez, hz = pz > ez ? pz : ez;
    const inv = this.invCell;
    const x0 = this.c(lx * inv), x1 = this.c(hx * inv);
    const y0 = this.c(ly * inv), y1 = this.c(hy * inv);
    const z0 = this.c(lz * inv), z1 = this.c(hz * inv);
    this.tick += 1;
    if (this.tick === 0xffffffff) { for (const s of this.stamp) s.fill(0); this.tick = 1; }
    this.rayTick += 1;
    if (this.rayTick === 0xffffffff) { this.rayStamp.fill(0); this.rayTick = 1; }
    const tick = this.tick, rtick = this.rayTick;
    const cells = this.cells, stamps = this.stamp, aabbs = this.aabb, meshes = this.meshes;
    const rStamp = this.rayStamp, rT = this.rayT, rU = this.rayU, rV = this.rayV, rW = this.rayW, rD = this.rayD;
    let hits = 0;
    for (let x = x0; x <= x1; x += 1) {
      const kx = (x + 65536) * 131072;
      for (let y = y0; y <= y1; y += 1) {
        const kxy = (kx + (y + 65536)) * 131072;
        for (let z = z0; z <= z1; z += 1) {
          const list = cells.get(kxy + (z + 65536));
          if (!list) continue;
          for (let i = 0, llen = list.length; i < llen; i += 2) {
            const mi = list[i]!, t = list[i + 1]!;
            const st = stamps[mi]!;
            if (st[t] === tick) continue;
            st[t] = tick;
            if (!accept(mi)) continue;
            const box = aabbs[mi]!, bo = t * 6;
            if (box[bo + 3]! < lx || box[bo]! > hx || box[bo + 4]! < ly || box[bo + 1]! > hy || box[bo + 5]! < lz || box[bo + 2]! > hz) continue;
            const m = meshes[mi]!, P = m.pos, I = m.idx;
            const a = I[t * 3]! * 3, b = I[t * 3 + 1]! * 3, c = I[t * 3 + 2]! * 3;
            // Moller-Trumbore
            const e1x = P[b]! - P[a]!, e1y = P[b + 1]! - P[a + 1]!, e1z = P[b + 2]! - P[a + 2]!;
            const e2x = P[c]! - P[a]!, e2y = P[c + 1]! - P[a + 1]!, e2z = P[c + 2]! - P[a + 2]!;
            const hx2 = dy * e2z - dz * e2y, hy2 = dz * e2x - dx * e2z, hz2 = dx * e2y - dy * e2x;
            const det = e1x * hx2 + e1y * hy2 + e1z * hz2;
            if (det > -1e-14 && det < 1e-14) continue;
            const invDet = 1 / det, sx = px - P[a]!, sy = py - P[a + 1]!, sz = pz - P[a + 2]!;
            const u = (sx * hx2 + sy * hy2 + sz * hz2) * invDet;
            if (u < 0 || u > 1) continue;
            const qx = sy * e1z - sz * e1y, qy = sz * e1x - sx * e1z, qz = sx * e1y - sy * e1x;
            const v = (dx * qx + dy * qy + dz * qz) * invDet;
            if (v < 0 || u + v > 1) continue;
            const d = (e2x * qx + e2y * qy + e2z * qz) * invDet;
            if (d < 0 || d > len) continue;
            if (rStamp[mi] !== rtick || d < rD[mi]! || (d === rD[mi]! && t < rT[mi]!)) {
              if (rStamp[mi] !== rtick) { rStamp[mi] = rtick; hits += 1; }
              rT[mi] = t; rU[mi] = 1 - u - v; rV[mi] = u; rW[mi] = v; rD[mi] = d;
            }
          }
        }
      }
    }
    if (hits === 0) return;
    for (let mi = 0, nm = meshes.length; mi < nm; mi += 1) {
      if (rStamp[mi] === rtick) f({ s: mi, t: rT[mi]!, u: rU[mi]!, v: rV[mi]!, w: rW[mi]!, d: rD[mi]! });
    }
  }
}

// ---------------------------------------------------------------- the fit

/** Small allocation-free bone weight accumulator: merges weights by bone id and writes top 4 (ties: lower bone id). */
class BoneAcc {
  private bones = new Int32Array(32);
  private weights = new Float64Array(32);
  private len = 0;
  clear(): void { this.len = 0; }
  add(bone: number, wt: number): void {
    if (!(wt > 0)) return;
    const B = this.bones, W = this.weights, n = this.len;
    for (let i = 0; i < n; i += 1) {
      if (B[i] === bone) { W[i] = W[i]! + wt; return; }
    }
    if (n === B.length) {
      const nb = new Int32Array(n * 2), nw = new Float64Array(n * 2);
      nb.set(B); nw.set(W); this.bones = nb; this.weights = nw;
    }
    this.bones[n] = bone; this.weights[n] = wt; this.len = n + 1;
  }
  writeTop4(outB: Uint16Array, outW: Float32Array, offset: number): void {
    const n = this.len, B = this.bones, W = this.weights;
    let b0 = 0, b1 = 0, b2 = 0, b3 = 0;
    let w0 = -1, w1 = -1, w2 = -1, w3 = -1;
    for (let i = 0; i < n; i += 1) {
      const bi = B[i]!, wi = W[i]!;
      if (wi > w0 || (wi === w0 && bi < b0)) {
        b3 = b2; w3 = w2; b2 = b1; w2 = w1; b1 = b0; w1 = w0; b0 = bi; w0 = wi;
      } else if (wi > w1 || (wi === w1 && bi < b1)) {
        b3 = b2; w3 = w2; b2 = b1; w2 = w1; b1 = bi; w1 = wi;
      } else if (wi > w2 || (wi === w2 && bi < b2)) {
        b3 = b2; w3 = w2; b2 = bi; w2 = wi;
      } else if (wi > w3 || (wi === w3 && bi < b3)) {
        b3 = bi; w3 = wi;
      }
    }
    const s0 = w0 > 0 ? w0 : 0, s1 = w1 > 0 ? w1 : 0, s2 = w2 > 0 ? w2 : 0, s3 = w3 > 0 ? w3 : 0;
    const sum = s0 + s1 + s2 + s3 || 1;
    outB[offset] = s0 > 0 ? b0 : 0; outW[offset] = s0 / sum;
    outB[offset + 1] = s1 > 0 ? b1 : 0; outW[offset + 1] = s1 / sum;
    outB[offset + 2] = s2 > 0 ? b2 : 0; outW[offset + 2] = s2 / sum;
    outB[offset + 3] = s3 > 0 ? b3 : 0; outW[offset + 3] = s3 / sum;
  }
}

/** Laplacian passes over 4-bone skin weights (each vertex half its own, half its neighbours' mean; top 4, renormalised). */
function smoothSkin(idx: Uint32Array, bones: Uint16Array, weights: Float32Array, passes: number): void {
  if (!passes) return;
  const n = weights.length / 4, nb: number[][] = Array.from({ length: n }, () => []);
  for (let t = 0; t < idx.length; t += 3) for (let k = 0; k < 3; k += 1) {
    const a = idx[t + k]!, b = idx[t + ((k + 1) % 3)]!;
    if (!nb[a]!.includes(b)) nb[a]!.push(b);
    if (!nb[b]!.includes(a)) nb[b]!.push(a);
  }
  const acc = new BoneAcc();
  for (let p = 0; p < passes; p += 1) {
    const B = bones.slice(), W = weights.slice();
    for (let i = 0; i < n; i += 1) {
      const list = nb[i]!;
      const deg = list.length;
      if (!deg) continue;
      acc.clear();
      const io = i * 4;
      for (let j = 0; j < 4; j += 1) { const wt = W[io + j]! * 0.5; if (wt > 0) acc.add(B[io + j]!, wt); }
      const f = 0.5 / deg;
      for (let m = 0; m < deg; m += 1) {
        const vo = list[m]! * 4;
        for (let j = 0; j < 4; j += 1) { const wt = W[vo + j]! * f; if (wt > 0) acc.add(B[vo + j]!, wt); }
      }
      acc.writeTop4(bones, weights, io);
    }
  }
}

function floats(a: Num, n: number, what: string): Float32Array {
  if (a.length !== n) throw new RangeError(`${what}: expected ${n} numbers, got ${a.length}.`);
  const out = Float32Array.from(a as ArrayLike<number>);
  for (const v of out) if (!Number.isFinite(v)) throw new RangeError(`${what}: numbers must be finite.`);
  return out;
}
function index(a: Num, verts: number, what: string): Uint32Array {
  if (a.length % 3 !== 0) throw new RangeError(`${what}: a triangle index is a multiple of 3 long.`);
  const out = Uint32Array.from(a as ArrayLike<number>);
  for (const i of out) if (i >= verts) throw new RangeError(`${what}: index ${i} is past the ${verts} vertices.`);
  return out;
}

interface Work {
  id: string; layer: string; order: number; opaque: boolean; gap: number; push: boolean; transfer: boolean;
  pos: Float32Array; nor: Float32Array; idx: Uint32Array; bones: Uint16Array | null; weights: Float32Array | null;
  pushed: number; maxPush: number;
}

function surfaceOf(s: LayerSurface, what: string): { pos: Float32Array; nor: Float32Array; idx: Uint32Array; bones: Uint16Array | null; weights: Float32Array | null } {
  if (s.positions.length % 3 !== 0) throw new RangeError(`${what}: positions are xyz triples.`);
  const n = s.positions.length / 3;
  const pos = floats(s.positions, n * 3, `${what} positions`);
  const idx = index(s.indices, n, `${what} indices`);
  const nor = s.normals ? unit3(floats(s.normals, n * 3, `${what} normals`)) : normalsOf(pos, idx);
  if ((s.bones === undefined) !== (s.weights === undefined)) throw new RangeError(`${what}: bones and weights come together.`);
  let bones: Uint16Array | null = null, weights: Float32Array | null = null;
  if (s.bones && s.weights) {
    if (s.bones.length !== n * 4) throw new RangeError(`${what} bones: 4 per vertex.`);
    bones = Uint16Array.from(s.bones as ArrayLike<number>);
    weights = floats(s.weights, n * 4, `${what} weights`);
  }
  return { pos, nor, idx, bones, weights };
}

const FIT_CACHE_MAX = 8;
const fitCache = new Map<string, LayerFit>();

function hashArrayInto(h: [number, number], a: ArrayLike<number> | undefined): void {
  if (!a) { h[0] = Math.imul(h[0] ^ 0x55, 0x01000193) >>> 0; return; }
  const len = a.length;
  h[0] = Math.imul(h[0] ^ len, 0x01000193) >>> 0;
  h[1] = Math.imul(h[1] ^ len, 0x5bd1e995) >>> 0;
  if (ArrayBuffer.isView(a)) {
    const u32 = new Uint32Array(a.buffer, a.byteOffset, a.byteLength >> 2);
    let h1 = h[0], h2 = h[1];
    for (let i = 0, n = u32.length; i < n; i += 1) {
      const v = u32[i]!;
      h1 = Math.imul(h1 ^ v, 0x01000193) >>> 0;
      h2 = Math.imul(h2 ^ (v >>> 16) ^ (v << 16), 0x5bd1e995) >>> 0;
    }
    const rem = new Uint8Array(a.buffer, a.byteOffset + (u32.length << 2), a.byteLength & 3);
    for (let i = 0; i < rem.length; i += 1) h1 = Math.imul(h1 ^ rem[i]!, 0x01000193) >>> 0;
    h[0] = h1; h[1] = h2;
    return;
  }
  const f = new Float64Array(1), u = new Uint32Array(f.buffer);
  let h1 = h[0], h2 = h[1];
  for (let i = 0; i < len; i += 1) {
    f[0] = a[i]!;
    h1 = Math.imul(h1 ^ u[0]!, 0x01000193) >>> 0;
    h2 = Math.imul(h2 ^ u[1]!, 0x5bd1e995) >>> 0;
  }
  h[0] = h1; h[1] = h2;
}

function hashStrInto(h: [number, number], s: string): void {
  let h1 = h[0], h2 = h[1];
  for (let i = 0; i < s.length; i += 1) {
    const c = s.charCodeAt(i);
    h1 = Math.imul(h1 ^ c, 0x01000193) >>> 0;
    h2 = Math.imul(h2 ^ (c + i), 0x5bd1e995) >>> 0;
  }
  h[0] = h1; h[1] = h2;
}

function fitCacheKey(work: readonly Work[], stack: LayerStack, conform: boolean, smoothPasses: number, reach: number, coverLen: number, facing: number, margin: number, epsilon: number): string {
  const h: [number, number] = [0x811c9dc5, 0x9e3779b9];
  hashStrInto(h, stack.names.join("|"));
  hashArrayInto(h, [conform ? 1 : 0, smoothPasses, reach, coverLen, facing, margin, epsilon]);
  for (const w of work) {
    hashStrInto(h, `${w.id}:${w.layer}:${w.order}:${w.opaque ? 1 : 0}:${w.gap}:${w.push ? 1 : 0}:${w.transfer ? 1 : 0}`);
    hashArrayInto(h, w.pos);
    hashArrayInto(h, w.nor);
    hashArrayInto(h, w.idx);
    hashArrayInto(h, w.bones ?? undefined);
    hashArrayInto(h, w.weights ?? undefined);
  }
  return `${h[0].toString(36)}-${h[1].toString(36)}-${work.length}`;
}

function cloneLayerFit(fit: LayerFit): LayerFit {
  return {
    stack: fit.stack,
    margin: fit.margin,
    surfaces: fit.surfaces.map((s) => ({
      ...s,
      positions: s.positions.slice(),
      normals: s.normals.slice(),
      bones: s.bones ? s.bones.slice() : null,
      weights: s.weights ? s.weights.slice() : null,
      indices: s.indices.slice(),
      triangles: s.triangles.slice(),
      hidden: s.hidden.slice(),
      cover: {
        by: s.cover.by.slice(),
        surface: s.cover.surface.slice(),
        tri: s.cover.tri.slice(),
        bary: s.cover.bary.slice(),
        side: s.cover.side.slice(),
      },
    })),
  };
}

/**
 * Fit pieces over a body, layer by layer (stable: pieces on one layer keep their given order and don't push each
 * other). Returns the body and every piece with their pushed positions, transferred skins, drawn triangles and
 * cover records. Throws RangeError for an unknown layer, a malformed surface, or a vertex that must take a skin
 * and finds no skinned surface within 8 x reach.
 */
export function fitLayers(body: LayerSurface, pieces: readonly GarmentPiece[], options: LayerFitOptions = {}): LayerFit {
  const steps = fitLayersSteps(body, pieces, options);
  for (;;) { const r = steps.next(); if (r.done) return r.value; }
}

/** A clock for a steps generator's loops: true about every `ms` of work (read every `every` calls). */
function stepDue(ms = 3, every = 32): () => boolean {
  const now = (): number => (typeof performance !== "undefined" ? performance.now() : Date.now());
  let n = 0, last = now();
  return () => { if (++n < every) return false; n = 0; const t = now(); if (t - last < ms) return false; last = t; return true; };
}

/**
 * fitLayers as steps: the same fit, yielding about every 3 ms of work so a caller can spread it over frames
 * (run it with lit's runSliced; fitLayers runs it to the end at once).
 */
export function* fitLayersSteps(body: LayerSurface, pieces: readonly GarmentPiece[], options: LayerFitOptions = {}): Generator<string, LayerFit, void> {
  const due = stepDue();
  const stack = options.stack ?? DEFAULT_STACK;
  const conform = options.conform ?? true, smoothPasses = options.smooth ?? 2;
  if (!Number.isInteger(smoothPasses) || smoothPasses < 0 || smoothPasses > 16) throw new RangeError("smooth is a whole number of passes, 0..16.");
  const reach = options.reach ?? 0.05, coverLen = options.cover ?? 0.03, facing = options.facing ?? 0.25, margin = options.margin ?? 1, epsilon = options.epsilon ?? LAYER_EPSILON;
  for (const [k, v] of [["reach", reach], ["cover", coverLen], ["epsilon", epsilon]] as const) if (!(v > 0) || !Number.isFinite(v)) throw new RangeError(`${k} must be a positive number.`);
  if (!Number.isInteger(margin) || margin < 0 || margin > 8) throw new RangeError("margin is a whole number of rings, 0..8.");
  if (pieces.length > MAX_PIECES) throw new RangeError(`At most ${MAX_PIECES} pieces in one fit.`);
  const ids = new Set<string>(["body"]);
  const b = surfaceOf(body, "body");
  const work: Work[] = [{ id: "body", layer: stack.names[0]!, order: 0, opaque: true, gap: 0, push: false, transfer: false, ...b, pushed: 0, maxPush: 0 }];
  for (const p of pieces) {
    if (typeof p.id !== "string" || p.id.length === 0 || ids.has(p.id)) throw new RangeError(`Piece id ${JSON.stringify(p.id)}: nonempty and unique ("body" is the body).`);
    ids.add(p.id);
    const order = layerOrder(stack, p.layer);
    if (order === 0) throw new RangeError(`Piece ${p.id}: "${p.layer}" is the body's own layer; wear it on a layer above.`);
    const gap = p.gap ?? layerGap(p.layer);
    if (!(gap >= 0) || !Number.isFinite(gap)) throw new RangeError(`Piece ${p.id}: gap must be >= 0.`);
    const s = surfaceOf(p, `piece ${p.id}`);
    const transfer = (p.skin ?? "transfer") === "transfer";
    if (!transfer && !s.bones) throw new RangeError(`Piece ${p.id}: skin "keep" needs its own bones and weights.`);
    work.push({ id: p.id, layer: p.layer, order, opaque: p.opaque ?? true, gap, push: p.push ?? true, transfer, ...s, pushed: 0, maxPush: 0 });
  }
  const cacheKey = fitCacheKey(work, stack, conform, smoothPasses, reach, coverLen, facing, margin, epsilon);
  const cached = fitCache.get(cacheKey);
  if (cached) {
    fitCache.delete(cacheKey);
    fitCache.set(cacheKey, cached);
    return cloneLayerFit(cached);
  }
  const meshes = (): Mesh[] => work.map((w, s) => ({ pos: w.pos, idx: w.idx, nor: w.nor, s }));

  // ---- 2. ordered push-out and skin transfer, lowest layer first
  const levels = [...new Set(work.slice(1).map((w) => w.order))].sort((x, y) => x - y);
  const pt: [number, number, number] = [0, 0, 0];
  const dv: [number, number, number] = [0, 0, 0];
  const acc = new BoneAcc();
  for (const level of levels) {
    const below = (mi: number): boolean => work[mi]!.order < level;
    yield "fit layers";
    const grid = new TriGrid(meshes(), reach, below);
    yield "fit layers";
    const skinned = (mi: number): boolean => below(mi) && work[mi]!.weights !== null;
    const anySkin = work.some((w, mi) => skinned(mi));
    for (const w of work) {
      if (w.order !== level) continue;
      const n = w.pos.length / 3;
      if (w.push) for (let i = 0; i < n; i += 1) {
        if (due()) yield "fit layers";
        const i3 = i * 3;
        const ox = w.pos[i3]!, oy = w.pos[i3 + 1]!, oz = w.pos[i3 + 2]!;
        for (let it = 0; it < 2; it += 1) {
          pt[0] = w.pos[i3]!; pt[1] = w.pos[i3 + 1]!; pt[2] = w.pos[i3 + 2]!;
          const h = grid.closest(pt, reach, below);
          if (!h) break;
          const m = work[h.s]!, a = m.idx[h.t * 3]! * 3, bb = m.idx[h.t * 3 + 1]! * 3, c = m.idx[h.t * 3 + 2]! * 3;
          let nx = h.u * m.nor[a]! + h.v * m.nor[bb]! + h.w * m.nor[c]!, ny = h.u * m.nor[a + 1]! + h.v * m.nor[bb + 1]! + h.w * m.nor[c + 1]!, nz = h.u * m.nor[a + 2]! + h.v * m.nor[bb + 2]! + h.w * m.nor[c + 2]!;
          const l = sqrt(nx * nx + ny * ny + nz * nz);
          if (!(l > 0)) break;
          nx /= l; ny /= l; nz /= l;
          if (w.nor[i3]! * nx + w.nor[i3 + 1]! * ny + w.nor[i3 + 2]! * nz < facing) break;
          const qx = h.u * m.pos[a]! + h.v * m.pos[bb]! + h.w * m.pos[c]!, qy = h.u * m.pos[a + 1]! + h.v * m.pos[bb + 1]! + h.w * m.pos[c + 1]!, qz = h.u * m.pos[a + 2]! + h.v * m.pos[bb + 2]! + h.w * m.pos[c + 2]!;
          const need = w.gap - ((pt[0] - qx) * nx + (pt[1] - qy) * ny + (pt[2] - qz) * nz);
          if (!(need > 1e-7)) break;
          w.pos[i3] = pt[0] + nx * need; w.pos[i3 + 1] = pt[1] + ny * need; w.pos[i3 + 2] = pt[2] + nz * need;
        }
        const dx = w.pos[i3]! - ox, dy = w.pos[i3 + 1]! - oy, dz = w.pos[i3 + 2]! - oz;
        const moved = sqrt(dx * dx + dy * dy + dz * dz);
        if (moved > 0) { w.pushed += 1; w.maxPush = Math.max(w.maxPush, moved); }
      }
      if (!w.transfer || !anySkin) continue;
      const bones = new Uint16Array(n * 4), weights = new Float32Array(n * 4);
      for (let i = 0; i < n; i += 1) {
        if (due()) yield "fit layers";
        pt[0] = w.pos[i * 3]!; pt[1] = w.pos[i * 3 + 1]!; pt[2] = w.pos[i * 3 + 2]!;
        let h: Hit | null = null;
        for (let r = reach; !h && r <= reach * 8; r *= 2) h = grid.closest(pt, r, skinned);
        if (!h) {
          if (w.bones && w.weights) { bones.set(w.bones.subarray(i * 4, i * 4 + 4), i * 4); weights.set(w.weights.subarray(i * 4, i * 4 + 4), i * 4); continue; }
          throw new RangeError(`Piece ${w.id}: vertex ${i} has no skinned surface below it within ${reach * 8} m to take its weights from.`);
        }
        const m = work[h.s]!, v0 = m.idx[h.t * 3]! * 4, v1 = m.idx[h.t * 3 + 1]! * 4, v2 = m.idx[h.t * 3 + 2]! * 4;
        const mW = m.weights!, mB = m.bones!;
        acc.clear();
        for (let j = 0; j < 4; j += 1) {
          const wt0 = mW[v0 + j]! * h.u; if (wt0 > 0) acc.add(mB[v0 + j]!, wt0);
          const wt1 = mW[v1 + j]! * h.v; if (wt1 > 0) acc.add(mB[v1 + j]!, wt1);
          const wt2 = mW[v2 + j]! * h.w; if (wt2 > 0) acc.add(mB[v2 + j]!, wt2);
        }
        acc.writeTop4(bones, weights, i * 4);
      }
      yield "fit layers";
      smoothSkin(w.idx, bones, weights, smoothPasses);
      yield "fit layers";
      w.bones = bones; w.weights = weights;
    }
  }

  // ---- 1. what covers what: from each vertex out along its normal, the first triangle of each higher layer
  const minOrder = work.reduce((lo, w) => Math.min(lo, w.order), Infinity);
  yield "fit layers";
  const grid = new TriGrid(meshes(), coverLen, (mi) => work[mi]!.order > minOrder);
  yield "fit layers";
  const coverOf = function* (w: Work, si: number) {
    const n = w.pos.length / 3;
    const by = new Uint32Array(n), surface = new Int16Array(n).fill(-1), tri = new Uint32Array(n), bary = new Float32Array(n * 3), side = new Int8Array(n);
    const opaqueBy = new Uint8Array(n), under: (Hit | null)[] = new Array<Hit | null>(n).fill(null);
    const hasHigher = work.some((o, mi) => mi !== si && o.order > w.order);
    if (!hasHigher) return { by, surface, tri, bary, side, opaqueBy, under, conformed: 0 };
    const higher = (mi: number): boolean => mi !== si && work[mi]!.order > w.order;
    for (let i = 0; i < n; i += 1) {
      if (due()) yield "fit layers";
      const i3 = i * 3;
      pt[0] = w.pos[i3]!; pt[1] = w.pos[i3 + 1]!; pt[2] = w.pos[i3 + 2]!;
      dv[0] = w.nor[i3]!; dv[1] = w.nor[i3 + 1]!; dv[2] = w.nor[i3 + 2]!;
      let nearest: Hit | null = null, opaque: Hit | null = null;
      grid.ray(pt, dv, coverLen, higher, (h) => {
        by[i] = by[i]! | (1 << h.s);
        if (!nearest || h.d < nearest.d) nearest = h;
        if (work[h.s]!.opaque) { opaqueBy[i] = 1; if (!opaque || h.d < opaque.d) opaque = h; }
      });
      under[i] = opaque;
      const h = nearest as Hit | null;
      if (!h) continue;
      const m = work[h.s]!, a = m.idx[h.t * 3]! * 3, bb = m.idx[h.t * 3 + 1]! * 3, c = m.idx[h.t * 3 + 2]! * 3;
      surface[i] = h.s; tri[i] = h.t; bary[i3] = h.u; bary[i3 + 1] = h.v; bary[i3 + 2] = h.w;
      const e1x = m.pos[bb]! - m.pos[a]!, e1y = m.pos[bb + 1]! - m.pos[a + 1]!, e1z = m.pos[bb + 2]! - m.pos[a + 2]!;
      const e2x = m.pos[c]! - m.pos[a]!, e2y = m.pos[c + 1]! - m.pos[a + 1]!, e2z = m.pos[c + 2]! - m.pos[a + 2]!;
      const fnx = e1y * e2z - e1z * e2y, fny = e1z * e2x - e1x * e2z, fnz = e1x * e2y - e1y * e2x;
      // the vertex is h.d back along d from the hit: its side of the triangle is -sign(d . n)
      side[i] = dv[0] * fnx + dv[1] * fny + dv[2] * fnz > 0 ? -1 : 1;
    }
    return { by, surface, tri, bary, side, opaqueBy, under, conformed: 0 };
  };
  const covers: { by: Uint32Array; surface: Int16Array; tri: Uint32Array; bary: Float32Array; side: Int8Array; opaqueBy: Uint8Array; under: (Hit | null)[]; conformed: number }[] = [];
  for (let si = 0; si < work.length; si += 1) covers.push(yield* coverOf(work[si]!, si));
  // ---- conform: from the top layer down, a covered skinned vertex takes the skin of the opaque piece over it
  if (conform) {
    for (const si of work.map((_, k) => k).sort((x, y) => work[y]!.order - work[x]!.order || x - y)) {
      const w = work[si]!, cv = covers[si]!;
      if (!w.bones || !w.weights) continue;
      for (let i = 0; i < cv.under.length; i += 1) {
        if (due()) yield "fit layers";
        const h = cv.under[i];
        const m = h ? work[h.s]! : null;
        if (!h || !m || !m.bones || !m.weights) continue;
        acc.clear();
        const v0 = m.idx[h.t * 3]! * 4, v1 = m.idx[h.t * 3 + 1]! * 4, v2 = m.idx[h.t * 3 + 2]! * 4;
        const mW = m.weights, mB = m.bones;
        for (let j = 0; j < 4; j += 1) {
          const wt0 = mW[v0 + j]! * h.u; if (wt0 > 0) acc.add(mB[v0 + j]!, wt0);
          const wt1 = mW[v1 + j]! * h.v; if (wt1 > 0) acc.add(mB[v1 + j]!, wt1);
          const wt2 = mW[v2 + j]! * h.w; if (wt2 > 0) acc.add(mB[v2 + j]!, wt2);
        }
        acc.writeTop4(w.bones, w.weights, i * 4);
        cv.conformed += 1;
      }
    }
  }
  const surfaces: FittedSurface[] = work.map((w, si) => {
    const tris = w.idx.length / 3, { by, surface, tri, bary, side, opaqueBy, conformed } = covers[si]!;
    // the mask, eroded `margin` rings back from its edge
    let hide = opaqueBy;
    for (let r = 0; r < margin; r += 1) {
      const next = hide.slice();
      for (let t = 0; t < tris; t += 1) {
        const a = w.idx[t * 3]!, bb = w.idx[t * 3 + 1]!, c = w.idx[t * 3 + 2]!;
        if (!hide[a] || !hide[bb] || !hide[c]) { next[a] = 0; next[bb] = 0; next[c] = 0; }
      }
      hide = next;
    }
    const hidden = new Uint8Array(tris), drawn: number[] = [];
    for (let t = 0; t < tris; t += 1) {
      const a = w.idx[t * 3]!, bb = w.idx[t * 3 + 1]!, c = w.idx[t * 3 + 2]!;
      if (hide[a] && hide[bb] && hide[c]) hidden[t] = 1; else drawn.push(a, bb, c);
    }
    return {
      id: w.id, layer: w.layer, order: w.order, positions: w.pos, normals: w.nor, bones: w.bones, weights: w.weights,
      indices: Uint32Array.from(drawn), triangles: w.idx, hidden, cover: { by, surface, tri, bary, side }, pushed: w.pushed, maxPush: w.maxPush,
      conformed, bias: layerBias(w.order, epsilon), opaque: w.opaque,
    };
  });
  const result: LayerFit = { stack, surfaces, margin };
  if (fitCache.size >= FIT_CACHE_MAX) {
    const oldest = fitCache.keys().next().value;
    if (oldest !== undefined) fitCache.delete(oldest);
  }
  fitCache.set(cacheKey, cloneLayerFit(result));
  return result;
}

/**
 * A surface's drawn triangles when only some pieces are worn (each piece's region mask applies only while it is
 * on). `worn`: piece ids; the body is always on. Same margin as the fit.
 */
export function visibleIndices(fit: LayerFit, surface: number, worn: Iterable<string>): Uint32Array {
  const s = fit.surfaces[surface];
  if (!s) throw new RangeError(`No surface ${surface}.`);
  const on = new Set(worn);
  let bits = 0;
  fit.surfaces.forEach((p, k) => { if (k > 0 && p.opaque && on.has(p.id)) bits |= 1 << k; });
  const n = s.positions.length / 3, idx = s.triangles;
  let hide = new Uint8Array(n);
  for (let i = 0; i < n; i += 1) hide[i] = (s.cover.by[i]! & bits) !== 0 ? 1 : 0;
  for (let r = 0; r < fit.margin; r += 1) {
    const next = hide.slice();
    for (let t = 0; t < idx.length; t += 3) if (!hide[idx[t]!] || !hide[idx[t + 1]!] || !hide[idx[t + 2]!]) { next[idx[t]!] = 0; next[idx[t + 1]!] = 0; next[idx[t + 2]!] = 0; }
    hide = next;
  }
  const out: number[] = [];
  for (let t = 0; t < idx.length; t += 3) if (!(hide[idx[t]!] && hide[idx[t + 1]!] && hide[idx[t + 2]!])) out.push(idx[t]!, idx[t + 1]!, idx[t + 2]!);
  return Uint32Array.from(out);
}
export interface Clearance {
  /** The smallest clearance of any covered vertex under its cover (m; < 0: it has come through). */
  readonly worst: number;
  /** Where: surface and vertex index, and the surface covering it (-1 when nothing is covered). */
  readonly surface: number;
  readonly vertex: number;
  readonly by: number;
  /** Covered vertices checked, and how many came through by more than the tolerance. */
  readonly checked: number;
  readonly violations: number;
}

/** The generalised winding number of a closed triangle mesh about a point (1 inside, 0 outside; overlaps add). */
export function windingNumber(T: Num, Q: Num, px: number, py: number, pz: number): number {
  let sum = 0;
  for (let t = 0; t < T.length; t += 3) {
    const a = T[t]! * 3, b = T[t + 1]! * 3, c = T[t + 2]! * 3;
    const ax = Q[a]! - px, ay = Q[a + 1]! - py, az = Q[a + 2]! - pz, bx = Q[b]! - px, by = Q[b + 1]! - py, bz = Q[b + 2]! - pz, cx = Q[c]! - px, cy = Q[c + 1]! - py, cz = Q[c + 2]! - pz;
    const la = sqrt(ax * ax + ay * ay + az * az), lb = sqrt(bx * bx + by * by + bz * bz), lc = sqrt(cx * cx + cy * cy + cz * cz);
    const det = ax * (by * cz - bz * cy) - ay * (bx * cz - bz * cx) + az * (bx * cy - by * cx);
    const den = la * lb * lc + (ax * bx + ay * by + az * bz) * lc + (bx * cx + by * cy + bz * cz) * la + (cx * ax + cy * ay + cz * az) * lb;
    sum += 2 * datan2(det, den);
  }
  return sum / (4 * Math.PI);
}

/**
 * In any pose: posed[k] is surfaces[k]'s posed positions (null: skip it -- and anything it covers). Every covered
 * vertex is measured against the plane of the triangle it looked up at in bind pose, posed; on the bind side is
 * clearance >= 0, past it is < 0 (a body vertex outside its garment, a lower layer above an upper one).
 */
export function layerClearance(fit: LayerFit, posed: ReadonlyArray<Num | null>, { tolerance = 0, only, closed = false }: { tolerance?: number; only?: (surface: number, vertex: number) => boolean; closed?: boolean } = {}): Clearance {
  let worst = Infinity, ws = -1, wv = -1, wb = -1, checked = 0, violations = 0;
  fit.surfaces.forEach((s, si) => {
    const P = posed[si];
    if (!P) return;
    const n = s.positions.length / 3;
    for (let i = 0; i < n; i += 1) {
      const cs = s.cover.surface[i]!;
      if (cs < 0) continue;
      const Q = posed[cs];
      if (!Q || (only && !only(si, i))) continue;
      const T = fit.surfaces[cs]!.triangles, t = s.cover.tri[i]!;
      const a = T[t * 3]! * 3, b = T[t * 3 + 1]! * 3, cc = T[t * 3 + 2]! * 3;
      const u = s.cover.bary[i * 3]!, v = s.cover.bary[i * 3 + 1]!, w = s.cover.bary[i * 3 + 2]!;
      const qx = u * Q[a]! + v * Q[b]! + w * Q[cc]!, qy = u * Q[a + 1]! + v * Q[b + 1]! + w * Q[cc + 1]!, qz = u * Q[a + 2]! + v * Q[b + 2]! + w * Q[cc + 2]!;
      const e1x = Q[b]! - Q[a]!, e1y = Q[b + 1]! - Q[a + 1]!, e1z = Q[b + 2]! - Q[a + 2]!, e2x = Q[cc]! - Q[a]!, e2y = Q[cc + 1]! - Q[a + 1]!, e2z = Q[cc + 2]! - Q[a + 2]!;
      let nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
      const l = sqrt(nx * nx + ny * ny + nz * nz);
      if (!(l > 0)) continue;
      nx /= l; ny /= l; nz /= l;
      let d = s.cover.side[i]! * ((P[i * 3]! - qx) * nx + (P[i * 3 + 1]! - qy) * ny + (P[i * 3 + 2]! - qz) * nz);
      // (closed covers: past the plane but still inside the posed solid -- where a fold laps over itself -- is not through)
      if (closed && d < -tolerance && windingNumber(T, Q, P[i * 3]!, P[i * 3 + 1]!, P[i * 3 + 2]!) > 0.5) d = 0;
      checked += 1;
      if (d < -tolerance) violations += 1;
      if (d < worst) { worst = d; ws = si; wv = i; wb = cs; }
    }
  });
  return { worst: checked ? worst : 0, surface: ws, vertex: wv, by: wb, checked, violations };
}
