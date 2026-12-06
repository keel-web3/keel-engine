// Footwear: the UPPER, lasted over the last. Its surface is a grid between two curves on the last:
//   the feather line F (where the upper turns under onto the sole, all round the footprint) and
//   the top curve T: the collar topline from the heel's back round the ankle, the lacing opening's edge down to the
//   throat, then the centre line over the vamp and the toe box to the toe's front.
// Each column is a meridian from F up to T, projected onto the last (a shoemaker's pattern lines). The lateral and
// medial halves meet on the back seam (the heel's meridian) and along the front centre line (welded). The leather is a
// real shell: the outer face at f = thickness (lapped overlays a layer thicker, the collar padded), the lining at
// f = lining, and a rolled edge round every cut (collar, lacing opening).
import { datan2, dcos, dsin } from "@keel-engine/core/dmath";
import { arcLength, add, cross, dot, lerp3, len, resample, scl, smooth, sub, traceCurve, unit, type Last, type V3 } from "./last.ts";
import type { Design, Here, Panel } from "./design.ts";
import { MAT, PANELS, type MeshBuilder } from "./mesh.ts";
import { SLOT } from "./design.ts";

export interface UpperInfo {
  /** per half (0 lateral, 1 medial): columns of rows: points on the last */
  grid: V3[][][];
  here: Here[][][];
  /** outer face points and normals (same layout) */
  outer: V3[][][]; outerN: V3[][][];
  /** column ranges per segment for each half: [collar end, eyestay end, total] */
  segEnd: [number, number, number][];
  /** the feather loop on the last (heel back, lateral, toe, medial) */
  feather: V3[];
  /** the feather's halves, heel back -> toe tip */
  featherLat: V3[]; featherMed: V3[];
  /** the throat point and the lacing edges (laced) */
  topCurves: V3[][];
}

const TAU = 6.283185307179586;

/** Points on the last where f = 0 meets the collar surface y = collarY(angle round the leg). */
function collarG(last: Last, d: Design) {
  return (p: V3) => {
    const [cx, cz] = last.leg(p[1]);
    const th = datan2(Math.abs(p[0] - cx), -(p[2] - cz));
    return p[1] - d.collarY(th);
  };
}

/** How far under the footbed the upper's lasted edge runs (m): into the sole, under its lowest top (the leather welt's
 *  ledge at 1.8 mm over the footbed), so the upper overlaps every sole's top by > 1 mm (footwear.test.ts) */
export const LASTING_DROP = 0.0005;

export function buildUpper(last: Last, d: Design, mb: MeshBuilder): UpperInfo {
  const step = 0.0012;
  // ---------------------------------------------------------------- the feather loop
  const featherH = 0.0035;
  const gF = (p: V3) => p[1] - (last.floor + last.bed(p[2]) + featherH);
  const zMid = (last.z0 + last.z1) / 2;
  const startF = last.project([last.edges(zMid)[0] + 0.004, last.floor + last.bed(zMid) + featherH, zMid]);
  const loop = traceCurve(last, gF, startF, [0, 0, -1], step, (q, i) => i > 60 && len(sub(q, startF)) < step * 1.5, 4000);
  // split at the heel back (min z) and the toe tip (max z): lateral half = the x > 0 side between them
  let iB = 0, iT = 0;
  for (let i = 0; i < loop.length; i++) { if (loop[i]![2] < loop[iB]![2]) iB = i; if (loop[i]![2] > loop[iT]![2]) iT = i; }
  const ring = (a: number, b: number, dir: 1 | -1) => { const out: V3[] = []; for (let i = a; ; i = (i + dir + loop.length) % loop.length) { out.push(loop[i]!); if (i === b) break; } return out; };
  const halfA = ring(iB, iT, 1), halfB = ring(iB, iT, -1);
  const meanX = (h: V3[]) => h.reduce((s, q) => s + q[0], 0) / h.length;
  const featherLat = meanX(halfA) > meanX(halfB) ? halfA : halfB, featherMed = featherLat === halfA ? halfB : halfA;
  // ---------------------------------------------------------------- the top curves
  const gC = collarG(last, d);
  const [, zc0] = last.leg(0);
  // the collar's back point: on the back centre at the collar height there
  const yBack = d.collarY(0);
  const back = last.rayHit([0, yBack, last.z0 - 0.06], [0, yBack, zc0], 0)!;
  // the centre line from its start (the throat, or the collar's front) forward over the toe box to the toe's front
  const toeStop = (q: V3) => q[2] > last.z1 - 0.03 && q[1] < last.floor + last.bed(q[2]) + 0.0085;
  const centre = (from: V3, hint: V3) => traceCurve(last, (p) => p[0], from, hint, step, toeStop, 3000);
  const tops: V3[][] = [];
  let centreLine: V3[];
  const sideTop = (s: 1 | -1): { pts: V3[]; marks: number[] } => {
    const collar = traceCurve(last, gC, back, [s, 0, 0], step,
      d.laced ? (q) => q[2] > zc0 && s * q[0] < d.gap : (q, i) => i > 8 && q[2] > zc0 && s * q[0] <= 0, 4000);
    if (!d.laced) { const e = collar[collar.length - 1]!; collar[collar.length - 1] = last.project([0, e[1], e[2]]); return { pts: collar, marks: [collar.length - 1] }; }
    // the lacing opening's edge: |x| = gap/2, closing on the centre line at the throat in a round U
    const gE = (p: V3) => s * p[0] - d.gap * Math.sqrt(Math.max(0, Math.min(1, (d.zThroat - p[2]) / 0.011)));
    const eStart = collar[collar.length - 1]!;
    const eye = traceCurve(last, gE, eStart, [0, -0.3, 1], step, (q) => q[2] >= d.zThroat - 0.0004 || s * q[0] < 0.0004, 3000);
    return { pts: [...collar, ...eye.slice(1)], marks: [collar.length - 1, collar.length - 1 + eye.length - 1] };
  };
  const lat = sideTop(1), med = sideTop(-1);
  {
    // the centre line starts where the two halves' top curves end (the throat / the collar's front)
    const a = lat.pts[lat.pts.length - 1]!, b = med.pts[med.pts.length - 1]!;
    const c0 = last.project([0, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2]);
    lat.pts[lat.pts.length - 1] = c0; med.pts[med.pts.length - 1] = c0;
    centreLine = centre(c0, d.laced ? [0, -0.2, 1] : [0, -1, 0.15]);
  }
  tops.push(lat.pts, med.pts, centreLine);
  // ---------------------------------------------------------------- columns: landmarks F <-> T, resampled by arc length
  const zCross = (pts: V3[], z: number) => { let best = 0; for (let i = 0; i < pts.length; i++) if (Math.abs(pts[i]![2] - z) < Math.abs(pts[best]![2] - z)) best = i; return best; };
  const target = mb.res.col;
  const segCounts: number[] = [];
  const halfCols = (feather: V3[], top: { pts: V3[]; marks: number[] }, shared?: number[]) => {
    const tSegs: V3[][] = [], fSegs: V3[][] = [];
    let ta = 0, fa = 0;
    const marks = [...top.marks];
    for (const m of marks) { tSegs.push(top.pts.slice(ta, m + 1)); const fi = zCross(feather, top.pts[m]![2]); fSegs.push(feather.slice(fa, Math.max(fa + 2, fi + 1))); ta = m; fa = Math.max(fa + 1, fi); }
    tSegs.push(centreLine); fSegs.push(feather.slice(fa));
    const cols: [V3, V3, 0 | 1 | 2][] = [];
    tSegs.forEach((ts, k) => {
      const n = shared ? shared[k]! : Math.max(4, Math.round(Math.max(arcLength(ts), arcLength(fSegs[k]!)) / target));
      if (!shared) segCounts.push(n);
      const T = resample(ts, n + 1), Fp = resample(fSegs[k]!, n + 1);
      const seg = (k === tSegs.length - 1 ? 2 : k === 0 ? 0 : 1) as 0 | 1 | 2;
      for (let i = cols.length ? 1 : 0; i <= n; i++) cols.push([Fp[i]!, T[i]!, i === n && k < tSegs.length - 1 ? (k === 0 ? 0 : 1) : seg]);
    });
    return cols;
  };
  const colsLat = halfCols(featherLat, lat);
  // the medial half shares the centre line's column count so its welded top row is the same points
  const medShared = [...segCounts];
  if (med.marks.length !== lat.marks.length) throw new Error("footwear: halves differ in segments");
  // medial collar / eyestay counts from their own lengths, the centre line's from the lateral
  const colsMed = (() => {
    const tSegs: V3[][] = []; let ta = 0;
    for (const m of med.marks) { tSegs.push(med.pts.slice(ta, m + 1)); ta = m; }
    tSegs.forEach((ts, k) => { medShared[k] = Math.max(4, Math.round(Math.max(arcLength(ts), arcLength(ts)) / target)); });
    medShared[tSegs.length] = segCounts[segCounts.length - 1]!;
    return halfCols(featherMed, med, medShared);
  })();
  // ---------------------------------------------------------------- meridians
  const V = Math.max(4, Math.round(d.rows * mb.res.rows));
  const meridian = (A: V3, B: V3): V3[] => {
    // the last's section by the plane through A and B that stands normal to the surface (a pattern line)
    const AB = sub(B, A), dist = len(AB), ab = scl(AB, 1 / dist);
    const mid = last.project(lerp3(A, B, 0.5), 0, 20);
    let m = unit(last.grad(mid));
    let nP = cross(ab, m);
    if (len(nP) < 1e-6) nP = cross(ab, [0, 1, 0]);
    nP = unit(nP);
    const gP = (p: V3) => dot(sub(p, A), nP);
    const hint = sub(scl(ab, 1), scl(m, 0));
    const pts = traceCurve(last, gP, A, hint, Math.min(0.0025, dist / 12), (q) => dot(sub(q, A), ab) >= dist - 1e-4 || len(sub(q, B)) < 0.0015, 600);
    // finish exactly on B (drop a last sample that overshot)
    while (pts.length > 2 && dot(sub(pts[pts.length - 1]!, A), ab) > dist) pts.pop();
    pts.push(B);
    void m;
    // a section that set off the wrong way round the last (under the toes, then a chord back through the inside to B: an
    // internal fin the foot runs into) is replaced by A -> B over the outside, each point projected onto the last
    const floorY = Math.min(A[1], B[1]) - 0.002, out = resample(pts, V + 1);
    if (pts.some((q) => q[1] < floorY) || out.some((q) => last.f(q[0], q[1], q[2]) < -0.0015)) {
      const nOut = unit(add(last.normal(A), last.normal(B))), alt: V3[] = [];
      for (let k = 0; k <= 32; k++) { const t = k / 32; alt.push(k === 0 ? A : k === 32 ? B : last.project(add(lerp3(A, B, t), scl(nOut, 0.03 * Math.sin(Math.PI * t))), 0, 20)); }
      return resample(alt, V + 1);
    }
    return out;
  };
  const grid: V3[][][] = [colsLat.map(([A, B]) => meridian(A, B)), colsMed.map(([A, B]) => meridian(A, B))];
  // weld exactly: heel back column, toe column, and the centre-line top row
  const nL = colsLat.length - 1, nM = colsMed.length - 1;
  grid[1]![0] = grid[0]![0]!;
  grid[1]![nM] = grid[0]![nL]!;
  const frontStart = (cols: typeof colsLat) => cols.findIndex((c) => c[2] === 2);
  const fsL = frontStart(colsLat), fsM = frontStart(colsMed);
  if (nL - fsL !== nM - fsM) throw new Error("footwear: centre line counts differ");
  for (let k = 0; k <= nL - fsL; k++) grid[1]![fsM + k]![V] = grid[0]![fsL + k]![V]!;
  // ---------------------------------------------------------------- per point: where it is
  const segOf = (cols: typeof colsLat) => cols.map((c) => c[2]);
  const here: Here[][][] = [];
  const sides: (1 | -1)[] = [1, -1];
  for (let h = 0; h < 2; h++) {
    const G = grid[h]!, segs = segOf(h === 0 ? colsLat : colsMed);
    const su: number[][] = G.map(() => new Array(V + 1).fill(0));
    for (let i = 1; i < G.length; i++) for (let j = 0; j <= V; j++) su[i]![j] = su[i - 1]![j]! + len(sub(G[i]![j]!, G[i - 1]![j]!));
    here.push(G.map((col, i) => {
      const acc = [0]; for (let j = 1; j <= V; j++) acc.push(acc[j - 1]! + len(sub(col[j]!, col[j - 1]!)));
      const tot = acc[V]!;
      return col.map((p, j) => ({ p, side: sides[h]!, seg: segs[i]!, sTop: tot - acc[j]!, sBot: acc[j]!, su: su[i]![j]!, hb: p[1] - (last.floor + last.bed(p[2])) }));
    }));
  }
  // ---------------------------------------------------------------- panels -> layer, material, stitch
  interface PInfo { mat: number; slot: number; t: number; lin: number; seam: [number, number, number, number]; panel: number[] }
  mb.panels = d.panels.map((P) => [P.layer, P.slot, P.mat]); mb.base = [SLOT.upper, d.upperMat];
  if (d.panels.length > PANELS) throw new Error("footwear: too many panels");
  const panelsOf = (H: Here): PInfo => {
    let top: Panel | null = null, topSd = 0;
    for (const P of d.panels) { const s = P.sd(H); if (s > 0 && (!top || P.layer > top.layer)) { top = P; topSd = s; } }
    const layer = top ? top.layer : 0;
    // the stitched edge nearest this point
    let best = 99, along = 0, rows = 0, kind = 0;
    for (const P of d.panels) {
      if (!P.rows) continue;
      const s = P.sd(H);
      const ds = P.stitchSide > 0 ? (top === P ? s : -1) : (s < 0 && layer <= 1 ? -s : -1);
      if (ds > 0 && ds < 0.007 && ds * 1000 < best) { best = ds * 1000; along = P.along(H) * 1000; rows = P.rows; kind = P.stitchSide > 0 ? 0 : 2; }
    }
    // the cut edge's topline stitch
    if (H.seg !== 2 && H.sTop < 0.007 && H.sTop * 1000 < best) { best = H.sTop * 1000; along = H.su * 1000; rows = 1; kind = 1; }
    void topSd;
    const panel = d.panels.map((P) => P.sd(H) * 1000);
    // a lapped edge is 1.1 mm of leather standing proud, ramped over ~2.6 mm (about a grid cell: a sharper step
    // staircases across the grid; the shader draws the crisp edge from the panel distance); a gore lies .6 mm below
    let t = d.thickness(H);
    for (const P of d.panels) { const s = P.sd(H); if (P.layer > 0) t += 0.0011 * Math.min(P.layer, 2) * smooth(s / 0.0026 + 0.35) * (P.layer >= layer || s < 0.002 ? 1 : 1); else if (P.layer < 0) t -= 0.0006 * smooth(s / 0.0009 + 0.5); }
    return { mat: top ? top.mat : d.upperMat, slot: top ? top.slot : SLOT.upper, t, lin: d.lining(H), seam: [best, along, rows, kind], panel };
  };
  // ---------------------------------------------------------------- vertices: outer face, lining, rolled edge, bottom
  const outer: V3[][][] = [], outerN: V3[][][] = [];
  const idxO: number[][][] = [], idxI: number[][][] = [];
  // the offset direction: the last's normal averaged over the neighbouring grid points (twice where the shell is thick,
  // the padded collar): a 4-6 mm offset along a raw per-point normal turns the last's small ripples into lumps
  const NS: V3[][][] = [0, 1].map((h) => {
    const G = here[h]!, raw = G.map((col) => col.map((H) => last.normal(H.p)));
    const avg = (src: V3[][], i: number, j: number): V3 => {
      let a: V3 = [0, 0, 0];
      for (let di = -1; di <= 1; di++) for (let dj = -1; dj <= 1; dj++) {
        const ii = i + di, jj = j + dj;
        if (ii < 0 || ii >= src.length || jj < 0 || jj > V) continue;
        a = add(a, src[ii]![jj]!);
      }
      return unit(a);
    };
    const s1 = raw.map((col, i) => col.map((_, j) => avg(raw, i, j)));
    return s1.map((col, i) => col.map((n, j) => { const t = panelsOf(G[i]![j]!).t; return t > 0.0035 ? avg(s1, i, j) : n; }));
  });
  for (let h = 0; h < 2; h++) {
    const G = grid[h]!;
    outer.push([]); outerN.push([]); idxO.push([]); idxI.push([]);
    for (let i = 0; i < G.length; i++) {
      const oc: V3[] = [], on: V3[] = [], io: number[] = [], ii: number[] = [];
      for (let j = 0; j <= V; j++) {
        const welded = h === 1 && (i === 0 || i === nM || (i >= fsM && j === V));
        if (welded) {
          const li = i === 0 ? 0 : i === nM ? nL : fsL + (i - fsM);
          oc.push(outer[0]![li]![j]!); on.push(outerN[0]![li]![j]!); io.push(idxO[0]![li]![j]!); ii.push(idxI[0]![li]![j]!);
          continue;
        }
        const H = here[h]![i]![j]!, info = panelsOf(H);
        const n = NS[h]![i]![j]!;
        const po = add(H.p, scl(n, info.t)), pi = add(H.p, scl(n, info.lin)), ni = scl(n, -1);
        oc.push(po); on.push(n);
        io.push(mb.v(po, n, info.mat, info.slot, [H.su, H.sBot], info.seam, info.panel));
        ii.push(mb.v(pi, ni, MAT.lining, SLOT.lining, [H.su, H.sBot], [99, 0, 0, 0]));
      }
      outer[h]!.push(oc); outerN[h]!.push(on); idxO[h]!.push(io); idxI[h]!.push(ii);
    }
  }
  // the lasting margin's bottom row (the feather row dropped to LASTING_DROP under the footbed, straight down; the
  // heel-back and toe-tip columns welded across the halves like the feather row they hang from)
  const skirt: { o: number[]; i: number[] }[] = [];
  for (let h = 0; h < 2; h++) {
    const so: number[] = [], si: number[] = [];
    for (let i = 0; i < grid[h]!.length; i++) {
      if (h === 1 && (i === 0 || i === nM)) { const li = i === 0 ? 0 : nL; so.push(skirt[0]!.o[li]!); si.push(skirt[0]!.i[li]!); continue; }
      const H = here[h]![i]![0]!, info = panelsOf(H), po = outer[h]![i]![0]!, n = outerN[h]![i]![0]!, k = idxI[h]![i]![0]!;
      const pin: V3 = [mb.P[k * 3]!, mb.P[k * 3 + 1]!, mb.P[k * 3 + 2]!];
      const down = (q: V3): V3 => [q[0], Math.min(q[1], last.floor + last.bed(q[2]) - LASTING_DROP), q[2]];
      so.push(mb.v(down(po), n, info.mat, info.slot, [H.su, H.sBot], [99, 0, 0, 0], info.panel));
      si.push(mb.v(down(pin), scl(n, -1), MAT.lining, SLOT.lining, [H.su, H.sBot], [99, 0, 0, 0]));
    }
    skirt.push({ o: so, i: si });
  }
  // faces: outer counter-clockwise from outside. Lateral columns run heel -> toe; check the orientation once
  const orient = (h: number) => {
    const i = Math.floor(grid[h]!.length / 2), j = Math.floor(V / 2);
    const a = outer[h]![i]![j]!, b = outer[h]![i + 1]![j]!, c = outer[h]![i]![j + 1]!;
    return dot(cross(sub(b, a), sub(c, a)), outerN[h]![i]![j]!) > 0;
  };
  for (let h = 0; h < 2; h++) {
    const ccw = orient(h), O = idxO[h]!, I = idxI[h]!;
    for (let i = 0; i < O.length - 1; i++) for (let j = 0; j < V; j++) {
      const a = O[i]![j]!, b = O[i + 1]![j]!, c = O[i + 1]![j + 1]!, e = O[i]![j + 1]!;
      if (ccw) mb.quad(a, b, c, e); else mb.quad(a, e, c, b);
      const a2 = I[i]![j]!, b2 = I[i + 1]![j]!, c2 = I[i + 1]![j + 1]!, e2 = I[i]![j + 1]!;
      if (ccw) mb.quad(a2, e2, c2, b2); else mb.quad(a2, b2, c2, e2);
    }
    // the lasting margin: the upper runs on from the feather down into the sole, its edge LASTING_DROP under the
    // footbed, so it laps every sole's top (a welt's ledge 1.8 mm over the footbed, a cupsole's or a moccasin's wrap
    // higher) and no line of daylight runs between the upper and the sole round the shoe; closed there to the lining
    const SO = skirt[h]!.o, SI = skirt[h]!.i;
    for (let i = 0; i < O.length - 1; i++) {
      const a = SO[i]!, b = SO[i + 1]!, c = O[i + 1]![0]!, e = O[i]![0]!;
      if (ccw) mb.quad(a, b, c, e); else mb.quad(a, e, c, b);
      const a2 = SI[i]!, b2 = SI[i + 1]!, c2 = I[i + 1]![0]!, e2 = I[i]![0]!;
      if (ccw) mb.quad(a2, e2, c2, b2); else mb.quad(a2, b2, c2, e2);
      const a3 = SO[i]!, b3 = SO[i + 1]!, c3 = SI[i + 1]!, e3 = SI[i]!;
      if (ccw) mb.quad(a3, e3, c3, b3); else mb.quad(a3, b3, c3, e3);
    }
  }
  // the rolled edge round the cut (collar + lacing opening): columns before the front segment, both halves (one strip
  // through the heel's back column)
  const R = Math.max(1, mb.res.roll);
  const edgeRing = (h: number, i: number): number[] => {
    const G = grid[h]!, H = here[h]![i]![V]!;
    const po = outer[h]![i]![V]!, piIdx = idxI[h]![i]![V]!;
    const pin: V3 = [mb.P[piIdx * 3]!, mb.P[piIdx * 3 + 1]!, mb.P[piIdx * 3 + 2]!];
    const ahead = unit(sub(G[i]![V]!, G[i]![V - 2]!));
    const c = lerp3(po, pin, 0.5), rad = scl(sub(po, pin), 0.5), r = len(rad);
    const info = panelsOf(H);
    const out: number[] = [idxO[h]![i]![V]!];
    for (let k = 1; k < R; k++) {
      const a = Math.PI * k / R;
      const dir = add(scl(rad, dcos(a) / r), scl(ahead, dsin(a)));
      const p = add(c, add(scl(rad, dcos(a)), scl(ahead, dsin(a) * Math.max(r, 0.0012))));
      out.push(mb.v(p, unit(dir), k < R / 2 ? info.mat : MAT.lining, k < R / 2 ? info.slot : SLOT.lining, [H.su, H.sBot + 0.001 * k], [0.2, H.su * 1000, 0, 1], k < R / 2 ? info.panel : undefined));
    }
    out.push(piIdx);
    return out;
  };
  const cutCols = (h: number) => { const f = h === 0 ? fsL : fsM; return Array.from({ length: f }, (_, i) => i); };
  const ringsL = cutCols(0).map((i) => edgeRing(0, i)), ringsM = cutCols(1).map((i) => (i === 0 ? ringsL[0]! : edgeRing(1, i)));
  for (const [rings, h] of [[ringsL, 0], [ringsM, 1]] as const) {
    const ccw = orient(h);
    for (let i = 0; i < rings.length - 1; i++) for (let k = 0; k < R; k++) {
      const a = rings[i]![k]!, b = rings[i + 1]![k]!, c = rings[i + 1]![k + 1]!, e = rings[i]![k + 1]!;
      if (ccw) mb.quad(a, b, c, e); else mb.quad(a, e, c, b);
    }
  }
  return { grid, here, outer, outerN, segEnd: [[fsL, fsL, nL], [fsM, fsM, nM]], feather: [...featherLat, ...featherMed.slice(1, -1).reverse()], featherLat, featherMed, topCurves: tops };
}

void TAU;
