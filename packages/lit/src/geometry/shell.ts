// Interior sets: corridors, rooms and the portals between them, built watertight. KEEL's own (not an r180 port).
//
// A set is air: a tube (a convex profile swept along z), rooms (boxes) and sweeps (a floor-to-ceiling section between
// two walls: ramps, lanes, bores). Each piece is cut into convex cells; the shell is the boundary of their union, seen
// from inside. So a portal's hole is exactly the connecting piece's own section (it cannot be the wrong size), joints
// overlap rather than butt, and after the T-junctions are conformed every edge is shared by two triangles: nothing
// behind the set can show through. The recipe is data: the codec's keel/set/shell (@keel-engine/codec SET_SHELL).
//
//   buildSet(recipe)        one Geometry per group (each piece names the group, i.e. the mesh / material, it joins),
//                           with `aShell` (material, along, across, surface) per vertex, and a report. It throws on
//                           a bad recipe: pieces that overlap or touch without a declared portal, a portal whose piece does
//                           not reach into its host, any open seam outside a declared opening.
//   createSetLoader()       builds a set once per key and keeps it: acquire / release / persist / dispose, on the
//                           shared resource pool (createResourcePool).
//   openEdges(geometry)     the edges used by one triangle (vertices welded by position): a closed shell has none.

import { Attribute } from "../core/Attribute.ts";
import { Geometry } from "../core/Geometry.ts";
import { createResourcePool } from "../core/Pool.ts";
import type { ResourcePoolStats } from "../core/Pool.ts";
import { runSync, stepPacer } from "../core/TimeSlice.ts";

type V3 = [number, number, number];

// ------------------------------------------------------------------------------------------------ the recipe

/** A face left out of the shell: a prism's or sweep's "start" / "end", a room's "-x" ... "+z". */
export type SetFace = "start" | "end" | "-x" | "+x" | "-y" | "+y" | "-z" | "+z";
interface PieceBase {
  /** unique in the recipe */
  readonly id: string;
  /** which output geometry (mesh / material) the piece's surfaces join */
  readonly group: string;
  /** a code the group's shader reads (aShell.x) */
  readonly material?: number;
  /** faces left open: the set's real openings */
  readonly open?: readonly SetFace[];
}
/** A convex profile (x, y) swept straight along z; `step` cuts it into lengths (0: one cell). */
export interface SetPrism extends PieceBase { readonly kind: "prism"; readonly profile: readonly (readonly [number, number])[]; readonly z: readonly [number, number]; readonly step?: number }
/** An axis-aligned box. */
export interface SetRoom extends PieceBase { readonly kind: "room"; readonly min: readonly [number, number, number]; readonly max: readonly [number, number, number] }
/**
 * A floor-to-ceiling section between two walls, each a polyline of (x, z) samples (the same count): left is +x when
 * heading +z. `along` is the distance at each sample (aShell.y), or at the first, running on by the midline's length.
 */
export interface SetSweep extends PieceBase {
  readonly kind: "sweep"; readonly left: readonly (readonly [number, number])[]; readonly right: readonly (readonly [number, number])[];
  readonly along?: number | readonly number[]; readonly floor: number; readonly height: number;
}
export type SetPiece = SetPrism | SetRoom | SetSweep;
/** The decoded keel/set/shell document. `portals`: [host, piece] -- piece opens into host. */
export interface SetRecipe { readonly name: string; readonly pieces: readonly SetPiece[]; readonly portals?: readonly (readonly [string, string])[] }

export interface SetReport {
  readonly cells: number;
  readonly triangles: number;
  /** open edges outside the declared openings (always 0: buildSet throws otherwise) */
  readonly openSeams: number;
  /** pairs of pieces whose air overlaps: exactly the declared portals */
  readonly overlaps: readonly (readonly [string, string])[];
}
export interface SetBuild { readonly groups: Readonly<Record<string, Geometry>>; readonly report: SetReport }

// ------------------------------------------------------------------------------------------------ cells and faces

const EPS = 1e-4; // 0.1 mm: planes this close are one (a wall run down tangentially onto another), as the weld
/** aShell per vertex: material, along, across (-1 right .. 1 left), surface (0 floor, 1 wall, 2 ceiling: set at output) */
type Attr = [number, number, number];
/** a face (or what is left of it): `n` its outward plane normal; `src` each vertex's index in the face as given (a cut
 *  point takes the index of the corner it cut off); `inward` when the face as given winds counter-clockwise seen from inside */
interface Poly { p: V3[]; a: Attr[]; src: number[]; n: V3; d: number; open: boolean; inward: boolean; cell: number }
interface Plane { n: V3; d: number }
interface Cell { piece: number; planes: Plane[]; faces: Poly[]; lo: V3; hi: V3 }

const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const lerp3 = (a: V3, b: V3, t: number): V3 => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
const lerpA = (a: Attr, b: Attr, t: number): Attr => [a[0], a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
function newell(p: V3[]): V3 {
  const n: V3 = [0, 0, 0];
  for (let i = 0; i < p.length; i++) {
    const a = p[i]!, b = p[(i + 1) % p.length]!;
    n[0] += (a[1] - b[1]) * (a[2] + b[2]); n[1] += (a[2] - b[2]) * (a[0] + b[0]); n[2] += (a[0] - b[0]) * (a[1] + b[1]);
  }
  const l = Math.hypot(n[0], n[1], n[2]);
  return l > 0 ? [n[0] / l, n[1] / l, n[2] / l] : n;
}

/** A convex cell from its faces (any winding, kept): each face's plane, facing out, is kept for clipping. */
function cell(piece: number, index: number, faces: { p: V3[]; a: Attr[]; open: boolean }[]): Cell {
  const all = faces.flatMap((f) => f.p);
  const c: V3 = [0, 0, 0];
  for (const q of all) { c[0] += q[0] / all.length; c[1] += q[1] / all.length; c[2] += q[2] / all.length; }
  const lo: V3 = [Infinity, Infinity, Infinity], hi: V3 = [-Infinity, -Infinity, -Infinity];
  for (const q of all) for (let k = 0; k < 3; k++) { lo[k] = Math.min(lo[k]!, q[k]!); hi[k] = Math.max(hi[k]!, q[k]!); }
  const polys: Poly[] = [], planes: Plane[] = [];
  for (const f of faces) {
    // drop repeated points (a sweep's zero half-width), keep the face if it still has area
    const p: V3[] = [], a: Attr[] = [], src: number[] = [];
    f.p.forEach((q, i) => { const last = p[p.length - 1]; if (!last || Math.hypot(...sub(q, last)) > EPS) { p.push(q); a.push(f.a[i]!); src.push(i); } });
    while (p.length > 1 && Math.hypot(...sub(p[0]!, p[p.length - 1]!)) <= EPS) { p.pop(); a.pop(); src.pop(); }
    if (p.length < 3) continue;
    let n = newell(p);
    if (n[0] === 0 && n[1] === 0 && n[2] === 0) continue;
    const fc = p.reduce<V3>((s, q) => [s[0] + q[0] / p.length, s[1] + q[1] / p.length, s[2] + q[2] / p.length], [0, 0, 0]);
    const inward = dot(n, sub(fc, c)) < 0;
    if (inward) n = [-n[0], -n[1], -n[2]];
    const d = dot(n, p[0]!);
    polys.push({ p, a, src, n, d, open: f.open, inward, cell: index });
    planes.push({ n, d });
  }
  return { piece, planes, faces: polys, lo, hi };
}

function cellsOf(piece: SetPiece, pi: number, first: number): Cell[] {
  const m = piece.material ?? 0, open = new Set(piece.open ?? []);
  const out: Cell[] = [];
  const A = (along = 0, across = 0): Attr => [m, along, across];
  if (piece.kind === "room") {
    const [x0, y0, z0] = piece.min, [x1, y1, z1] = piece.max;
    const P = (x: number, y: number, z: number): V3 => [x, y, z];
    const face = (name: SetFace, p: V3[]) => ({ p, a: p.map(() => A()), open: open.has(name) });
    out.push(cell(pi, first, [
      face("-x", [P(x0, y0, z0), P(x0, y1, z0), P(x0, y1, z1), P(x0, y0, z1)]), face("+x", [P(x1, y0, z0), P(x1, y0, z1), P(x1, y1, z1), P(x1, y1, z0)]),
      face("-y", [P(x0, y0, z0), P(x0, y0, z1), P(x1, y0, z1), P(x1, y0, z0)]), face("+y", [P(x0, y1, z0), P(x1, y1, z0), P(x1, y1, z1), P(x0, y1, z1)]),
      face("-z", [P(x0, y0, z0), P(x1, y0, z0), P(x1, y1, z0), P(x0, y1, z0)]), face("+z", [P(x0, y0, z1), P(x0, y1, z1), P(x1, y1, z1), P(x1, y0, z1)]),
    ]));
  } else if (piece.kind === "prism") {
    const [za, zb] = piece.z, step = piece.step ?? 0, n = step > 0 ? Math.max(1, Math.ceil((zb - za) / step)) : 1;
    const prof = piece.profile;
    for (let i = 0; i < n; i++) {
      const z0 = za + ((zb - za) * i) / n, z1 = i === n - 1 ? zb : za + ((zb - za) * (i + 1)) / n;
      const ring = (z: number) => prof.map(([x, y]): V3 => [x, y, z]);
      const r0 = ring(z0), r1 = ring(z1);
      const faces = prof.map((_, k) => { const j = (k + 1) % prof.length; const p = [r0[k]!, r0[j]!, r1[j]!, r1[k]!]; return { p, a: p.map(() => A()), open: false }; });
      faces.push({ p: r0, a: r0.map(() => A()), open: i === 0 && open.has("start") });
      faces.push({ p: r1, a: r1.map(() => A()), open: i === n - 1 && open.has("end") });
      out.push(cell(pi, first + out.length, faces));
    }
  } else {
    const { left: Lp, right: Rp } = piece, n = Lp.length;
    if (n < 2 || Rp.length !== n) throw new Error(`set: sweep "${piece.id}" needs two or more samples on each wall, as many left as right`);
    const mid = (i: number) => [(Lp[i]![0] + Rp[i]![0]) / 2, (Lp[i]![1] + Rp[i]![1]) / 2] as const;
    let s: number[];
    if (typeof piece.along === "object") {
      if (piece.along.length !== n) throw new Error(`set: sweep "${piece.id}": ${piece.along.length} along values for ${n} samples`);
      s = [...piece.along];
    } else {
      s = [piece.along ?? 0];
      for (let i = 1; i < n; i++) s.push(s[i - 1]! + Math.hypot(mid(i)[0] - mid(i - 1)[0], mid(i)[1] - mid(i - 1)[1]));
    }
    const y0 = piece.floor, y1 = piece.floor + piece.height;
    for (let i = 0; i < n - 1; i++) {
      const a = { L: Lp[i]!, R: Rp[i]!, s: s[i]! }, b = { L: Lp[i + 1]!, R: Rp[i + 1]!, s: s[i + 1]! };
      const P = (q: readonly [number, number], y: number): V3 => [q[0], y, q[1]];
      const q = (pts: [readonly [number, number], number, number, number][]) => ({ p: pts.map(([xz, y]) => P(xz, y)), a: pts.map(([, , al, ac]) => A(al, ac)) });
      out.push(cell(pi, first + out.length, [
        { ...q([[a.R, y0, a.s, -1], [b.R, y0, b.s, -1], [b.L, y0, b.s, 1], [a.L, y0, a.s, 1]]), open: false },
        { ...q([[a.R, y1, a.s, -1], [a.L, y1, a.s, 1], [b.L, y1, b.s, 1], [b.R, y1, b.s, -1]]), open: false },
        { ...q([[a.L, y0, a.s, 1], [b.L, y0, b.s, 1], [b.L, y1, b.s, 1], [a.L, y1, a.s, 1]]), open: false },
        { ...q([[a.R, y0, a.s, -1], [a.R, y1, a.s, -1], [b.R, y1, b.s, -1], [b.R, y0, b.s, -1]]), open: false },
        { ...q([[a.R, y0, a.s, -1], [a.L, y0, a.s, 1], [a.L, y1, a.s, 1], [a.R, y1, a.s, -1]]), open: i === 0 && open.has("start") },
        { ...q([[b.R, y0, b.s, -1], [b.R, y1, b.s, -1], [b.L, y1, b.s, 1], [b.L, y0, b.s, 1]]), open: i === n - 2 && open.has("end") },
      ]));
    }
  }
  return out;
}

// ------------------------------------------------------------------------------------------------ clipping

/** Split a polygon by a plane: [front (outside), back (inside)], either may be null. */
function split(poly: Poly, pl: Plane): [Poly | null, Poly | null] {
  const ds = poly.p.map((q) => dot(pl.n, q) - pl.d);
  let fr = false, bk = false;
  for (const d of ds) { if (d > EPS) fr = true; else if (d < -EPS) bk = true; }
  if (!bk) return [poly, null];
  if (!fr) return [null, poly];
  const F: V3[] = [], FA: Attr[] = [], FS: number[] = [], B: V3[] = [], BA: Attr[] = [], BS: number[] = [];
  for (let i = 0; i < poly.p.length; i++) {
    const j = (i + 1) % poly.p.length, a = poly.p[i]!, b = poly.p[j]!, da = ds[i]!, db = ds[j]!;
    if (da >= -EPS) { F.push(a); FA.push(poly.a[i]!); FS.push(poly.src[i]!); }
    if (da <= EPS) { B.push(a); BA.push(poly.a[i]!); BS.push(poly.src[i]!); }
    if ((da > EPS && db < -EPS) || (da < -EPS && db > EPS)) {
      const t = da / (da - db), q = lerp3(a, b, t), qa = lerpA(poly.a[i]!, poly.a[j]!, t);
      // (the cut point stands in for the corner it cut off)
      F.push(q); FA.push(qa); FS.push(poly.src[da > 0 ? j : i]!); B.push(q); BA.push(qa); BS.push(poly.src[da > 0 ? i : j]!);
    }
  }
  return [{ ...poly, p: F, a: FA, src: FS }, { ...poly, p: B, a: BA, src: BS }];
}

/**
 * What is left of `poly` (a face of cell `self`) outside cell `other`. Coplanar faces: a face lying on another
 * cell's face pointing the same way survives once (the earlier cell's); pointing opposite ways, both go (the two
 * cells are joined there). `through` is set when part of the face lay inside the other cell or on its boundary
 * (a contact: pieces that touch are joined there, so they need a portal just as overlapping ones do).
 */
function outside(poly: Poly, self: number, other: Cell, oi: number, hit: { through: boolean }): Poly[] {
  const out: Poly[] = [];
  let inside: Poly | null = poly, onFace = false;
  for (const pl of other.planes) {
    if (!inside) break;
    const ds = inside.p.map((q) => dot(pl.n, q) - pl.d);
    if (ds.every((d) => Math.abs(d) <= EPS)) {
      onFace = true;
      if (dot(pl.n, inside.n) > 0 && oi > self) { out.push(inside); inside = null; }
      continue;
    }
    const [f, b] = split(inside, pl);
    if (f) out.push(f);
    inside = b;
  }
  if (inside) hit.through = true;
  return out;
}

// ------------------------------------------------------------------------------------------------ the build

/** Build a set recipe into one watertight Geometry per group (see the file's header). Throws on a bad recipe. */
export function buildSet(recipe: SetRecipe): SetBuild {
  return runSync(buildSetSteps(recipe));
}

/** buildSet as steps: it yields every few ms of work (runSliced spreads it across frames); the same result as buildSet. */
export function* buildSetSteps(recipe: SetRecipe): Generator<string, SetBuild, void> {
  const due = stepPacer(3, 8);
  const ids = new Map<string, number>();
  recipe.pieces.forEach((p, i) => { if (ids.has(p.id)) throw new Error(`set "${recipe.name}": two pieces are "${p.id}"`); ids.set(p.id, i); });
  const portals = new Set<string>();
  for (const [h, p] of recipe.portals ?? []) {
    for (const x of [h, p]) if (!ids.has(x)) throw new Error(`set "${recipe.name}": portal [${h}, ${p}] names no piece "${x}"`);
    portals.add([h, p].sort().join("\u0000"));
  }
  const cells: Cell[] = [];
  for (let i = 0; i < recipe.pieces.length; i++) { cells.push(...cellsOf(recipe.pieces[i]!, i, cells.length)); if (due()) yield "set cells"; }

  // a coarse grid over the cells' boxes, for "which cells could touch this polygon"
  const G = 8, grid = new Map<string, number[]>();
  const keys = (lo: V3, hi: V3, f: (k: string) => void) => {
    for (let x = Math.floor((lo[0] - EPS) / G); x <= Math.floor((hi[0] + EPS) / G); x++)
      for (let y = Math.floor((lo[1] - EPS) / G); y <= Math.floor((hi[1] + EPS) / G); y++)
        for (let z = Math.floor((lo[2] - EPS) / G); z <= Math.floor((hi[2] + EPS) / G); z++) f(`${x},${y},${z}`);
  };
  cells.forEach((c, i) => keys(c.lo, c.hi, (k) => (grid.get(k) ?? grid.set(k, []).get(k)!).push(i)));
  const near = (lo: V3, hi: V3) => {
    const s = new Set<number>();
    keys(lo, hi, (k) => grid.get(k)?.forEach((i) => s.add(i)));
    return [...s].filter((i) => { const c = cells[i]!; for (let k = 0; k < 3; k++) if (c.lo[k]! > hi[k]! + EPS || c.hi[k]! < lo[k]! - EPS) return false; return true; }).sort((a, b) => a - b);
  };

  const overlaps = new Set<string>();
  const kept: Poly[] = [], openFaces: Poly[] = [];
  for (let ci = 0; ci < cells.length; ci++) {
    const c = cells[ci]!;
    if (due()) yield "set cut";
    for (const face of c.faces) {
      const lo: V3 = [Infinity, Infinity, Infinity], hi: V3 = [-Infinity, -Infinity, -Infinity];
      for (const q of face.p) for (let k = 0; k < 3; k++) { lo[k] = Math.min(lo[k]!, q[k]!); hi[k] = Math.max(hi[k]!, q[k]!); }
      let parts = [face];
      for (const oi of near(lo, hi)) {
        if (oi === ci || !parts.length) continue;
        const o = cells[oi]!, next: Poly[] = [];
        // a piece's own cells only meet face to face (a prism's lengths, a sweep's steps): the face they share goes,
        // nothing else is cut (cutting by a neighbour's planes would only splinter the floor into slivers)
        if (o.piece === c.piece) {
          if (o.faces.some((g) => dot(g.n, face.n) < -1 + 1e-9 && face.p.every((q) => Math.abs(dot(g.n, q) - g.d) <= EPS))) parts = [];
          continue;
        }
        for (const part of parts) {
          const hit = { through: false };
          next.push(...outside(part, ci, o, oi, hit));
          if (hit.through) overlaps.add([recipe.pieces[c.piece]!.id, recipe.pieces[o.piece]!.id].sort().join("\u0000"));
        }
        parts = next;
      }
      for (const part of parts) (face.open ? openFaces : kept).push(part);
    }
  }
  for (const o of overlaps) if (!portals.has(o)) throw new Error(`set "${recipe.name}": "${o.split("\u0000").join("\" and \"")}" overlap or touch with no portal between them`);
  for (const p of portals) if (!overlaps.has(p)) throw new Error(`set "${recipe.name}": the portal between "${p.split("\u0000").join("\" and \"")}" does not open: the piece does not reach into its host`);

  // ---- weld, conform the T-junctions, triangulate: a fan from each face's first corner (a quad split along its first
  // diagonal, as given), wound counter-clockwise seen from inside
  const W = 1e-4, wgrid = new Map<string, number[]>(), wpos: V3[] = [];
  const wkey = (q: V3) => `${Math.floor(q[0] / W)},${Math.floor(q[1] / W)},${Math.floor(q[2] / W)}`;
  const weld = (q: V3): number => {
    const cx = Math.floor(q[0] / W), cy = Math.floor(q[1] / W), cz = Math.floor(q[2] / W);
    for (let dx = -1; dx <= 1; dx++) for (let dy = -1; dy <= 1; dy++) for (let dz = -1; dz <= 1; dz++)
      for (const i of wgrid.get(`${cx + dx},${cy + dy},${cz + dz}`) ?? []) { const r = wpos[i]!; if (Math.abs(r[0] - q[0]) <= W && Math.abs(r[1] - q[1]) <= W && Math.abs(r[2] - q[2]) <= W) return i; }
    const i = wpos.length; wpos.push(q); const k = wkey(q); (wgrid.get(k) ?? wgrid.set(k, []).get(k)!).push(i);
    return i;
  };
  yield "set weld";
  const polys: { src: Poly; v: number[] }[] = [];
  for (const p of kept) {
    if (due()) yield "set weld";
    let r = 0; // start at the face's first corner (or what stands in for it)
    p.src.forEach((x, k) => { if (x < p.src[r]!) r = k; });
    const rot = <T>(l: T[]) => [...l.slice(r), ...l.slice(0, r)];
    const q = { ...p, p: rot(p.p), a: rot(p.a), src: rot(p.src) };
    polys.push({ src: q, v: q.p.map(weld) });
  }
  const openPolys = openFaces.map((p) => ({ src: p, v: p.p.map(weld) }));
  // vertices by a 1 m grid, to find the ones lying on an edge
  const VG = 1, vgrid = new Map<string, number[]>();
  wpos.forEach((q, i) => { const k = `${Math.floor(q[0] / VG)},${Math.floor(q[1] / VG)},${Math.floor(q[2] / VG)}`; (vgrid.get(k) ?? vgrid.set(k, []).get(k)!).push(i); });
  const onEdge = (a: number, b: number): { i: number; t: number }[] => {
    const A = wpos[a]!, B = wpos[b]!, e = sub(B, A), l2 = dot(e, e), found: { i: number; t: number }[] = [];
    if (l2 <= W * W) return found;
    const lo = [0, 1, 2].map((k) => Math.floor((Math.min(A[k]!, B[k]!) - W) / VG)), hi = [0, 1, 2].map((k) => Math.floor((Math.max(A[k]!, B[k]!) + W) / VG));
    for (let x = lo[0]!; x <= hi[0]!; x++) for (let y = lo[1]!; y <= hi[1]!; y++) for (let z = lo[2]!; z <= hi[2]!; z++)
      for (const i of vgrid.get(`${x},${y},${z}`) ?? []) {
        if (i === a || i === b) continue;
        const q = wpos[i]!, t = dot(sub(q, A), e) / l2;
        if (t <= 1e-9 || t >= 1 - 1e-9) continue;
        const d = sub(q, lerp3(A, B, t));
        if (dot(d, d) <= W * W) found.push({ i, t });
      }
    return found.sort((p, q) => p.t - q.t);
  };

  const out = new Map<string, { pos: number[]; nor: number[]; att: number[]; idx: number[] }>();
  const tri: [number, number, number][] = []; // welded ids, for the seam check
  yield "set conform";
  for (const { src, v } of polys) {
    if (due()) yield "set conform";
    const ring: { i: number; a: Attr }[] = [];
    v.forEach((vi, k) => {
      const k1 = (k + 1) % v.length;
      ring.push({ i: vi, a: src.a[k]! });
      for (const { i, t } of onEdge(vi, v[k1]!)) ring.push({ i, a: lerpA(src.a[k]!, src.a[k1]!, t) });
    });
    const r = ring.filter((x, k) => x.i !== ring[(k + 1) % ring.length]!.i);
    if (r.length < 3) continue;
    const g = recipe.pieces[cells[src.cell]!.piece]!.group;
    const o = out.get(g) ?? out.set(g, { pos: [], nor: [], att: [], idx: [] }).get(g)!;
    const n: V3 = [-src.n[0], -src.n[1], -src.n[2]]; // seen from inside
    const surf = n[1] > 0.7 ? 0 : n[1] < -0.7 ? 2 : 1;
    const base = o.pos.length / 3;
    for (const x of r) { const q = wpos[x.i]!; o.pos.push(q[0], q[1], q[2]); o.nor.push(n[0], n[1], n[2]); o.att.push(x.a[0], x.a[1], x.a[2], surf); }
    for (let k = 1; k < r.length - 1; k++) {
      const [b1, b2] = src.inward ? [k, k + 1] : [k + 1, k];
      o.idx.push(base, base + b1, base + b2);
      tri.push([r[0]!.i, r[b1]!.i, r[b2]!.i]);
    }
  }

  // ---- every seam closed: an edge used by one triangle must lie on a declared opening
  yield "set seams";
  const uses = new Map<string, { n: number; a: number; b: number }>();
  for (const t of tri) for (let k = 0; k < 3; k++) {
    const a = t[k]!, b = t[(k + 1) % 3]!, key = a < b ? `${a}:${b}` : `${b}:${a}`;
    const u = uses.get(key); if (u) u.n++; else uses.set(key, { n: 1, a, b });
  }
  const onOpening = (q: V3) => openPolys.some(({ src }) => {
    if (Math.abs(dot(src.n, q) - src.d) > W) return false;
    for (let i = 0; i < src.p.length; i++) { const a = src.p[i]!, b = src.p[(i + 1) % src.p.length]!; const e = sub(b, a), cr = [e[1] * (q[2] - a[2]) - e[2] * (q[1] - a[1]), e[2] * (q[0] - a[0]) - e[0] * (q[2] - a[2]), e[0] * (q[1] - a[1]) - e[1] * (q[0] - a[0])] as V3; if (dot(cr, src.n) < -W * Math.hypot(...e)) return false; }
    return true;
  });
  let seams = 0, first = "";
  for (const u of uses.values()) {
    if (u.n === 2) continue;
    if (due()) yield "set seams";
    const pa = wpos[u.a], pb = wpos[u.b];
    if (u.n === 1 && pa && pb && onOpening(lerp3(pa, pb, 0.5))) continue;
    seams++;
    if (!first) first = `${u.n === 1 ? "open" : `shared by ${u.n} triangles`} near (${(pa ?? pb ?? [0, 0, 0]).map((x) => x.toFixed(3)).join(", ")})`;
  }
  if (seams) throw new Error(`set "${recipe.name}": ${seams} seam${seams > 1 ? "s" : ""} not closed, the first ${first}`);

  yield "set geometry";
  const groups: Record<string, Geometry> = {};
  let triangles = 0;
  for (const [g, o] of out) {
    const geo = new Geometry();
    geo.setAttribute("position", new Attribute(new Float32Array(o.pos), 3));
    geo.setAttribute("normal", new Attribute(new Float32Array(o.nor), 3));
    geo.setAttribute("aShell", new Attribute(new Float32Array(o.att), 4));
    geo.setIndex(o.idx);
    groups[g] = geo;
    triangles += o.idx.length / 3;
  }
  return { groups, report: { cells: cells.length, triangles, openSeams: 0, overlaps: [...overlaps].map((o) => o.split("\u0000") as [string, string]) } };
}

// ------------------------------------------------------------------------------------------------ the loader

export interface SetLoader {
  /** The set built for `key` (a scene, a seed): built on first use, shared after. `recipe` may be a thunk (decode lazily). */
  acquire(key: string, recipe: SetRecipe | (() => SetRecipe)): SetBuild;
  /** acquire as steps (the build sliced across frames by runSliced); the same set, shared the same way. */
  acquireSteps(key: string, recipe: SetRecipe | (() => SetRecipe)): Generator<string, SetBuild, void>;
  /** Keep `key` built across scene swaps and revisits, whatever its users release. */
  persist(key: string): void;
  /** One user done with `key`: disposed when the last lets go (unless persisted). */
  release(key: string): boolean;
  /** Dispose everything, persisted sets too. */
  dispose(): void;
  readonly stats: ResourcePoolStats;
}

/** Sets built once per key and kept (on keel/lit's shared resource pool): see SetLoader. */
export function createSetLoader(): SetLoader {
  const pool = createResourcePool<SetBuild>((b) => { for (const g of Object.values(b.groups)) g.dispose(); });
  return {
    acquire: (key, recipe) => pool.acquire(key, () => buildSet(typeof recipe === "function" ? recipe() : recipe)),
    *acquireSteps(key, recipe) {
      if (pool.has(key)) return pool.acquire(key, () => { throw new Error("unreachable"); });
      const r = typeof recipe === "function" ? recipe() : recipe;
      yield "set recipe";
      const built = yield* buildSetSteps(r);
      return pool.acquire(key, () => built); // (one that a caller built meanwhile wins; this one is dropped unused)
    },
    persist: (key) => pool.pin(key),
    release: (key) => pool.release(key),
    dispose: () => pool.clear(),
    get stats() { return pool.stats; },
  };
}

// ------------------------------------------------------------------------------------------------ open edges

export interface OpenEdge {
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
  const ids = new Int32Array(n), cellMap = new Map<string, number[]>(), inv = 1 / weld;
  const key = (x: number, y: number, z: number) => `${x},${y},${z}`;
  let next = 0;
  for (let i = 0; i < n; i++) {
    const x = p[i * 3]!, y = p[i * 3 + 1]!, z = p[i * 3 + 2]!;
    const cx = Math.floor(x * inv), cy = Math.floor(y * inv), cz = Math.floor(z * inv);
    let found = -1;
    for (let dx = -1; dx <= 1 && found < 0; dx++) for (let dy = -1; dy <= 1 && found < 0; dy++) for (let dz = -1; dz <= 1 && found < 0; dz++) {
      const list = cellMap.get(key(cx + dx, cy + dy, cz + dz));
      if (!list) continue;
      for (const j of list) if (Math.abs(p[j * 3]! - x) <= weld && Math.abs(p[j * 3 + 1]! - y) <= weld && Math.abs(p[j * 3 + 2]! - z) <= weld) { found = ids[j]!; break; }
    }
    ids[i] = found >= 0 ? found : next++;
    const k = key(cx, cy, cz);
    (cellMap.get(k) ?? cellMap.set(k, []).get(k)!).push(i);
  }
  return ids;
}

/** Every edge used by exactly one triangle (degenerate triangles ignored), with vertices welded within `weld` metres. */
export function openEdges(geometry: Geometry, opts: { weld?: number } = {}): OpenEdge[] {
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
