// Contact layers: which object must stay on which side of which body part.
//
// Garment layers (layers.ts) keep clothing in order on the body. Contact layers
// do the same between a posed actor and the things it touches: a seat cushion
// stays BELOW the pelvis and thighs while seated, the floor stays BELOW the
// soles, a door leaf stays OUTSIDE the body, the body stays NOT_INSIDE the car
// shell, and the pelvis MUST_TOUCH the cushion once it is supposed to be seated.
//
//   const layers = createContactLayers({
//     objects: [
//       { id: "seat.cushion", follow: "car.cabin", bound: topSurfaceFromMesh(seatTris, { up: [0, 1, 0] }) },
//       { id: "door.leaf", follow: "car.door", bound: shellFromMesh(doorTris, { thickness: .04 }) },
//       { id: "floor", follow: "world", bound: planeBound([0, 0, 0], [0, 1, 0]) },
//     ],
//     rules: [
//       "seat.cushion BELOW driver.pelvis,driver.thigh.* during descent|seated tol 12mm",
//       "floor BELOW driver.sole.* tol 4mm",
//       "door.leaf OUTSIDE driver.* except-parts driver.hand.* tol 5mm",
//       "seat.cushion MUST_TOUCH driver.pelvis during seated tol 12mm",
//     ],
//   });
//   const report = layers.check({ tick, clip, phases: ["transfer", "descent"], signals: { door: .4 },
//     transforms: { "car.cabin": cabin.matrixWorld.elements, "car.door": hinge.matrixWorld.elements },
//     body: { positions, parts, partNames } });          // posed/skinned WORLD vertices + a part per vertex
//   report.violations       // red: rule, object, part, depth (m), vertex, point, tick, clip
//   report.vertexStatus     // per body vertex: 0 clear, 1 amber (near miss), 2 red
//   contactOverlay(report)  // red/amber points + grid cells to draw on the real frame
//   log.add(report); log.worst()  // worst tick per rule x part over a whole take
//
// Bounds live in the local space of the transform they follow (a car cabin, a
// door hinge, the world), so they ride the animated object. Generated objects
// differ per seed, so derive bounds from the actual generated triangles
// (topSurfaceFromMesh, shellFromMesh, boxFromPoints, hullFromPoints) and fall
// back to primitives (planeBound, box, capsule) or overrides where needed.
//
// The detector is a grid: posed body vertices are hashed into cells; each
// object's world box selects candidate cells; one representative per cell is
// tested and only cells that could reach the threshold (by the cell diagonal,
// all distances here are 1-Lipschitz) are refined vertex by vertex, so the
// result is exact for every rendered vertex at a fraction of the cost.
// Distances are metres in the bound's space times the transform's uniform scale.

import { dcbrt, dcos, dhypot, dsin, sdBox, sdCapsule } from "@keel-engine/core";

export type V3 = readonly [number, number, number];
/** Column-major 4x4 affine (the elements of a three.js style matrixWorld). */
export type Mat4 = ArrayLike<number>;

/* ------------------------------------------------------------------ bounds */

/** A plane with "up" along normal. Optional finite rectangle (tangent, half extents) and a depth window below it. */
export interface PlaneBound { kind: "plane"; origin: V3; normal: V3; tangent?: V3 | undefined; halfExtent?: readonly [number, number] | undefined; depth?: number | undefined }
/** Oriented box: centre, half sizes along axes (default local XYZ). */
export interface BoxBound { kind: "box"; center: V3; half: V3; axes?: readonly [V3, V3, V3] }
export interface CapsuleBound { kind: "capsule"; a: V3; b: V3; radius: number }
/** Convex volume as half-spaces n.p <= d (nx, ny, nz, d per plane). */
export interface HullBound { kind: "hull"; planes: Float64Array }
/**
 * A surface sampled on a grid along `up` (e.g. the top of a cushion from its upward-facing triangles).
 * heights[c] is NaN outside the footprint. `depth`: how far below the surface still counts as "in" it.
 */
export interface HeightfieldBound {
  kind: "heightfield"; up: V3; u: V3; v: V3; u0: number; v0: number; cell: number; cols: number; rows: number;
  heights: Float32Array; depth: number;
}
/** A triangle surface with outward normals and a skin thickness: points behind a face, within `thickness`, are inside. */
export interface ShellBound {
  kind: "shell"; triangles: Float32Array; normals: Float32Array; thickness: number;
  /** Triangles are indexed this far around themselves: distances beyond it are reported as `reach` (a lower bound). */
  reach: number;
  cell: number; origin: V3; dims: readonly [number, number, number]; cells: Map<number, Uint32Array>; box: Box6;
  /**
   * Open-rim flags per triangle (shellFromMesh `openRims: "outside"`): bits 0-2 = edge AB / BC / CA used by no other
   * triangle, bits 3-5 = corner A / B / C on such a rim. A point whose nearest feature is a rim is outside.
   */
  rims?: Uint8Array;
  /**
   * Per-triangle skin thickness (shellFromMesh `measured`): the distance behind the face to the first surface facing
   * the other way (the panel's own back wall), at most `thickness`, at least the floor for a lone skin. Without it every
   * face has `thickness` of solid behind it, which a single-sided body panel does not (a calf 2 cm inboard of a sill's
   * outer skin, with no inner wall, read 2 cm "in").
   */
  faceThickness?: Float32Array;
  /**
   * Layer id per triangle (shellFromMesh `groups`): each layer (a garment, the skin under it) decides inside from its
   * own nearest face, and the point is inside if any layer says so. One nearest face over all layers misses a point
   * between a jacket and the shirt under it (nearest = the shirt's outside).
   */
  layer?: Uint16Array;
  layers?: number;
  /**
   * Confirm every "inside" by ray parity (shellFromMesh `confirm`): 4 rays perpendicular to the nearest segment of
   * this bone axis, inside only if at least 3 cross the layer an odd number of times. The nearest-face sign alone
   * cannot tell a point behind a stray inward-wound sheet (a waistband lining, a collar, a pocket) from a point in
   * the body; a skin wrapped round a bone is closed across the bone, so parity across it can.
   */
  confirm?: { axis: readonly V3[]; stamp: Uint32Array; mark: number };
}
export type ContactBound = PlaneBound | BoxBound | CapsuleBound | HullBound | HeightfieldBound | ShellBound;
/** [minX, minY, minZ, maxX, maxY, maxZ] */
export type Box6 = [number, number, number, number, number, number];

const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const crossV = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const normalize = (a: V3): V3 => {
  const l = dhypot(a[0], a[1], a[2]);
  if (!(l > 0) || !Number.isFinite(l)) throw new RangeError("Contact layers need a finite nonzero direction");
  return [a[0] / l, a[1] / l, a[2] / l];
};
const emptyBox = (): Box6 => [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity];
const grow = (b: Box6, x: number, y: number, z: number) => {
  if (x < b[0]) b[0] = x; if (y < b[1]) b[1] = y; if (z < b[2]) b[2] = z;
  if (x > b[3]) b[3] = x; if (y > b[4]) b[4] = y; if (z > b[5]) b[5] = z;
};
function tangentFrame(up: V3): [V3, V3] {
  const u = normalize(crossV(up, Math.abs(up[0]) < .9 ? [1, 0, 0] : [0, 1, 0]));
  return [u, crossV(up, u)];
}

export function planeBound(origin: V3, normal: V3, o: { tangent?: V3 | undefined; halfExtent?: readonly [number, number] | undefined; depth?: number | undefined } = {}): PlaneBound {
  return { kind: "plane", origin, normal: normalize(normal), ...o, tangent: o.tangent ? normalize(o.tangent) : undefined };
}

/** Axis-aligned box over points in the given local frame (an OBB once posed by its transform). */
export function boxFromPoints(points: ArrayLike<number>, pad = 0): BoxBound {
  const b = emptyBox();
  for (let i = 0; i + 2 < points.length; i += 3) grow(b, points[i]!, points[i + 1]!, points[i + 2]!);
  if (!(b[3] >= b[0])) throw new RangeError("boxFromPoints needs at least one point");
  return { kind: "box", center: [(b[0] + b[3]) / 2, (b[1] + b[4]) / 2, (b[2] + b[5]) / 2], half: [(b[3] - b[0]) / 2 + pad, (b[4] - b[1]) / 2 + pad, (b[5] - b[2]) / 2 + pad] };
}

/** 13 axes of a 26-DOP: faces, edges and corners of a cube. */
export const KDOP26: readonly V3[] = Object.freeze([
  [1, 0, 0], [0, 1, 0], [0, 0, 1], [1, 1, 0], [1, -1, 0], [1, 0, 1], [1, 0, -1], [0, 1, 1], [0, 1, -1], [1, 1, 1], [1, 1, -1], [1, -1, 1], [1, -1, -1],
].map(d => normalize(d as unknown as V3)));

/** Convex hull approximation (k-DOP) of points: tight on boxy generated parts, always convex, deterministic. */
export function hullFromPoints(points: ArrayLike<number>, { directions = KDOP26, pad = 0 }: { directions?: readonly V3[]; pad?: number } = {}): HullBound {
  const planes = new Float64Array(directions.length * 8);
  directions.forEach((d, k) => {
    let lo = Infinity, hi = -Infinity;
    for (let i = 0; i + 2 < points.length; i += 3) {
      const s = d[0] * points[i]! + d[1] * points[i + 1]! + d[2] * points[i + 2]!;
      if (s < lo) lo = s; if (s > hi) hi = s;
    }
    if (!(hi >= lo)) throw new RangeError("hullFromPoints needs at least one point");
    planes.set([d[0], d[1], d[2], hi + pad, -d[0], -d[1], -d[2], -lo + pad], k * 8);
  });
  return { kind: "hull", planes };
}

/** Capsule along the longest axis of the points' box, radius covering the other two. */
export function capsuleFromPoints(points: ArrayLike<number>): CapsuleBound {
  const { center: c, half: h } = boxFromPoints(points);
  const axis = h[0] >= h[1] && h[0] >= h[2] ? 0 : h[1] >= h[2] ? 1 : 2;
  const radius = dhypot(...h.filter((_, i) => i !== axis) as [number, number]);
  const a = [...c] as [number, number, number], b = [...c] as [number, number, number];
  const reach = Math.max(0, h[axis]! - radius);
  a[axis] -= reach; b[axis] += reach;
  return { kind: "capsule", a, b, radius };
}

/** A ball (a joint's contact zone, e.g. the armpit around the shoulder): a capsule of zero length. */
export function sphereBound(center: V3, radius: number): CapsuleBound {
  return { kind: "capsule", a: center, b: center, radius };
}

/**
 * Triangles of a posed mesh whose three corners all pass `keepVertex` (a body part of a labelled mesh: the right leg
 * of the jeans, the torso of a shirt), as a soup for shellFromMesh. Positions are already in the bound's space.
 */
export function subsetTriangles(position: ArrayLike<number>, index: ArrayLike<number> | null | undefined, keepVertex: (v: number) => boolean): Float32Array {
  const count = index ? index.length : position.length / 3;
  const out: number[] = [];
  for (let t = 0; t + 2 < count; t += 3) {
    const a = index ? index[t]! : t, b = index ? index[t + 1]! : t + 1, c = index ? index[t + 2]! : t + 2;
    if (!keepVertex(a) || !keepVertex(b) || !keepVertex(c)) continue;
    for (const v of [a, b, c]) out.push(position[v * 3]!, position[v * 3 + 1]!, position[v * 3 + 2]!);
  }
  return new Float32Array(out);
}

/** Triangle soup (xyz per corner) from a position buffer and optional index, optionally carried by a matrix into the bound's space. */
export function meshTriangles(position: ArrayLike<number>, index?: ArrayLike<number> | null, matrix?: Mat4, keep?: (cx: number, cy: number, cz: number) => boolean): Float32Array {
  const count = index ? index.length : position.length / 3;
  const out: number[] = [];
  const p = [0, 0, 0, 0, 0, 0, 0, 0, 0];
  for (let t = 0; t + 2 < count; t += 3) {
    for (let k = 0; k < 3; k++) {
      const i = (index ? index[t + k]! : t + k) * 3;
      const x = position[i]!, y = position[i + 1]!, z = position[i + 2]!;
      if (matrix) {
        p[k * 3] = matrix[0]! * x + matrix[4]! * y + matrix[8]! * z + matrix[12]!;
        p[k * 3 + 1] = matrix[1]! * x + matrix[5]! * y + matrix[9]! * z + matrix[13]!;
        p[k * 3 + 2] = matrix[2]! * x + matrix[6]! * y + matrix[10]! * z + matrix[14]!;
      } else { p[k * 3] = x; p[k * 3 + 1] = y; p[k * 3 + 2] = z; }
    }
    if (keep && !keep((p[0]! + p[3]! + p[6]!) / 3, (p[1]! + p[4]! + p[7]!) / 3, (p[2]! + p[5]! + p[8]!) / 3)) continue;
    out.push(...p);
  }
  return new Float32Array(out);
}

/**
 * The surface a body rests on, derived from the generated triangles: every triangle facing `up` (cosine >= minFacing)
 * is rasterised on a `cell` grid in the plane across `up`; the highest one wins. Query it with BELOW / MUST_TOUCH.
 * `depth` (default 0.15 m): a part deeper than this under the top is "under the object", not "through" it.
 */
export function topSurfaceFromMesh(triangles: ArrayLike<number>, { up = [0, 1, 0] as V3, minFacing = .5, cell = .02, depth = .15 } = {}): HeightfieldBound {
  const n = normalize(up), [u, v] = tangentFrame(n);
  const tris: number[][] = [];
  let u0 = Infinity, v0 = Infinity, u1 = -Infinity, v1 = -Infinity;
  for (let t = 0; t + 8 < triangles.length; t += 9) {
    const a: V3 = [triangles[t]!, triangles[t + 1]!, triangles[t + 2]!], b: V3 = [triangles[t + 3]!, triangles[t + 4]!, triangles[t + 5]!], c: V3 = [triangles[t + 6]!, triangles[t + 7]!, triangles[t + 8]!];
    const f = crossV([b[0] - a[0], b[1] - a[1], b[2] - a[2]], [c[0] - a[0], c[1] - a[1], c[2] - a[2]]);
    const fl = dhypot(...f);
    if (!(fl > 1e-12)) continue;
    // Winding may be either way on generated parts: an upward face is any face whose normal is near +-up; take the top by height.
    if (Math.abs(dot(f, n)) / fl < minFacing) continue;
    const q = [a, b, c].flatMap(p => [dot(p, u), dot(p, v), dot(p, n)]);
    for (let k = 0; k < 3; k++) { u0 = Math.min(u0, q[k * 3]!); u1 = Math.max(u1, q[k * 3]!); v0 = Math.min(v0, q[k * 3 + 1]!); v1 = Math.max(v1, q[k * 3 + 1]!); }
    tris.push(q);
  }
  if (!tris.length) throw new RangeError("topSurfaceFromMesh found no triangle facing up");
  const cols = Math.max(1, Math.ceil((u1 - u0) / cell) + 1), rows = Math.max(1, Math.ceil((v1 - v0) / cell) + 1);
  const heights = new Float32Array(cols * rows).fill(NaN);
  const put = (cu: number, cv: number, h: number) => {
    if (cu < 0 || cv < 0 || cu >= cols || cv >= rows) return;
    const k = cv * cols + cu;
    if (!(heights[k]! >= h)) heights[k] = h;
  };
  for (const q of tris) {
    const [au, av, ah, bu, bv, bh, cu, cv, ch] = q as [number, number, number, number, number, number, number, number, number];
    const det = (bv - cv) * (au - cu) + (cu - bu) * (av - cv);
    const lo = [Math.floor((Math.min(au, bu, cu) - u0) / cell), Math.floor((Math.min(av, bv, cv) - v0) / cell)];
    const hi = [Math.ceil((Math.max(au, bu, cu) - u0) / cell), Math.ceil((Math.max(av, bv, cv) - v0) / cell)];
    for (let gv = lo[1]!; gv <= hi[1]!; gv++) for (let gu = lo[0]!; gu <= hi[0]!; gu++) {
      const pu = u0 + (gu + .5) * cell, pv = v0 + (gv + .5) * cell;
      if (Math.abs(det) < 1e-14) continue;
      const w0 = ((bv - cv) * (pu - cu) + (cu - bu) * (pv - cv)) / det;
      const w1 = ((cv - av) * (pu - cu) + (au - cu) * (pv - cv)) / det;
      const w2 = 1 - w0 - w1;
      if (w0 < -1e-6 || w1 < -1e-6 || w2 < -1e-6) continue;
      put(gu, gv, w0 * ah + w1 * bh + w2 * ch);
    }
    // Sliver triangles can miss every cell centre: their corners still mark their cells.
    for (let k = 0; k < 3; k++) put(Math.floor((q[k * 3]! - u0) / cell), Math.floor((q[k * 3 + 1]! - v0) / cell), q[k * 3 + 2]!);
  }
  return { kind: "heightfield", up: n, u, v, u0, v0, cell, cols, rows, heights, depth };
}

/** The underside of a mesh (a roof, a door's lower edge) for ABOVE: the same heightfield seen from below. */
export function bottomSurfaceFromMesh(triangles: ArrayLike<number>, o: { down?: V3; minFacing?: number; cell?: number; depth?: number | undefined } = {}): HeightfieldBound {
  return topSurfaceFromMesh(triangles, { up: o.down ?? [0, -1, 0], minFacing: o.minFacing, cell: o.cell, depth: o.depth } as any);
}

/**
 * A panel surface with thickness, derived from the generated triangles (a car body, a door leaf).
 * Outward normals come from the winding; pass `outward` vertex normals (per corner, same layout as triangles) to orient
 * faces whose winding disagrees with the renderer's normals.
 */
/**
 * Rim flags for an open mesh (see ShellBound.rims). shellFromMesh uses them by default (`openRims: "outside"`): a skin
 * has no inside past its own border. Generated car panels are single-sided and open (a sill's top edge, a door's
 * lower edge): a foot over the sill or a head under a lifted door read up to the full thickness "inside" from the
 * rim face's normal. `openRims: "face-sign"` keeps the old reading.
 */
/**
 * Rim flags for an open mesh (see ShellBound.rims). Vertices are welded by position (0.01 mm), so split UV seams
 * do not count as rims.
 */
export function meshRims(triangles: ArrayLike<number>): Uint8Array {
  const count = Math.floor(triangles.length / 9), ids = new Int32Array(count * 3), weld = new Map<string, number>();
  for (let v = 0; v < count * 3; v++) {
    const k = `${Math.round(triangles[v * 3]! * 1e5)},${Math.round(triangles[v * 3 + 1]! * 1e5)},${Math.round(triangles[v * 3 + 2]! * 1e5)}`;
    let id = weld.get(k); if (id === undefined) weld.set(k, id = weld.size); ids[v] = id;
  }
  const edge = (a: number, b: number) => a < b ? a * 4194304 + b : b * 4194304 + a;
  const uses = new Map<number, number>();
  for (let t = 0; t < count; t++) for (let e = 0; e < 3; e++) { const k = edge(ids[t * 3 + e]!, ids[t * 3 + (e + 1) % 3]!); uses.set(k, (uses.get(k) ?? 0) + 1); }
  const rimVertex = new Uint8Array(weld.size), out = new Uint8Array(count);
  for (let t = 0; t < count; t++) for (let e = 0; e < 3; e++) {
    const a = ids[t * 3 + e]!, b = ids[t * 3 + (e + 1) % 3]!;
    if (uses.get(edge(a, b)) === 1) { out[t]! |= 1 << e; rimVertex[a] = rimVertex[b] = 1; }
  }
  for (let t = 0; t < count; t++) for (let c = 0; c < 3; c++) if (rimVertex[ids[t * 3 + c]!]) out[t]! |= 8 << c;
  return out;
}

export function shellFromMesh(triangles: ArrayLike<number>, { thickness = .03, cell = .04, reach: reachIn, outward, openRims = "outside", groups, confirm, measured }: { thickness?: number; cell?: number; reach?: number; outward?: ArrayLike<number>; openRims?: "outside" | "face-sign"; groups?: readonly number[]; confirm?: { axis: readonly V3[] }; measured?: { floor?: number; search?: number } } = {}): ShellBound {
  // The detector's grid cells are 1 cm by default (diagonal 1.7 cm): index far enough that a skipped cell is provably clear.
  const reach = Math.max(reachIn ?? thickness + .025, thickness);
  const count = Math.floor(triangles.length / 9);
  if (!count) throw new RangeError("shellFromMesh needs triangles");
  const tri = Float32Array.from(triangles as ArrayLike<number>).subarray(0, count * 9);
  const normals = new Float32Array(count * 3);
  const box = emptyBox();
  for (let t = 0; t < count; t++) {
    const o = t * 9;
    const e1: V3 = [tri[o + 3]! - tri[o]!, tri[o + 4]! - tri[o + 1]!, tri[o + 5]! - tri[o + 2]!];
    const e2: V3 = [tri[o + 6]! - tri[o]!, tri[o + 7]! - tri[o + 1]!, tri[o + 8]! - tri[o + 2]!];
    let f = crossV(e1, e2);
    const l = dhypot(...f) || 1;
    f = [f[0] / l, f[1] / l, f[2] / l];
    if (outward) {
      const s = (outward[o]! + outward[o + 3]! + outward[o + 6]!) * f[0] + (outward[o + 1]! + outward[o + 4]! + outward[o + 7]!) * f[1] + (outward[o + 2]! + outward[o + 5]! + outward[o + 8]!) * f[2];
      if (s < 0) f = [-f[0], -f[1], -f[2]];
    }
    normals.set(f, t * 3);
    for (let k = 0; k < 3; k++) grow(box, tri[o + k * 3]!, tri[o + k * 3 + 1]!, tri[o + k * 3 + 2]!);
  }
  const origin: V3 = [box[0] - reach, box[1] - reach, box[2] - reach];
  const dims: [number, number, number] = [0, 1, 2].map(a => Math.max(1, Math.ceil((box[a + 3]! - box[a]! + 2 * reach) / cell))) as any;
  const lists = new Map<number, number[]>();
  for (let t = 0; t < count; t++) {
    const o = t * 9;
    const lo = [0, 1, 2].map(a => Math.max(0, Math.floor((Math.min(tri[o + a]!, tri[o + 3 + a]!, tri[o + 6 + a]!) - reach - origin[a]!) / cell)));
    const hi = [0, 1, 2].map(a => Math.min(dims[a]! - 1, Math.floor((Math.max(tri[o + a]!, tri[o + 3 + a]!, tri[o + 6 + a]!) + reach - origin[a]!) / cell)));
    for (let z = lo[2]!; z <= hi[2]!; z++) for (let y = lo[1]!; y <= hi[1]!; y++) for (let x = lo[0]!; x <= hi[0]!; x++) {
      const key = x + dims[0] * (y + dims[1] * z);
      let list = lists.get(key);
      if (!list) lists.set(key, list = []);
      list.push(t);
    }
  }
  const cells = new Map<number, Uint32Array>();
  for (const [k, list] of lists) cells.set(k, Uint32Array.from(list));
  const shell: ShellBound = { kind: "shell", triangles: tri, normals, thickness, reach, cell, origin, dims, cells, box };
  if (openRims === "outside") shell.rims = meshRims(tri);
  if (groups && groups.length > 1) {
    const layer = new Uint16Array(count);
    let t = 0;
    groups.forEach((g, i) => { for (const end = Math.min(count, t + g); t < end; t++) layer[t] = i; });
    shell.layer = layer; shell.layers = groups.length;
  }
  if (confirm && confirm.axis.length) shell.confirm = { axis: confirm.axis, stamp: new Uint32Array(count), mark: 0 };
  if (measured) shell.faceThickness = measureFaceThickness(shell, Math.min(measured.floor ?? .005, thickness), Math.max(thickness, measured.search ?? .25));
  return shell;
}

/**
 * Each face's skin: from its centroid straight back (against its outward normal) to the first face that points the other
 * way (a double wall's inner face, a closed part's far side), within `search`, clamped to [floor, thickness]; nothing
 * behind it within `search`: a lone skin, `floor`. Several samples per face
 * (centroid and the three corner-centroid midpoints): the thinnest wins, so a back wall under part of a large face counts.
 */
function measureFaceThickness(b: ShellBound, floor: number, search: number): Float32Array {
  const T = b.triangles, N = b.normals, count = T.length / 9, out = new Float32Array(count);
  const seen = new Uint32Array(count); let mark = 0;
  const step = b.cell / 2;
  for (let t = 0; t < count; t++) {
    const o = t * 9, nx = N[t * 3]!, ny = N[t * 3 + 1]!, nz = N[t * 3 + 2]!;
    const gx = (T[o]! + T[o + 3]! + T[o + 6]!) / 3, gy = (T[o + 1]! + T[o + 4]! + T[o + 7]!) / 3, gz = (T[o + 2]! + T[o + 5]! + T[o + 8]!) / 3;
    let thin = search, hit = false;
    for (let s = 0; s < 4; s++) {
      const ox = s ? (gx + T[o + (s - 1) * 3]!) / 2 : gx, oy = s ? (gy + T[o + (s - 1) * 3 + 1]!) / 2 : gy, oz = s ? (gz + T[o + (s - 1) * 3 + 2]!) / 2 : gz;
      mark++;
      for (let d = 0; d <= thin + step; d += step) {
        const px = ox - nx * d, py = oy - ny * d, pz = oz - nz * d;
        const cx = Math.floor((px - b.origin[0]) / b.cell), cy = Math.floor((py - b.origin[1]) / b.cell), cz = Math.floor((pz - b.origin[2]) / b.cell);
        if (cx < 0 || cy < 0 || cz < 0 || cx >= b.dims[0] || cy >= b.dims[1] || cz >= b.dims[2]) continue;
        const list = b.cells.get(cx + b.dims[0] * (cy + b.dims[1] * cz)); if (!list) continue;
        for (let k = 0; k < list.length; k++) {
          const u = list[k]!; if (u === t || seen[u] === mark) continue; seen[u] = mark;
          if (N[u * 3]! * nx + N[u * 3 + 1]! * ny + N[u * 3 + 2]! * nz >= 0) continue;   // not facing back toward this face
          const h = rayTriangle(ox, oy, oz, -nx, -ny, -nz, T, u * 9);
          if (h > 1e-6 && h <= thin) { thin = h; hit = true; }
        }
      }
    }
    // (a back wall within `search` (25 cm): the gap, capped at `thickness`; none: a lone skin, the floor)
    out[t] = hit ? Math.min(b.thickness, Math.max(floor, thin)) : floor;
  }
  return out;
}
/** Möller–Trumbore: distance along the ray to triangle o, or Infinity. */
function rayTriangle(ox: number, oy: number, oz: number, dx: number, dy: number, dz: number, T: Float32Array, o: number): number {
  const ax = T[o]!, ay = T[o + 1]!, az = T[o + 2]!;
  const e1x = T[o + 3]! - ax, e1y = T[o + 4]! - ay, e1z = T[o + 5]! - az, e2x = T[o + 6]! - ax, e2y = T[o + 7]! - ay, e2z = T[o + 8]! - az;
  const px = dy * e2z - dz * e2y, py = dz * e2x - dx * e2z, pz = dx * e2y - dy * e2x, det = e1x * px + e1y * py + e1z * pz;
  if (Math.abs(det) < 1e-12) return Infinity;
  const inv = 1 / det, sx = ox - ax, sy = oy - ay, sz = oz - az, u = (sx * px + sy * py + sz * pz) * inv;
  if (u < 0 || u > 1) return Infinity;
  const qx = sy * e1z - sz * e1y, qy = sz * e1x - sx * e1z, qz = sx * e1y - sy * e1x, v = (dx * qx + dy * qy + dz * qz) * inv;
  if (v < 0 || u + v > 1) return Infinity;
  return (e2x * qx + e2y * qy + e2z * qz) * inv;
}

/** Closest facing shell on either side of a point along a unit normal.
 * Returns an outward hit when available, or the closest inward hit. */
export function facingShellOffset(shell: ShellBound, point: V3, direction: V3, search: number): number | undefined {
  const candidates = shellProbeCandidates(shell, point, search);
  if (!candidates) return;
  const [dx, dy, dz] = direction;
  let outside = Infinity, inside = -Infinity;
  for (const t of candidates) {
    const n = t * 3;
    if (shell.normals[n]! * dx + shell.normals[n + 1]! * dy + shell.normals[n + 2]! * dz < .1) continue;
    const h = rayTriangle(...point, dx, dy, dz, shell.triangles, t * 9);
    if (h >= 0 && h <= search) outside = Math.min(outside, h);
    if (h < 0 && h >= -search) inside = Math.max(inside, h);
  }
  return outside < Infinity ? outside : inside > -Infinity ? inside : undefined;
}

function shellProbeCandidates(shell: ShellBound, [px, py, pz]: V3, search: number) {
  if (!(search > 0 && search <= shell.reach)) throw new RangeError("Shell query exceeds its indexed reach");
  const [ox, oy, oz] = shell.origin, [nx, ny, nz] = shell.dims;
  const x = Math.floor((px - ox) / shell.cell), y = Math.floor((py - oy) / shell.cell), z = Math.floor((pz - oz) / shell.cell);
  if (x < 0 || y < 0 || z < 0 || x >= nx || y >= ny || z >= nz) return;
  return shell.cells.get(x + nx * (y + ny * z));
}

/**
 * Width of an expected air channel between two posed surfaces. Cast along a
 * unit axis through the supplied point (e.g. between the actual thigh axes).
 * An open channel has opposing faces looking into that channel. A blocked
 * channel has a face pointing the wrong way, or contact at the sample.
 * Authored samples belong below a legitimate junction such as a gusset.
 */
export function measureShellChannel(shell: ShellBound, point: V3, axis: V3, search: number) {
  const candidates = shellProbeCandidates(shell, point, search);
  const [dx, dy, dz] = axis;
  let left = -Infinity, right = Infinity, leftFacing = 0, rightFacing = 0;
  let contact = false;
  for (const triangle of candidates ?? []) {
    const i = triangle * 3;
    const facing = shell.normals[i]! * dx + shell.normals[i + 1]! * dy + shell.normals[i + 2]! * dz;
    if (Math.abs(facing) < .025) continue;
    const offset = rayTriangle(...point, dx, dy, dz, shell.triangles, triangle * 9);
    if (Math.abs(offset) <= .00005) contact = true;
    if (offset < 0 && offset >= -search && offset > left) { left = offset; leftFacing = facing; }
    if (offset > 0 && offset <= search && offset < right) { right = offset; rightFacing = facing; }
  }
  const bounded = Number.isFinite(left) && Number.isFinite(right);
  const status = contact || (bounded && !(leftFacing > 0 && rightFacing < 0)) ? "blocked" :
    bounded ? "open" : "unbounded";
  return {
    status, width: status === "open" ? right - left : status === "blocked" ? 0 : null,
    left: Number.isFinite(left) ? left : null, right: Number.isFinite(right) ? right : null,
  } as const;
}

/** Closest point on triangle abc to p (Ericson). Writes into out. */
/** Closest point on triangle o into out; returns the feature: -1 face, 0-2 edge AB / BC / CA, 3-5 corner A / B / C. */
function closestOnTriangle(px: number, py: number, pz: number, t: Float32Array, o: number, out: number[]): number {
  const ax = t[o]!, ay = t[o + 1]!, az = t[o + 2]!, bx = t[o + 3]!, by = t[o + 4]!, bz = t[o + 5]!, cx = t[o + 6]!, cy = t[o + 7]!, cz = t[o + 8]!;
  const abx = bx - ax, aby = by - ay, abz = bz - az, acx = cx - ax, acy = cy - ay, acz = cz - az;
  const apx = px - ax, apy = py - ay, apz = pz - az;
  const d1 = abx * apx + aby * apy + abz * apz, d2 = acx * apx + acy * apy + acz * apz;
  const set = (x: number, y: number, z: number, f: number) => { out[0] = x; out[1] = y; out[2] = z; return f; };
  if (d1 <= 0 && d2 <= 0) return set(ax, ay, az, 3);
  const bpx = px - bx, bpy = py - by, bpz = pz - bz;
  const d3 = abx * bpx + aby * bpy + abz * bpz, d4 = acx * bpx + acy * bpy + acz * bpz;
  if (d3 >= 0 && d4 <= d3) return set(bx, by, bz, 4);
  const vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) { const w = d1 / (d1 - d3); return set(ax + abx * w, ay + aby * w, az + abz * w, 0); }
  const cpx = px - cx, cpy = py - cy, cpz = pz - cz;
  const d5 = abx * cpx + aby * cpy + abz * cpz, d6 = acx * cpx + acy * cpy + acz * cpz;
  if (d6 >= 0 && d5 <= d6) return set(cx, cy, cz, 5);
  const vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) { const w = d2 / (d2 - d6); return set(ax + acx * w, ay + acy * w, az + acz * w, 2); }
  const va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); return set(bx + (cx - bx) * w, by + (cy - by) * w, bz + (cz - bz) * w, 1); }
  const denom = 1 / (va + vb + vc), v = vb * denom, w = vc * denom;
  return set(ax + abx * v + acx * w, ay + aby * v + acy * w, az + abz * v + acz * w, -1);
}

const scratch = [0, 0, 0], foot = [0, 0, 0];
/** Distance from a point on the surface to the nearest open-rim edge among these triangles. */
function rimDistance(b: ShellBound, list: Uint32Array, p: readonly number[]): number {
  const T = b.triangles; let best = Infinity;
  for (let k = 0; k < list.length; k++) {
    const t = list[k]!, m = b.rims![t]! & 7; if (!m) continue;
    for (let e = 0; e < 3; e++) if (m & (1 << e)) {
      const a = t * 9 + e * 3, c = t * 9 + ((e + 1) % 3) * 3;
      const ex = T[c]! - T[a]!, ey = T[c + 1]! - T[a + 1]!, ez = T[c + 2]! - T[a + 2]!, l2 = ex * ex + ey * ey + ez * ez || 1;
      const u = Math.max(0, Math.min(1, ((p[0]! - T[a]!) * ex + (p[1]! - T[a + 1]!) * ey + (p[2]! - T[a + 2]!) * ez) / l2));
      const d = dhypot(p[0]! - T[a]! - ex * u, p[1]! - T[a + 1]! - ey * u, p[2]! - T[a + 2]! - ez * u);
      if (d < best) best = d;
    }
  }
  return best;
}
let layerBest = new Float64Array(16), layerSign = new Int8Array(16);
/**
 * Signed distance of a local point to a bound: negative inside (by how much), positive outside.
 * Surfaces (plane, heightfield) are solid below their top down to their depth window; outside their footprint they are +Infinity.
 * Shells report exact distances up to `reach` and `reach` beyond it (a lower bound); inside means behind a face within `thickness`.
 */
export function boundDistance(b: ContactBound, x: number, y: number, z: number): number {
  switch (b.kind) {
    case "box": {
      let px = x - b.center[0], py = y - b.center[1], pz = z - b.center[2];
      if (b.axes) { const [ax, ay, az] = b.axes; const qx = px * ax[0] + py * ax[1] + pz * ax[2], qy = px * ay[0] + py * ay[1] + pz * ay[2]; pz = px * az[0] + py * az[1] + pz * az[2]; px = qx; py = qy; }
      return sdBox(px, py, pz, b.half[0], b.half[1], b.half[2]);
    }
    case "capsule": return sdCapsule(x, y, z, b.a[0], b.a[1], b.a[2], b.b[0], b.b[1], b.b[2], b.radius);
    case "hull": {
      let d = -Infinity;
      for (let i = 0; i < b.planes.length; i += 4) { const s = b.planes[i]! * x + b.planes[i + 1]! * y + b.planes[i + 2]! * z - b.planes[i + 3]!; if (s > d) d = s; }
      return d;
    }
    case "plane": case "heightfield": {
      const h = surfaceHeight(b, x, y, z);
      if (h === undefined) return Infinity;
      const depth = b.depth ?? Infinity;
      return h < -depth ? Infinity : h;
    }
    case "shell": {
      const cx = Math.floor((x - b.origin[0]) / b.cell), cy = Math.floor((y - b.origin[1]) / b.cell), cz = Math.floor((z - b.origin[2]) / b.cell);
      if (cx < 0 || cy < 0 || cz < 0 || cx >= b.dims[0] || cy >= b.dims[1] || cz >= b.dims[2]) return b.reach;
      const list = b.cells.get(cx + b.dims[0] * (cy + b.dims[1] * cz));
      if (!list) return b.reach;
      let best = Infinity, sign = 1, bestT = -1;
      const L = b.layer && b.layers ? b.layers : 0;
      const lBest = L ? (layerBest.length >= L ? layerBest : (layerBest = new Float64Array(L * 2))) : undefined;
      const lSign = L ? (layerSign.length >= L ? layerSign : (layerSign = new Int8Array(L * 2))) : undefined;
      if (L) { lBest!.fill(Infinity, 0, L); lSign!.fill(1, 0, L); }
      for (let k = 0; k < list.length; k++) {
        const t = list[k]!;
        const feature = closestOnTriangle(x, y, z, b.triangles, t * 9, scratch);
        const dx = x - scratch[0]!, dy = y - scratch[1]!, dz = z - scratch[2]!;
        const d = dhypot(dx, dy, dz);
        // Ties (shared edges): prefer the face that says "inside", so a point under a crease is not missed.
        // Nearest to an open rim (a garment's hem or cuff, a cut-out piece's border): the face normal says nothing
        // about a point beyond the rim, so it is outside.
        const onRim = b.rims !== undefined && feature >= 0 && (b.rims[t]! & (1 << feature)) !== 0;
        const s = onRim ? 1 : dx * b.normals[t * 3]! + dy * b.normals[t * 3 + 1]! + dz * b.normals[t * 3 + 2]!;
        if (d < best - 1e-7 || (Math.abs(d - best) <= 1e-7 && s < 0)) { best = d; sign = s < 0 ? -1 : 1; bestT = t; foot[0] = scratch[0]!; foot[1] = scratch[1]!; foot[2] = scratch[2]!; }
        if (lBest) { const g = b.layer![t]!; if (d < lBest[g]! - 1e-7 || (Math.abs(d - lBest[g]!) <= 1e-7 && s < 0)) { lBest[g] = d; lSign![g] = s < 0 ? -1 : 1; } }
      }
      if (lBest) {
        // Inside any layer (confirmed, if asked): report the deepest such reading.
        let deep = -1;
        for (let g = 0; g < L; g++) if (lSign![g]! < 0 && lBest[g]! <= b.thickness && lBest[g]! > deep && (!b.confirm || parityInside(b, x, y, z, g))) deep = lBest[g]!;
        if (deep >= 0) return -deep;
        return Math.min(best, b.reach);
      }
      if (sign < 0 && best <= (b.faceThickness && bestT >= 0 ? b.faceThickness[bestT]! : b.thickness) && (!b.confirm || parityInside(b, x, y, z, -1))) {
        // An open panel's skin is a slab behind the face that ends at the panel's rim: the way out may be sideways past
        // the rim (a sole 4 mm under a sill's top edge, 3 cm inboard of the outer panel, is 4 mm in, not 3 cm).
        if (b.rims) { const r = rimDistance(b, list, foot); if (r < best) return -Math.max(r, 1e-4); }
        return -best;
      }
      return Math.min(best, b.reach);
    }
  }
}

/** Ray parity across the bone axis for a shell with `confirm` (layer -1 = all triangles). */
function parityInside(b: ShellBound, x: number, y: number, z: number, layer: number): boolean {
  const c = b.confirm!, ax = c.axis;
  // nearest axis segment direction
  let dir: V3 = [0, 1, 0], bestD = Infinity;
  for (let s = 0; s + 1 < Math.max(2, ax.length); s++) {
    const a = ax[s]!, e = ax[Math.min(s + 1, ax.length - 1)]!;
    const ab: V3 = [e[0] - a[0], e[1] - a[1], e[2] - a[2]], l2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
    if (!(l2 > 1e-12)) continue;
    const t = Math.max(0, Math.min(1, ((x - a[0]) * ab[0] + (y - a[1]) * ab[1] + (z - a[2]) * ab[2]) / l2));
    const d = dhypot(x - a[0] - ab[0] * t, y - a[1] - ab[1] * t, z - a[2] - ab[2] * t);
    if (d < bestD) { bestD = d; const l = Math.sqrt(l2); dir = [ab[0] / l, ab[1] / l, ab[2] / l]; }
  }
  const ref: V3 = Math.abs(dir[0]) < .8 ? [1, 0, 0] : [0, 0, 1];
  const u = normalize(crossV(dir, ref)), v = crossV(dir, u);
  let odd = 0;
  for (let k = 0; k < 4; k++) {
    const th = .31 + k * Math.PI / 2, ct = dcos(th), st = dsin(th);
    // a slight tilt along the bone keeps rays off shared edges of rings
    const d: V3 = [u[0] * ct + v[0] * st + dir[0] * .013, u[1] * ct + v[1] * st + dir[1] * .013, u[2] * ct + v[2] * st + dir[2] * .013];
    if (rayCrossings(b, x, y, z, d, layer) & 1) odd++;
    if (odd >= 3 || odd + (3 - k) < 3) break;
  }
  return odd >= 3;
}

/** Crossings of a ray with the shell's triangles (one layer, or all), marching its grid cells (3D DDA). */
function rayCrossings(b: ShellBound, x: number, y: number, z: number, d: V3, layer: number): number {
  const c = b.confirm!;
  if (++c.mark >= 0xffffffff) { c.stamp.fill(0); c.mark = 1; }
  const T = b.triangles, mark = c.mark;
  let ix = Math.floor((x - b.origin[0]) / b.cell), iy = Math.floor((y - b.origin[1]) / b.cell), iz = Math.floor((z - b.origin[2]) / b.cell);
  const step = [Math.sign(d[0]), Math.sign(d[1]), Math.sign(d[2])];
  const next = (i: number, p: number, o: number, dd: number) => dd > 0 ? (o + (i + 1) * b.cell - p) / dd : dd < 0 ? (o + i * b.cell - p) / dd : Infinity;
  let tx = next(ix, x, b.origin[0], d[0]), ty = next(iy, y, b.origin[1], d[1]), tz = next(iz, z, b.origin[2], d[2]);
  const dtx = d[0] ? b.cell / Math.abs(d[0]) : Infinity, dty = d[1] ? b.cell / Math.abs(d[1]) : Infinity, dtz = d[2] ? b.cell / Math.abs(d[2]) : Infinity;
  let hits = 0;
  while (ix >= 0 && iy >= 0 && iz >= 0 && ix < b.dims[0] && iy < b.dims[1] && iz < b.dims[2]) {
    const list = b.cells.get(ix + b.dims[0] * (iy + b.dims[1] * iz));
    if (list) for (let k = 0; k < list.length; k++) {
      const t = list[k]!;
      if (c.stamp[t] === mark) continue; c.stamp[t] = mark;
      if (layer >= 0 && b.layer![t] !== layer) continue;
      const o = t * 9;
      const e1x = T[o + 3]! - T[o]!, e1y = T[o + 4]! - T[o + 1]!, e1z = T[o + 5]! - T[o + 2]!;
      const e2x = T[o + 6]! - T[o]!, e2y = T[o + 7]! - T[o + 1]!, e2z = T[o + 8]! - T[o + 2]!;
      const hx = d[1] * e2z - d[2] * e2y, hy = d[2] * e2x - d[0] * e2z, hz = d[0] * e2y - d[1] * e2x;
      const a = e1x * hx + e1y * hy + e1z * hz;
      if (Math.abs(a) < 1e-14) continue;
      const f = 1 / a, sx = x - T[o]!, sy = y - T[o + 1]!, sz = z - T[o + 2]!;
      const uu = f * (sx * hx + sy * hy + sz * hz); if (uu < 0 || uu > 1) continue;
      const qx = sy * e1z - sz * e1y, qy = sz * e1x - sx * e1z, qz = sx * e1y - sy * e1x;
      const vv = f * (d[0] * qx + d[1] * qy + d[2] * qz); if (vv < 0 || uu + vv > 1) continue;
      if (f * (e2x * qx + e2y * qy + e2z * qz) > 1e-7) hits++;
    }
    if (tx <= ty && tx <= tz) { ix += step[0]!; tx += dtx; } else if (ty <= tz) { iy += step[1]!; ty += dty; } else { iz += step[2]!; tz += dtz; }
  }
  return hits;
}

/** Height of a local point above a surface along its up/normal; undefined outside the footprint. */
export function surfaceHeight(b: PlaneBound | HeightfieldBound, x: number, y: number, z: number): number | undefined {
  if (b.kind === "plane") {
    const dx = x - b.origin[0], dy = y - b.origin[1], dz = z - b.origin[2];
    if (b.halfExtent && b.tangent) {
      const bt = crossV(b.normal, b.tangent);
      if (Math.abs(dx * b.tangent[0] + dy * b.tangent[1] + dz * b.tangent[2]) > b.halfExtent[0] || Math.abs(dx * bt[0] + dy * bt[1] + dz * bt[2]) > b.halfExtent[1]) return undefined;
    }
    return dx * b.normal[0] + dy * b.normal[1] + dz * b.normal[2];
  }
  const pu = x * b.u[0] + y * b.u[1] + z * b.u[2], pv = x * b.v[0] + y * b.v[1] + z * b.v[2];
  const gu = Math.floor((pu - b.u0) / b.cell), gv = Math.floor((pv - b.v0) / b.cell);
  if (gu < 0 || gv < 0 || gu >= b.cols || gv >= b.rows) return undefined;
  const top = b.heights[gv * b.cols + gu]!;
  if (Number.isNaN(top)) return undefined;
  return x * b.up[0] + y * b.up[1] + z * b.up[2] - top;
}

/** Local box of a bound (for the broad phase). */
export function boundBox(b: ContactBound): Box6 {
  const out = emptyBox();
  switch (b.kind) {
    case "box": {
      const ax: readonly [V3, V3, V3] = b.axes ?? [[1, 0, 0], [0, 1, 0], [0, 0, 1]];
      for (let a = 0; a < 3; a++) {
        const r = Math.abs(ax[0][a as 0]) * b.half[0] + Math.abs(ax[1][a as 0]) * b.half[1] + Math.abs(ax[2][a as 0]) * b.half[2];
        out[a] = b.center[a]! - r; out[a + 3] = b.center[a]! + r;
      }
      return out;
    }
    case "capsule": for (const p of [b.a, b.b]) { grow(out, p[0] - b.radius, p[1] - b.radius, p[2] - b.radius); grow(out, p[0] + b.radius, p[1] + b.radius, p[2] + b.radius); } return out;
    case "shell": return [b.box[0] - b.thickness, b.box[1] - b.thickness, b.box[2] - b.thickness, b.box[3] + b.thickness, b.box[4] + b.thickness, b.box[5] + b.thickness];
    case "plane": {
      if (!b.halfExtent || !b.tangent) return [-Infinity, -Infinity, -Infinity, Infinity, Infinity, Infinity];
      const bt = crossV(b.normal, b.tangent), d = Math.min(b.depth ?? 1, 1e3);
      for (const su of [-1, 1]) for (const sv of [-1, 1]) for (const sn of [-d, d]) {
        grow(out, b.origin[0] + b.tangent[0] * su * b.halfExtent[0] + bt[0] * sv * b.halfExtent[1] + b.normal[0] * sn,
          b.origin[1] + b.tangent[1] * su * b.halfExtent[0] + bt[1] * sv * b.halfExtent[1] + b.normal[1] * sn,
          b.origin[2] + b.tangent[2] * su * b.halfExtent[0] + bt[2] * sv * b.halfExtent[1] + b.normal[2] * sn);
      }
      return out;
    }
    case "heightfield": {
      let lo = Infinity, hi = -Infinity;
      for (const h of b.heights) if (!Number.isNaN(h)) { if (h < lo) lo = h; if (h > hi) hi = h; }
      // Room above the top for MUST_TOUCH gaps; depth below it.
      const reachUp = .5, reachDown = Math.min(b.depth, 1e3);
      for (const cu of [0, b.cols]) for (const cv of [0, b.rows]) for (const h of [lo - reachDown, hi + reachUp]) {
        const pu = b.u0 + cu * b.cell, pv = b.v0 + cv * b.cell;
        grow(out, b.u[0] * pu + b.v[0] * pv + b.up[0] * h, b.u[1] * pu + b.v[1] * pv + b.up[1] * h, b.u[2] * pu + b.v[2] * pv + b.up[2] * h);
      }
      return out;
    }
    case "hull": {
      // Bound by the axis planes when present (k-DOPs always carry them); otherwise unbounded.
      for (let a = 0; a < 3; a++) { out[a] = -Infinity; out[a + 3] = Infinity; }
      for (let i = 0; i < b.planes.length; i += 4) {
        const nx = b.planes[i]!, ny = b.planes[i + 1]!, nz = b.planes[i + 2]!, d = b.planes[i + 3]!;
        const axis = Math.abs(nx) === 1 ? 0 : Math.abs(ny) === 1 ? 1 : Math.abs(nz) === 1 ? 2 : -1;
        if (axis < 0) continue;
        const s = [nx, ny, nz][axis as 0 | 1 | 2]!;
        const ai = axis as 0 | 1 | 2;
        if (s > 0) out[ai + 3] = Math.min(out[ai + 3]!, d); else out[ai] = Math.max(out[ai]!, -d);
      }
      return out;
    }
  }
}

/* ---------------------------------------------------------------- matrices */

/** Inverse of a column-major affine 4x4 (rotation/scale/shear + translation). */
export function invertAffine(m: Mat4): Float64Array {
  const a = m[0]!, b = m[4]!, c = m[8]!, d = m[1]!, e = m[5]!, f = m[9]!, g = m[2]!, h = m[6]!, i = m[10]!;
  const A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
  const det = a * A + b * B + c * C;
  if (!(Math.abs(det) > 1e-15)) throw new RangeError("Contact layers cannot follow a singular transform");
  const r = 1 / det;
  const o = new Float64Array(16);
  o[0] = A * r; o[4] = -(b * i - c * h) * r; o[8] = (b * f - c * e) * r;
  o[1] = B * r; o[5] = (a * i - c * g) * r; o[9] = -(a * f - c * d) * r;
  o[2] = C * r; o[6] = -(a * h - b * g) * r; o[10] = (a * e - b * d) * r;
  const tx = m[12]!, ty = m[13]!, tz = m[14]!;
  o[12] = -(o[0]! * tx + o[4]! * ty + o[8]! * tz); o[13] = -(o[1]! * tx + o[5]! * ty + o[9]! * tz); o[14] = -(o[2]! * tx + o[6]! * ty + o[10]! * tz);
  o[15] = 1;
  return o;
}
/** a * b, both column-major affine. */
export function multiplyAffine(a: Mat4, b: Mat4): Float64Array {
  const o = new Float64Array(16);
  for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) o[c * 4 + r] = a[r]! * b[c * 4]! + a[4 + r]! * b[c * 4 + 1]! + a[8 + r]! * b[c * 4 + 2]! + a[12 + r]! * b[c * 4 + 3]!;
  return o;
}
export function transformPoint(m: Mat4, p: V3): V3 {
  return [m[0]! * p[0] + m[4]! * p[1] + m[8]! * p[2] + m[12]!, m[1]! * p[0] + m[5]! * p[1] + m[9]! * p[2] + m[13]!, m[2]! * p[0] + m[6]! * p[1] + m[10]! * p[2] + m[14]!];
}
const IDENTITY = Object.freeze([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);

/** World box of a local box under an affine transform. */
function worldBox(b: Box6, m: Mat4): Box6 {
  if (!b.every(Number.isFinite)) return [-Infinity, -Infinity, -Infinity, Infinity, Infinity, Infinity];
  const out = emptyBox();
  for (let a = 0; a < 3; a++) {
    const cx = (b[0] + b[3]) / 2, cy = (b[1] + b[4]) / 2, cz = (b[2] + b[5]) / 2, hx = (b[3] - b[0]) / 2, hy = (b[4] - b[1]) / 2, hz = (b[5] - b[2]) / 2;
    const c = m[a]! * cx + m[a + 4]! * cy + m[a + 8]! * cz + m[a + 12]!;
    const r = Math.abs(m[a]!) * hx + Math.abs(m[a + 4]!) * hy + Math.abs(m[a + 8]!) * hz;
    out[a] = c - r; out[a + 3] = c + r;
  }
  return out;
}

/* ------------------------------------------------------------------- parts */

/** A named segment of the posed skeleton (thigh: hip -> knee) used to label rendered vertices. */
export interface PartSegment { name: string; a: V3; b: V3; radius?: number }

/**
 * Label each posed vertex with the nearest skeleton segment (distance minus its radius). Vertices farther than
 * `maxDistance` from every segment get `fallback`. Returns the per-vertex part index and the name table.
 */
export function labelBySegments(positions: ArrayLike<number>, segments: readonly PartSegment[], { fallback = "body", maxDistance = Infinity, names: given }: { fallback?: string; maxDistance?: number; names?: string[] } = {}) {
  const names = given ?? [];
  const id = (n: string) => { let i = names.indexOf(n); if (i < 0) { i = names.length; names.push(n); } return i; };
  const ids = segments.map(s => id(s.name)), fb = id(fallback);
  const parts = new Uint16Array(positions.length / 3);
  for (let v = 0; v < parts.length; v++) {
    const x = positions[v * 3]!, y = positions[v * 3 + 1]!, z = positions[v * 3 + 2]!;
    let best = Infinity, which = fb;
    segments.forEach((s, k) => {
      const d = sdCapsule(x, y, z, s.a[0], s.a[1], s.a[2], s.b[0], s.b[1], s.b[2], s.radius ?? 0);
      if (d < best) { best = d; which = ids[k]!; }
    });
    parts[v] = best <= maxDistance ? which : fb;
  }
  return { parts, names };
}

/** Concatenate posed vertex sets (one per mesh) with a part per vertex into one body sample. */
export function joinBody(pieces: readonly { positions: ArrayLike<number>; parts: ArrayLike<number> | number; names?: readonly string[] }[], names: string[] = []): BodySample {
  let n = 0;
  for (const p of pieces) n += p.positions.length / 3;
  const positions = new Float32Array(n * 3), parts = new Uint16Array(n);
  let at = 0;
  for (const p of pieces) {
    positions.set(p.positions as ArrayLike<number>, at * 3);
    const count = p.positions.length / 3;
    const map = (i: number) => {
      const name = p.names ? p.names[i]! : names[i]!;
      let k = names.indexOf(name); if (k < 0) { k = names.length; names.push(name); }
      return k;
    };
    if (typeof p.parts === "number") parts.fill(map(p.parts), at, at + count);
    else { const cache = new Map<number, number>(); for (let i = 0; i < count; i++) { const src = p.parts[i]!; let k = cache.get(src); if (k === undefined) cache.set(src, k = map(src)); parts[at + i] = k; } }
    at += count;
  }
  return { positions, parts, partNames: names };
}

/* ------------------------------------------------------------------- rules */

export type ContactRelation = "below" | "above" | "not-inside" | "must-touch" | "no-slide";
/** Signal test for `while door<1` style gating. */
export interface SignalTest { signal: string; op: "<" | "<=" | ">" | ">=" | "=="; value: number }
export interface ContactRule {
  id: string;
  relation: ContactRelation;
  /** The tagged object (surface or volume). */
  object: string;
  /** Body part patterns: exact names or globs with `*` ("driver.thigh.*"). */
  parts: readonly string[];
  exceptParts?: readonly string[];
  /** Objects whose volume excuses a vertex (e.g. the cabin volume inside a shell hull). */
  except?: readonly string[];
  /** Active only when the tick's phases include one of these (absent: always). */
  during?: readonly string[];
  when?: SignalTest | ((signals: Readonly<Record<string, number>>) => boolean);
  /** Allowed penetration (or gap, for must-touch), metres. */
  tolerance: number;
  /** no-slide: a vertex counts as planted while within this height of the surface (default 4 mm). */
  contact?: number | undefined;
  /** Amber band below the tolerance (default half the tolerance, at least 2 mm). */
  nearMiss?: number;
  note?: string;
}

const REL: Record<string, ContactRelation> = { BELOW: "below", ABOVE: "above", NOT_INSIDE: "not-inside", OUTSIDE: "not-inside", MUST_TOUCH: "must-touch", NO_SLIDE: "no-slide" };
const lengthOf = (s: string) => {
  const m = /^(-?[\d.]+)(mm|cm|m)?$/.exec(s);
  if (!m) throw new SyntaxError(`Contact rule: "${s}" is not a length (12mm, 1.2cm, 0.012)`);
  return Number(m[1]) * (m[2] === "mm" ? .001 : m[2] === "cm" ? .01 : 1);
};

/**
 * One rule per line, e.g.
 *   seat.cushion BELOW driver.pelvis,driver.thigh.* during descent|seated tol 12mm near 6mm
 *   door.leaf OUTSIDE driver.* except-parts driver.hand.* while door<1 tol 5mm
 *   driver.* NOT_INSIDE car.shell except car.cabin tol 1cm
 *   seat.cushion MUST_TOUCH driver.pelvis during seated tol 12mm
 *   footwell NO_SLIDE driver.sole.* tol 12mm contact 4mm
 * BELOW/ABOVE/OUTSIDE/MUST_TOUCH/NO_SLIDE read "object REL parts"; NOT_INSIDE reads "parts NOT_INSIDE object".
 * NO_SLIDE is stateful: each vertex that stays within `contact` of the surface is anchored where it landed (in the
 * surface's own space, so a moving car carries the anchor) and may not slide along it more than `tol`.
 */
export function parseContactRule(text: string, id?: string): ContactRule {
  const words = text.trim().split(/\s+/);
  const r = words.findIndex(w => w in REL);
  if (r !== 1 || words.length < 3) throw new SyntaxError(`Contact rule "${text}": expected "<object> BELOW|ABOVE|OUTSIDE|MUST_TOUCH <parts>" or "<parts> NOT_INSIDE <object>"`);
  const relation = REL[words[1]!]!;
  const partsFirst = words[1] === "NOT_INSIDE";
  const rule: ContactRule = { id: id ?? text.trim(), relation, object: partsFirst ? words[2]! : words[0]!, parts: (partsFirst ? words[0]! : words[2]!).split(","), tolerance: .005 };
  for (let i = 3; i < words.length; i += 2) {
    const key = words[i]!, value = words[i + 1];
    if (value === undefined) throw new SyntaxError(`Contact rule "${text}": ${key} needs a value`);
    if (key === "during") rule.during = value.split("|");
    else if (key === "tol") rule.tolerance = lengthOf(value);
    else if (key === "near") rule.nearMiss = lengthOf(value);
    else if (key === "contact") rule.contact = lengthOf(value);
    else if (key === "except") rule.except = value.split(",");
    else if (key === "except-parts") rule.exceptParts = value.split(",");
    else if (key === "while") {
      const m = /^([\w.-]+)(<=|>=|==|<|>)(-?[\d.]+)$/.exec(value);
      if (!m) throw new SyntaxError(`Contact rule "${text}": while ${value} is not <signal><op><number>`);
      rule.when = { signal: m[1]!, op: m[2] as SignalTest["op"], value: Number(m[3]) };
    } else throw new SyntaxError(`Contact rule "${text}": unknown clause ${key}`);
  }
  return rule;
}

const globRe = (g: string) => new RegExp("^" + g.split("*").map(s => s.replace(/[.+?^${}()|[\]\\]/g, "\\$&")).join(".*") + "$");
const testSignal = (t: SignalTest, s: Readonly<Record<string, number>>) => {
  const v = s[t.signal];
  if (v === undefined) return false;
  return t.op === "<" ? v < t.value : t.op === "<=" ? v <= t.value : t.op === ">" ? v > t.value : t.op === ">=" ? v >= t.value : v === t.value;
};

/* ---------------------------------------------------------------- detector */

export interface ContactObject {
  id: string;
  /** Omit for a dynamic object: its bound comes with each tick (`ContactTick.bounds`), e.g. a posed body part. */
  bound?: ContactBound | undefined;
  /** Key into the tick's transforms (default "world" = identity). */
  follow?: string;
  /** Extra offset inside the followed space (bound space -> followed node space). */
  offset?: Mat4;
  note?: string;
}

export interface BodySample {
  /** Posed WORLD positions of the rendered vertices (skinned/CPU-posed), xyz per vertex. */
  positions: ArrayLike<number>;
  /** Part index per vertex into partNames. */
  parts: ArrayLike<number>;
  partNames: readonly string[];
}

export interface ContactTick {
  tick: number;
  seconds?: number | undefined;
  /** Clip address for the report ("transfer@0.62"). */
  clip?: string | undefined;
  /** Active phase tags this tick (stage names plus derived ones such as "descent", "seated"). */
  phases?: readonly string[];
  signals?: Readonly<Record<string, number>>;
  /** World matrix per followed key (column-major). Missing keys: identity. */
  transforms?: Readonly<Record<string, Mat4>>;
  /** This tick's bounds for dynamic objects (and overrides for static ones). A rule whose object or `except` has no
   *  bound this tick is inactive (listed in `report.skipped`). */
  bounds?: Readonly<Record<string, ContactBound>>;
  body: BodySample;
}

export type ContactStatus = 0 | 1 | 2;
export interface ContactHit {
  rule: string; relation: ContactRelation; object: string; part: string;
  /** Penetration (below/above/not-inside) or gap beyond contact (must-touch), metres. Positive is worse. */
  depth: number; tolerance: number; status: "red" | "amber";
  vertex: number; point: V3; vertices: number; redVertices: number;
  tick: number; seconds?: number | undefined; clip?: string | undefined; phases: readonly string[];
  /** not-inside a shell: how far the object's REAL surface lies inside the part (partOverlap), m. The skin only finds
   *  the candidates; `depth` is the larger of this and the deepest vertex in the skin. */
  surfaceDepth?: number;
  /** The deepest part vertex inside the shell's skin (the broad phase), m. */
  skinDepth?: number;
}
export interface ContactCell { key: string; center: V3; size: number; status: ContactStatus; depth: number; vertices: number }
export interface ContactReport {
  tick: number; seconds?: number | undefined; clip?: string | undefined; phases: readonly string[];
  /** Worst hit per rule x part, red first. */
  hits: ContactHit[];
  violations: ContactHit[];
  nearMisses: ContactHit[];
  /** Per body vertex: 0 clear, 1 amber, 2 red. */
  vertexStatus: Uint8Array;
  /** Per body vertex: worst depth over active rules (NaN when untested). */
  vertexDepth: Float32Array;
  /** Occupied grid cells that hold an amber or red vertex. */
  cells: ContactCell[];
  /** Rules evaluated this tick (phase/when gates passed). */
  active: string[];
  /** Rules gated in but without a bound this tick (a dynamic object not supplied). */
  skipped: string[];
  positions: ArrayLike<number>;
  cell: number;
}

export interface ContactLayers {
  readonly objects: ReadonlyMap<string, ContactObject>;
  readonly rules: readonly ContactRule[];
  check(tick: ContactTick): ContactReport;
  /** Object bound -> world matrix this tick (for drawing outlines). */
  matrixOf(id: string, transforms?: ContactTick["transforms"]): Float64Array;
}

/** The grid: posed body vertices hashed into cubic cells (a linked list per cell). */
export function hashVertices(positions: ArrayLike<number>, cell: number) {
  const n = positions.length / 3;
  const head = new Map<number, number>(), next = new Int32Array(n).fill(-1);
  // 17 bits per axis (|index| < 65536 cells, 655 m at 1 cm) packed exactly in a double (51 bits).
  const B = 131072, O = 65536;
  const key = (x: number, y: number, z: number) => ((Math.floor(x / cell) + O) * B + (Math.floor(y / cell) + O)) * B + (Math.floor(z / cell) + O);
  for (let v = 0; v < n; v++) {
    const x = positions[v * 3]!, y = positions[v * 3 + 1]!, z = positions[v * 3 + 2]!;
    if (!Number.isFinite(x + y + z)) continue;
    const k = key(x, y, z);
    const h = head.get(k);
    if (h !== undefined) next[v] = h;
    head.set(k, v);
  }
  const unpack = (k: number): [number, number, number] => {
    const z = k % B, rest = (k - z) / B, y = rest % B, x = (rest - y) / B;
    return [x - O, y - O, z - O];
  };
  return { head, next, cell, unpack };
}

/**
 * How far a shell's REAL surface lies inside one body part, in the shell's space (metres). The skin a shell carries
 * (`thickness`, or the measured faceThickness) can only read a vertex as deep as the panel is thick: a shin through a
 * 1.3 cm wheel rim reads 1.3 cm at most, however far the rim passes into the shin. So, for a part the skin flagged:
 * - the part is modelled as a star around its own principal axis: 1 cm slices along the axis, 12 angular bins per
 *   slice, the bin's radius = the farthest part vertex in it (the part's outer surface in that direction);
 * - the shell's triangles near the part are sampled at about 1 cm (corners, edges and interior);
 * - a sample inside the star (in a slice the part spans, closer to the axis than that bin's surface) is inside the
 *   part, as deep as its distance to the nearest part vertex (capped by the radial depth); the deepest wins.
 * `positions` are the part's vertices already in the shell's space. Returns 0 when nothing of the surface is inside,
 * and NaN when the part has too few vertices to model (< 24).
 */
export function partOverlap(b: ShellBound, positions: ArrayLike<number>, { slice = .01, bins = 12, sample = .01 } = {}): number {
  const n = Math.floor(positions.length / 3);
  if (n < 24) return NaN;
  // principal axis (power iteration on the covariance)
  let mx = 0, my = 0, mz = 0;
  for (let i = 0; i < n; i++) { mx += positions[i * 3]!; my += positions[i * 3 + 1]!; mz += positions[i * 3 + 2]!; }
  mx /= n; my /= n; mz /= n;
  let cxx = 0, cxy = 0, cxz = 0, cyy = 0, cyz = 0, czz = 0;
  const lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < n; i++) {
    const x = positions[i * 3]! - mx, y = positions[i * 3 + 1]! - my, z = positions[i * 3 + 2]! - mz;
    cxx += x * x; cxy += x * y; cxz += x * z; cyy += y * y; cyz += y * z; czz += z * z;
    for (let k = 0; k < 3; k++) { const v = positions[i * 3 + k]!; if (v < lo[k]!) lo[k] = v; if (v > hi[k]!) hi[k] = v; }
  }
  let ax: V3 = cxx >= cyy && cxx >= czz ? [1, 0, 0] : cyy >= czz ? [0, 1, 0] : [0, 0, 1];
  for (let it = 0; it < 32; it++) ax = normalize([cxx * ax[0] + cxy * ax[1] + cxz * ax[2], cxy * ax[0] + cyy * ax[1] + cyz * ax[2], cxz * ax[0] + cyz * ax[1] + czz * ax[2]]);
  const [u, w] = tangentFrame(ax);
  let t0 = Infinity, t1 = -Infinity;
  for (let i = 0; i < n; i++) { const t = (positions[i * 3]! - mx) * ax[0] + (positions[i * 3 + 1]! - my) * ax[1] + (positions[i * 3 + 2]! - mz) * ax[2]; if (t < t0) t0 = t; if (t > t1) t1 = t; }
  const S = Math.max(1, Math.ceil((t1 - t0) / slice));
  const R = new Float32Array(S * bins);   // 0 = no vertex in that bin
  const polar = (x: number, y: number, z: number, out: number[]) => {
    const dx = x - mx, dy = y - my, dz = z - mz;
    const t = dx * ax[0] + dy * ax[1] + dz * ax[2];
    const a = dx * u[0] + dy * u[1] + dz * u[2], c = dx * w[0] + dy * w[1] + dz * w[2];
    out[0] = t; out[1] = Math.hypot(a, c); out[2] = (Math.atan2(c, a) + Math.PI) / (2 * Math.PI) * bins;
  };
  const pq = [0, 0, 0];
  for (let i = 0; i < n; i++) {
    polar(positions[i * 3]!, positions[i * 3 + 1]!, positions[i * 3 + 2]!, pq);
    const s = Math.min(S - 1, Math.floor((pq[0]! - t0) / slice)), g = Math.min(bins - 1, Math.floor(pq[2]!));
    if (pq[1]! > R[s * bins + g]!) R[s * bins + g] = pq[1]!;
  }
  // The shell's triangles near the part (its cells overlapping the part's box).
  const ci = (v: number, a: number) => Math.floor((v - b.origin[a]!) / b.cell);
  const seen = new Set<number>();
  for (let z = Math.max(0, ci(lo[2]!, 2)); z <= Math.min(b.dims[2] - 1, ci(hi[2]!, 2)); z++)
    for (let y = Math.max(0, ci(lo[1]!, 1)); y <= Math.min(b.dims[1] - 1, ci(hi[1]!, 1)); y++)
      for (let x = Math.max(0, ci(lo[0]!, 0)); x <= Math.min(b.dims[0] - 1, ci(hi[0]!, 0)); x++) {
        const list = b.cells.get(x + b.dims[0] * (y + b.dims[1] * z));
        if (list) for (const t of list) seen.add(t);
      }
  // Depth of an inside sample = its distance to the part's nearest surface vertex (a plate 3 cm into a head is 3 cm in,
  // not the head's radius), found on a 1.5 cm vertex grid in growing rings.
  const G = .015, grid = new Map<string, number[]>();
  const gk = (i: number, j: number, k: number) => `${i},${j},${k}`;
  for (let i = 0; i < n; i++) {
    const key = gk(Math.floor(positions[i * 3]! / G), Math.floor(positions[i * 3 + 1]! / G), Math.floor(positions[i * 3 + 2]! / G));
    const l = grid.get(key); if (l) l.push(i); else grid.set(key, [i]);
  }
  const maxRing = Math.ceil(Math.max(hi[0]! - lo[0]!, hi[1]! - lo[1]!, hi[2]! - lo[2]!) / G) + 1;
  const nearest = (x: number, y: number, z: number) => {
    const ci0 = Math.floor(x / G), cj0 = Math.floor(y / G), ck0 = Math.floor(z / G);
    let best = Infinity;
    for (let ring = 0; ring <= maxRing; ring++) {
      for (let i = -ring; i <= ring; i++) for (let j = -ring; j <= ring; j++) for (let k = -ring; k <= ring; k++) {
        if (Math.max(Math.abs(i), Math.abs(j), Math.abs(k)) !== ring) continue;
        const l = grid.get(gk(ci0 + i, cj0 + j, ck0 + k));
        if (l) for (const v of l) { const d = Math.hypot(positions[v * 3]! - x, positions[v * 3 + 1]! - y, positions[v * 3 + 2]! - z); if (d < best) best = d; }
      }
      if (best <= ring * G) break;
    }
    return best;
  };
  let deepest = 0;
  const T = b.triangles;
  const test = (x: number, y: number, z: number) => {
    if (x < lo[0]! || y < lo[1]! || z < lo[2]! || x > hi[0]! || y > hi[1]! || z > hi[2]!) return;
    polar(x, y, z, pq);
    if (pq[0]! < t0 || pq[0]! > t1) return;
    const s = Math.min(S - 1, Math.floor((pq[0]! - t0) / slice)), g = Math.min(bins - 1, Math.floor(pq[2]!));
    const r = R[s * bins + g]!;
    // Inside the star, and a cheap upper bound (r - radial) can still beat the deepest so far.
    if (!(r > 0 && r - pq[1]! > 0) || r - pq[1]! <= deepest) return;
    const d = nearest(x, y, z);
    if (d > deepest) deepest = Math.min(d, r - pq[1]!);
  };
  for (const t of seen) {
    const o = t * 9;
    const tlo = [0, 1, 2].map(k => Math.min(T[o + k]!, T[o + 3 + k]!, T[o + 6 + k]!)), thi = [0, 1, 2].map(k => Math.max(T[o + k]!, T[o + 3 + k]!, T[o + 6 + k]!));
    if (thi[0]! < lo[0]! || thi[1]! < lo[1]! || thi[2]! < lo[2]! || tlo[0]! > hi[0]! || tlo[1]! > hi[1]! || tlo[2]! > hi[2]!) continue;
    const edge = Math.max(Math.hypot(T[o + 3]! - T[o]!, T[o + 4]! - T[o + 1]!, T[o + 5]! - T[o + 2]!), Math.hypot(T[o + 6]! - T[o]!, T[o + 7]! - T[o + 1]!, T[o + 8]! - T[o + 2]!), Math.hypot(T[o + 6]! - T[o + 3]!, T[o + 7]! - T[o + 4]!, T[o + 8]! - T[o + 5]!));
    const k = Math.min(400, Math.max(1, Math.ceil(edge / sample)));
    for (let i = 0; i <= k; i++) for (let j = 0; j <= k - i; j++) {
      const a = i / k, c = j / k, e = 1 - a - c;
      test(e * T[o]! + a * T[o + 3]! + c * T[o + 6]!, e * T[o + 1]! + a * T[o + 4]! + c * T[o + 7]!, e * T[o + 2]! + a * T[o + 5]! + c * T[o + 8]!);
    }
  }
  return deepest;
}

export function createContactLayers({ objects, rules, cell = .01 }: { objects: readonly ContactObject[]; rules: readonly (ContactRule | string)[]; cell?: number }): ContactLayers {
  const map = new Map<string, ContactObject>();
  for (const o of objects) {
    if (map.has(o.id)) throw new RangeError(`Contact object ${o.id} is declared twice`);
    map.set(o.id, o);
  }
  const parsed = rules.map((r, i) => typeof r === "string" ? parseContactRule(r) : { ...r, id: r.id ?? `rule${i}` });
  for (const r of parsed) {
    for (const id of [r.object, ...(r.except ?? [])]) if (!map.has(id)) throw new RangeError(`Contact rule ${r.id}: no object ${id}`);
    if (!(r.tolerance >= 0)) throw new RangeError(`Contact rule ${r.id}: tolerance must be >= 0`);
    const b = map.get(r.object)!.bound?.kind;
    if (r.relation !== "not-inside" && b && b !== "plane" && b !== "heightfield") {
      throw new RangeError(`Contact rule ${r.id}: ${r.relation} needs a surface (plane or heightfield), ${r.object} is a ${b}`);
    }
  }
  const matchers = parsed.map(r => ({ parts: r.parts.map(globRe), except: (r.exceptParts ?? []).map(globRe) }));

  function matrixOf(id: string, transforms: ContactTick["transforms"] = {}) {
    const o = map.get(id)!;
    const follow = transforms[o.follow ?? "world"] ?? (o.follow && o.follow !== "world" ? undefined : IDENTITY);
    if (!follow) throw new RangeError(`Contact object ${id} follows "${o.follow}" but the tick has no such transform`);
    return o.offset ? multiplyAffine(follow, o.offset) : Float64Array.from(follow);
  }

  // no-slide anchors per rule: in-plane landing point (bound space) per body vertex, NaN = not planted.
  const anchors = new Map<string, { n: number; tick: number; at: Float64Array; since: Int32Array }>();

  function check(t: ContactTick): ContactReport {
    const { body } = t;
    const n = body.positions.length / 3;
    if (body.parts.length !== n) throw new RangeError("Contact body: one part per vertex");
    const phases = t.phases ?? [], signals = t.signals ?? {};
    const vertexStatus = new Uint8Array(n), vertexDepth = new Float32Array(n).fill(NaN);
    const grid = hashVertices(body.positions, cell);
    const diag = cell * Math.sqrt(3);
    const hits: ContactHit[] = [];
    const active: string[] = [];
    const P = body.positions;
    // Per object this tick: inverse matrix, scale, world box.
    const frames = new Map<string, { inv: Float64Array; scale: number; box: Box6 }>();
    const boundOf = (id: string) => t.bounds?.[id] ?? map.get(id)!.bound;
    const skipped: string[] = [];
    const frame = (id: string) => {
      let f = frames.get(id);
      if (!f) {
        const m = matrixOf(id, t.transforms);
        const det = m[0]! * (m[5]! * m[10]! - m[9]! * m[6]!) - m[4]! * (m[1]! * m[10]! - m[9]! * m[2]!) + m[8]! * (m[1]! * m[6]! - m[5]! * m[2]!);
        f = { inv: invertAffine(m), scale: dcbrt(Math.abs(det)), box: worldBox(boundBox(boundOf(id)!), m) };
        frames.set(id, f);
      }
      return f;
    };
    const localOf = (inv: Float64Array, v: number, out: number[]) => {
      const x = P[v * 3]!, y = P[v * 3 + 1]!, z = P[v * 3 + 2]!;
      out[0] = inv[0]! * x + inv[4]! * y + inv[8]! * z + inv[12]!;
      out[1] = inv[1]! * x + inv[5]! * y + inv[9]! * z + inv[13]!;
      out[2] = inv[2]! * x + inv[6]! * y + inv[10]! * z + inv[14]!;
    };
    const q = [0, 0, 0];

    parsed.forEach((rule, ri) => {
      if (rule.during && !rule.during.some(p => phases.includes(p))) return;
      if (rule.when && !(typeof rule.when === "function" ? rule.when(signals) : testSignal(rule.when, signals))) return;
      if (!boundOf(rule.object) || (rule.except ?? []).some(id => !boundOf(id))) { skipped.push(rule.id); return; }
      active.push(rule.id);
      const partOk = body.partNames.map(name => matchers[ri]!.parts.some(re => re.test(name)) && !matchers[ri]!.except.some(re => re.test(name)));
      const obj = { ...map.get(rule.object)!, bound: boundOf(rule.object)! };
      const f = frame(rule.object);
      const near = rule.nearMiss ?? Math.max(.002, rule.tolerance / 2);
      const amberAt = rule.tolerance - near;
      const excepts = (rule.except ?? []).map(id => ({ b: boundOf(id)!, f: frame(id) }));
      // depth of one vertex: positive = penetration (or gap for must-touch), -Infinity = not applicable
      const depthOf = (v: number): number => {
        localOf(f.inv, v, q);
        const b = obj.bound;
        if (rule.relation === "not-inside") {
          const d = boundDistance(b, q[0]!, q[1]!, q[2]!);
          return Number.isFinite(d) ? -d * f.scale : -Infinity;
        }
        const h = surfaceHeight(b as PlaneBound | HeightfieldBound, q[0]!, q[1]!, q[2]!);
        if (h === undefined) return -Infinity;
        const hs = h * f.scale;
        const window = ((b as PlaneBound).depth ?? Infinity) * f.scale;
        if (rule.relation === "below") return -hs > window ? -Infinity : -hs;
        if (rule.relation === "above") return hs > window ? -Infinity : hs;
        return hs < -window ? -Infinity : hs; // must-touch: height above the surface (gap)
      };
      const excused = (v: number) => excepts.some(e => { localOf(e.f.inv, v, q); return boundDistance(e.b, q[0]!, q[1]!, q[2]!) < 0; });
      const box = f.box;
      const worst = new Map<number, ContactHit>();
      const record = (v: number, depth: number, status: "red" | "amber") => {
        const part = body.parts[v]!;
        let h: ContactHit | undefined = worst.get(part);
        if (!h) {
          h = { rule: rule.id, relation: rule.relation, object: rule.object, part: body.partNames[part]!, depth: -Infinity, tolerance: rule.tolerance, status,
            vertex: v, point: [0, 0, 0], vertices: 0, redVertices: 0, tick: t.tick, seconds: t.seconds, clip: t.clip, phases };
          worst.set(part, h);
        }
        h.vertices++;
        if (status === "red") { h.redVertices++; h.status = "red"; }
        if (depth > h.depth) { h.depth = depth; h.vertex = v; h.point = [P[v * 3]!, P[v * 3 + 1]!, P[v * 3 + 2]!]; }
      };
      const mark = (v: number, depth: number) => {
        if (Number.isNaN(vertexDepth[v]!) || depth > vertexDepth[v]!) vertexDepth[v] = depth;
        const s: ContactStatus = depth > rule.tolerance ? 2 : depth > amberAt ? 1 : 0;
        if (s > vertexStatus[v]!) vertexStatus[v] = s;
        if (s) record(v, depth, s === 2 ? "red" : "amber");
      };

      if (rule.relation === "no-slide") {
        const b = obj.bound as PlaneBound | HeightfieldBound;
        const up = b.kind === "plane" ? b.normal : b.up;
        const band = rule.contact ?? .004;
        let state = anchors.get(rule.id);
        // A new take (fewer ticks, a different body) starts clean.
        if (!state || state.n !== n || t.tick < state.tick) anchors.set(rule.id, state = { n, tick: t.tick, at: new Float64Array(n * 3).fill(NaN), since: new Int32Array(n) });
        state.tick = t.tick;
        const seen = new Uint8Array(n);
        for (const [k, first] of grid.head) {
          const [cx, cy, cz] = grid.unpack(k);
          if ((cx + 1) * cell < box[0] || cx * cell > box[3] || (cy + 1) * cell < box[1] || cy * cell > box[4] || (cz + 1) * cell < box[2] || cz * cell > box[5]) continue;
          for (let v = first; v >= 0; v = grid.next[v]!) {
            if (!partOk[body.parts[v]!]) continue;
            localOf(f.inv, v, q);
            const h = surfaceHeight(b, q[0]!, q[1]!, q[2]!);
            if (h === undefined || Math.abs(h * f.scale) > band) continue;
            seen[v] = 1;
            // In-plane position: remove the component along the surface normal.
            const x = q[0]! - up[0] * (q[0]! * up[0] + q[1]! * up[1] + q[2]! * up[2]), y = q[1]! - up[1] * (q[0]! * up[0] + q[1]! * up[1] + q[2]! * up[2]), z = q[2]! - up[2] * (q[0]! * up[0] + q[1]! * up[1] + q[2]! * up[2]);
            if (Number.isNaN(state.at[v * 3]!)) { state.at[v * 3] = x; state.at[v * 3 + 1] = y; state.at[v * 3 + 2] = z; state.since[v] = t.tick; continue; }
            const drift = dhypot(x - state.at[v * 3]!, y - state.at[v * 3 + 1]!, z - state.at[v * 3 + 2]!) * f.scale;
            if (drift > amberAt) mark(v, drift);
          }
        }
        // Lifted vertices let go of their anchor (a rolling heel or a step is not a slide).
        for (let v = 0; v < n; v++) if (!seen[v]) state.at[v * 3] = NaN;
        hits.push(...worst.values());
        return;
      }

      if (rule.relation === "must-touch") {
        // Smallest gap over the parts in the footprint (every vertex in the box: surfaces can step, no shortcut).
        let best = Infinity, bestV = -1;
        for (const [k, first] of grid.head) {
          const [cx, cy, cz] = grid.unpack(k);
          if ((cx + 1) * cell < box[0] || cx * cell > box[3] || (cy + 1) * cell < box[1] || cy * cell > box[4] || (cz + 1) * cell < box[2] || cz * cell > box[5]) continue;
          for (let v = first; v >= 0; v = grid.next[v]!) {
            if (!partOk[body.parts[v]!]) continue;
            const g = depthOf(v);
            if (g === -Infinity) continue;
            const gap = Math.max(0, g);
            if (gap < best) { best = gap; bestV = v; }
          }
        }
        const gap = bestV < 0 ? Infinity : best;
        const status = gap > rule.tolerance ? "red" : gap > amberAt ? "amber" : undefined;
        if (status) {
          const v = bestV;
          const part = v >= 0 ? body.partNames[body.parts[v]!]! : rule.parts.join(",");
          hits.push({ rule: rule.id, relation: rule.relation, object: rule.object, part, depth: gap, tolerance: rule.tolerance, status, vertex: v,
            point: v >= 0 ? [P[v * 3]!, P[v * 3 + 1]!, P[v * 3 + 2]!] : [NaN, NaN, NaN], vertices: v >= 0 ? 1 : 0, redVertices: status === "red" ? 1 : 0,
            tick: t.tick, seconds: t.seconds, clip: t.clip, phases });
          if (v >= 0) { vertexStatus[v] = Math.max(vertexStatus[v]!, status === "red" ? 2 : 1) as ContactStatus; vertexDepth[v] = gap; }
        }
        return;
      }

      // Shells: parts with any vertex inside the skin (the broad phase) get the real-surface overlap below.
      const shellRule = rule.relation === "not-inside" && obj.bound.kind === "shell";
      const candidates = new Set<number>();
      for (const [k, first] of grid.head) {
        const [cx, cy, cz] = grid.unpack(k);
        if ((cx + 1) * cell < box[0] || cx * cell > box[3] || (cy + 1) * cell < box[1] || cy * cell > box[4] || (cz + 1) * cell < box[2] || cz * cell > box[5]) continue;
        // Volumes (box, capsule, hull, shell) are tested on one representative per cell first. A signed distance is
        // 1-Lipschitz, so no vertex of a cell is deeper than the representative plus the cell diagonal; a shell's skin
        // can only be reached by a cell within thickness + diagonal of it. Surfaces can step, so they are tested whole.
        let rep = -1;
        for (let v = first; v >= 0; v = grid.next[v]!) if (partOk[body.parts[v]!]) { rep = v; break; }
        if (rep < 0) continue;
        let d = NaN;
        if (rule.relation === "not-inside") {
          const kind = obj.bound.kind;
          d = depthOf(rep);
          if (kind === "shell") { if (-d > ((obj.bound as ShellBound).thickness * f.scale) + diag || d > (obj.bound as ShellBound).thickness * f.scale + diag) continue; }
          else if (kind === "box" || kind === "capsule" || kind === "hull") { if (d + diag <= amberAt) continue; }
        }
        for (let v = first; v >= 0; v = grid.next[v]!) {
          if (!partOk[body.parts[v]!]) continue;
          const dv = v === rep && !Number.isNaN(d) ? d : depthOf(v);
          if (shellRule && dv > 0 && !candidates.has(body.parts[v]!) && !(excepts.length && excused(v))) candidates.add(body.parts[v]!);
          if (!(dv > amberAt)) continue;
          if (excepts.length && excused(v)) continue;
          mark(v, dv);
        }
      }
      // Narrow phase (shells): depth against the real surface. A skin reads a vertex at most as deep as the panel is
      // thick, so a shin through a 1.3 cm rim read 1.3 cm wherever the rim passed through it.
      if (shellRule && candidates.size) {
        const byPart = new Map<number, number[]>(), firstOf = new Map<number, number>();
        for (const p of candidates) byPart.set(p, []);
        for (let v = 0; v < n; v++) { const l = byPart.get(body.parts[v]!); if (l) { if (!l.length) firstOf.set(body.parts[v]!, v); localOf(f.inv, v, q); l.push(q[0]!, q[1]!, q[2]!); } }
        for (const [p, pts] of byPart) {
          const real = partOverlap(obj.bound as ShellBound, pts) * f.scale;
          const h0 = worst.get(p);
          if (h0) { h0.skinDepth = h0.depth; if (Number.isNaN(real)) delete h0.surfaceDepth; else h0.surfaceDepth = real; }
          if (!(real > amberAt) || (h0 && real <= h0.depth)) continue;
          const status = real > rule.tolerance ? "red" : "amber";
          const h = h0 ?? { rule: rule.id, relation: rule.relation, object: rule.object, part: body.partNames[p]!, depth: -Infinity, tolerance: rule.tolerance, status,
            vertex: firstOf.get(p)!, point: [P[firstOf.get(p)! * 3]!, P[firstOf.get(p)! * 3 + 1]!, P[firstOf.get(p)! * 3 + 2]!] as V3, vertices: 0, redVertices: 0, tick: t.tick, seconds: t.seconds, clip: t.clip, phases, skinDepth: 0, surfaceDepth: real };
          if (!h0) worst.set(p, h);
          h.depth = real;
          if (status === "red") h.status = "red";
        }
      }
      hits.push(...worst.values());
    });

    hits.sort((a, b) => (a.status === b.status ? 0 : a.status === "red" ? -1 : 1) || b.depth - a.depth);
    // Grid cells holding flagged vertices (the heat view).
    const cells: ContactCell[] = [];
    for (const [k, first] of grid.head) {
      let status: ContactStatus = 0, depth = -Infinity, count = 0;
      for (let v = first; v >= 0; v = grid.next[v]!) {
        if (vertexStatus[v]! > status) status = vertexStatus[v] as ContactStatus;
        if (vertexStatus[v]) { count++; if (vertexDepth[v]! > depth) depth = vertexDepth[v]!; }
      }
      if (!status) continue;
      const [cx, cy, cz] = grid.unpack(k);
      cells.push({ key: `${cx},${cy},${cz}`, center: [(cx + .5) * cell, (cy + .5) * cell, (cz + .5) * cell], size: cell, status, depth, vertices: count });
    }
    return { tick: t.tick, seconds: t.seconds, clip: t.clip, phases, hits, violations: hits.filter(h => h.status === "red"), nearMisses: hits.filter(h => h.status === "amber"),
      vertexStatus, vertexDepth, cells, active, skipped, positions: body.positions, cell };
  }

  return { objects: map, rules: parsed, check, matrixOf };
}

/* ------------------------------------------------------- inspector hook */

/** One mesh exactly as the inspector rasterizes it this tick: WORLD xyz, optional index, stable id. */
export type ContactFrameMesh = { id: string; node?: unknown; position: ArrayLike<number>; index?: ArrayLike<number> | undefined };
/** Per-tick input of the seat inspector's --contacts hook (same shape as SKYWAY seat-transfer.ts ContactFrameInput). */
export type ContactFrameInput = { tick: number; seconds: number; stage: string; fraction: number; phase: string; meshes: readonly ContactFrameMesh[] };
export type ContactFrameViolation = { rule: string; id: string; vertex?: number; depth: number; severity: "red" | "amber"; part?: string; object?: string; relation?: ContactRelation };
/** Per-vertex marks per mesh id (0 none, 1 amber, 2 red) and the worst hit per rule x part. */
export type ContactFrameResult = { marks: { id: string; flags: ArrayLike<number> }[]; violations?: ContactFrameViolation[] };
export type ContactFrameEvaluator = (frame: ContactFrameInput) => ContactFrameResult & { report: ContactReport };

const drawnMasks = new WeakMap<object, Uint8Array>();
function drawnMask(m: ContactFrameMesh): Uint8Array | undefined {
  if (!m.index || typeof m.index !== "object") return undefined;
  let d = drawnMasks.get(m.index);
  if (!d) { d = new Uint8Array(m.position.length / 3); for (let i = 0; i < m.index.length; i++) d[m.index[i]!] = 1; drawnMasks.set(m.index, d); }
  return d;
}

/**
 * Adapt contact layers to the inspector's per-tick hook. `label` picks the body meshes (return undefined for the car,
 * floors, overlays) and names their vertices: one part name for the whole mesh, or a part per vertex. Only vertices the
 * index draws are tested. `context` gives the tick's phases, signals and object transforms (live engine matrices).
 */
export function createFrameEvaluator(layers: ContactLayers, {
  label, context,
}: {
  label: (mesh: ContactFrameMesh) => string | { parts: ArrayLike<number>; names: readonly string[] } | undefined;
  context: (frame: ContactFrameInput) => Pick<ContactTick, "phases" | "signals" | "transforms" | "bounds">;
}): ContactFrameEvaluator {
  return frame => {
    const names: string[] = [];
    const pieces: Parameters<typeof joinBody>[0][number][] = [];
    const owners: { id: string; vertices: Int32Array; count: number }[] = [];
    for (const mesh of frame.meshes) {
      const tag = label(mesh);
      if (tag === undefined) continue;
      const n = mesh.position.length / 3, mask = drawnMask(mesh);
      const keep: number[] = [];
      for (let v = 0; v < n; v++) if (!mask || mask[v]) keep.push(v);
      const pos = new Float32Array(keep.length * 3);
      keep.forEach((v, k) => { pos[k * 3] = mesh.position[v * 3]!; pos[k * 3 + 1] = mesh.position[v * 3 + 1]!; pos[k * 3 + 2] = mesh.position[v * 3 + 2]!; });
      if (typeof tag === "string") pieces.push({ positions: pos, parts: 0, names: [tag] });
      else pieces.push({ positions: pos, parts: keep.map(v => tag.parts[v]!), names: tag.names });
      owners.push({ id: mesh.id, vertices: Int32Array.from(keep), count: n });
    }
    const body = joinBody(pieces, names);
    const report = layers.check({ tick: frame.tick, seconds: frame.seconds, clip: `${frame.stage}@${frame.fraction.toFixed(2)}`, ...context(frame), body });
    const marks: ContactFrameResult["marks"] = [];
    const where: { id: string; vertex: number }[] = [];
    let at = 0;
    for (const o of owners) {
      const flags = new Uint8Array(o.count);
      for (let k = 0; k < o.vertices.length; k++) { flags[o.vertices[k]!] = report.vertexStatus[at + k]!; where[at + k] = { id: o.id, vertex: o.vertices[k]! }; }
      at += o.vertices.length;
      marks.push({ id: o.id, flags });
    }
    const violations = report.hits.map(h => {
      const w = h.vertex >= 0 ? where[h.vertex] : undefined;
      return { rule: h.rule, id: w?.id ?? "", ...(w ? { vertex: w.vertex } : {}), depth: h.depth, severity: h.status, part: h.part, object: h.object, relation: h.relation };
    });
    return { marks, violations, report };
  };
}

/* ----------------------------------------------------------------- overlay */

export const CONTACT_COLORS = Object.freeze({ red: [255, 40, 40] as const, amber: [255, 176, 0] as const, clear: [120, 130, 150] as const });

/** Red and amber body vertices as coloured world points (draw them over the real frame), plus the flagged grid cells. */
export function contactOverlay(report: ContactReport) {
  const pts: number[] = [], colors: number[] = [], status: number[] = [];
  for (let v = 0; v < report.vertexStatus.length; v++) {
    const s = report.vertexStatus[v]!;
    if (!s) continue;
    pts.push(report.positions[v * 3]!, report.positions[v * 3 + 1]!, report.positions[v * 3 + 2]!);
    colors.push(...(s === 2 ? CONTACT_COLORS.red : CONTACT_COLORS.amber));
    status.push(s);
  }
  return { points: new Float32Array(pts), colors: new Uint8Array(colors), status: new Uint8Array(status), cells: report.cells };
}

export interface ContactRaster { width: number; height: number; rgba: Uint8ClampedArray }
/**
 * Troubleshooting heat view: an orthographic projection of the body along `view` (right/up axes), every vertex grey,
 * flagged grid cells filled amber/red with intensity by depth, and optional object outlines (world polylines).
 */
export function contactHeatRaster(report: ContactReport, { right = [1, 0, 0] as V3, up = [0, 1, 0] as V3, width = 320, height = 320, pixel, center, outlines = [] }:
  { right?: V3; up?: V3; width?: number; height?: number; pixel?: number; center?: V3; outlines?: readonly { points: readonly V3[]; color: readonly [number, number, number] }[] } = {}): ContactRaster {
  const P = report.positions, n = P.length / 3;
  const r = normalize(right), u = normalize(up);
  let lo = [Infinity, Infinity], hi = [-Infinity, -Infinity];
  for (let v = 0; v < n; v++) {
    const a = P[v * 3]! * r[0] + P[v * 3 + 1]! * r[1] + P[v * 3 + 2]! * r[2], b = P[v * 3]! * u[0] + P[v * 3 + 1]! * u[1] + P[v * 3 + 2]! * u[2];
    lo = [Math.min(lo[0]!, a), Math.min(lo[1]!, b)]; hi = [Math.max(hi[0]!, a), Math.max(hi[1]!, b)];
  }
  const c0 = center ? [dot(center, r), dot(center, u)] : [(lo[0]! + hi[0]!) / 2, (lo[1]! + hi[1]!) / 2];
  const px = pixel ?? Math.max((hi[0]! - lo[0]!) / (width * .9), (hi[1]! - lo[1]!) / (height * .9), 1e-4);
  const rgba = new Uint8ClampedArray(width * height * 4);
  for (let i = 0; i < width * height; i++) rgba.set([14, 17, 24, 255], i * 4);
  const plot = (a: number, b: number, c: readonly number[], size = 1) => {
    const x = Math.round((a - c0[0]!) / px + width / 2), y = Math.round(height / 2 - (b - c0[1]!) / px);
    for (let dy = 0; dy < size; dy++) for (let dx = 0; dx < size; dx++) {
      const X = x + dx - (size >> 1), Y = y + dy - (size >> 1);
      if (X >= 0 && Y >= 0 && X < width && Y < height) rgba.set([c[0]!, c[1]!, c[2]!, 255], (Y * width + X) * 4);
    }
  };
  const proj = (p: V3) => [dot(p, r), dot(p, u)] as const;
  for (let v = 0; v < n; v++) if (!report.vertexStatus[v]) { const [a, b] = proj([P[v * 3]!, P[v * 3 + 1]!, P[v * 3 + 2]!]); plot(a, b, CONTACT_COLORS.clear); }
  for (const o of outlines) for (let i = 1; i < o.points.length; i++) {
    const [a0, b0] = proj(o.points[i - 1]!), [a1, b1] = proj(o.points[i]!);
    const steps = Math.max(1, Math.ceil(dhypot(a1 - a0, b1 - b0) / px));
    for (let s = 0; s <= steps; s++) plot(a0 + (a1 - a0) * s / steps, b0 + (b1 - b0) * s / steps, o.color);
  }
  const maxDepth = Math.max(...report.cells.map(c => c.depth), 1e-6);
  const cellPx = Math.max(2, Math.round(report.cell / px));
  for (const c of [...report.cells].sort((a, b) => a.status - b.status || a.depth - b.depth)) {
    const base = c.status === 2 ? CONTACT_COLORS.red : CONTACT_COLORS.amber;
    const k = .55 + .45 * Math.min(1, Math.max(0, c.depth) / maxDepth);
    const [a, b] = proj(c.center);
    plot(a, b, base.map(x => Math.round(x * k)), cellPx);
  }
  return { width, height, rgba };
}

/* --------------------------------------------------------------------- log */

export interface ContactWorst extends ContactHit {
  failingTicks: number; amberTicks: number; firstFailTick?: number; lastFailTick?: number; ticks: number;
  /** Contiguous red tick ranges with their deepest value: [firstTick, lastTick, maxDepth]. */
  spans: [number, number, number][];
  /** not-inside a shell: the deepest skin (broad-phase) reading over the take, for comparing with the real-surface depth. */
  skinMax?: number;
}

/** Worst tick per rule x part over a take (add one report per tick). */
export function createContactLog({ gap = 1 }: { gap?: number } = {}) {
  // Ticks closer than `gap` (the sampling stride) continue a span.
  const worst = new Map<string, ContactWorst>();
  let ticks = 0;
  return {
    add(report: ContactReport) {
      ticks++;
      for (const h of report.hits) {
        const key = `${h.rule}\u0000${h.part}`;
        let w = worst.get(key);
        if (!w) worst.set(key, w = { ...h, failingTicks: 0, amberTicks: 0, ticks: 0, spans: [] });
        if (h.status === "red") {
          const last = w.spans[w.spans.length - 1];
          if (last && h.tick - last[1] <= gap && h.tick >= last[1]) { last[1] = h.tick; last[2] = Math.max(last[2], h.depth); }
          else w.spans.push([h.tick, h.tick, h.depth]);
          w.failingTicks++;
          w.firstFailTick ??= h.tick;
          w.lastFailTick = h.tick;
        } else w.amberTicks++;
        if (h.skinDepth !== undefined) w.skinMax = Math.max(w.skinMax ?? -Infinity, h.skinDepth);
        const better = (h.status === "red" && w.status !== "red") || ((h.status === w.status) && h.depth > w.depth);
        if (better) Object.assign(w, { ...h, failingTicks: w.failingTicks, amberTicks: w.amberTicks, firstFailTick: w.firstFailTick, lastFailTick: w.lastFailTick, spans: w.spans, skinMax: w.skinMax });
      }
      for (const w of worst.values()) w.ticks = ticks;
    },
    /** Red first, deepest first. */
    worst(): ContactWorst[] {
      return [...worst.values()].sort((a, b) => (a.status === b.status ? 0 : a.status === "red" ? -1 : 1) || b.depth - a.depth);
    },
    failures(): ContactWorst[] { return this.worst().filter(w => w.status === "red"); },
  };
}

const cm = (m: number) => Number.isFinite(m) ? `${(m * 100).toFixed(1)}cm` : "none in reach";
/** One line per worst hit: what went through what, how far, when. */
export function formatContactHit(w: ContactHit | ContactWorst): string {
  const what = w.relation === "no-slide" ? `${w.part} slid ${cm(w.depth)} while planted on ${w.object}` : w.relation === "must-touch" ? `${w.part} gap ${cm(w.depth)} from ${w.object}` : w.relation === "not-inside" ? `${w.part} ${cm(w.depth)} inside ${w.object}`
    : w.relation === "below" ? `${w.part} ${cm(w.depth)} below the top of ${w.object}` : `${w.part} ${cm(w.depth)} above the underside of ${w.object}`;
  const when = `tick ${w.tick}${w.seconds !== undefined ? ` ${w.seconds.toFixed(3)}s` : ""}${w.clip ? ` ${w.clip}` : ""}`;
  const span = "failingTicks" in w ? ` (${w.failingTicks}/${w.ticks} ticks red${w.firstFailTick !== undefined ? `, first ${w.firstFailTick}, last ${w.lastFailTick}` : ""})` : "";
  const pt = w.point.every(Number.isFinite) ? ` at [${w.point.map(x => x.toFixed(3)).join(", ")}]` : "";
  return `${w.status === "red" ? "FAIL" : "NEAR"} ${w.rule}: ${what} (tol ${cm(w.tolerance)}) worst ${when}${pt}${span}`;
}
