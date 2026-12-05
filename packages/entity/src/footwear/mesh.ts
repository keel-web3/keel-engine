// Footwear: the mesh a shoe is built into. One indexed triangle mesh per shoe with the attributes the footwear shader
// reads; colours are NOT in it (only slot indices), so a colourway is a uniform change.
//   mat   material: see MAT
//   slot  colour slot (recipe.ts SLOTS)
//   pat   surface coordinates (m): along a panel's rows and up its meridians, for grain, weave, perforation, tread
//   seam  x: signed distance (mm) to the nearest panel edge, + on the side that carries the stitching; y: distance along
//         that edge (mm, for the stitch dashes); z: stitch rows (0 none, 1 single, 2 double, 3 hand/moc stitch);
//         w: edge kind (0 an overlay's lapped edge, 1 a cut / bound edge, 2 a butted seam, 3 a stacked-heel lift)
//   psd   the upper's panels, PANELS per vertex: each panel's signed distance (mm, + inside, clamped to +-20; -99 on parts
//         that are not the upper). The fragment shader takes the highest-layer panel whose interpolated distance is > 0,
//         so panel cuts are crisp lines (vertex colours would staircase at the grid) and their slot/material come from
//         the mesh's panel table (layer, slot, mat), not from the vertex
//   bend  weight of the ball crease (0 rides the foot, 1 rides the forefoot past the crease)
export const MAT = {
  leather: 0, suede: 1, textile: 2, cupRubber: 3, outsole: 4, metal: 5, lace: 6, elastic: 7, lining: 8, stacked: 9,
  soleEdge: 10, perforated: 11, leatherSole: 12,
} as const;

export interface ShoeMesh {
  readonly positions: Float32Array;
  readonly normals: Float32Array;
  readonly index: Uint32Array;
  readonly mat: Float32Array;
  readonly slot: Float32Array;
  readonly pat: Float32Array;
  readonly seam: Float32Array;
  readonly psd: Float32Array;
  /** per panel: [layer, slot, mat]; panel -1 (none positive) falls back to the base [0, baseSlot, baseMat] */
  readonly panels: readonly (readonly [number, number, number])[];
  readonly base: readonly [number, number];
  readonly bend: Float32Array;
}
export const PANELS = 8;

type V3 = [number, number, number];

/** A level of detail: the same program, sampled coarser (runtime, not decimated). 0 hero/close-up, 1 in-game near
 *  (~6-10k vertices), 2 far / 128 px (~1-2k). Fine geometry dropped at a level is left to the shader (eyelets,
 *  nubs and the bow at 2). */
export interface ShoeRes {
  readonly lod: 0 | 1 | 2;
  /** upper: column spacing (m), meridian rows as a fraction of the design's, rolled-edge segments */
  readonly col: number; readonly rows: number; readonly roll: number;
  /** sole: rings along, rows across, rows per profile segment; heel block columns; nubs (dome segments / rings, 0 off) */
  readonly soleH: number; readonly soleM: number; readonly soleSub: number; readonly heelN: number; readonly nubS: number; readonly nubR: number;
  /** details: eyelet torus (0 off), cord sides (8 round, 4 flat), samples along cords/tongue as a fraction, the bow */
  readonly torusU: number; readonly torusV: number; readonly cordSides: number; readonly along: number; readonly bow: boolean;
}
export const RES: readonly [ShoeRes, ShoeRes, ShoeRes] = [
  { lod: 0, col: 0.0017, rows: 1, roll: 5, soleH: 150, soleM: 18, soleSub: 2, heelN: 40, nubS: 12, nubR: 4, torusU: 14, torusV: 6, cordSides: 8, along: 1, bow: true },
  { lod: 1, col: 0.0052, rows: 0.4, roll: 2, soleH: 48, soleM: 6, soleSub: 0, heelN: 16, nubS: 5, nubR: 1, torusU: 6, torusV: 3, cordSides: 4, along: 0.45, bow: true },
  { lod: 2, col: 0.014, rows: 0.15, roll: 1, soleH: 20, soleM: 2, soleSub: 0, heelN: 8, nubS: 0, nubR: 0, torusU: 0, torusV: 0, cordSides: 3, along: 0.25, bow: false },
];

export class MeshBuilder {
  readonly res: ShoeRes;
  constructor(res: ShoeRes = RES[0]) { this.res = res; }
  P: number[] = []; N: number[] = []; M: number[] = []; S: number[] = []; T: number[] = []; E: number[] = []; Q: number[] = []; I: number[] = [];
  get count() { return this.P.length / 3; }
  panels: [number, number, number][] = []; base: [number, number] = [0, 0];
  v(p: V3, n: V3, mat: number, slot: number, pat: readonly [number, number] = [0, 0], seam: readonly [number, number, number, number] = [99, 0, 0, 0], psd?: readonly number[]): number {
    this.P.push(p[0], p[1], p[2]); this.N.push(n[0], n[1], n[2]); this.M.push(mat); this.S.push(slot);
    for (let k = 0; k < PANELS; k++) this.Q.push(psd ? (k < psd.length ? Math.max(-20, Math.min(20, psd[k]!)) : -20) : -99);
    this.T.push(pat[0], pat[1]); this.E.push(seam[0], seam[1], seam[2], seam[3]);
    return this.count - 1;
  }
  tri(a: number, b: number, c: number) { if (a !== b && b !== c && a !== c) this.I.push(a, b, c); }
  /** quad a b c d (counter-clockwise seen from the front) */
  quad(a: number, b: number, c: number, d: number) { this.tri(a, b, c); this.tri(a, c, d); }
  pos(i: number): V3 { return [this.P[i * 3]!, this.P[i * 3 + 1]!, this.P[i * 3 + 2]!]; }
  /** Smooth vertex normals from the faces, area-weighted; a face only counts toward a vertex whose authored normal it
   *  agrees with (within ~60 deg), so the hard edges the parts were authored with (sole edges, heel breast) stay hard. */
  private faceNormals(): Float64Array {
    const n = this.count, P = this.P, I = this.I, N = this.N, acc = new Float64Array(n * 3);
    for (let t = 0; t < I.length; t += 3) {
      const a = I[t]! * 3, b = I[t + 1]! * 3, c = I[t + 2]! * 3;
      const ux = P[b]! - P[a]!, uy = P[b + 1]! - P[a + 1]!, uz = P[b + 2]! - P[a + 2]!;
      const vx = P[c]! - P[a]!, vy = P[c + 1]! - P[a + 1]!, vz = P[c + 2]! - P[a + 2]!;
      const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
      const l = Math.sqrt(nx * nx + ny * ny + nz * nz);
      if (l === 0) continue;
      for (const k of [a, b, c]) if ((nx * N[k]! + ny * N[k + 1]! + nz * N[k + 2]!) > 0.5 * l) { acc[k] = acc[k]! + nx; acc[k + 1] = acc[k + 1]! + ny; acc[k + 2] = acc[k + 2]! + nz; }
    }
    for (let i = 0; i < n; i++) {
      const k = i * 3, l = Math.sqrt(acc[k]! * acc[k]! + acc[k + 1]! * acc[k + 1]! + acc[k + 2]! * acc[k + 2]!);
      if (l > 0) { acc[k] = acc[k]! / l; acc[k + 1] = acc[k + 1]! / l; acc[k + 2] = acc[k + 2]! / l; } else { acc[k] = N[k]!; acc[k + 1] = N[k + 1]!; acc[k + 2] = N[k + 2]!; }
    }
    return acc;
  }
  finish(bend: (p: V3) => number): ShoeMesh {
    const n = this.count, B = new Float32Array(n);
    for (let i = 0; i < n; i++) B[i] = bend(this.pos(i));
    return {
      positions: Float32Array.from(this.P), normals: Float32Array.from(this.faceNormals()), index: Uint32Array.from(this.I),
      mat: Float32Array.from(this.M), slot: Float32Array.from(this.S), pat: Float32Array.from(this.T), seam: Float32Array.from(this.E), psd: Float32Array.from(this.Q), panels: this.panels, base: this.base, bend: B,
    };
  }
}
