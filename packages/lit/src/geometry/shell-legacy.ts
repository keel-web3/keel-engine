// DEPRECATED: sealSeams and hullBox, kept only until SKYWAY's tunnel stops importing them (it moves to buildSet, shell.ts).
// Remove this file then.
// Watertight interior shells: KEEL's own (not an r180 port).
//
// An interior set (a tunnel, a garage, a corridor) is usually built from separate panels: a floor in strips, walls
// per bay, a bore swept in segments, a side room butted against a tube whose wall a shader cuts open. Panels that
// meet along a line but not at the same vertices (a T-junction) leave sub-pixel cracks when rasterised, and a panel
// that stops short of its neighbour leaves a real gap: either way whatever is behind the set shows through, and at
// night that is a bright sky in a dark room.
//
//   openEdges(geometry)        the edges used by a single triangle (vertices welded by position): the shell's seams
//                              and its real openings. A closed shell has none.
//   sealSeams(geometry)        a skirt behind every open edge: a strip hanging from the edge straight back along its
//                              face's normal, carrying the edge's own attributes. A skirt shares its edge's vertices
//                              exactly, so wherever the neighbouring panel's rasterisation leaves a crack, the skirt
//                              is there, shaded as the panel; from in front it is hidden behind the panels.
//   hullBox(min, max, holes)   an inward-facing closed box with rectangular holes: the backstop behind an interior
//                              set (a sky blocker). Whatever the set leaves open, the eye finds the hull, not the
//                              sky; the holes are the set's real openings (a tunnel's mouth). Its faces point
//                              inward, so with front-face culling it is invisible from outside.

import { Attribute } from "../core/Attribute.ts";
import { Geometry } from "../core/Geometry.ts";

type V3 = [number, number, number];

interface OpenEdge {
  /** vertex indices (of the geometry) of the edge, in its triangle's winding order */
  a: number;
  b: number;
  /** the triangle (index into the triangle list) that owns it */
  tri: number;
}

/** A geometry's triangles as vertex-index triples (indexed or not). */
function triangles(g: Geometry): Uint32Array {
  const pos = g.attributes.position;
  if (!pos) throw new Error("shell: geometry has no position attribute");
  if (g.index) return Uint32Array.from(g.index.array as ArrayLike<number>);
  const n = pos.count - (pos.count % 3), t = new Uint32Array(n);
  for (let i = 0; i < n; i++) t[i] = i;
  return t;
}

/** Weld ids: vertices closer than `weld` share an id (a position grid; neighbour cells are checked, so no seam is missed). */
function weldIds(g: Geometry, weld: number): Int32Array {
  const p = g.attributes.position!.array as ArrayLike<number>, n = g.attributes.position!.count;
  const ids = new Int32Array(n), cell = new Map<string, number[]>(), inv = 1 / weld;
  const key = (x: number, y: number, z: number) => `${x},${y},${z}`;
  let next = 0;
  for (let i = 0; i < n; i++) {
    const x = p[i * 3]!, y = p[i * 3 + 1]!, z = p[i * 3 + 2]!;
    const cx = Math.floor(x * inv), cy = Math.floor(y * inv), cz = Math.floor(z * inv);
    let found = -1;
    for (let dx = -1; dx <= 1 && found < 0; dx++) for (let dy = -1; dy <= 1 && found < 0; dy++) for (let dz = -1; dz <= 1 && found < 0; dz++) {
      const list = cell.get(key(cx + dx, cy + dy, cz + dz));
      if (!list) continue;
      for (const j of list) if (Math.abs(p[j * 3]! - x) <= weld && Math.abs(p[j * 3 + 1]! - y) <= weld && Math.abs(p[j * 3 + 2]! - z) <= weld) { found = ids[j]!; break; }
    }
    ids[i] = found >= 0 ? found : next++;
    const k = key(cx, cy, cz);
    (cell.get(k) ?? cell.set(k, []).get(k)!).push(i);
  }
  return ids;
}

/** Every edge used by exactly one triangle (degenerate triangles ignored), with vertices welded within `weld` metres. */
function openEdges(geometry: Geometry, opts: { weld?: number } = {}): OpenEdge[] {
  const tri = triangles(geometry), ids = weldIds(geometry, opts.weld ?? 1e-4);
  const uses = new Map<string, { n: number; e: OpenEdge }>();
  for (let t = 0; t < tri.length / 3; t++) {
    const v = [tri[t * 3]!, tri[t * 3 + 1]!, tri[t * 3 + 2]!];
    const w = v.map((i) => ids[i]!);
    if (w[0] === w[1] || w[1] === w[2] || w[0] === w[2]) continue;
    for (let k = 0; k < 3; k++) {
      const a = v[k]!, b = v[(k + 1) % 3]!, wa = w[k]!, wb = w[(k + 1) % 3]!;
      const key = wa < wb ? `${wa}:${wb}` : `${wb}:${wa}`;
      const u = uses.get(key);
      if (u) u.n++; else uses.set(key, { n: 1, e: { a, b, tri: t } });
    }
  }
  const out: OpenEdge[] = [];
  for (const u of uses.values()) if (u.n === 1) out.push(u.e);
  return out;
}

export interface SealOptions {
  /** how far the skirt hangs behind the face, metres (default 0.3) */
  depth?: number;
  /** vertices within this distance are one vertex when finding open edges (default 1e-4) */
  weld?: number;
  /** leave an open edge unskirted (e.g. a mouth whose rim is seen from outside) */
  keep?: (a: V3, b: V3) => boolean;
}

/**
 * The geometry with a skirt behind every open edge (see the file's header). Returns a new indexed geometry: the
 * original vertices and triangles unchanged, then two triangles per skirt. Every attribute is carried: a skirt's top
 * vertices copy the edge's vertices, its bottom ones the same values moved `depth` back along the face's normal (its
 * `normal` attribute where it has one, else its winding; the normal is copied unchanged, so the skirt shades as its
 * panel).
 */
/** @deprecated use buildSet (shell.ts): a set built watertight needs no skirts. */
export function sealSeams(geometry: Geometry, opts: SealOptions = {}): Geometry {
  const depth = opts.depth ?? 0.3;
  const edges = openEdges(geometry, opts.weld === undefined ? {} : { weld: opts.weld });
  const tri = triangles(geometry);
  const pos = geometry.attributes.position!.array as ArrayLike<number>;
  const P = (i: number): V3 => [pos[i * 3]!, pos[i * 3 + 1]!, pos[i * 3 + 2]!];
  const n0 = geometry.attributes.position!.count;
  const nrm = geometry.attributes.normal?.itemSize === 3 ? geometry.attributes.normal.array as ArrayLike<number> : null;
  const skirts: { a: number; b: number; off: V3 }[] = [];
  for (const e of edges) {
    const A = P(e.a), B = P(e.b);
    if (opts.keep?.(A, B)) continue;
    // the face's front: the edge's normal attribute where there is one (a double-sided set's winding is often
    // arbitrary, its normals are not), else the triangle's winding
    let n: number[];
    if (nrm) n = [0, 1, 2].map((c) => nrm[e.a * 3 + c]! + nrm[e.b * 3 + c]!);
    else {
      const t3 = [tri[e.tri * 3]!, tri[e.tri * 3 + 1]!, tri[e.tri * 3 + 2]!];
      const C = P(t3.find((i) => i !== e.a && i !== e.b)!);
      const u = [B[0] - A[0], B[1] - A[1], B[2] - A[2]], v = [C[0] - A[0], C[1] - A[1], C[2] - A[2]];
      n = [u[1]! * v[2]! - u[2]! * v[1]!, u[2]! * v[0]! - u[0]! * v[2]!, u[0]! * v[1]! - u[1]! * v[0]!];
    }
    const l = Math.hypot(n[0]!, n[1]!, n[2]!);
    if (!(l > 1e-12)) continue;
    skirts.push({ a: e.a, b: e.b, off: [(-n[0]! / l) * depth, (-n[1]! / l) * depth, (-n[2]! / l) * depth] });
  }
  const out = new Geometry();
  const n1 = n0 + skirts.length * 2;
  for (const [name, attr] of Object.entries(geometry.attributes)) {
    const s = attr.itemSize, src = attr.array as ArrayLike<number>;
    const dst = new (attr.array.constructor as new (n: number) => Float32Array)(n1 * s);
    for (let i = 0; i < n0 * s; i++) dst[i] = src[i]!;
    skirts.forEach((k, j) => {
      const ia = n0 + j * 2, ib = ia + 1;
      for (let c = 0; c < s; c++) { dst[ia * s + c] = src[k.a * s + c]!; dst[ib * s + c] = src[k.b * s + c]!; }
      if (name === "position") for (let c = 0; c < 3; c++) { dst[ia * 3 + c] = dst[ia * 3 + c]! + k.off[c]!; dst[ib * 3 + c] = dst[ib * 3 + c]! + k.off[c]!; }
    });
    out.setAttribute(name, new Attribute(dst, s, attr.normalized));
  }
  const idx: number[] = Array.from(tri);
  skirts.forEach((k, j) => {
    const ia = n0 + j * 2, ib = ia + 1;
    // (one winding: the skirt is seen from either side only through a crack, so cull it with care or draw both sides)
    idx.push(k.a, ib, k.b, k.a, ia, ib);
  });
  out.setIndex(idx);
  return out;
}

/** A face of a hull box: the axis its normal is on, and the side of the box it is on. */
export type HullFace = "-x" | "+x" | "-y" | "+y" | "-z" | "+z";
/** A rectangular hole in a hull face, in world coordinates on the face's two other axes (x/y for a z face, y/z for x, x/z for y). */
export interface HullHole { face: HullFace; min: [number, number]; max: [number, number] }

/**
 * An inward-facing closed box from `min` to `max` (normals point inside; triangles wound counter-clockwise seen from
 * inside), with rectangular holes. Every face is a grid on all the holes' lines, so the cells (and the faces, along the
 * box's edges) meet at shared vertices: the hull is watertight but for its holes (openEdges finds only their rims).
 */
/** @deprecated use buildSet (shell.ts): a set built watertight needs no hull. */
export function hullBox(min: V3, max: V3, holes: HullHole[] = []): Geometry {
  const pos: number[] = [], nor: number[] = [], idx: number[] = [];
  const faces: HullFace[] = ["-x", "+x", "-y", "+y", "-z", "+z"];
  // one set of grid lines per axis, from every hole: a face's border then has the same vertices as its neighbour's
  // (a hole's lines cut the faces beside it too), so no T-junction is left along the box's edges
  const cuts: number[][] = [0, 1, 2].map((a) => {
    const at = holes.flatMap((h) => {
      const ax = h.face[1] === "x" ? 0 : h.face[1] === "y" ? 1 : 2, nat = [0, 1, 2].filter((k) => k !== ax);
      const k = nat.indexOf(a);
      return k < 0 ? [] : [h.min[k]!, h.max[k]!];
    });
    return [...new Set([min[a]!, max[a]!, ...at.filter((x) => x > min[a]! && x < max[a]!)])].sort((p, q) => p - q);
  });
  for (const f of faces) {
    const ax = f[1] === "x" ? 0 : f[1] === "y" ? 1 : 2, pos1 = f[0] === "+";
    // the face's in-plane axes (u, v), ordered so u x v points inward
    const [ua, va] = ax === 0 ? [1, 2] : ax === 1 ? [2, 0] : [0, 1];
    const inward = pos1 ? -1 : 1;
    const flip = inward < 0; // u x v is +axis: flip the winding when inward is -axis
    const mine = holes.filter((h) => h.face === f);
    const lo = (a: number) => min[a]!, hi = (a: number) => max[a]!;
    // hole rectangles in (u, v); a hole's (min, max) are in the face's natural axis order (x<y<z without the normal axis)
    const nat = [0, 1, 2].filter((a) => a !== ax);
    const rect = mine.map((h) => {
      const m: Record<number, [number, number]> = { [nat[0]!]: [h.min[0], h.max[0]], [nat[1]!]: [h.min[1], h.max[1]] };
      return { u: m[ua]!, v: m[va]! };
    });
    const us = cuts[ua]!, vs = cuts[va]!;
    const base = pos.length / 3, row = us.length;
    for (const v of vs) for (const u of us) {
      const p: V3 = [0, 0, 0]; p[ax] = pos1 ? hi(ax) : lo(ax); p[ua] = u; p[va] = v;
      pos.push(...p);
      const n: V3 = [0, 0, 0]; n[ax] = inward; nor.push(...n);
    }
    for (let j = 0; j < vs.length - 1; j++) for (let i = 0; i < us.length - 1; i++) {
      const cu = (us[i]! + us[i + 1]!) / 2, cv = (vs[j]! + vs[j + 1]!) / 2;
      if (rect.some((r) => cu > r.u[0] && cu < r.u[1] && cv > r.v[0] && cv < r.v[1])) continue;
      const a = base + j * row + i, b = a + 1, c = a + row + 1, d = a + row;
      if (flip) idx.push(a, d, c, a, c, b); else idx.push(a, b, c, a, c, d);
    }
  }
  const g = new Geometry();
  g.setAttribute("position", new Attribute(new Float32Array(pos), 3));
  g.setAttribute("normal", new Attribute(new Float32Array(nor), 3));
  g.setIndex(idx);
  return g;
}
