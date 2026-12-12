// Wardrobe spike (P1): measurements -> patterns -> sewn, draped, layered, skinned garments -> render shells.
//
//   dressOutfit(measurements) runs the whole generator (in a worker in the browser, or in Node for gates):
//     1. cut the tee and the bomber from the body's measurements (pattern.ts);
//     2. sew and drape the tee on the A-posed body with XPBD (cloth.ts), then the bomber over the tee's layer;
//     3. squish the tee under the bomber (compression, not ballooning);
//     4. transfer skin weights from the body (closest point + diffusion where the cloth stands off the body);
//     5. settle both garments in the relaxed standing pose (the bind for walking) and on a seat (the seated corrective);
//     6. build render shells with real thickness at hems, cuffs and collars, the zip, and pattern attributes;
//     7. fingerprint every stage (SHA-256 of the Float64 state).
// Everything is a pure function of the measurements and parameters: run it twice, get the same bytes.
import { B, buildBody, mtv, mv, NB, restPose, seatedPose, seatProxy, standingPose, type Body, type M3, type Pose, type V3 } from "./body.ts";
import { buildCloth, drape, orientOutward, projectOut, squishUnder, vertexNormals, weldSeams, FAB_INDEX, type Cloth, type SDF3 } from "./cloth.ts";
import type { BodyMeasurements } from "./measure.ts";
import { bomberProgram, FABRICS, teeProgram, BOMBER_DEFAULT, TEE_DEFAULT, type BomberParams, type FitFrame, type GarmentSpec, type TeeParams } from "./pattern.ts";
import { hashF64, sha256 } from "./sha256.ts";

export * from "./measure.ts";
export * from "./body.ts";
export * from "./pattern.ts";
export * from "./cloth.ts";
export { sha256, hashF64 } from "./sha256.ts";
export { FABRIC_GLSL, fabricShaders } from "./fabric-glsl.ts";
export * from "./secondary.ts";
export * from "./morph.ts";

/** The garment frame the pattern programs place panels in, measured off the body's own rings and arms. */
export function fitFrame(body: Body): FitFrame {
  const m = body.m;
  const ringAt = (y: number) => {
    let best = body.rings[0]!;
    for (const r of body.rings) if (Math.abs(r.y - y) < Math.abs(best.y - y)) best = r;
    return best;
  };
  const chest = ringAt(m.hipY + 0.31), waist = ringAt(m.hipY + 0.15), hip = ringAt(m.hipY - 0.03);
  const unit = (v: V3): V3 => { const l = Math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); return [v[0] / l, v[1] / l, v[2] / l]; };
  // outward: up, minus its part along the bone
  const upOff = (d: V3): V3 => unit([0 - d[1] * d[0], 1 - d[1] * d[1], 0 - d[1] * d[2]]);
  const arm = (s: "L" | "R") => {
    const sh = body.joints[B[`upperarm.${s}`]]!, el = body.joints[B[`forearm.${s}`]]!, wr = body.joints[B[`hand.${s}`]]!;
    const d = unit([el[0] - sh[0], el[1] - sh[1], el[2] - sh[2]]), f = unit([wr[0] - el[0], wr[1] - el[1], wr[2] - el[2]]);
    const ua = Math.sqrt((el[0] - sh[0]) ** 2 + (el[1] - sh[1]) ** 2 + (el[2] - sh[2]) ** 2);
    return { o: sh, d, out: upOff(d), el: el as V3, ua, f, fout: upOff(f) };
  };
  return {
    hpsY: m.neckBaseY + 0.014,
    chest: { a: chest.a + 0.03, b: chest.b + 0.035, zc: chest.c + 0.012 },
    waist: { a: waist.a + 0.02, b: waist.b + 0.02, zc: waist.c },
    hip: { a: hip.a + 0.02, b: hip.b + 0.02, zc: hip.c },
    arm: { L: arm("L"), R: arm("R") },
    neck: { y: m.neckBaseY, a: 0.062, b: 0.058, zc: -0.012 },
    waistY: m.hipY + 0.15, hipY: m.hipY,
    bustY: body.bust.y, bustX: body.bust.x,
  };
}

// ---------------------------------------------------------------- skinning
export interface Skin { bones: Uint8Array; weights: Float64Array }
/** Weights from the body's closest point, diffused over the cloth where it stands off the body (an inpainting-lite:
 *  confident vertices keep the body's weights, loose ones take their neighbours'). */
export function transferWeights(c: Cloth, body: Body): Skin {
  const n = c.n, dense = new Float64Array(n * NB), conf = new Float64Array(n);
  const bb = [0, 0, 0, 0], bw = [0, 0, 0, 0], H = 0.0008;
  for (let i = 0; i < n; i++) {
    const px = c.x[i * 3]!, py = c.x[i * 3 + 1]!, pz = c.x[i * 3 + 2]!;
    const d = body.sdf(px, py, pz);
    const gx = body.sdf(px + H, py, pz) - d, gy = body.sdf(px, py + H, pz) - d, gz = body.sdf(px, py, pz + H) - d;
    const gl = Math.sqrt(gx * gx + gy * gy + gz * gz) || 1;
    body.weights(px - gx / gl * d, py - gy / gl * d, pz - gz / gl * d, bb, bw, 0);
    for (let s = 0; s < 4; s++) dense[i * NB + bb[s]!] = dense[i * NB + bb[s]!]! + bw[s]!;
    const cf = 1 - (d - 0.012) / 0.05;
    conf[i] = cf < 0 ? 0 : cf > 1 ? 1 : cf;
  }
  // adjacency from stretch edges and seams, in constraint order
  const nbr: number[][] = Array.from({ length: n }, () => []);
  for (let q = 0; q < c.nStretch; q++) { nbr[c.cI[q]!]!.push(c.cJ[q]!); nbr[c.cJ[q]!]!.push(c.cI[q]!); }
  for (let q = 0; q < c.sI.length; q++) { nbr[c.sI[q]!]!.push(c.sJ[q]!); nbr[c.sJ[q]!]!.push(c.sI[q]!); }
  const orig = dense.slice(), tmp = new Float64Array(n * NB);
  for (let it = 0; it < 24; it++) {
    for (let i = 0; i < n; i++) {
      const nb = nbr[i]!, k = conf[i]! * (it < 20 ? 1 : 0.6);
      for (let b = 0; b < NB; b++) {
        let s = 0;
        for (const j of nb) s += dense[j * NB + b]!;
        const avg = nb.length ? s / nb.length : dense[i * NB + b]!;
        tmp[i * NB + b] = k * orig[i * NB + b]! + (1 - k) * avg;
      }
    }
    dense.set(tmp);
  }
  const bones = new Uint8Array(n * 4), weights = new Float64Array(n * 4);
  for (let i = 0; i < n; i++) {
    const pick = [-1, -1, -1, -1];
    for (let b = 0; b < NB; b++) {
      const w = dense[i * NB + b]!;
      if (w <= 1e-6) continue;
      for (let s = 0; s < 4; s++) if (pick[s]! < 0 || w > dense[i * NB + pick[s]!]!) { for (let t = 3; t > s; t--) pick[t] = pick[t - 1]!; pick[s] = b; break; }
    }
    let sum = 0;
    for (let s = 0; s < 4; s++) if (pick[s]! >= 0) sum += dense[i * NB + pick[s]!]!;
    for (let s = 0; s < 4; s++) { const b = pick[s]!; bones[i * 4 + s] = b < 0 ? 0 : b; weights[i * 4 + s] = b < 0 ? 0 : dense[i * NB + b]! / sum; }
  }
  return { bones, weights };
}

/** Skinning matrices from one pose (the bind) to another: p' = R (p - P0) + P per bone, R = Rpose * Rbind^T. */
export function skinMatrices(bind: Pose, pose: Pose): { R: M3[]; t: V3[] } {
  const R: M3[] = [], t: V3[] = [];
  for (let b = 0; b < NB; b++) {
    const A = pose.R[b]!, Bm = bind.R[b]!;
    const M = [0, 0, 0, 0, 0, 0, 0, 0, 0] as M3;
    for (let i = 0; i < 3; i++) for (let j = 0; j < 3; j++) M[i * 3 + j] = A[i * 3]! * Bm[j * 3]! + A[i * 3 + 1]! * Bm[j * 3 + 1]! + A[i * 3 + 2]! * Bm[j * 3 + 2]!;
    const p0 = bind.P[b]!, p1 = pose.P[b]!;
    const r = mv(M, p0[0], p0[1], p0[2]);
    R.push(M); t.push([p1[0] - r[0], p1[1] - r[1], p1[2] - r[2]]);
  }
  return { R, t };
}
/** Linear-blend skin positions (and optionally direction attributes) with 4 bones per vertex. */
export function lbs(src: ArrayLike<number>, bones: ArrayLike<number>, weights: ArrayLike<number>, m: { R: M3[]; t: V3[] }, out: Float64Array | Float32Array, dir = false): void {
  const n = src.length / 3;
  for (let i = 0; i < n; i++) {
    const x = src[i * 3]!, y = src[i * 3 + 1]!, z = src[i * 3 + 2]!;
    let ox = 0, oy = 0, oz = 0;
    for (let s = 0; s < 4; s++) {
      const w = weights[i * 4 + s]!;
      if (w === 0) continue;
      const b = bones[i * 4 + s]!, R = m.R[b]!, t = m.t[b]!;
      ox += w * (R[0] * x + R[1] * y + R[2] * z + (dir ? 0 : t[0]));
      oy += w * (R[3] * x + R[4] * y + R[5] * z + (dir ? 0 : t[1]));
      oz += w * (R[6] * x + R[7] * y + R[8] * z + (dir ? 0 : t[2]));
    }
    out[i * 3] = ox; out[i * 3 + 1] = oy; out[i * 3 + 2] = oz;
  }
}

// ---------------------------------------------------------------- render shell
export interface Shell {
  position: Float32Array; normal: Float32Array; pat: Float32Array; grain: Float32Array;
  /** seam distance (cm), free-edge distance (cm), fabric (0 jersey, 1 rib, 2 satin, 4 metal), quilt spacing (cm) */
  cloth: Float32Array;
  /** 0 outside, 1 inside (lining / the cloth's back), 2 the rolled edge */
  layer: Float32Array;
  bones: Float32Array; weights: Float32Array;
  index: Uint32Array;
  vertices: number; triangles: number;
}
function grainOf(c: Cloth, X: Float64Array): Float64Array {
  const G = new Float64Array(c.n * 3), T = c.tris;
  for (let t = 0; t < T.length; t += 3) {
    const a = T[t]!, b = T[t + 1]!, d = T[t + 2]!;
    const u1 = c.flat[b * 2]! - c.flat[a * 2]!, v1 = c.flat[b * 2 + 1]! - c.flat[a * 2 + 1]!;
    const u2 = c.flat[d * 2]! - c.flat[a * 2]!, v2 = c.flat[d * 2 + 1]! - c.flat[a * 2 + 1]!;
    const det = u1 * v2 - u2 * v1;
    if (det === 0) continue;
    const r = 1 / det;
    for (let k = 0; k < 3; k++) {
      const e1 = X[b * 3 + k]! - X[a * 3 + k]!, e2 = X[d * 3 + k]! - X[a * 3 + k]!;
      // dP/dv (the warp: the pattern's y)
      const gv = (-u2 * e1 + u1 * e2) * r;
      G[a * 3 + k] = G[a * 3 + k]! + gv; G[b * 3 + k] = G[b * 3 + k]! + gv; G[d * 3 + k] = G[d * 3 + k]! + gv;
    }
  }
  for (let i = 0; i < c.n; i++) {
    const k = i * 3, l = Math.sqrt(G[k]! * G[k]! + G[k + 1]! * G[k + 1]! + G[k + 2]! * G[k + 2]!) || 1;
    G[k] = G[k]! / l; G[k + 1] = G[k + 1]! / l; G[k + 2] = G[k + 2]! / l;
  }
  return G;
}

export function buildShell(c: Cloth, spec: GarmentSpec, X: Float64Array, skin: Skin, ref: Float64Array = X): Shell {
  const N = vertexNormals(c, X), G = grainOf(c, X);
  const pos: number[] = [], nrm: number[] = [], pat: number[] = [], grn: number[] = [], clo: number[] = [], lay: number[] = [], bo: number[] = [], we: number[] = [], idx: number[] = [];
  const offOut = new Float64Array(c.n), offIn = new Float64Array(c.n);
  for (let i = 0; i < c.n; i++) {
    const P = spec.panels[c.panelOf[i]!]!, f = FABRICS[P.fabric];
    let ply = 0;
    if (P.hemDepth && c.freeDist[i]! < P.hemDepth) {
      // the turned hem: a second ply, eased in over the last few mm before the stitch line
      const t = (P.hemDepth - c.freeDist[i]!) / 0.35;
      ply = f.thickness * (t > 1 ? 1 : t);
    }
    offOut[i] = f.thickness * (P.fabric === "satin" ? 0.65 : 0.5) + ply;
    offIn[i] = f.thickness * (P.fabric === "satin" ? 0.35 : 0.5);
  }
  const quiltOf = (i: number) => spec.panels[c.panelOf[i]!]!.quilt ?? 0;
  const vert = (i: number, p: [number, number, number], n: [number, number, number], layer: number) => {
    pos.push(p[0], p[1], p[2]); nrm.push(n[0], n[1], n[2]);
    pat.push(c.flat[i * 2]!, c.flat[i * 2 + 1]!);
    grn.push(G[i * 3]!, G[i * 3 + 1]!, G[i * 3 + 2]!);
    clo.push(c.seamDist[i]!, c.freeDist[i]!, c.fab[i]!, quiltOf(i));
    lay.push(layer);
    for (let s = 0; s < 4; s++) { bo.push(skin.bones[i * 4 + s]!); we.push(skin.weights[i * 4 + s]!); }
    return pos.length / 3 - 1;
  };
  const outer = new Int32Array(c.n), inner = new Int32Array(c.n);
  for (let i = 0; i < c.n; i++) {
    const k = i * 3, n: [number, number, number] = [N[k]!, N[k + 1]!, N[k + 2]!];
    outer[i] = vert(i, [X[k]! + n[0] * offOut[i]!, X[k + 1]! + n[1] * offOut[i]!, X[k + 2]! + n[2] * offOut[i]!], n, 0);
  }
  for (let i = 0; i < c.n; i++) {
    const k = i * 3, n: [number, number, number] = [-N[k]!, -N[k + 1]!, -N[k + 2]!];
    inner[i] = vert(i, [X[k]! + n[0] * offIn[i]!, X[k + 1]! + n[1] * offIn[i]!, X[k + 2]! + n[2] * offIn[i]!], n, 1);
  }
  const T = c.tris;
  for (let t = 0; t < T.length; t += 3) {
    idx.push(outer[T[t]!]!, outer[T[t + 1]!]!, outer[T[t + 2]!]!);
    idx.push(inner[T[t]!]!, inner[T[t + 2]!]!, inner[T[t + 1]!]!);
  }
  // rolled edges on every free edge: a half-round from the outside over to the inside
  const RS = 5;
  for (const f of c.free) {
    const Pg = c.panels[f.panel]!;
    const rings: number[][] = [];
    for (let q = 0; q < f.verts.length; q++) {
      const v = f.verts[q]!, local = v - Pg.base, i = local % (Pg.nu + 1), j = (local - i) / (Pg.nu + 1);
      let wi = i, wj = j;
      if (j === 0) wj = 1; else if (j === Pg.nv) wj = Pg.nv - 1; else if (i === 0) wi = 1; else wi = Pg.nu - 1;
      const w = Pg.base + wj * (Pg.nu + 1) + wi;
      const k = v * 3, kw = w * 3;
      const n: V3 = [N[k]!, N[k + 1]!, N[k + 2]!];
      let ex = X[k]! - X[kw]!, ey = X[k + 1]! - X[kw + 1]!, ez = X[k + 2]! - X[kw + 2]!;
      const en = ex * n[0] + ey * n[1] + ez * n[2];
      ex -= en * n[0]; ey -= en * n[1]; ez -= en * n[2];
      const el = Math.sqrt(ex * ex + ey * ey + ez * ez) || 1; ex /= el; ey /= el; ez /= el;
      const ro = offOut[v]!, ri = offIn[v]!, rr = (ro + ri) / 2, cOff = (ro - ri) / 2;
      const ring: number[] = [];
      for (let s = 0; s <= RS; s++) {
        const a = (s / RS) * 3.141592653589793;
        // cos/sin of a fixed table angle: s/RS of a half turn (exact rationals of the unit circle are enough here)
        const ca = COS_HALF[s]!, sa = SIN_HALF[s]!;
        const p: [number, number, number] = [X[k]! + n[0] * (cOff + rr * ca) + ex * rr * sa * 1.15, X[k + 1]! + n[1] * (cOff + rr * ca) + ey * rr * sa * 1.15, X[k + 2]! + n[2] * (cOff + rr * ca) + ez * rr * sa * 1.15];
        const nn: [number, number, number] = [n[0] * ca + ex * sa, n[1] * ca + ey * sa, n[2] * ca + ez * sa];
        void a;
        ring.push(vert(v, p, nn, 2));
      }
      rings.push(ring);
    }
    for (let q = 0; q < rings.length - 1; q++) for (let s = 0; s < RS; s++) {
      const a = rings[q]![s]!, b = rings[q + 1]![s]!, cc = rings[q + 1]![s + 1]!, d = rings[q]![s + 1]!;
      idx.push(a, b, cc, a, cc, d, a, cc, b, a, d, cc);
    }
  }
  // the zip: a tape with teeth along the closed pairs, and a pull at its top
  if (c.zip.length > 1) {
    const mids: V3[] = [], ns: V3[] = [];
    for (const [a, b] of c.zip) {
      mids.push([(X[a * 3]! + X[b * 3]!) / 2, (X[a * 3 + 1]! + X[b * 3 + 1]!) / 2, (X[a * 3 + 2]! + X[b * 3 + 2]!) / 2]);
      const nx = N[a * 3]! + N[b * 3]!, ny = N[a * 3 + 1]! + N[b * 3 + 1]!, nz = N[a * 3 + 2]! + N[b * 3 + 2]!;
      const l = Math.sqrt(nx * nx + ny * ny + nz * nz) || 1;
      ns.push([nx / l, ny / l, nz / l]);
    }
    // the band's zip pair sits at the hem: keep only the pairs along the front edge (ordered by height)
    // the order and the tooth count come from the bind drape (ref), so every pose's shell has the same vertices
    const refY = c.zip.map(([a, b]) => (ref[a * 3 + 1]! + ref[b * 3 + 1]!) / 2);
    const order = mids.map((m, i) => i).sort((p, q) => refY[p]! - refY[q]! || p - q);
    const refLen = (p: number, q: number) => {
      const [a0, b0] = c.zip[p]!, [a1, b1] = c.zip[q]!;
      const dx = (ref[a1 * 3]! + ref[b1 * 3]! - ref[a0 * 3]! - ref[b0 * 3]!) / 2, dy = (ref[a1 * 3 + 1]! + ref[b1 * 3 + 1]! - ref[a0 * 3 + 1]! - ref[b0 * 3 + 1]!) / 2, dz = (ref[a1 * 3 + 2]! + ref[b1 * 3 + 2]! - ref[a0 * 3 + 2]! - ref[b0 * 3 + 2]!) / 2;
      return Math.sqrt(dx * dx + dy * dy + dz * dz);
    };
    const src = c.zip[order[0]!]![0];
    const addBox = (cx: V3, ax: V3, up: V3, nn: V3, hw: number, hl: number, hh: number) => {
      const side: V3 = [up[1] * nn[2] - up[2] * nn[1], up[2] * nn[0] - up[0] * nn[2], up[0] * nn[1] - up[1] * nn[0]];
      void ax;
      const base = pos.length / 3;
      for (let s = 0; s < 8; s++) {
        const sx = (s & 1 ? 1 : -1) * hw, sy = (s & 2 ? 1 : -1) * hl, sz = (s & 4 ? 1 : 0) * hh;
        const p: [number, number, number] = [cx[0] + side[0] * sx + up[0] * sy + nn[0] * sz, cx[1] + side[1] * sx + up[1] * sy + nn[1] * sz, cx[2] + side[2] * sx + up[2] * sy + nn[2] * sz];
        const dn: [number, number, number] = [nn[0] * (sz > 0 ? 1 : -0.3) + side[0] * (sx > 0 ? 0.5 : -0.5), nn[1] * (sz > 0 ? 1 : -0.3) + side[1] * (sx > 0 ? 0.5 : -0.5), nn[2] * (sz > 0 ? 1 : -0.3) + side[2] * (sx > 0 ? 0.5 : -0.5)];
        const dl = Math.sqrt(dn[0] * dn[0] + dn[1] * dn[1] + dn[2] * dn[2]);
        pos.push(p[0], p[1], p[2]); nrm.push(dn[0] / dl, dn[1] / dl, dn[2] / dl);
        pat.push(0, 0); grn.push(up[0], up[1], up[2]); clo.push(0, 99, 4, 0); lay.push(0);
        for (let q = 0; q < 4; q++) { bo.push(skin.bones[src * 4 + q]!); we.push(skin.weights[src * 4 + q]!); }
      }
      const F = [[4, 5, 7, 4, 7, 6], [0, 2, 3, 0, 3, 1], [0, 1, 5, 0, 5, 4], [2, 6, 7, 2, 7, 3], [0, 4, 6, 0, 6, 2], [1, 3, 7, 1, 7, 5]];
      for (const f of F) for (const q of f) idx.push(base + q);
    };
    const chain = order;
    for (let q = 0; q < chain.length - 1; q++) {
      const a = mids[chain[q]!]!, b = mids[chain[q + 1]!]!, nn = ns[chain[q]!]!;
      const up: V3 = [b[0] - a[0], b[1] - a[1], b[2] - a[2]];
      const ul = Math.sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]) || 1;
      up[0] /= ul; up[1] /= ul; up[2] /= ul;
      const TEETH = Math.max(2, Math.round(refLen(chain[q]!, chain[q + 1]!) / 0.0034));
      for (let t = 0; t < TEETH; t++) {
        const f = (t + 0.5) / TEETH;
        const cx: V3 = [a[0] + (b[0] - a[0]) * f + nn[0] * 0.0035, a[1] + (b[1] - a[1]) * f + nn[1] * 0.0035, a[2] + (b[2] - a[2]) * f + nn[2] * 0.0035];
        addBox(cx, up, up, nn, 0.0031, 0.0011, 0.0016);
      }
    }
    // the pull, hanging from the slider at the top of the closed run
    const top = mids[chain[chain.length - 1]!]!, nn = ns[chain[chain.length - 1]!]!;
    const down: V3 = [0, 1, 0];
    addBox([top[0] + nn[0] * 0.006, top[1] + nn[1] * 0.006 - 0.004, top[2] + nn[2] * 0.006], down, down, nn, 0.0055, 0.006, 0.0022);
    addBox([top[0] + nn[0] * 0.0085, top[1] + nn[1] * 0.0085 - 0.019, top[2] + nn[2] * 0.0085 + 0.002], down, down, nn, 0.0042, 0.011, 0.0014);
  }
  return {
    position: Float32Array.from(pos), normal: Float32Array.from(nrm), pat: Float32Array.from(pat), grain: Float32Array.from(grn),
    cloth: Float32Array.from(clo), layer: Float32Array.from(lay), bones: Float32Array.from(bo), weights: Float32Array.from(we),
    index: Uint32Array.from(idx), vertices: pos.length / 3, triangles: idx.length / 3,
  };
}
// half-turn table (cos, sin of s * 36 degrees), written out so the rim needs no trig at all
const COS_HALF = [1, 0.8090169943749475, 0.30901699437494745, -0.30901699437494734, -0.8090169943749473, -1];
const SIN_HALF = [0, 0.5877852522924731, 0.9510565162951535, 0.9510565162951536, 0.5877852522924732, 0];

// ---------------------------------------------------------------- the whole generator
export interface GarmentOut {
  name: string;
  spec: { panels: number; seams: number };
  clothVerts: number; clothTris: number; constraints: number;
  drapeMs: number; settleStandMs: number; settleSeatMs: number;
  /** Shells: the relaxed standing bind (turntable / walk via LBS), the seated corrective (static), the A-pose drape. */
  stand: Shell; seated: Shell; apose: Shell;
  hash: { apose: string; stand: string; seated: string };
  squish?: { moved: number; maxMove: number };
}
export interface OutfitOut {
  measurementsHash: string;
  garments: GarmentOut[];
  totalMs: number;
  hash: string;
  seat: { top: number; front: number; back: number; half: number };
}
export interface OutfitOptions {
  tee?: Partial<TeeParams>; bomber?: Partial<BomberParams>; frames?: number; substeps?: number; settleFrames?: number;
  /** The evaluated body to dress (keel.character@1's body section): any Body -- SDF at rest and posed, skin
   *  weights, joints, torso rings, bust point -- with its measurements. Defaults to the measurement-driven stand-in
   *  (buildBody(m)); the garments are cut from this body's measurements and skeleton, never from a fixed character. */
  body?: Body;
}

const cloneCloth = (c: Cloth): Cloth => ({ ...c, x: c.x.slice() });

export function dressOutfit(m: BodyMeasurements, o: OutfitOptions = {}): OutfitOut {
  const T0 = performance.now();
  const body = o.body ?? buildBody(m);
  const fit = fitFrame(body);
  const teeSpec = teeProgram(m, fit, { ...TEE_DEFAULT, ...o.tee });
  const bomSpec = bomberProgram(m, fit, { ...BOMBER_DEFAULT, ...o.bomber });
  const frames = o.frames ?? 80, sub = o.substeps ?? 8, settleF = o.settleFrames ?? 36;
  const sdf: SDF3 = body.sdf;
  const SKIN = 0.0016;
  // ---- tee
  const tee = buildCloth(teeSpec);
  projectOut(tee, sdf, SKIN + 0.004);
  const teeStats = drape(tee, { frames, substeps: sub, closeFrames: 26, sdf, margin: SKIN + FABRICS.jersey.thickness * 0.5, friction: 0.15, damping: 0.6, vmax: 1 });
  // ---- bomber over the tee's compressed layer
  const bom = buildCloth(bomSpec);
  const teeLayer = FABRICS.jersey.thickness - FABRICS.jersey.compress + 0.0012;
  const bomMargin = new Float64Array(bom.n);
  for (let i = 0; i < bom.n; i++) bomMargin[i] = SKIN + teeLayer + FABRICS[bomSpec.panels[bom.panelOf[i]!]!.fabric].thickness * 0.35;
  projectOut(bom, sdf, SKIN + 0.012);
  const bomStats = drape(bom, { frames, substeps: sub, closeFrames: 30, sdf, margin: bomMargin, friction: 0.25, damping: 0.6, vmax: 1 });
  orientOutward(tee, sdf); orientOutward(bom, sdf);
  weldSeams(tee); weldSeams(bom);
  // ---- the tee compresses under the bomber
  const squishGap = FABRICS.satin.thickness * 0.35 + FABRICS.jersey.thickness * 0.5 + 0.0006;
  const sq = squishUnder(tee, bom, bom.x, vertexNormals(bom), squishGap, sdf, SKIN + FABRICS.jersey.thickness * 0.5);
  // ---- skin weights (A-pose)
  const teeSkin = transferWeights(tee, body), bomSkin = transferWeights(bom, body);
  const rest = restPose(body);
  // ---- settle in a pose: LBS from the A-pose drape, then XPBD against the posed body (+ seat)
  const settle = (c: Cloth, skin: Skin, pose: Pose, margin: Float64Array | number, seat: ReturnType<typeof seatProxy> | null) => {
    const k = cloneCloth(c);
    lbs(c.x, skin.bones, skin.weights, skinMatrices(rest, pose), k.x);
    const target = k.x.slice();
    const posed: SDF3 = (x, y, z) => body.sdfPosed(pose, x, y, z);
    // seated: the hem must fall onto the thighs, so the cloth may travel further from its LBS spot and gravity is
    // raised to beat the quasi-static damping (the settle is a relaxation, not a timed fall)
    const st = drape(k, { frames: settleF, substeps: sub, closeFrames: 0, sdf: posed, margin, friction: seat ? 0.25 : 0.4, damping: 0.65, vmax: 1, seat, gravity: seat ? 40 : 9.81, tether: { target, max: seat ? 0.15 : 0.06 } });
    weldSeams(k);
    return { k, ms: st.ms, posed };
  };
  const stand = standingPose(body), seat = seatedPose(body), seatBox = seatProxy(body, seat);
  const teeMargin = SKIN + FABRICS.jersey.thickness * 0.5;
  const teeStand = settle(tee, teeSkin, stand, teeMargin, null), bomStand = settle(bom, bomSkin, stand, bomMargin, null);
  squishUnder(teeStand.k, bomStand.k, bomStand.k.x, vertexNormals(bomStand.k), squishGap, teeStand.posed, teeMargin);
  const teeSeat = settle(tee, teeSkin, seat, teeMargin, seatBox), bomSeat = settle(bom, bomSkin, seat, bomMargin, seatBox);
  squishUnder(teeSeat.k, bomSeat.k, bomSeat.k.x, vertexNormals(bomSeat.k), squishGap, teeSeat.posed, teeMargin);
  // ---- shells. The standing shell is the bind for walking: its skin weights are the same (vertex for vertex).
  const out = (c: Cloth, spec: GarmentSpec, skin: Skin, stats: { ms: number; constraints: number }, st: { k: Cloth; ms: number }, se: { k: Cloth; ms: number }): GarmentOut => ({
    name: spec.name, spec: { panels: spec.panels.length, seams: spec.seams.length },
    clothVerts: c.n, clothTris: c.tris.length / 3, constraints: stats.constraints,
    drapeMs: stats.ms, settleStandMs: st.ms, settleSeatMs: se.ms,
    stand: buildShell(st.k, spec, st.k.x, skin, c.x), seated: buildShell(se.k, spec, se.k.x, skin, c.x), apose: buildShell(c, spec, c.x, skin),
    hash: { apose: hashF64(c.x), stand: hashF64(st.k.x), seated: hashF64(se.k.x) },
  });
  const garments = [out(tee, teeSpec, teeSkin, teeStats, teeStand, teeSeat), out(bom, bomSpec, bomSkin, bomStats, bomStand, bomSeat)];
  garments[0]!.squish = sq;
  const mh = sha256(new TextEncoder().encode(JSON.stringify(m)));
  const all = garments.map((g) => `${g.hash.apose}${g.hash.stand}${g.hash.seated}`).join("");
  return { measurementsHash: mh, garments, totalMs: performance.now() - T0, hash: sha256(new TextEncoder().encode(all)), seat: seatBox };
}

export { FAB_INDEX, buildBody, restPose, standingPose, seatedPose, NB };
export type { Body, Pose, M3, V3 };
// (re-exported for hosts that skin the body themselves)
export const _mtv = mtv;
