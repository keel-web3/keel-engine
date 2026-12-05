// The visible foot: the body's own foot skin (a region of the parametric body's render mesh: foot, ball and the lower
// calf), refined for open footwear and bare feet. Nothing is baked: from the region's rest mesh, its landmarks and a
// seed it builds, deterministically,
//   - the toes found on the mesh (five, ordered big -> little), each with its axis, web, tip, joints;
//   - the toes' form (Egyptian / Greek / square: the second to fifth toes' reach), a little splay, as small
//     displacements of the region's own vertices (stored in each vertex's surface frame, so they ride any pose);
//   - TOENAILS as real geometry: a closed nail plate per toe (top, underside, walls; thicker at the root, a free edge
//     past the hyponychium), its bed sunk into the skin, and a skin fold over its root and sides (the eponychium /
//     cuticle and the lateral folds) that tucks over the plate;
//   - per-vertex attributes for the shader (barefoot-glsl.ts): the toe joints (signed distances along each toe to its
//     joints: the dorsal knuckle wrinkles and the plantar creases), the plantar skin (heel, ball pad, toe pads, arch)
//     and the nail plate's coordinates.
// Every added vertex is attached to a skin triangle (barycentric + offset in its frame): poseBarefoot() moves the whole
// foot from the body's posed skin, and the added vertices also carry the skin's bone weights [foot, ball, calf] for an
// engine that skins them itself.
import { choiceStream } from "../species.ts";
import { sha256 } from "../wardrobe/sha256.ts";
import { NAIL_FOLD_HOOD, NAIL_FOLD_TUCK, nailPlateSize } from "../nail-plate.ts";

type V3 = [number, number, number];
const sub = (a: readonly number[], b: readonly number[]): V3 => [a[0]! - b[0]!, a[1]! - b[1]!, a[2]! - b[2]!];
const add = (a: readonly number[], b: readonly number[]): V3 => [a[0]! + b[0]!, a[1]! + b[1]!, a[2]! + b[2]!];
const scl = (a: readonly number[], s: number): V3 => [a[0]! * s, a[1]! * s, a[2]! * s];
const dot = (a: readonly number[], b: readonly number[]) => a[0]! * b[0]! + a[1]! * b[1]! + a[2]! * b[2]!;
const cross = (a: readonly number[], b: readonly number[]): V3 => [a[1]! * b[2]! - a[2]! * b[1]!, a[2]! * b[0]! - a[0]! * b[2]!, a[0]! * b[1]! - a[1]! * b[0]!];
const len = (a: readonly number[]) => Math.sqrt(dot(a, a));
const unit = (a: readonly number[]): V3 => { const l = len(a); return l > 1e-12 ? [a[0]! / l, a[1]! / l, a[2]! / l] : [0, 1, 0]; };
const clamp01 = (x: number) => (x < 0 ? 0 : x > 1 ? 1 : x);
const smooth = (x: number) => { const t = clamp01(x); return t * t * (3 - 2 * t); };

// ------------------------------------------------------------------------------------------------ the recipe
export type ToeForm = "egyptian" | "greek" | "square";
export type NailShape = "square" | "squoval" | "round";
export interface BarefootRecipe {
  readonly toeForm: ToeForm;
  readonly nailShape: NailShape;
  /** the nails' free edge past the hyponychium (m) */
  readonly nailFree: number;
  /** the toes' fan (rad, total across the five) */
  readonly splay: number;
  /** heel / ball callus strength 0..1 (shader) */
  readonly callus: number;
  /** a thong sandal's post between the first and second toes: the toes part round it (geometry) */
  readonly thong: boolean;
}
export interface BarefootChoices {
  readonly toeForm?: ToeForm | "seeded"; readonly nailShape?: NailShape | "seeded";
  readonly nailFree?: number | "seeded"; readonly splay?: number | "seeded"; readonly callus?: number | "seeded";
  readonly thong?: boolean;
}
/** The foot's own variance from a seed (streams "foot.<field>"); explicit values win. */
export function barefootOf(seed: unknown, c: BarefootChoices = {}): BarefootRecipe {
  const toeForm = c.toeForm && c.toeForm !== "seeded" ? c.toeForm
    : choiceStream(seed, "foot.toeForm").weighted<ToeForm>([["egyptian", 5], ["greek", 3], ["square", 2]]);
  const nailShape = c.nailShape && c.nailShape !== "seeded" ? c.nailShape
    : choiceStream(seed, "foot.nailShape").weighted<NailShape>([["squoval", 5], ["square", 3], ["round", 2]]);
  const r = (n: number) => Math.round(n * 1e6) / 1e6;
  const nailFree = typeof c.nailFree === "number" ? c.nailFree : r(choiceStream(seed, "foot.nailFree").between(0.0002, 0.0016));
  const splay = typeof c.splay === "number" ? c.splay : r(choiceStream(seed, "foot.splay").between(0, 0.035));
  const callus = typeof c.callus === "number" ? c.callus : r(choiceStream(seed, "foot.callus").between(0.1, 0.7));
  return { toeForm, nailShape, nailFree, splay, callus, thong: !!c.thong };
}

/** a thong sandal's post (m): its thickness across the toe cleft and its width front to back (open.ts builds it) */
export const THONG_POST = { thick: 0.0032, wide: 0.0065 } as const;

// ------------------------------------------------------------------------------------------------ input / output
/** A region of the body's skin around the foot, at rest (barefoot standing), in the body's world frame. */
export interface FootSkinInput {
  readonly side: "l" | "r";
  readonly positions: ArrayLike<number>;
  readonly normals: ArrayLike<number>;
  readonly index: ArrayLike<number>;
  /** per vertex [foot, ball, calf] bone weights (the body's own skinning, measured or read) */
  readonly weights: ArrayLike<number>;
  readonly ankle: readonly number[]; readonly ball: readonly number[]; readonly toeTip: readonly number[];
  readonly heelBack: readonly number[]; readonly heelContact: readonly number[];
}
export interface ToeInfo {
  /** 1 big .. 5 little */
  readonly id: number;
  readonly tip: V3; readonly axis: V3; readonly up: V3; readonly across: V3;
  /** along the toe's axis from its tip (m, negative = back): the web, the joints */
  readonly web: number; readonly joints: readonly [number, number];
  readonly length: number; readonly width: number;
  readonly vertices: number;
  /** the distal phalanx's width across the nail's station, and the nail plate's width and bed length (m) */
  readonly distalWidth: number; readonly nailWidth: number; readonly nailBed: number;
}
export interface BarefootMesh {
  readonly key: string;
  /** the first nRegion vertices are the region's, in its order (displaced); the rest are added (nails, folds) */
  readonly nRegion: number;
  readonly positions: Float32Array; readonly normals: Float32Array; readonly index: Uint32Array;
  /** [foot, ball, calf] per vertex */
  readonly weights: Float32Array;
  /** 0 skin, 1 nail plate, 3 nail fold skin */
  readonly mat: Float32Array;
  /** [along-to-joint 1 (m), along-to-joint 2 (m), dorsal (-1 plantar .. 1 dorsal), toe id (0 none)] */
  readonly crease: Float32Array;
  /** [plantar, heel, ball pad, toe pad] */
  readonly zone: Float32Array;
  /** nail plate: [u across -1..1, v root 0 .. free edge 1, mm past the bed (+ = free edge), face 0 top 1 under 2 wall] */
  readonly nail: Float32Array;
  readonly toes: readonly ToeInfo[];
  /** the region's displacement per vertex in its surface frame (normal, tangent to ref neighbour, bitangent) */
  readonly disp: Float32Array; readonly ref: Uint32Array;
  /** added vertices: the region triangle (3 region ids), barycentrics (2), offset in the triangle's frame (N, T, B) */
  readonly attachTri: Uint32Array; readonly attachBary: Float32Array; readonly attachOff: Float32Array;
  /** added vertices whose normal is the skin's (the fold's outer row: no seam where it meets the skin) */
  readonly skinNormal: Uint8Array;
  /** the mean share of the toe form applied over the five toes (1 all; less where the body's toes already sit close) */
  readonly formScale: number;
  readonly ms: number;
}

/** The cache key: the region's shape (rounded to 0.1 mm), its landmarks and the recipe. */
export function barefootKey(f: FootSkinInput, r: BarefootRecipe): string {
  const P = f.positions, q = (v: number) => Math.round(v * 1e4);
  let h1 = 0, h2 = 0;
  for (let i = 0; i < P.length; i++) { const v = q(P[i]!); h1 = (h1 * 31 + v) | 0; h2 = (h2 + v * (i % 97 + 1)) | 0; }
  const txt = ["barefoot@1", f.side, P.length / 3, f.index.length / 3, h1, h2, ...[f.ankle, f.ball, f.toeTip].flat().map(q), r.toeForm, r.nailShape, r.nailFree, r.splay, r.callus, r.thong ? "thong" : ""].join("|");
  return sha256(new TextEncoder().encode(txt));
}

// ------------------------------------------------------------------------------------------------ helpers
/** nearest of a point set within r (a uniform grid of r cells): [index, squared distance] or [-1, r^2] */
function nearestIn(B: readonly V3[], r: number): (p: V3) => [number, number] {
  const key = (i: number, j: number, k: number) => (i * 73856093) ^ (j * 19349663) ^ (k * 83492791);
  const g = new Map<number, number[]>();
  B.forEach((q, m) => { const k = key(Math.floor(q[0] / r), Math.floor(q[1] / r), Math.floor(q[2] / r)); let l = g.get(k); if (!l) g.set(k, l = []); l.push(m); });
  return (p) => {
    const ci = Math.floor(p[0] / r), cj = Math.floor(p[1] / r), ck = Math.floor(p[2] / r);
    let best = -1, bd = r * r;
    for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) for (let c = -1; c <= 1; c++) {
      const l = g.get(key(ci + a, cj + b, ck + c)); if (!l) continue;
      for (const m of l) { const q = B[m]!, d = (p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 + (p[2] - q[2]) ** 2; if (d < bd) { bd = d; best = m; } }
    }
    return [best, bd];
  };
}

function rayTri(o: V3, d: V3, a: V3, b: V3, c: V3): [number, number, number] | null {
  const e1 = sub(b, a), e2 = sub(c, a), p = cross(d, e2), det = dot(e1, p);
  if (Math.abs(det) < 1e-14) return null;
  const inv = 1 / det, t0 = sub(o, a), u = dot(t0, p) * inv;
  if (u < -1e-6 || u > 1 + 1e-6) return null;
  const q = cross(t0, e1), v = dot(d, q) * inv;
  if (v < -1e-6 || u + v > 1 + 1e-6) return null;
  const t = dot(e2, q) * inv;
  return t > 0 ? [t, u, v] : null;
}

type Toe = { id: number; verts: number[]; tip: V3; tipI: number; axis: V3; up: V3; across: V3; web: number; joints: [number, number]; length: number; width: number };

/** The toes on the region at rest (five, big -> little) and the region's frame. */
function findToes(f: FootSkinInput) {
  const n = f.positions.length / 3, I = f.index, nt = I.length / 3;
  const P0 = (i: number): V3 => [f.positions[i * 3]!, f.positions[i * 3 + 1]!, f.positions[i * 3 + 2]!];
  const N0 = (i: number): V3 => [f.normals[i * 3]!, f.normals[i * 3 + 1]!, f.normals[i * 3 + 2]!];
  const up: V3 = [0, 1, 0];
  const fwd = unit([f.toeTip[0]! - f.heelBack[0]!, 0, f.toeTip[2]! - f.heelBack[2]!]);
  const lat = unit(cross(up, fwd));                                   // +x of the left foot's frame (its lateral side)
  const ball = f.ball as V3;
  const along = new Float64Array(n), across = new Float64Array(n);
  for (let i = 0; i < n; i++) { const d = sub(P0(i), ball); along[i] = dot(d, fwd); across[i] = dot(d, lat); }
  const adj: number[][] = Array.from({ length: n }, () => []);
  for (let t = 0; t < nt; t++) for (let k = 0; k < 3; k++) {
    const a = I[t * 3 + k]!, b = I[t * 3 + (k + 1) % 3]!;
    if (!adj[a]!.includes(b)) adj[a]!.push(b);
    if (!adj[b]!.includes(a)) adj[b]!.push(a);
  }

  // ---------------------------------------------------------------- the toes: a sweep from the tips back (union-find)
  // Vertices in order of reach; a toe is a component that reaches past the others. Five big components exist just before
  // the first web joins two of them; each toe's web is the reach at which it joins another.
  const order = [...Array(n).keys()].filter((i) => along[i]! > -0.01).sort((a, b) => along[b]! - along[a]! || a - b);
  const parent = new Int32Array(n).fill(-1), size = new Int32Array(n);
  const find = (x: number): number => { while (parent[x] !== x) { parent[x] = parent[parent[x]!]!; x = parent[x]!; } return x; };
  const BIG = 12;
  let bigRoots = new Set<number>(), snapshot: Map<number, number> | null = null, snapAlong = 0;
  const seedOf = new Int32Array(n).fill(-1);
  const web = new Map<number, number>();                              // snapshot root -> reach of its first merge
  for (const v of order) {
    parent[v] = v; size[v] = 1;
    for (const w of adj[v]!) {
      if (parent[w] === -1) continue;
      const a = find(v), b = find(w);
      if (a === b) continue;
      const big = size[a]! >= BIG && size[b]! >= BIG;
      if (big && snapshot) {
        // two toes meet: their webs (the first time each meets another)
        for (const root of [a, b]) for (const [sr, rr] of snapshot) if (find(sr) === root && !web.has(rr)) web.set(rr, along[v]!);
      }
      if (size[a]! < size[b]!) { parent[a] = b; size[b]! += size[a]!; } else { parent[b] = a; size[a]! += size[b]!; }
    }
    // count the big components; keep the last state with five
    const roots = new Set<number>(); for (const r0 of bigRoots) roots.add(find(r0));
    const rv = find(v); if (size[rv]! >= BIG) roots.add(rv);
    bigRoots = roots;
    if (roots.size === 5 && web.size === 0) {
      snapshot = new Map(); let k = 0; for (const r0 of roots) snapshot.set(r0, k++); snapAlong = along[v]!;
    }
    if (snapshot && web.size >= 5) break;
  }
  if (!snapshot) throw new Error("barefoot: five toes not found on the region");
  // the toe seeds: vertices in each snapshot component (reach above the snapshot level)
  const comp: number[][] = [[], [], [], [], []];
  {
    const rootOf = new Map<number, number>();
    for (const [r0, k] of snapshot) rootOf.set(r0, k);
    // re-run the union-find to the snapshot level only
    parent.fill(-1); size.fill(0);
    for (const v of order) {
      if (along[v]! < snapAlong) break;
      parent[v] = v; size[v] = 1;
      for (const w of adj[v]!) { if (parent[w] === -1) continue; const a = find(v), b = find(w); if (a !== b) { if (size[a]! < size[b]!) { parent[a] = b; size[b]! += size[a]!; } else { parent[b] = a; size[a]! += size[b]!; } } }
    }
    const rootK = new Map<number, number>();
    for (const v of order) {
      if (along[v]! < snapAlong) break;
      const rt = find(v); if (size[rt]! < BIG) continue;
      if (!rootK.has(rt)) rootK.set(rt, rootK.size);
      const k = rootK.get(rt)!; if (k < 5) { comp[k]!.push(v); seedOf[v] = k; }
    }
  }
  const webOfComp = [...snapshot.values()].map((k) => web.get(k) ?? snapAlong - 0.01);
  // order: the big toe is the widest component; the rest by their distance across from it
  const meanAcross = comp.map((c) => c.reduce((s, i) => s + across[i]!, 0) / Math.max(1, c.length));
  const widthOf = comp.map((c) => { let lo = 1, hi = -1; for (const i of c) { lo = Math.min(lo, across[i]!); hi = Math.max(hi, across[i]!); } return hi - lo; });
  let big = 0; for (let k = 1; k < 5; k++) if (widthOf[k]! > widthOf[big]!) big = k;
  const ordK = [0, 1, 2, 3, 4].sort((a, b) => Math.abs(meanAcross[a]! - meanAcross[big]!) - Math.abs(meanAcross[b]! - meanAcross[big]!));
  const medialSign = Math.sign(meanAcross[big]! - meanAcross[ordK[4]!]!) || -1;   // across of the big toe's side
  // grow the toe labels over the forefoot (multi-source, by edge length) up to a little behind the webs
  const label = new Int8Array(n).fill(0), dist = new Float64Array(n).fill(Infinity);
  {
    const q: number[] = [];
    ordK.forEach((k, rank) => { for (const i of comp[k]!) { label[i] = rank + 1; dist[i] = 0; q.push(i); } });
    const webMin = Math.min(...webOfComp) - 0.012;
    // Dijkstra-lite: relax in passes (the region is small)
    for (let pass = 0; pass < 200 && q.length; pass++) {
      const next: number[] = [];
      for (const v of q) for (const w of adj[v]!) {
        if (along[w]! < webMin) continue;
        const d = dist[v]! + len(sub(P0(v), P0(w)));
        if (d < dist[w]!) { dist[w] = d; label[w] = label[v]!; next.push(w); }
      }
      q.length = 0; q.push(...new Set(next));
    }
  }

  // ---------------------------------------------------------------- per toe: tip, axis, web, joints, width
  const toes: Toe[] = [];
  for (let rank = 0; rank < 5; rank++) {
    const k = ordK[rank]!, verts: number[] = [];
    for (let i = 0; i < n; i++) if (label[i] === rank + 1) verts.push(i);
    let tipI = verts[0]!; for (const i of verts) if (along[i]! > along[tipI]!) tipI = i;
    const webA = webOfComp[k]!;
    // the axis: from the toe's mid-section centroid at its web to its distal centroid (plan + pitch)
    const cen = (lo: number, hi: number): V3 => { const c: V3 = [0, 0, 0]; let m = 0; for (const i of verts) { const a = along[i]!; if (a >= lo && a <= hi) { const p = P0(i); c[0] += p[0]; c[1] += p[1]; c[2] += p[2]; m++; } } return m ? scl(c, 1 / m) : P0(tipI); };
    const tipA = along[tipI]!, L = Math.max(0.008, tipA - webA);
    const c0 = cen(tipA - 0.75 * L, tipA - 0.45 * L), c1 = cen(tipA - 0.3 * L, tipA - 0.05 * L);
    let axis = unit(sub(c1, c0)); axis = unit([axis[0], Math.max(-0.35, Math.min(0.15, axis[1])), axis[2]]);
    // the dorsum's normal over the distal half
    const nu: V3 = [0, 0, 0];
    for (const i of verts) if (along[i]! > tipA - 0.5 * L) { const nn = N0(i); if (nn[1] > 0.3) { nu[0] += nn[0]; nu[1] += nn[1]; nu[2] += nn[2]; } }
    let upT = unit(sub(nu, scl(axis, dot(nu, axis))));
    if (upT[1] < 0.3) upT = unit(sub(up, scl(axis, dot(up, axis))));
    const acr = unit(cross(upT, axis));
    // width at 30-60 % back from the tip, across
    let lo = 1, hi = -1;
    for (const i of verts) { const s = dot(sub(P0(i), P0(tipI)), axis); if (s < -0.3 * L && s > -0.6 * L) { const c = dot(sub(P0(i), P0(tipI)), acr); lo = Math.min(lo, c); hi = Math.max(hi, c); } }
    const width = hi > lo ? hi - lo : 0.6 * L;
    // the tip: the most distal point on the dorsal/plantar mid-line (not a corner)
    let best = tipI, bs = -1;
    for (const i of verts) { const d = sub(P0(i), P0(tipI)); const s = dot(d, axis) - 3 * Math.abs(dot(d, acr)); if (s > bs || best === tipI && bs === -1) { bs = s; best = i; } }
    const tip = P0(best);
    // joints from the tip (m along): the big toe has one interphalangeal joint, the lesser toes two
    const joints: [number, number] = rank === 0 ? [-0.48 * L, -1.0 * L] : [-0.3 * L, -0.62 * L];
    toes.push({ id: rank + 1, verts, tip, tipI: best, axis, up: upT, across: acr, web: -(dot(sub(tip, ball), fwd) - webA), joints, length: L, width });
  }
  return { n, I, nt, P0, N0, up, fwd, lat, ball, along, across, adj, label, toes, medialSign, webOfComp: ordK.map((k) => webOfComp[k]!) };
}


/**
 * Where a thong's post goes: the cleft between the first and second toes, a little ahead of their web, at rest (the
 * body's world frame). `base` on the plantar level under the cleft, `top` at the toes' dorsal height there, `across`
 * the foot's medial -> lateral direction, `gap` the toes' clear gap there (m). Depends on the body's foot only.
 */
export interface ToeGap { readonly base: V3; readonly top: V3; readonly across: V3; readonly gap: number }
export function footToeGap(f: FootSkinInput): ToeGap {
  const T = findToes(f);
  return toeGapOf(T, T.P0);
}
function toeGapOf(T: ReturnType<typeof findToes>, Q: (i: number) => V3): ToeGap {
  const [t1, t2] = [T.toes[0]!, T.toes[1]!];
  // the web's reach: where the two toes' skins first come within 1.2 mm of each other going back from the tips
  const al = (i: number) => dot(sub(Q(i), T.ball), T.fwd);
  let webR = -1;
  for (let s = 0.07; s > 0; s -= 0.0005) {
    let close = false;
    for (const i of t1.verts) { if (Math.abs(al(i) - s) > 0.0012) continue; for (const j of t2.verts) { if (Math.abs(al(j) - s) > 0.0012) continue; if (len(sub(Q(i), Q(j))) < 0.0012) { close = true; break; } } if (close) break; }
    if (close) { webR = s; break; }
  }
  if (webR < 0) webR = Math.min(...T.webOfComp.slice(0, 2));
  // the closest pair of points of the two toes in a 3 mm slice just ahead of the web: the cleft between them
  const at = webR + 0.0038;
  let best = Infinity, pa: V3 = t1.tip, pb: V3 = t2.tip;
  for (const i of t1.verts) { if (Math.abs(al(i) - at) > 0.0015) continue; for (const j of t2.verts) { if (Math.abs(al(j) - at) > 0.0015) continue; const d = len(sub(Q(i), Q(j))); if (d < best) { best = d; pa = Q(i); pb = Q(j); } } }
  const mid = scl(add(pa, pb), 0.5);
  // plantar and dorsal levels of the two toes in the slice
  // (the dorsal level: nearer the lower toe's top beside the cleft than the big toe's crown)
  let yLo = Infinity; const yTop = [-Infinity, -Infinity];
  [t1, t2].forEach((t, k) => { for (const i of t.verts) { if (Math.abs(al(i) - at) > 0.002) continue; const y = Q(i)[1]; if (y < yLo) yLo = y; if (y > yTop[k]!) yTop[k] = y; } });
  const yHi = 0.75 * Math.max(yTop[0]!, yTop[1]!) + 0.25 * Math.min(yTop[0]!, yTop[1]!);
  const across = scl(T.lat, -T.medialSign);
  return { base: [mid[0], yLo, mid[2]], top: [mid[0], yHi, mid[2]], across, gap: Number.isFinite(best) ? best : 0 };
}

/** Build the visible foot from the body's foot region at rest. */
export function buildBarefoot(f: FootSkinInput, r: BarefootRecipe): BarefootMesh {
  const t0 = typeof performance !== "undefined" ? performance.now() : Date.now();
  const T = findToes(f);
  const { n, I, nt, P0, N0, fwd, lat, ball, label, toes, medialSign, adj } = T;
  const toeGap = toeGapOf(T, P0);
  // ---------------------------------------------------------------- the toes' form: reach and splay (rest displacements)
  // Each toe's reach moves toward the form's (relative to the big toe, limited by its length) and the toes fan about
  // their webs. Toes sit close: the form is scaled back until no toe comes closer to its neighbour than the body's own
  // foot already has it (or 0.2 mm), so a form never pushes one toe into another.
  let formScale = 1;
  const disp = new Float64Array(n * 3);
  {
    const reach = toes.map((t) => dot(sub(t.tip, ball), fwd));
    const target: Record<ToeForm, number[]> = { egyptian: [0, -0.0035, -0.008, -0.0135, -0.019], greek: [0, 0.003, -0.0025, -0.009, -0.015], square: [0, -0.0008, -0.0025, -0.009, -0.015] };
    const want = target[r.toeForm];
    const moves = toes.map((t, k) => {
      const lim = 0.0035 * Math.min(1, t.length / 0.03);
      return { dReach: k === 0 ? 0 : Math.max(-lim, Math.min(lim, (want[k]! - (reach[k]! - reach[0]!)) * 0.8)), fan: r.splay * (k - 2) / 4 * -medialSign, webP: add(t.tip, scl(t.axis, -t.length)) };
    });
    const scales = [1, 1, 1, 1, 1];
    const apply = () => {
      disp.fill(0);
      toes.forEach((t, k) => {
        const scale = scales[k]!, { dReach, fan, webP } = moves[k]!, ca = Math.cos(fan * scale), sa = Math.sin(fan * scale);
        for (const i of t.verts) {
          const s0 = dot(sub(P0(i), t.tip), t.axis);                    // -L at the web .. 0 at the tip
          const w = smooth((s0 + t.length) / (0.7 * t.length));
          if (w <= 0) continue;
          const d0 = sub(P0(i), webP), rx = d0[0] * ca + d0[2] * sa, rz = -d0[0] * sa + d0[2] * ca;
          const dv = add(scl(t.axis, dReach * scale * w), [(rx - d0[0]) * w, 0, (rz - d0[2]) * w]);
          disp[i * 3]! += dv[0]; disp[i * 3 + 1]! += dv[1]; disp[i * 3 + 2]! += dv[2];
        }
      });
    };
    // the closest any toe's distal skin comes to (or goes into) a neighbour's: signed, along the neighbour's normal
    const distal = toes.map((t) => t.verts.filter((i) => dot(sub(P0(i), t.tip), t.axis) > -0.7 * t.length));
    const clearance = (withDisp: boolean, only = -1) => {
      const Q = (i: number): V3 => withDisp ? [f.positions[i * 3]! + disp[i * 3]!, f.positions[i * 3 + 1]! + disp[i * 3 + 1]!, f.positions[i * 3 + 2]! + disp[i * 3 + 2]!] : P0(i);
      let worst = Infinity;
      for (let a = 0; a < 5; a++) for (const b of [a - 1, a + 1]) {
        if (b < 0 || b > 4 || only >= 0 && a !== only && b !== only) continue;
        const B = distal[b]!.map(Q), near = nearestIn(B, 0.003);
        for (const i of toes[a]!.verts) {
          const p = Q(i), [best] = near(p);
          if (best >= 0) worst = Math.min(worst, dot(sub(p, B[best]!), N0(distal[b]![best]!)));
        }
      }
      return worst;
    };
    const floor = Math.min(clearance(false), 0.0002) - 0.00005;
    // per toe, from the big toe out: the most of its form that keeps it off its neighbours
    for (let k = 0; k < 5; k++) for (apply(); scales[k]! > 0 && clearance(true, k) < floor; apply()) scales[k] = Math.max(0, scales[k]! - 0.25);
    if (clearance(true) < floor) { scales.fill(0); apply(); }
    // the toes moved: so do their tips and frames
    toes.forEach((t, k) => {
      const scale = scales[k]!, { dReach, fan, webP } = moves[k]!, ca = Math.cos(fan * scale), sa = Math.sin(fan * scale);
      const d0 = sub(t.tip, webP), dt: V3 = [d0[0] * ca + d0[2] * sa - d0[0], 0, -d0[0] * sa + d0[2] * ca - d0[2]];
      t.tip = add(add(t.tip, scl(t.axis, dReach * scale)), dt);
      const rot = (v: V3): V3 => [v[0] * ca + v[2] * sa, v[1], -v[0] * sa + v[2] * ca];
      t.axis = rot(t.axis); t.across = rot(t.across); t.up = rot(t.up);
    });
    formScale = scales.reduce((a, b) => a + b, 0) / 5;
  }
  const Pd = (i: number): V3 => [f.positions[i * 3]! + disp[i * 3]!, f.positions[i * 3 + 1]! + disp[i * 3 + 1]!, f.positions[i * 3 + 2]! + disp[i * 3 + 2]!];

  // ---------------------------------------------------------------- the toes' build: taper, curl, lie together
  // Toes are not fingers: the lesser toes taper to the tip (the distal phalanx is narrower and flatter than the
  // proximal), curl a little down at their middle joint, and lie against each other, opening only slightly toward the
  // tips. The body's foot carries its toes apart (2.5-4 mm gaps): each toe moves toward its medial neighbour (big toe
  // fixed) until their skins are TOE_GAP apart, ramped in from the web so the webs stay where they are.
  const floorY0 = f.heelContact[1]!;
  for (const t of toes) {
    const lesser = t.id > 1, L = t.length;
    const tau = lesser ? 0.15 : 0.1, flat = lesser ? 0.08 : 0.04, curl = lesser ? 0.27 + 0.035 * (t.id - 2) : 0;
    // the little toe turns in: rolled so its nail faces out a little, its tip toward the fourth (varus)
    const latA = Math.sign(dot(t.across, scl(lat, -medialSign))) || 1;
    const roll = t.id === 5 ? 0.3 : t.id === 4 ? 0.1 : 0, yaw = t.id === 5 ? 0.07 : 0;
    // the fat pad under the tip: a soft bulge down and forward under the distal phalanx
    const pad = t.id === 1 ? 0.0011 : 0.0009 - 0.00005 * (t.id - 2), padDir = unit(add(scl(t.up, -1), scl(t.axis, 0.15)));
    const pivot = add(t.tip, scl(t.axis, lesser ? t.joints[1] : t.joints[0]));
    const cc = Math.cos(curl), ss = Math.sin(curl);
    // (two passes: the curled, padded toe is lifted back so its pad stands where the tip stood, its middle joint
    // rising into the knuckle of a toe that grips: a curl never drives the tip into the ground)
    const moved: [number, V3, number][] = [];
    let drop = 0;
    for (const i of t.verts) {
      const p = Pd(i), s0 = dot(sub(p, t.tip), t.axis);
      const u = smooth((s0 + 0.62 * L) / (0.62 * L));                  // 0 at the proximal joint .. 1 at the tip
      if (u <= 0) continue;
      const rel = sub(p, add(t.tip, scl(t.axis, s0)));                   // off the toe's centre line
      const c = dot(rel, t.across), h = dot(rel, t.up);
      let q = add(p, add(scl(t.across, -c * tau * u), scl(t.up, -h * flat * u)));
      if (curl) {
        // the distal part turned down about the proximal joint's across axis (weight eased in past the joint)
        const w = smooth((s0 - (pivot === t.tip ? 0 : t.joints[1])) / (0.25 * L));
        const d = sub(q, pivot), da = dot(d, t.axis), du = dot(d, t.up), dc = dot(d, t.across);
        const na = da * Math.cos(curl * w) + du * Math.sin(curl * w), nu = -da * Math.sin(curl * w) + du * Math.cos(curl * w);
        q = add(pivot, add(add(scl(t.axis, na), scl(t.up, nu)), scl(t.across, dc)));
      }
      if (roll || yaw) {
        const w = smooth((s0 - t.joints[1]) / (0.3 * L)), cr = Math.cos(roll * w), sr = Math.sin(roll * w), cy = Math.cos(yaw * w), sy = Math.sin(yaw * w);
        const ctr = add(t.tip, scl(t.axis, dot(sub(q, t.tip), t.axis))), rr = sub(q, ctr), c2 = dot(rr, t.across), h2 = dot(rr, t.up), a2 = dot(rr, t.axis);
        q = add(ctr, add(add(scl(t.across, c2 * cr + h2 * sr * latA), scl(t.up, h2 * cr - c2 * sr * latA)), scl(t.axis, a2)));
        const pv = add(t.tip, scl(t.axis, t.joints[1])), d = sub(q, pv), da = dot(d, t.axis), dc = dot(d, t.across), m = -latA;
        q = add(q, add(scl(t.axis, da * cy - dc * sy * m - da), scl(t.across, dc * cy + da * sy * m - dc)));
      }
      {
        // the pad: under the centre line, centred a fifth of the toe back from the tip
        const sP2 = dot(sub(q, t.tip), t.axis), rel2 = sub(q, add(t.tip, scl(t.axis, sP2))), h3 = dot(rel2, t.up) / Math.max(1e-4, t.width);
        const k = pad * Math.exp(-(((sP2 + 0.2 * L) / (0.16 * L)) ** 2)) * smooth((-h3 - 0.12) / 0.3);
        if (k > 0) q = add(q, scl(padDir, k));
      }
      if (p[1] < floorY0 + 0.004) drop = Math.max(drop, Math.min(p[1], floorY0 + 0.004) - q[1]);
      moved.push([i, q, curl ? smooth((s0 - t.joints[1]) / (0.25 * L)) : 1]);
    }
    for (const [i, q0, wl] of moved) {
      const p = Pd(i);
      let q: V3 = [q0[0], q0[1] + drop * wl, q0[2]];
      // never under the floor (the pad may come down to it, no further)
      { const lim = Math.min(p[1], floorY0 + 0.0008); if (q[1] < lim) q = [q[0], lim, q[2]]; }
      disp[i * 3]! += q[0] - p[0]; disp[i * 3 + 1]! += q[1] - p[1]; disp[i * 3 + 2]! += q[2] - p[2];
    }
    if (curl) {
      // the tip and frame follow the curl (the nail is laid on the curled toe)
      const d = sub(t.tip, pivot), da = dot(d, t.axis), du = dot(d, t.up);
      t.tip = add(pivot, add(scl(t.axis, da * cc + du * ss), scl(t.up, -da * ss + du * cc)));
      const ax = unit(add(scl(t.axis, cc), scl(t.up, -ss))), upv = unit(add(scl(t.axis, ss), scl(t.up, cc)));
      t.axis = ax; t.up = upv;
    }
    if (roll || yaw) {
      // the frame follows the turn (the nail is laid on the turned toe)
      const cr = Math.cos(roll), sr = Math.sin(roll), cy = Math.cos(yaw), sy = Math.sin(yaw), m = -latA;
      const up2 = unit(add(scl(t.up, cr), scl(t.across, sr * latA))), ac2 = unit(add(scl(t.across, cr), scl(t.up, -sr * latA)));
      t.up = up2; t.across = ac2;
      const pv = add(t.tip, scl(t.axis, t.joints[1])), d = sub(t.tip, pv), da = dot(d, t.axis);
      const ax2 = unit(add(scl(t.axis, cy), scl(t.across, sy * m)));
      t.tip = add(pv, scl(ax2, da)); t.across = unit(sub(t.across, scl(ax2, dot(t.across, ax2)))); t.axis = ax2;
    }
    t.tip = [t.tip[0], t.tip[1] + drop, t.tip[2]];
  }
  // the gaps: per neighbour pair, the closest any skin of one toe comes to the other's (signed along its normals)
  const TOE_GAP = 0.0005;
  const distalOf = toes.map((t) => t.verts.filter((i) => dot(sub(Pd(i), t.tip), t.axis) > -0.75 * t.length));
  const medial = scl(lat, medialSign);
  const alOf = (i: number) => dot(sub(Pd(i), ball), fwd);
  const rampOf = (t: Toe, f0: number) => t.verts.map((i) => smooth((dot(sub(P0(i), t.tip), t.axis) + t.length) / (f0 * t.length)));
  const longR = toes.map((t) => rampOf(t, 0.7)), shortR = toes.map((t) => rampOf(t, 0.12)), webR = toes.map((t) => rampOf(t, 0.04));
  const moveToe = (k: number, d: number, R: number[][]) => toes[k]!.verts.forEach((i, m) => { const w = R[k]![m]! * d; disp[i * 3]! += medial[0] * w; disp[i * 3 + 2]! += medial[2] * w; });
  /** the gap profile of toe a against toe b: per 2 mm station by reach (web -> tip), the least distance of a's skin to b's */
  const ST = 0.002;
  const profile = (a: number, b: number) => {
    const t = toes[a]!, nb = distalOf[b]!, B = nb.map(Pd);
    const tipA = dot(sub(t.tip, ball), fwd), webA = tipA - t.length, nS = Math.max(2, Math.ceil(t.length / ST) + 1);
    const gap = new Float64Array(nS).fill(Infinity), near = nearestIn(B, 0.006);
    for (const i of t.verts) {
      const p = Pd(i), st = Math.round((alOf(i) - webA) / ST); if (st < 0 || st >= nS) continue;
      const [best, bd] = near(p);
      if (best >= 0) gap[st] = Math.min(gap[st]!, Math.min(Math.sqrt(bd), dot(sub(p, B[best]!), N0(nb[best]!))));
    }
    return { gap, webA, nS };
  };
  const target = (u: number) => 0.0003 + 0.0006 * u;                  // touching at the base, a hair open at the tips
  const tip0 = toes.map((t) => [disp[t.tipI * 3]!, disp[t.tipI * 3 + 2]!]);
  // 1. the toes come together about the second toe (the foot's axis): the big toe a little laterally, the lesser toes
  //    medially, each by its gap's typical excess over the distal half, eased in along the toe (the web stays)
  const typical = (a: number, b: number) => {
    const { gap, nS } = profile(a, b), v: number[] = [];
    for (let j = Math.floor(nS * 0.4); j < nS; j++) if (Number.isFinite(gap[j]!)) v.push(gap[j]! - target(j / (nS - 1)));
    // (the least excess over the distal half: a rigid move never closes past the nearest point)
    return v.length ? Math.max(0, Math.min(...v)) : 0;
  };
  moveToe(0, -Math.min(0.0015, typical(0, 1) * 0.6), longR);
  let acc = 0;
  for (let k = 2; k < 5; k++) { acc += Math.min(0.003, typical(k, k - 1) * 0.85); moveToe(k, acc, longR); }
  // 2. what is left, station by station, half from each toe of the pair (short ease: closes up to the web)
  for (let pass = 0; pass < 3; pass++) for (let k = 1; k < 5; k++) {
    const { gap, webA, nS } = profile(k, k - 1);
    const want = new Float64Array(nS);
    for (let j = 0; j < nS; j++) want[j] = Number.isFinite(gap[j]!) ? Math.max(0, Math.min(0.003, gap[j]! - target(j / (nS - 1)))) : 0;
    const sm = new Float64Array(nS);
    for (let j = 0; j < nS; j++) { let mn = Infinity, v = 0, w = 0; for (let d = -2; d <= 2; d++) { const jj = Math.max(0, Math.min(nS - 1, j + d)); mn = Math.min(mn, want[jj]!); v += want[jj]! * (3 - Math.abs(d)); w += 3 - Math.abs(d); } sm[j] = Math.min(v / w, mn + 0.0003); }
    const at = (i: number) => { const x = (alOf(i) - webA) / ST, j0 = Math.max(0, Math.min(nS - 1, Math.floor(x))), j1 = Math.min(nS - 1, j0 + 1), fr = Math.max(0, Math.min(1, x - j0)); return sm[j0]! * (1 - fr) + sm[j1]! * fr; };
    const mvA = toes[k]!.verts.map(at), mvB = toes[k - 1]!.verts.map(at);
    // (the big toe holds its line on the first metatarsal: the second toe closes to it alone)
    const share = k === 1 ? 1 : 0.5;
    toes[k]!.verts.forEach((i, m) => { const d = share * mvA[m]! * shortR[k]![m]!; disp[i * 3]! += medial[0] * d; disp[i * 3 + 2]! += medial[2] * d; });
    if (k > 1) toes[k - 1]!.verts.forEach((i, m) => { const d = -0.5 * mvB[m]! * shortR[k - 1]![m]!; disp[i * 3]! += medial[0] * d; disp[i * 3 + 2]! += medial[2] * d; });
  }
  toes.forEach((t, k) => { t.tip = add(t.tip, [disp[t.tipI * 3]! - tip0[k]![0]!, 0, disp[t.tipI * 3 + 2]! - tip0[k]![1]!]); });
  // 3. the sides meet: a toe's skin that faces its neighbour comes out to it (toes press together, flattening where
  //    they touch: seen from above a line between them, not a V of floor), half from each, eased over the skin
  const inToe = new Uint8Array(n); for (const t of toes) for (const i of t.verts) inToe[i] = 1;
  for (let pass = 0; pass < 6; pass++) {
    const add3 = new Float64Array(n * 3);
    for (let a = 0; a < 5; a++) for (const b of [a - 1, a + 1]) {
      if (b < 0 || b > 4) continue;
      const Bi = toes[b]!.verts, B = Bi.map(Pd), t = toes[a]!;
      const near = nearestIn(B, 0.005);
      t.verts.forEach((i, m) => {
        const w0 = webR[a]![m]!; if (w0 <= 0 || dot(N0(i), t.up) > 0.55) return;
        const p = Pd(i), [best, bd] = near(p);
        if (best < 0) return;
        const to = sub(B[best]!, p), r0 = Math.sqrt(bd), dir = scl(to, 1 / Math.max(1e-9, r0));
        const facing = dot(N0(i), dir); if (facing < 0.2) return;
        if (t.id === 1) return;                                        // (the big toe holds; its neighbour comes to it)
        // the gap is the distance off the neighbour's skin along ITS normal (a vertex distance overstates it on a
        // coarse mesh); a neighbour turned away gives no push
        const gap = Math.min(r0, Math.max(0, -dot(to, N0(Bi[best]!))));
        const mv = Math.min(0.0015, Math.max(0, (gap - 0.00025) * 0.5)) * smooth((facing - 0.2) / 0.4) * w0;
        add3[i * 3]! += dir[0] * mv; add3[i * 3 + 1]! += dir[1] * mv * 0.3; add3[i * 3 + 2]! += dir[2] * mv;
      });
    }
    for (let it = 0; it < 2; it++) {
      const nx = add3.slice();
      for (let i = 0; i < n; i++) { if (!inToe[i]) continue; const nbs = adj[i]!; let x = 0, y = 0, z = 0; for (const j of nbs) { x += add3[j * 3]!; y += add3[j * 3 + 1]!; z += add3[j * 3 + 2]!; } const k = nbs.length || 1; nx[i * 3] = 0.6 * add3[i * 3]! + 0.4 * x / k; nx[i * 3 + 1] = 0.6 * add3[i * 3 + 1]! + 0.4 * y / k; nx[i * 3 + 2] = 0.6 * add3[i * 3 + 2]! + 0.4 * z / k; }
      add3.set(nx);
    }
    for (let i = 0; i < n * 3; i++) disp[i]! += add3[i]!;
  }
  // 4. never into a neighbour: any toe skin past its neighbour's (along the neighbour's normal) goes back out, half
  //    from each side (a few passes: the meshes are coarse and the pushes above are estimates)
  for (let pass = 0; pass < 8; pass++) {
    let moved = 0;
    for (let a = 0; a < 5; a++) for (let b = 0; b < 5; b++) {
      if (b === a) continue;
      const tb = toes[b]!, Bi = tb.verts.filter((w) => dot(sub(Pd(w), tb.tip), tb.axis) > -0.6 * tb.length), B = Bi.map(Pd);
      const near = nearestIn(B, 0.003);
      for (const i of toes[a]!.verts) {
        const p = Pd(i), [best] = near(p);
        if (best < 0) continue;
        const nq = N0(Bi[best]!), d = dot(sub(p, B[best]!), nq);
        if (d >= 0.00005) continue;
        const k = (0.00005 - d) * 0.6;
        disp[i * 3]! += nq[0] * k; disp[i * 3 + 1]! += nq[1] * k; disp[i * 3 + 2]! += nq[2] * k; moved = Math.max(moved, k);
      }
    }
    if (moved < 0.00002) break;
  }

  // ---------------------------------------------------------------- a thong's post: the first two toes part round it
  if (r.thong) {
    // the post is a flat strip across the cleft: push the skin of the two toes off its plane (across only), most at
    // the cleft and fading over a few mm along and up, so the toes part round it as they do round a real post;
    // the post stands in the body's own cleft (footToeGap, as the shoe places it): each toe's skin inside the post's
    // footprint (its length along the foot, base to top) must keep half a post off the post's plane, on its own side
    const gp = toeGap, ax = gp.across, half = THONG_POST.thick / 2 + 0.0006;
    const sx = 0.005, sz = 0.012;
    for (let pass = 0; pass < 3; pass++) for (const t of [toes[0]!, toes[1]!]) {
      const side = t.id === 1 ? -1 : 1;                                      // the big toe goes medial, the second lateral
      let need = 0;
      for (const i of t.verts) {
        const p = Pd(i), d = sub(p, gp.base), a = dot(d, ax), z = dot(d, fwd);
        if (Math.abs(z) > THONG_POST.wide / 2 + 0.001 || p[1] < gp.base[1] || p[1] > gp.top[1] + 0.001) continue;
        need = Math.max(need, half - side * a);
      }
      if (need <= 0) continue;
      for (const i of t.verts) {
        const p = Pd(i), d = sub(p, gp.base);
        const a = dot(d, ax), z = dot(d, fwd), y = p[1] - gp.top[1];
        const k = need * Math.exp(-(a * a) / (sx * sx) - (z * z) / (sz * sz)) * (y > 0 ? Math.exp(-(y * y) / (0.004 * 0.004)) : 1);
        disp[i * 3]! += ax[0] * side * k; disp[i * 3 + 2]! += ax[2] * side * k;
      }
    }
  }

  // ---------------------------------------------------------------- nails
  const addP: number[] = [], addN: number[] = [], addIdx: number[] = [], addMat: number[] = [], addNail: number[] = [];
  const attT: number[] = [], attB: number[] = [], attO: number[] = [], addSkinN: number[] = [], addToe: number[] = [];
  const triOfToe = toes.map((t) => { const set = new Set(t.verts), out: number[] = []; for (let q = 0; q < nt; q++) if (set.has(I[q * 3]!) || set.has(I[q * 3 + 1]!) || set.has(I[q * 3 + 2]!)) out.push(q); return out; });
  const hitSkin = (o: V3, d: V3, tris: number[]): { p: V3; n: V3; tri: number; u: number; v: number } | null => {
    let best: { p: V3; n: V3; tri: number; u: number; v: number } | null = null, bt = Infinity;
    for (const q of tris) {
      const a = I[q * 3]!, b = I[q * 3 + 1]!, c = I[q * 3 + 2]!;
      const h = rayTri(o, d, Pd(a), Pd(b), Pd(c));
      if (h && h[0] < bt) {
        bt = h[0]; const w = 1 - h[1] - h[2];
        const nn = unit(add(add(scl(N0(a), w), scl(N0(b), h[1])), scl(N0(c), h[2])));
        best = { p: add(o, scl(d, h[0])), n: nn, tri: q, u: h[1], v: h[2] };
      }
    }
    return best;
  };
  /** attach an added point to a skin triangle: barycentrics of its foot on the triangle + offset in the frame */
  // (after the bed has sunk: the region's final rest positions)
  const Pf = (i: number): V3 => add(Pd(i), scl(N0(i), -bedSink[i]!));
  const attach = (p: V3, q: number, skinN: boolean) => {
    const a = Pf(I[q * 3]!), b = Pf(I[q * 3 + 1]!), c = Pf(I[q * 3 + 2]!);
    const e1 = sub(b, a), e2 = sub(c, a), nq = unit(cross(e1, e2));
    const w0 = sub(p, a), h = dot(w0, nq), pl = sub(w0, scl(nq, h));
    const d00 = dot(e1, e1), d01 = dot(e1, e2), d11 = dot(e2, e2), d20 = dot(pl, e1), d21 = dot(pl, e2), den = d00 * d11 - d01 * d01;
    let u = (d11 * d20 - d01 * d21) / den, v = (d00 * d21 - d01 * d20) / den;
    // clamp into the triangle, keep the rest as a tangent offset
    const uc = Math.max(0, Math.min(1, u)), vc = Math.max(0, Math.min(1 - uc, v));
    const foot = add(a, add(scl(e1, uc), scl(e2, vc)));
    const off = sub(p, foot);
    const T = unit(e1), B = cross(nq, T);
    // in the frame of the interpolated normal (what poseBarefoot rebuilds)
    const wv = 1 - uc - vc;
    const ni = unit(add(add(scl(N0(I[q * 3]!), wv), scl(N0(I[q * 3 + 1]!), uc)), scl(N0(I[q * 3 + 2]!), vc)));
    const Ti = unit(sub(T, scl(ni, dot(T, ni)))), Bi = cross(ni, Ti);
    attT.push(I[q * 3]!, I[q * 3 + 1]!, I[q * 3 + 2]!); attB.push(uc, vc); attO.push(dot(off, ni), dot(off, Ti), dot(off, Bi));
    addSkinN.push(skinN ? 1 : 0);
    void u; void v; void B;
  };
  const pushV = (p: V3, n: V3, mat: number, nail: [number, number, number, number], q: number, skinN: boolean, toe: number) => {
    addP.push(...p); addN.push(...n); addMat.push(mat); addNail.push(...nail); pendQ.push(q); pendS.push(skinN); addToe.push(toe);
    return n0 + addP.length / 3 - 1;
  };
  const pendQ: number[] = [], pendS: boolean[] = [];
  const n0 = n;
  const bedSink = new Float64Array(n);
  const nailInfo: [number, number, number][] = toes.map(() => [0, 0, 0]), plateMm: [number, number][] = toes.map(() => [0, 0]);                                  // the bed's sink per region vertex (m)
  for (const t of toes) {
    const bigT = t.id === 1, W = t.width;
    const sH = -(bigT ? 0.0022 : 0.0016);                              // the hyponychium, back from the tip
    // the nail sits on the dorsum: probe across, a third of the way back, for where the skin turns past ~55 deg
    let dors = 0; const edges: number[] = [];
    for (const sg of [-1, 1]) {
      let edge = 0.05 * W;
      for (let c = 0; c <= 0.6 * W; c += 0.0003) {
        const o = add(add(add(t.tip, scl(t.axis, sH - 0.3 * W)), scl(t.across, sg * c)), scl(t.up, 0.012));
        const h = hitSkin(o, scl(t.up, -1), triOfToe[t.id - 1]!);
        if (!h || dot(h.n, t.up) < 0.6) break;
        edge = c;
      }
      dors += edge; edges.push(edge);
    }
    const cOff = (edges[1]! - edges[0]!) / 2;                          // the dorsum's ridge, off the toe's axis
    // the plate from the distal phalanx (the shared nail law, nail-plate.ts): the toe's width across the nail's station
    let dlo = 1, dhi = -1;
    for (const i of t.verts) { const d = sub(Pd(i), t.tip), s = dot(d, t.axis); if (s < -0.15 * t.length && s > -0.35 * t.length && dot(N0(i), t.up) > -0.3) { const c = dot(d, t.across); dlo = Math.min(dlo, c); dhi = Math.max(dhi, c); } }
    const distalW = dhi > dlo ? dhi - dlo : 0.8 * W;
    const size = nailPlateSize(bigT ? "hallux" : "toe", distalW, dors);
    nailInfo[t.id - 1] = [distalW, size.width, size.bed];
    const nailW = size.width, hw = nailW / 2;
    const bedL = size.bed;                                             // root -> hyponychium
    const sP = sH - bedL, sF = sH + r.nailFree * (bigT ? 1 : 0.7);
    const thick = bigT ? 0.00055 : 0.0004, sink = thick * 0.75;
    const S = bigT ? 13 : 9, V = bigT ? 12 : 9, cCurve = bigT ? 0.08 : 0.06, dive = 0;   // (the plate's C-curve; the bed sinks with it)
    // the outline: the root a convex arc (the cuticle), the sides a gentle taper, the free edge by shape
    // (the big toe's a shield: a deeper cuticle arc and a root narrower than its free edge; never a box)
    const s0 = (c: number) => sP + (bigT ? 0.3 : 0.22) * bedL * c * c;
    const s1 = (c: number) => {
      const a = Math.abs(c);
      return r.nailShape === "square" ? sF - 0.0006 * Math.pow(a, 8) / 1 - 0.0004 * smooth((a - 0.8) / 0.2)
        : r.nailShape === "round" ? sF - 0.42 * hw * (1 - Math.sqrt(Math.max(0, 1 - a * a)))
        : sF - 0.18 * hw * (1 - Math.sqrt(Math.max(0, 1 - a * a))) - 0.0005 * smooth((a - 0.75) / 0.25);
    };
    // the plate's half width along it: the law's shape (a root narrower than the free edge), never past the toe's own
    // dorsum at that station (a toe narrows to its tip: the plate stays on its top, inside the lateral folds, instead
    // of wrapping down its sides); past the hyponychium the free edge keeps the last on-skin width
    const law = (v: number) => hw * ((bigT ? 0.8 : 0.86) + (bigT ? 0.2 : 0.14) * smooth(v * 1.6));
    const NT = 12, hwTab: number[] = [];
    for (let k = 0; k < NT; k++) {
      const v = k / (NT - 1), sv = s0(0) + (s1(0) - s0(0)) * v;
      if (sv > sH - 0.0004 && hwTab.length) { hwTab.push(hwTab[hwTab.length - 1]!); continue; }
      let e = Infinity;
      for (const sg of [-1, 1]) {
        let edge = 0.2 * hw;
        for (let c = 0; c <= 0.7 * W; c += 0.0002) {
          const h = hitSkin(add(add(add(t.tip, scl(t.axis, sv)), scl(t.across, cOff + sg * c)), scl(t.up, 0.012)), scl(t.up, -1), triOfToe[t.id - 1]!);
          if (!h || dot(h.n, t.up) < 0.45) break;
          edge = c;
        }
        e = Math.min(e, edge);
      }
      hwTab.push(Math.min(law(v), 0.9 * e));
    }
    const halfW = (v: number) => { const x = clamp01(v) * (NT - 1), k = Math.min(NT - 2, Math.floor(x)), f = x - k; return hwTab[k]! * (1 - f) + hwTab[k + 1]! * f; };
    plateMm[t.id - 1] = [2 * halfW(0.5) * 1000, (sF - sP) * 1000];
    const base = (c: number, s: number): V3 => add(add(t.tip, scl(t.axis, s)), scl(t.across, c + cOff));
    // the plate's underside on the (sunk) skin: rays down the toe's up axis; past the hyponychium, carried on straight
    const grid: { p: V3; n: V3; q: number; s: number; c: number }[][] = [];
    for (let i = 0; i < S; i++) {
      const cu = 2 * i / (S - 1) - 1, col: typeof grid[0] = [];
      for (let j = 0; j < V; j++) {
        const v = j / (V - 1), s = s0(cu) + (s1(cu) - s0(cu)) * v, c = cu * halfW(v);
        if (s <= sH - 0.0002 || col.length < 2) {                         // (on the bed: right out to the hyponychium)
          let h = null as ReturnType<typeof hitSkin>, cc = c;
          for (let k = 0; k < (col.length < 2 ? 6 : 1) && !h; k++, cc *= 0.85) h = hitSkin(add(base(cc, s), scl(t.up, 0.012)), scl(t.up, -1), triOfToe[t.id - 1]!);
          // (the plate's C-curve: a nail is more curved across than the skin under it, its sides dipping into the
          // lateral folds; a ray that missed the falling side drops further, as the side it stands for)
          if (h) { col.push({ p: add(add(add(h.p, scl(h.n, -sink + 0.00004)), scl(t.across, c - cc)), scl(t.up, -cCurve * hw * cu * cu - dive * smooth((Math.abs(cu) - 0.78) / 0.22) - 0.6 * Math.abs(c - cc))), n: h.n, q: h.tri, s, c }); continue; }
        }
        // free edge (or a miss): on from the last two rows, a nail grows near straight (a slight droop, never a claw)
        const a = col[col.length - 1]!, b = col[col.length - 2] ?? a;
        const dd = sub(a.p, b.p), da = dot(dd, t.axis);
        // (a trimmed nail follows the tip's curve a little past it: its free edge droops with the bed it left)
        const slope = Math.max(-0.6, Math.min(0, da > 1e-6 ? dot(dd, t.up) / da : 0)) - 0.08;
        const ds = s - a.s;
        let pe = add(add(a.p, scl(t.axis, ds)), add(scl(t.up, slope * ds), scl(t.across, c - a.c)));
        // (never under the tip's skin: where the curled, padded tip still rises under the free edge, the plate rides it)
        const hs = hitSkin(add(pe, scl(t.up, 0.012)), scl(t.up, -1), triOfToe[t.id - 1]!);
        if (hs) { const over = dot(sub(hs.p, pe), t.up) + 0.00012; if (over > 0) pe = add(pe, scl(t.up, over)); }
        col.push({ p: pe, n: a.n, q: a.q, s, c });
      }
      grid.push(col);
    }
    // sink the bed: skin vertices inside the root and the sides, down by the sink; a 0.8 mm ramp outside
    for (const i of t.verts) {
      const d = sub(Pd(i), t.tip), s = dot(d, t.axis), c = dot(d, t.across) - cOff;
      if (dot(N0(i), t.up) < 0.2) continue;
      const v = clamp01((s - sP) / (sF - sP)), hwv = halfW(v);
      const inS = Math.min(s - s0(c / hw), sH - s), inC = hwv - Math.abs(c);
      const k = smooth(1 + Math.min(inS, inC) / 0.0016);   // (a 1.6 mm ramp: wider than the skin's triangles, so no edge of skin cuts the plate)
      bedSink[i] = Math.max(bedSink[i]!, (sink + cCurve * hw * Math.min(1, (c / hwv) ** 2)) * k);   // (the bed follows the plate's C-curve)
    }
    // the plate: top, underside, walls (closed); thicker at the root, thin at the free edge
    const top: number[][] = [], bot: number[][] = [];
    for (let i = 0; i < S; i++) {
      top.push([]); bot.push([]);
      for (let j = 0; j < V; j++) {
        const g = grid[i]![j]!, v = j / (V - 1), cu = 2 * i / (S - 1) - 1;
        const past = (g.s - sH) * 1000;
        // the plate's own transverse arch on top of the dorsum's (a nail is more curved than the skin under it)
        const arch = (bigT ? 0.0004 : 0.0002) * (1 - cu * cu);
        // (a clean thin rim: the plate thins toward the free edge and to its sides, never a block edge)
        const th = thick * (1 - 0.5 * smooth((past + 0.6) / 1.2)) * (0.4 + 0.6 * Math.sqrt(Math.max(0, 1 - cu * cu)));
        const tp = add(g.p, scl(g.n, th + arch));
        top[i]!.push(pushV(tp, g.n, 1, [cu, v, past, 0], g.q, false, t.id));
        bot[i]!.push(pushV(add(g.p, scl(g.n, 0.00002)), scl(g.n, -1), 1, [cu, v, past, 1], g.q, false, t.id));
      }
    }
    const loc = (gi: number) => gi - n0;
    for (let i = 0; i < S - 1; i++) for (let j = 0; j < V - 1; j++) {
      const a = top[i]![j]!, b = top[i + 1]![j]!, c = top[i + 1]![j + 1]!, d = top[i]![j + 1]!;
      addIdx.push(a, c, b, a, d, c);
      const e = bot[i]![j]!, fb = bot[i + 1]![j]!, g2 = bot[i + 1]![j + 1]!, h2 = bot[i]![j + 1]!;
      addIdx.push(e, fb, g2, e, g2, h2);
    }
    // the walls: own vertices (a crisp edge), the ring round the outline
    const ring: [number, number][] = [];
    for (let i = 0; i < S; i++) ring.push([i, 0]);
    for (let j = 1; j < V; j++) ring.push([S - 1, j]);
    for (let i = S - 2; i >= 0; i--) ring.push([i, V - 1]);
    for (let j = V - 2; j >= 1; j--) ring.push([0, j]);
    const wt: number[] = [], wb: number[] = [];
    for (const [i, j] of ring) {
      const vt = top[i]![j]!, vb = bot[i]![j]!;
      const pt: V3 = [addP[loc(vt) * 3]!, addP[loc(vt) * 3 + 1]!, addP[loc(vt) * 3 + 2]!], pb: V3 = [addP[loc(vb) * 3]!, addP[loc(vb) * 3 + 1]!, addP[loc(vb) * 3 + 2]!];
      const g = grid[i]![j]!, cu = 2 * i / (S - 1) - 1, v = j / (V - 1);
      const out = unit(add(scl(t.across, j === 0 || j === V - 1 ? 0 : Math.sign(cu)), scl(t.axis, j === 0 ? -1 : j === V - 1 ? 1 : 0)));
      wt.push(pushV(pt, out, 1, [cu, v, (g.s - sH) * 1000, 2], g.q, false, t.id));
      wb.push(pushV(pb, out, 1, [cu, v, (g.s - sH) * 1000, 2], g.q, false, t.id));
    }
    for (let k = 0; k < ring.length; k++) { const k2 = (k + 1) % ring.length; addIdx.push(wt[k]!, wb[k]!, wb[k2]!, wt[k]!, wb[k2]!, wt[k2]!); }
    // the fold: over the root and up the sides (fading out toward the free edge): skin outside -> crest -> tucked over
    // (the fourth and fifth toes' lateral fold hoods over the plate's side: their small nails sit half-buried)
    const hoodL = ((NAIL_FOLD_HOOD[t.id - 1] ?? 0) + NAIL_FOLD_TUCK) * 2 * halfW(0.3), hoodM = NAIL_FOLD_TUCK * 2 * halfW(0.3), latA = Math.sign(dot(t.across, scl(lat, -medialSign))) || 1;
    const vSide = bigT ? 0.62 : (NAIL_FOLD_HOOD[t.id - 1] ?? 0) > 0.1 ? 0.65 : 0.55, path: [number, number][] = [];
    for (let j = Math.round(vSide * (V - 1)); j >= 1; j--) path.push([0, j]);
    for (let i = 0; i < S; i++) path.push([i, 0]);
    for (let j = 1; j <= Math.round(vSide * (V - 1)); j++) path.push([S - 1, j]);
    const rows: number[][] = [];
    path.forEach(([i, j], k) => {
      const g = grid[i]![j]!, v = j / (V - 1), cu = 2 * i / (S - 1) - 1;
      const vt = top[i]![j]!, pt: V3 = [addP[loc(vt) * 3]!, addP[loc(vt) * 3 + 1]!, addP[loc(vt) * 3 + 2]!];
      const prev = path[Math.max(0, k - 1)]!, nxt = path[Math.min(path.length - 1, k + 1)]!;
      const tg = unit(sub(grid[nxt[0]]![nxt[1]]!.p, grid[prev[0]]![prev[1]]!.p));
      let out = unit(cross(tg, g.n)); if (dot(out, sub(g.p, base(0, (sP + sH) / 2))) < 0) out = scl(out, -1);
      const fade = j === 0 ? 1 : 1 - smooth(v / vSide - 0.15);
      const crest = (j === 0 ? 0.00032 : 0.00022) * (0.35 + 0.65 * fade) * (bigT ? 1 : 0.8);
      // the outer row on the skin (1.8 mm out: a gentle rise to the crest), its own normal the skin's
      const o0 = add(add(g.p, scl(out, 0.0018)), scl(g.n, 0.012));
      const h0 = hitSkin(o0, scl(g.n, -1), triOfToe[t.id - 1]!);
      const r0: V3 = h0 ? add(h0.p, scl(h0.n, -0.00006)) : add(g.p, scl(out, 0.0018));   // just under the skin: the fold grows out of it
      const n0v = h0 ? h0.n : g.n;
      // the hood: on the lateral side the fold rolls in over the plate (most at the root, easing off to the free edge)
      // (each side's fold covers its share; the root row eases between them over the corners)
      const sd = Math.sign(cu) || 1, hood = sd === latA ? hoodL : hoodM;
      const hd = j === 0 ? hood * smooth((Math.abs(cu) - 0.2) / 0.8) : hood * (1 - 0.6 * v / vSide);
      // (over the plate: the plate rises inward from its dived, C-curved edge; the fold rides that height plus its own)
      const ci = Math.max(0, Math.abs(cu) - hd / hw), rise = cCurve * hw * (cu * cu - ci * ci) + dive * (smooth((Math.abs(cu) - 0.78) / 0.22) - smooth((ci - 0.78) / 0.22));
      const hv = scl(t.across, -sd * hd), hu = 0.00025 * Math.min(1, hd / 0.0005) + rise;
      const r1 = add(add(add(pt, scl(out, 0.00018)), hv), scl(g.n, crest + hu));
      const r2 = add(add(add(pt, scl(out, -0.00032 * (0.4 + 0.6 * fade))), hv), scl(g.n, 0.00005 + crest * 0.25 + hu * 0.6));
      const r3 = add(add(add(pt, scl(out, -0.00042 * (0.4 + 0.6 * fade))), hv), scl(g.n, -0.0002 + rise));
      const q0 = h0 ? h0.tri : g.q;
      const fl: [number, number, number, number] = [cu, v, -1, 3];
      rows.push([pushV(r0, n0v, 3, fl, q0, true, t.id), pushV(r1, g.n, 3, fl, g.q, false, t.id), pushV(r2, g.n, 3, fl, g.q, false, t.id), pushV(r3, g.n, 3, fl, g.q, false, t.id)]);
    });
    // wind the fold outward (its face normal with the skin's at the outer row)
    const AP = (gi: number): V3 => [addP[loc(gi) * 3]!, addP[loc(gi) * 3 + 1]!, addP[loc(gi) * 3 + 2]!];
    const mid = Math.floor(rows.length / 2), qa = rows[mid]![0]!, qb = rows[mid]![1]!, qd = rows[mid + 1]![0]!;
    const fnrm = cross(sub(AP(qd), AP(qa)), sub(AP(qb), AP(qa)));
    const flip = dot(fnrm, [addN[loc(qa) * 3]!, addN[loc(qa) * 3 + 1]!, addN[loc(qa) * 3 + 2]!]) < 0;
    for (let k = 0; k < rows.length - 1; k++) for (let m = 0; m < 3; m++) {
      const a = rows[k]![m]!, b = rows[k]![m + 1]!, c = rows[k + 1]![m + 1]!, d = rows[k + 1]![m]!;
      if (flip) addIdx.push(a, c, d, a, b, c); else addIdx.push(a, d, c, a, c, b);
    }
  }

  for (let k = 0; k < pendQ.length; k++) attach([addP[k * 3]!, addP[k * 3 + 1]!, addP[k * 3 + 2]!], pendQ[k]!, pendS[k]!);
  // ---------------------------------------------------------------- the region's final displacement (form + bed) in each vertex's frame
  const ref = new Uint32Array(n), dispL = new Float32Array(n * 3);
  for (let i = 0; i < n; i++) {
    const nn = N0(i);
    const d: V3 = add([disp[i * 3]!, disp[i * 3 + 1]!, disp[i * 3 + 2]!], scl(nn, -bedSink[i]!));
    const nb = adj[i]![0] ?? i; ref[i] = nb;
    const T = unit(sub(sub(P0(nb), P0(i)), scl(nn, dot(sub(P0(nb), P0(i)), nn)))), B = cross(nn, T);
    dispL[i * 3] = dot(d, nn); dispL[i * 3 + 1] = dot(d, T); dispL[i * 3 + 2] = dot(d, B);
  }

  // ---------------------------------------------------------------- assemble + attributes
  const na = addP.length / 3, N = n + na;
  const positions = new Float32Array(N * 3), normals = new Float32Array(N * 3), weights = new Float32Array(N * 3);
  const mat = new Float32Array(N), crease = new Float32Array(N * 4), zone = new Float32Array(N * 4), nail = new Float32Array(N * 4);
  for (let i = 0; i < n; i++) {
    const p = add(P0(i), [disp[i * 3]!, disp[i * 3 + 1]!, disp[i * 3 + 2]!]), nn = N0(i), pp = add(p, scl(nn, -bedSink[i]!));
    positions.set(pp, i * 3); normals.set(nn, i * 3);
    for (let k = 0; k < 3; k++) weights[i * 3 + k] = f.weights[i * 3 + k]!;
  }
  for (let k = 0; k < na; k++) {
    positions.set(addP.slice(k * 3, k * 3 + 3), (n + k) * 3); normals.set(addN.slice(k * 3, k * 3 + 3), (n + k) * 3);
    mat[n + k] = addMat[k]!; nail.set(addNail.slice(k * 4, k * 4 + 4), (n + k) * 4);
    const [a, b, c] = [attT[k * 3]!, attT[k * 3 + 1]!, attT[k * 3 + 2]!], u = attB[k * 2]!, v = attB[k * 2 + 1]!, w = 1 - u - v;
    for (let j = 0; j < 3; j++) weights[(n + k) * 3 + j] = f.weights[a * 3 + j]! * w + f.weights[b * 3 + j]! * u + f.weights[c * 3 + j]! * v;
  }
  // the skin's zones and the toes' joints, for every vertex (added ones from their attachment's first corner)
  const floorY = f.heelContact[1]!;
  const zoneOf = (p: V3, nn: V3, lab: number): [number, number, number, number] => {
    const pl = smooth((-nn[1] - 0.25) / 0.45) * smooth(1 - (p[1] - floorY - 0.004) / 0.02);
    const heel = pl * smooth(1 - len(sub([p[0], 0, p[2]], [f.heelContact[0]!, 0, f.heelContact[2]! + 0.02])) / 0.035);
    const ballPad = pl * smooth(1 - Math.abs(dot(sub(p, ball), fwd) + 0.003) / 0.022) * (lab ? 0.3 : 1);
    const toePad = lab ? smooth((-nn[1] + 0.1) / 0.5) : 0;
    return [pl, heel * r.callus * 1.4, ballPad * (0.4 + 0.6 * r.callus), toePad];
  };
  const creaseOf = (p: V3, nn: V3, lab: number): [number, number, number, number] => {
    if (!lab) return [1, 1, nn[1], 0];
    const t = toes[lab - 1]!, s = dot(sub(p, t.tip), t.axis);
    return [s - t.joints[0], s - t.joints[1], dot(nn, t.up), lab];
  };
  for (let i = 0; i < N; i++) {
    const src = i < n ? i : attT[(i - n) * 3]!;
    const lab = i < n ? label[i]! : addToe[i - n]!;
    const p: V3 = [positions[i * 3]!, positions[i * 3 + 1]!, positions[i * 3 + 2]!], nn = N0(src);
    crease.set(creaseOf(p, i < n ? nn : [normals[i * 3]!, normals[i * 3 + 1]!, normals[i * 3 + 2]!], lab), i * 4);
    zone.set(zoneOf(P0(src), nn, lab), i * 4);
    if (i >= n && mat[i] === 1) { const pm = plateMm[lab - 1] ?? [0, 0]; zone.set([pm[0], pm[1], 0, 0], i * 4); }   // a plate: its size (mm), for the polish's clip
  }
  // the added parts' normals from their own triangles (the fold's outer row keeps the skin's)
  const idxAll = new Uint32Array(I.length + addIdx.length);
  idxAll.set(Array.from(I as ArrayLike<number>), 0); idxAll.set(addIdx, I.length);
  recomputeAddedNormals(positions, normals, idxAll, I.length, n, Uint8Array.from(addSkinN), mat);
  const ms = (typeof performance !== "undefined" ? performance.now() : Date.now()) - t0;
  const toeInfo: ToeInfo[] = toes.map((t) => ({ id: t.id, tip: t.tip, axis: t.axis, up: t.up, across: t.across, web: -t.length, joints: t.joints, length: t.length, width: t.width, vertices: t.verts.length, distalWidth: nailInfo[t.id - 1]![0], nailWidth: nailInfo[t.id - 1]![1], nailBed: nailInfo[t.id - 1]![2] }));
  return {
    key: barefootKey(f, r), nRegion: n, positions, normals, index: idxAll, weights, mat, crease, zone, nail, toes: toeInfo,
    disp: dispL, ref, attachTri: Uint32Array.from(attT), attachBary: Float32Array.from(attB), attachOff: Float32Array.from(attO),
    skinNormal: Uint8Array.from(addSkinN), formScale, ms,
  };
}

/** Normals of the added parts from their own faces (per part: the nail plate's walls crisp, the folds smooth). */
function recomputeAddedNormals(P: Float32Array, N: Float32Array, idx: Uint32Array, from: number, n: number, skinN: Uint8Array, mat: Float32Array): void {
  const na = P.length / 3 - n, acc = new Float64Array(na * 3);
  for (let t = from; t < idx.length; t += 3) {
    const a = idx[t]!, b = idx[t + 1]!, c = idx[t + 2]!;
    const e1 = [P[b * 3]! - P[a * 3]!, P[b * 3 + 1]! - P[a * 3 + 1]!, P[b * 3 + 2]! - P[a * 3 + 2]!];
    const e2 = [P[c * 3]! - P[a * 3]!, P[c * 3 + 1]! - P[a * 3 + 1]!, P[c * 3 + 2]! - P[a * 3 + 2]!];
    const fn = cross(e1, e2);
    for (const v of [a, b, c]) if (v >= n) { acc[(v - n) * 3]! += fn[0]; acc[(v - n) * 3 + 1]! += fn[1]; acc[(v - n) * 3 + 2]! += fn[2]; }
  }
  for (let k = 0; k < na; k++) {
    if (skinN[k]) continue;
    const l = Math.hypot(acc[k * 3]!, acc[k * 3 + 1]!, acc[k * 3 + 2]!);
    if (l < 1e-20) continue;
    N[(n + k) * 3] = acc[k * 3]! / l; N[(n + k) * 3 + 1] = acc[k * 3 + 1]! / l; N[(n + k) * 3 + 2] = acc[k * 3 + 2]! / l;
    void mat;
  }
}

/**
 * The foot in a pose, from the body's posed region (its posed positions and normals, the region's vertex order):
 * the region's own displacements re-applied in each vertex's posed frame, every added vertex rebuilt on its skin
 * triangle. Out: positions and normals for buildBarefoot()'s mesh (same order and index).
 */
export function poseBarefoot(bf: BarefootMesh, posedP: ArrayLike<number>, posedN: ArrayLike<number>): { positions: Float32Array; normals: Float32Array } {
  const n = bf.nRegion, N = bf.positions.length / 3;
  const positions = new Float32Array(N * 3), normals = new Float32Array(N * 3);
  const Q = (i: number): V3 => [posedP[i * 3]!, posedP[i * 3 + 1]!, posedP[i * 3 + 2]!];
  const M = (i: number): V3 => [posedN[i * 3]!, posedN[i * 3 + 1]!, posedN[i * 3 + 2]!];
  for (let i = 0; i < n; i++) {
    const p = Q(i), nn = M(i), nb = Q(bf.ref[i]!);
    const T = unit(sub(sub(nb, p), scl(nn, dot(sub(nb, p), nn)))), B = cross(nn, T);
    const d = add(add(scl(nn, bf.disp[i * 3]!), scl(T, bf.disp[i * 3 + 1]!)), scl(B, bf.disp[i * 3 + 2]!));
    positions.set(add(p, d), i * 3); normals.set(nn, i * 3);
  }
  const R = (i: number): V3 => [positions[i * 3]!, positions[i * 3 + 1]!, positions[i * 3 + 2]!];
  for (let k = 0; k < N - n; k++) {
    const a = bf.attachTri[k * 3]!, b = bf.attachTri[k * 3 + 1]!, c = bf.attachTri[k * 3 + 2]!, u = bf.attachBary[k * 2]!, v = bf.attachBary[k * 2 + 1]!, w = 1 - u - v;
    const pa = R(a), pb = R(b), pc = R(c);
    const foot = add(add(scl(pa, w), scl(pb, u)), scl(pc, v));
    const ni = unit(add(add(scl(M(a), w), scl(M(b), u)), scl(M(c), v)));
    const e1 = sub(pb, pa), T = unit(sub(e1, scl(ni, dot(e1, ni)))), B = cross(ni, T);
    const o = bf.attachOff;
    positions.set(add(foot, add(add(scl(ni, o[k * 3]!), scl(T, o[k * 3 + 1]!)), scl(B, o[k * 3 + 2]!))), (n + k) * 3);
    if (bf.skinNormal[k]) normals.set(ni, (n + k) * 3);
  }
  recomputeAddedNormals(positions, normals, bf.index, regionTriCount(bf) * 3, n, bf.skinNormal, bf.mat);
  return { positions, normals };
}
const regionTriCount = (bf: BarefootMesh): number => { let t = 0; const I = bf.index; while (t < I.length && I[t]! < bf.nRegion && I[t + 1]! < bf.nRegion && I[t + 2]! < bf.nRegion) t += 3; return t / 3; };
