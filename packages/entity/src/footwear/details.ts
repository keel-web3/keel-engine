// Footwear: the program details that are their own parts. Sneaker: a padded tongue under the eyestays, metal eyelets
// and flat laces criss-crossed over it, tied in a bow. Chelsea: webbing pull tabs at the back and the front. Driver: a
// leather thong round the collar, tied in a bow at the front.
// Every part is placed on the last (projected, then offset along its normal), so it lies on the shoe it belongs to.
import { dcos, dsin } from "@keel-engine/core/dmath";
import { add, cross, dot, len, lerp3, resample, scl, smooth, sub, traceCurve, unit, type Last, type V3 } from "./last.ts";
import { SLOT, type Design } from "./design.ts";
import { MAT, type MeshBuilder } from "./mesh.ts";
import type { UpperInfo } from "./upper.ts";
import { buildClosure } from "./closure.ts";

const PI = Math.PI;

/** A strip swept along a path: a rectangle (w across, th through, the through axis the given normal) or a round cord. */
export function sweep(mb: MeshBuilder, path: readonly V3[], ups: readonly V3[], w: (k: number) => number, th: (k: number) => number, mat: number, slot: number, round: boolean, capped = true, psd?: readonly number[]): void {
  const n = path.length, sides = round ? mb.res.cordSides : 4;
  const rings: number[][] = [];
  let along = 0;
  for (let k = 0; k < n; k++) {
    const p = path[k]!;
    if (k > 0) along += len(sub(p, path[k - 1]!));
    const T = unit(sub(path[Math.min(n - 1, k + 1)]!, path[Math.max(0, k - 1)]!));
    let N = sub(ups[k]!, scl(T, dot(ups[k]!, T)));
    N = len(N) > 1e-9 ? unit(N) : unit(cross(T, [1, 0, 0]));
    const B = cross(T, N);
    const ring: number[] = [];
    const hw = w(k) / 2, ht = th(k) / 2;
    if (round) {
      for (let s = 0; s < sides; s++) {
        const a = 2 * PI * s / sides, c = dcos(a), si = dsin(a);
        const dir = add(scl(N, c), scl(B, si));
        ring.push(mb.v(add(p, add(scl(N, c * ht), scl(B, si * hw))), dir, mat, slot, [along, s / sides], undefined, psd));
      }
    } else {
      // a flat strip with softly rounded edges: 4 corners, each with its own (bevelled) normal
      const corner: [number, number][] = [[1, 1], [-1, 1], [-1, -1], [1, -1]];
      for (const [cb, cn] of corner) ring.push(mb.v(add(p, add(scl(B, cb * hw), scl(N, cn * ht))), unit(add(scl(B, cb * 0.6), scl(N, cn))), mat, slot, [along, cb], undefined, psd));
    }
    rings.push(ring);
  }
  for (let k = 0; k < n - 1; k++) for (let s = 0; s < sides; s++) {
    const a = rings[k]![s]!, b = rings[k]![(s + 1) % sides]!, c = rings[k + 1]![(s + 1) % sides]!, d = rings[k + 1]![s]!;
    mb.quad(a, d, c, b);
  }
  if (capped) {
    const r0 = rings[0]!, r1 = rings[n - 1]!;
    for (let s = 1; s < sides - 1; s++) { mb.tri(r0[0]!, r0[s]!, r0[s + 1]!); mb.tri(r1[0]!, r1[s + 1]!, r1[s]!); }
  }
}

/** A torus (an eyelet's rolled rim) at c, its axis n. */
export function torus(mb: MeshBuilder, c: V3, n: V3, R: number, r: number, mat: number, slot: number): void {
  const a0 = unit(cross(n, Math.abs(n[1]) < 0.9 ? [0, 1, 0] : [1, 0, 0])), b0 = cross(n, a0);
  const U = mb.res.torusU, Vn = mb.res.torusV, ids: number[][] = [];
  if (U === 0) return;
  for (let i = 0; i < U; i++) {
    const t = 2 * PI * i / U, rd = add(scl(a0, dcos(t)), scl(b0, dsin(t)));
    const row: number[] = [];
    for (let j = 0; j < Vn; j++) {
      const s = 2 * PI * j / Vn, nn = add(scl(rd, dcos(s)), scl(n, dsin(s)));
      row.push(mb.v(add(c, add(scl(rd, R), scl(nn, r))), nn, mat, slot, [t, s]));
    }
    ids.push(row);
  }
  for (let i = 0; i < U; i++) for (let j = 0; j < Vn; j++) {
    const a = ids[i]![j]!, b = ids[(i + 1) % U]![j]!, cc = ids[(i + 1) % U]![(j + 1) % Vn]!, d = ids[i]![(j + 1) % Vn]!;
    mb.quad(a, b, cc, d);
  }
}

/** A small ellipsoid (a knot). */
export function blob(mb: MeshBuilder, c: V3, ax: V3, ay: V3, az: V3, mat: number, slot: number): void {
  const U = mb.res.lod ? 6 : 10, Vn = mb.res.lod ? 3 : 6, ids: number[][] = [];
  for (let j = 0; j <= Vn; j++) {
    const ph = PI * j / Vn - PI / 2, row: number[] = [];
    for (let i = 0; i < U; i++) {
      const t = 2 * PI * i / U, x = dcos(ph) * dcos(t), y = dcos(ph) * dsin(t), z = dsin(ph);
      const p = add(c, add(add(scl(ax, x), scl(ay, y)), scl(az, z)));
      row.push(mb.v(p, unit(sub(p, c)), mat, slot, [t, ph]));
    }
    ids.push(row);
  }
  for (let j = 0; j < Vn; j++) for (let i = 0; i < U; i++) mb.quad(ids[j]![i]!, ids[j]![(i + 1) % U]!, ids[j + 1]![(i + 1) % U]!, ids[j + 1]![i]!);
}

/** Lay a path on the shoe: each point projected onto the last, then lifted `off(k)` along the normal. */
function drape(last: Last, pts: readonly V3[], off: (k: number, chordOff: number) => number): { path: V3[]; ups: V3[] } {
  const path: V3[] = [], ups: V3[] = [];
  pts.forEach((p, k) => {
    const q = last.project(p, 0, 12), n = last.normal(q);
    const chord = dot(sub(p, q), n);
    path.push(add(q, scl(n, off(k, chord)))); ups.push(n);
  });
  return { path, ups };
}

export function buildDetails(last: Last, d: Design, up: UpperInfo, mb: MeshBuilder): void {
  const prog = last.g.program, cl = last.g.closure;
  // a mary-jane is its own low-cut pattern on any closed last: none of the program's own parts, only its strap
  if (cl === "maryjane") { buildClosure(last, d, mb); return; }
  if (d.laced) {
    // straps or buckles in place of the laces: the tongue stays under them
    const strapped = cl === "strap" || cl === "buckle";
    const lacing = sneaker(last, d, up, mb, !strapped);
    // a webbing pull loop at the back of a high collar
    if (prog === "hightop" || prog === "combat") pullTab(last, d, mb, 0, 0.013, 0.008, 0.0058, 0.0024);
    if (strapped) buildClosure(last, d, mb, lacing.tongueOff, lacing.eyes);
    return;
  } else if (prog === "chelsea") chelsea(last, d, mb);
  else if (prog === "blockboot") { pullTab(last, d, mb, 0, 0.011, 0.01); zipPull(last, d, mb); }
  else if (prog === "driver") driver(last, d, up, mb);
  // slip-on, loafer: the pattern is the whole shoe
  buildClosure(last, d, mb);
}

// ------------------------------------------------------------------------------------------------ sneaker
function sneaker(last: Last, d: Design, up: UpperInfo, mb: MeshBuilder, laces = true): { tongueOff: (p: V3) => number; eyes: { c: V3; n: V3 }[][] } {
  const V = up.grid[0]![0]!.length - 1, g = last.g;
  // --- the lacing edges (outer face, top row of the eyestay columns), throat -> collar
  const edge = (h: number) => {
    const cols: { i: number; p: V3 }[] = [];
    up.here[h]!.forEach((col, i) => { if (col[V]!.seg === 1) cols.push({ i, p: up.outer[h]![i]![V]! }); });
    return cols.reverse();
  };
  const eL = edge(0), eM = edge(1);
  const arc = (e: { p: V3 }[]) => { const a = [0]; for (let k = 1; k < e.length; k++) a.push(a[k - 1]! + len(sub(e[k]!.p, e[k - 1]!.p))); return a; };
  const aL = arc(eL), aM = arc(eM);
  const N = g.eyelets;
  // an eyelet `inset` below the edge on the column at arc s
  const eyeAt = (h: number, e: { i: number }[], a: number[], s: number): { c: V3; n: V3 } => {
    let k = 0; while (k < a.length - 2 && a[k + 1]! < s) k++;
    const i = e[k]!.i, col = up.here[h]![i]!;
    let j = V; while (j > 0 && col[j]!.sTop < 0.0062) j--;
    const c = up.outer[h]![i]![j]!, n = up.outerN[h]![i]![j]!;
    return { c: add(c, scl(n, 0.0003)), n };
  };
  const eyes: { c: V3; n: V3 }[][] = [[], []];
  for (let k = 0; k < N; k++) {
    const u = k / (N - 1);
    eyes[0]!.push(eyeAt(0, eL, aL, 0.0095 + u * (aL[aL.length - 1]! - 0.0145)));
    eyes[1]!.push(eyeAt(1, eM, aM, 0.0095 + u * (aM[aM.length - 1]! - 0.0145)));
  }
  // a runner's lace loops are webbing in the overlay's colour; the rest are metal eyelets
  const runner = g.program === "runner";
  if (laces) for (const side of eyes) for (const e of side) torus(mb, e.c, e.n, runner ? 0.0017 : 0.0019, runner ? 0.0008 : 0.00062, runner ? MAT.textile : MAT.metal, runner ? SLOT.overlay : SLOT.metal);

  // --- the tongue: up the centre line from under the vamp past the collar's front, padded, leaning off the shin
  const throat = last.project([0, last.floor + last.bed(d.zThroat) + 0.04, d.zThroat - 0.008]);
  // (under straps the tongue stops just over the collar: no laces to tie over it)
  const yTop = d.collarY(PI) + (laces ? (last.g.sole >= 0.03 ? 0.008 : 0.013) : 0.005);
  const cl = traceCurve(last, (p) => p[0], throat, [0, 0.5, -1], 0.002, (q, i) => q[1] > yTop || i > 70, 400);
  const C = resample(cl, Math.max(8, Math.round(28 * mb.res.along)));
  const tl = C.length - 1;
  const xCut = (v: number) => {
    const end = v > 0.86 ? Math.sqrt(Math.max(0, 1 - ((v - 0.86) / 0.14) * ((v - 0.86) / 0.14))) : 1;
    return (d.gap + 0.012 + 0.004 * smooth(v / 0.5)) * end + 0.002;
  };
  const XS = 11;
  const tO: number[][] = [], tI: number[][] = [];
  const tops: V3[][] = [];
  for (let k = 0; k <= tl; k++) {
    const v = k / tl, c = C[k]!, w = xCut(v);
    const lean = 0.006 * smooth((v - 0.62) / 0.38);
    const ro: number[] = [], ri: number[] = [], tr: V3[] = [];
    for (let s = 0; s < XS; s++) {
      const x = -w + 2 * w * s / (XS - 1), xn = Math.abs(x) / w;
      const q = last.project([x, c[1], c[2]], 0, 12), n = last.normal(q);
      // padding: thick in the middle, thinning to the edges and the bottom
      const pad = 0.0011 + (0.0017 + 0.0016 * smooth((v - 0.55) / 0.35)) * (1 - xn * xn) * smooth(v / 0.25);
      const base = 0.0004 + lean;
      const po = add(q, scl(n, base + pad)), pi = add(q, scl(n, base));
      ro.push(mb.v(po, n, MAT.textile, SLOT.upper, [x, v], [99, 0, 0, 0])); ri.push(mb.v(pi, scl(n, -1), MAT.lining, SLOT.lining, [x, v]));
      tr.push(po);
    }
    tO.push(ro); tI.push(ri); tops.push(tr);
  }
  for (let k = 0; k < tl; k++) for (let s = 0; s < XS - 1; s++) {
    mb.quad(tO[k]![s]!, tO[k]![s + 1]!, tO[k + 1]![s + 1]!, tO[k + 1]![s]!);
    mb.quad(tI[k]![s]!, tI[k + 1]![s]!, tI[k + 1]![s + 1]!, tI[k]![s + 1]!);
  }
  // rims: the sides and the top end
  for (let k = 0; k < tl; k++) { mb.quad(tO[k]![0]!, tO[k + 1]![0]!, tI[k + 1]![0]!, tI[k]![0]!); mb.quad(tO[k]![XS - 1]!, tI[k]![XS - 1]!, tI[k + 1]![XS - 1]!, tO[k + 1]![XS - 1]!); }
  for (let s = 0; s < XS - 1; s++) mb.quad(tO[tl]![s]!, tI[tl]![s]!, tI[tl]![s + 1]!, tO[tl]![s + 1]!);
  // orientation of the tongue's faces: check once (the centre line runs up the instep, x across)
  {
    const a = mb.pos(tO[5]![5]!), b = mb.pos(tO[5]![6]!), c = mb.pos(tO[6]![5]!), n = last.normal(C[5]!);
    if (dot(cross(sub(b, a), sub(c, a)), n) < 0) { /* the quads above are wound for this case */ }
  }
  // the tongue's top surface over the centre line (for the laces): height over the last at a point
  const tongueOff = (p: V3): number => {
    const q = last.project(p, 0, 12);
    let best = 0, bd = 1e9;
    for (let k = 0; k <= tl; k++) { const dd = Math.abs(C[k]![1] - q[1]) + Math.abs(C[k]![2] - q[2]); if (dd < bd) { bd = dd; best = k; } }
    const v = best / tl, w = xCut(v), xn = Math.min(1, Math.abs(q[0]) / w);
    return 0.0004 + 0.006 * smooth((v - 0.62) / 0.38) + 0.0011 + (0.0017 + 0.0016 * smooth((v - 0.55) / 0.35)) * (1 - xn * xn) * smooth(v / 0.25);
  };

  if (!laces) return { tongueOff, eyes };
  // --- the laces: a bar across the throat pair, then criss-cross to the top pair, a bow on the top
  // (a platform sneaker's laces: a thicker, rounder lace, so the criss-cross stands off the tongue at the pool's scale)
  const plat = last.g.sole >= 0.03, LW = plat ? 0.0056 : 0.0062, LT = plat ? 0.0021 : 0.0011;
  const laceSeg = (A: { c: V3; n: V3 }, B: { c: V3; n: V3 }, over: number) => {
    const S = Math.max(mb.res.lod === 2 ? 2 : 4, Math.round(18 * mb.res.along) - (mb.res.lod === 2 ? 2 : 0)), pts: V3[] = [];
    for (let k = 0; k <= S; k++) pts.push(lerp3(A.c, B.c, k / S));
    const { path, ups } = drape(last, pts, (k, chord) => {
      const u = k / S, endW = k === 0 || k === S ? 1 : 0;
      const lift = Math.max(chord + LT / 2, tongueOff(pts[k]!) + LT / 2 + over);
      // into the eyelet's hole at the ends
      return lift * (1 - endW) + (chord - 0.0008) * endW + 0 * u;
    });
    sweep(mb, path, ups, () => LW, () => LT, MAT.lace, SLOT.lace, false);
  };
  laceSeg(eyes[0]![0]!, eyes[1]![0]!, 0);
  for (let k = 0; k < N - 1; k++) {
    laceSeg(eyes[0]![k]!, eyes[1]![k + 1]!, plat ? 0.0024 : 0.0011);
    laceSeg(eyes[1]![k]!, eyes[0]![k + 1]!, 0);
  }
  // the bow: a knot over the centre above the top pair, two loops lying out to the sides, two tails hanging
  const tL = eyes[0]![N - 1]!, tM = eyes[1]![N - 1]!;
  const mid = lerp3(tL.c, tM.c, 0.5);
  const kq = last.project(add(mid, [0, 0.004, -0.0015]), 0, 12), kn = last.normal(kq);
  const knotOff = tongueOff(kq) + 0.0024;
  const K = add(kq, scl(kn, knotOff));
  laceSeg(tL, { c: K, n: kn }, 0.0009); laceSeg(tM, { c: K, n: kn }, 0.0009);
  const X = unit(sub(tL.c, tM.c)), upT: V3 = [0, 1, -0.6], Y = unit(sub(upT, add(scl(kn, dot(upT, kn)), scl(X, dot(upT, X)))));
  blob(mb, K, scl(X, 0.0045), scl(Y, 0.0034), scl(kn, 0.0024), MAT.lace, SLOT.lace);
  // far (128 px): the knot alone; the loops and tails are under a pixel
  if (mb.res.bow) for (const sg of [1, -1]) {
    // loop: out to the side and back, a flattened ellipse in the shoe's surface, draped
    const lp: V3[] = [];
    // (a platform sneaker's bow: smaller loops lying on the vamp; the film's 19 mm loops read as an empty ring at the pool's scale)
    const R1 = plat ? 0.012 : 0.019, R2 = plat ? 0.0055 : 0.0085, tilt = sg > 0 ? -0.35 : -0.5;
    for (let k = 0; k <= 24; k++) {
      const a = 2 * PI * k / 24;
      const lx = sg * R1 * (1 - dcos(a)), ly = R2 * dsin(a) + tilt * Math.abs(lx);
      lp.push(add(K, add(scl(X, lx), scl(Y, ly))));
    }
    const lo = drape(last, lp, (k) => { const e = Math.min(k, 24 - k) / 12; return knotOff * (1 - 0.4 * e) + 0.0028 * dsin(PI * e); });
    sweep(mb, lo.path, lo.ups, () => LW * 0.9, () => LT, MAT.lace, SLOT.lace, false, false);
    // tail: from the knot down the side, ending in an aglet
    const tp: V3[] = [];
    for (let k = 0; k <= 14; k++) { const u = k / 14; tp.push(add(K, add(scl(X, sg * (0.003 + 0.016 * u - 0.006 * u * u)), scl(Y, -0.004 - 0.046 * u)))); }
    const ta = drape(last, tp, (k) => knotOff * (1 - k / 14) + Math.max(tongueOff(tp[k]!), 0.0065) * (k / 14) + 0.0012);
    sweep(mb, ta.path, ta.ups, () => LW * 0.92, () => LT, MAT.lace, SLOT.lace, false);
    const aEnd = ta.path[ta.path.length - 1]!, aDir = unit(sub(aEnd, ta.path[ta.path.length - 2]!));
    sweep(mb, [aEnd, add(aEnd, scl(aDir, 0.011))], [ta.ups[ta.ups.length - 1]!, ta.ups[ta.ups.length - 1]!], () => 0.0026, () => 0.0026, MAT.metal, SLOT.lace, true);
  }
  return { tongueOff, eyes };
}

// ------------------------------------------------------------------------------------------------ chelsea
function chelsea(last: Last, d: Design, mb: MeshBuilder): void {
  // pull tabs: a webbing loop at the back (and a smaller one at the front)
  pullTab(last, d, mb, 0, 0.014, 0.02);
  pullTab(last, d, mb, PI, 0.012, 0.012);
}

/** A zip's pull: a small metal tab hanging from the slider at the top of the inside zip. */
function zipPull(last: Last, d: Design, mb: MeshBuilder): void {
  const [cx, cz, rx] = last.leg(0.01);
  const y = d.collarY(PI / 2) - 0.006;
  const hit = last.rayHit([cx - rx - 0.06, y, cz + 0.002], [cx, y, cz + 0.002], 0);
  if (!hit) return;
  const n = last.normal(hit), c = add(hit, scl(n, 0.0032));
  blob(mb, c, [0, 0.0016, 0], [0, 0, 0.0022], scl(n, 0.0009), MAT.metal, SLOT.metal);
  const down = add(c, [0, -0.011, 0]);
  sweep(mb, [c, down], [n, n], () => 0.0036, () => 0.0007, MAT.metal, SLOT.metal, false);
}

/** A webbing pull loop at angle th round the collar, stitched down outside, folded over the top. */
function pullTab(last: Last, d: Design, mb: MeshBuilder, th0: number, w0: number, hUp0: number, shell = 0.0023, inner = 0): void {
  const tab = (th: number, w: number, hUp: number) => {
    const top = d.collarY(th);
    const [cx, cz] = last.leg(top);
    const dir: V3 = [0, 0, th < PI / 2 ? -1 : 1];
    const at = (y: number) => last.rayHit(add([cx, y, cz], scl(dir, 0.09)), [cx, y, cz], 0);
    const pTop = at(top - 0.0005);
    if (!pTop) return;
    const nTop = last.normal(pTop);
    const path: V3[] = [], ups: V3[] = [];
    // outside: stitched down from top-.022 to the top
    for (let k = 0; k <= 6; k++) {
      const y = top - 0.022 + 0.022 * k / 6, p = at(y);
      if (!p) continue;
      const n = last.normal(p);
      path.push(add(p, scl(n, shell + 0.0006))); ups.push(n);
    }
    // the loop over the top: up, round, and down inside
    const r = 0.0035;
    for (let k = 1; k <= 10; k++) {
      const a = PI * k / 10;
      const o = shell + 0.0006 - (shell + 0.0006 + 0.0012 + inner) * (1 - dcos(a)) / 2;
      const yUp = hUp * dsin(a / 2) + r * dsin(a);
      const p = add(add(pTop, scl(nTop, o)), [0, yUp * (k < 10 ? 1 : 1), 0]);
      path.push(p); ups.push(unit(add(scl(nTop, dcos(a)), [0, dsin(a), 0])));
    }
    for (let k = 1; k <= 5; k++) {
      const y = top - 0.02 * k / 5, p = at(y);
      if (!p) continue;
      const n = last.normal(p);
      path.push(add(p, scl(n, -0.0012 - inner))); ups.push(scl(n, -1));
    }
    sweep(mb, path, ups, () => w, () => 0.0012, MAT.textile, SLOT.accent, false);
  };
  tab(th0, w0, hUp0);
}

// ------------------------------------------------------------------------------------------------ driver
function driver(last: Last, d: Design, up: UpperInfo, mb: MeshBuilder): void {
  const V = up.grid[0]![0]!.length - 1;
  // the thong runs round the collar 6 mm under its edge, on the binding, both halves, heel -> front
  const run = (h: number) => {
    const pts: V3[] = [], ups: V3[] = [];
    up.here[h]!.forEach((col, i) => {
      if (col[V]!.seg !== 0) return;
      let j = V; while (j > 0 && col[j]!.sTop < 0.0045) j--;
      const p = up.outer[h]![i]![j]!, n = up.outerN[h]![i]![j]!;
      pts.push(add(p, scl(n, 0.0009))); ups.push(n);
    });
    return { pts, ups };
  };
  const a = run(0), b = run(1);
  // one cord: medial front -> heel -> lateral front
  const path = [...[...b.pts].reverse(), ...a.pts.slice(1)], ups = [...[...b.ups].reverse(), ...a.ups.slice(1)];
  const rp = resample(path, Math.max(12, Math.round(Math.max(24, path.length / 2) * mb.res.along)));
  const ru = rp.map((p) => last.normal(last.project(p, 0, 10)));
  // it goes through slots: dips under the leather every 22 mm for 5 mm (pushed in, so the binding covers it)
  let acc = 0;
  const dip = rp.map((p, k) => { if (k > 0) acc += len(sub(p, rp[k - 1]!)); const u = (acc % 0.022) / 0.022; return u > 0.78 ? -0.0016 * dsin(PI * (u - 0.78) / 0.22) : 0; });
  const cord = rp.map((p, k) => add(p, scl(ru[k]!, dip[k]!)));
  sweep(mb, cord, ru, () => 0.0026, () => 0.0026, MAT.lace, SLOT.lace, true);
  // the bow at the front: a knot, two short loops and two tails ending in little knots
  const front = lerp3(a.pts[a.pts.length - 1]!, b.pts[b.pts.length - 1]!, 0.5);
  const fq = last.project(front, 0, 12), fn = last.normal(fq);
  const K = add(fq, scl(fn, 0.0045));
  const X: V3 = [1, 0, 0], Y = unit(cross(fn, X));
  blob(mb, K, scl(X, 0.0035), scl(Y, 0.0028), scl(fn, 0.0022), MAT.lace, SLOT.lace);
  if (mb.res.bow) for (const sg of [1, -1]) {
    const lp: V3[] = [];
    for (let k = 0; k <= 18; k++) { const t = 2 * PI * k / 18; lp.push(add(K, add(scl(X, sg * 0.011 * (1 - dcos(t))), scl(Y, 0.005 * dsin(t) - 0.003 * (1 - dcos(t)))))); }
    const lo = drape(last, lp, (k) => 0.0045 + 0.002 * dsin(PI * k / 18));
    sweep(mb, lo.path, lo.ups, () => 0.0026, () => 0.0026, MAT.lace, SLOT.lace, true, false);
    const tp: V3[] = [];
    for (let k = 0; k <= 10; k++) { const u = k / 10; tp.push(add(K, add(scl(X, sg * (0.003 + 0.007 * u)), scl(Y, -0.004 - 0.03 * u)))); }
    const ta = drape(last, tp, () => 0.0042);
    sweep(mb, ta.path, ta.ups, () => 0.0026, () => 0.0026, MAT.lace, SLOT.lace, true);
    const e = ta.path[ta.path.length - 1]!, en = ta.ups[ta.ups.length - 1]!;
    blob(mb, e, scl(X, 0.0024), scl(Y, 0.0024), scl(en, 0.002), MAT.lace, SLOT.lace);
  }
}
