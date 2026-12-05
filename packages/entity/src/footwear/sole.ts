// Footwear: the BOTTOM of the shoe, built from the feather outline outward the way it is made:
//   sneaker  a stitched rubber cupsole: a gum outsole layer, a white cup wall rising round the upper (higher at the
//            toe bumper and the heel), a groove and a stitch row round its wall, the tread underneath;
//   chelsea  a Goodyear-welted leather sole: a welt ledge with its stitch round the forefoot, a burnished sole edge, the
//            shank raised off the floor through the waist, and a stacked-leather block heel with a rubber top lift;
//   driver   a thin rubber sole that wraps up the heel, studded with rubber nubs (gommini) underneath and round the heel.
// Every ring of the sole shares one outline parameter (arc length round the footprint), so the wall is a clean grid
// and the bottom is a strip between the lateral and medial halves.
import { dcos, dsin } from "@keel-engine/core/dmath";
import { add, len, lerp3, resample, scl, smooth, sub, unit, type Last, type V3 } from "./last.ts";
import { MAT, type MeshBuilder } from "./mesh.ts";
import { SLOT } from "./design.ts";

export interface SoleInfo {
  /** heel contact (z of the rearmost floor contact standing) and the sole's toe tip (z) */
  heelContact: number; toeTip: number; heelBack: number;
  /** the sole's outline (plan) and its bottom height */
  outline: V3[];
  bottom(z: number): number;
}

type Prof = { d: number; y: number; mat: number; slot: number; seam?: [number, number, number, number] | undefined };

export function buildSole(last: Last, featherLat: V3[], featherMed: V3[], mb: MeshBuilder): SoleInfo {
  const g = last.g, F = last.foot, L = F.length, prog = g.program;
  const H = mb.res.soleH, Mc = Math.max(2, Math.round(mb.res.soleM * (prog === "driver" ? 22 / 18 : 1)));
  const lat = resample(featherLat, H + 1), med = resample(featherMed, H + 1);
  med[0] = lat[0]!; med[H] = lat[H]!;
  const z0 = lat[0]![2], z1 = lat[H]![2];
  const zBreast = -F.back + 0.27 * L, crease = last.crease;
  const spring = (z: number) => { const zs = crease + 0.012; if (z <= zs) return 0; const u = (z - zs) / (z1 + 0.006 - zs); return g.spring * u * u; };
  // the bottom's height standing (y)
  const bottom = (z: number): number => {
    let y = last.floor + spring(z);
    if (prog === "sneaker") y += 0.0055 * smooth((z0 + 0.024 - z) / 0.026);
    // the driver's plate rides its nubs' height (2.6 mm) so the nub tips, not the plate, stand on the floor
    else if (prog === "driver") y += 0.0026 + 0.0075 * smooth((z0 + 0.034 - z) / 0.036);
    else {
      // the shank: raised off the floor from the heel's breast to the ball (the waist of a heeled shoe)
      const w = 1 - smooth((z - zBreast) / (crease - 0.018 - zBreast));
      y += w * (last.bed(z) - 0.0085);
    }
    return y;
  };
  // outward plan normals
  const nrm = (pts: V3[], i: number, s: 1 | -1): V3 => {
    const a = pts[Math.max(0, i - 1)]!, b = pts[Math.min(pts.length - 1, i + 1)]!;
    const t = unit([b[0] - a[0], 0, b[2] - a[2]]);
    const n: V3 = [t[2] * s, 0, -t[0] * s];
    return n;
  };
  const sideN = (pts: V3[], i: number): V3 => {
    // pick the sign that points away from the footprint's centre line at that z
    const [xl, xm] = last.edges(Math.max(last.z0 + 1e-4, Math.min(last.z1 - 1e-4, pts[i]![2])));
    const c = (xl + xm) / 2;
    let n = nrm(pts, i, 1);
    const p = pts[i]!;
    if (i === 0) return [0, 0, -1];
    if (i === pts.length - 1) return [0, 0, 1];
    if ((p[0] - c) * n[0] + (p[2] - (z0 + z1) / 2) * n[2] * 0.02 < 0) n = scl(n, -1);
    return n;
  };
  // the profile up the wall at outline point (z, side)
  const prof = (z: number, side: 1 | -1, k: number): Prof[] => {
    const yb = bottom(z), bed = last.floor + last.bed(z);
    const along = k * 0.0013 * 1000;
    if (prog === "sneaker") {
      const toe = smooth((z - (z1 - 0.045)) / 0.04), heel = smooth((z0 + 0.03 - z) / 0.03);
      const ext = 0.0043 + 0.0012 * toe + 0.0004 * heel;
      const top = bed + 0.0085 + 0.0055 * toe + 0.0025 * heel;
      const r = 0.0028, ol = yb + 0.0048;
      const out: Prof[] = [];
      for (let a = 0; a <= 3; a++) { const t = (a / 3) * Math.PI / 2; out.push({ d: ext - r + r * dsin(t), y: yb + r - r * dcos(t), mat: MAT.outsole, slot: SLOT.outsole }); }
      out.push({ d: ext, y: ol, mat: MAT.outsole, slot: SLOT.outsole });
      out.push({ d: ext - 0.0007, y: ol + 0.0002, mat: MAT.cupRubber, slot: SLOT.cup });
      out.push({ d: ext - 0.0004, y: ol + 0.0012, mat: MAT.cupRubber, slot: SLOT.cup });
      const gy = Math.max(ol + 0.004, top - 0.0085);
      out.push({ d: ext, y: gy - 0.0012, mat: MAT.cupRubber, slot: SLOT.cup });
      out.push({ d: ext - 0.0008, y: gy, mat: MAT.cupRubber, slot: SLOT.cup });
      out.push({ d: ext, y: gy + 0.0012, mat: MAT.cupRubber, slot: SLOT.cup, seam: [3, along, 1, 2] });
      out.push({ d: ext, y: top - 0.0035, mat: MAT.cupRubber, slot: SLOT.cup, seam: [0, along, 1, 2] });
      out.push({ d: ext, y: top - 0.0016, mat: MAT.cupRubber, slot: SLOT.cup, seam: [1.9, along, 1, 2] });
      out.push({ d: ext - 0.0009, y: top - 0.0002, mat: MAT.cupRubber, slot: SLOT.cup });
      out.push({ d: ext - 0.0024, y: top, mat: MAT.cupRubber, slot: SLOT.cup });
      return out;
    }
    if (prog === "chelsea") {
      const fore = smooth((z - (zBreast + 0.01)) / 0.03);
      const ext = 0.0019 + 0.0038 * fore;
      const top = bed + 0.0018;
      const out: Prof[] = [];
      out.push({ d: ext - 0.0012, y: yb, mat: MAT.leatherSole, slot: SLOT.outsole });
      out.push({ d: ext, y: yb + 0.0012, mat: MAT.soleEdge, slot: SLOT.edge });
      out.push({ d: ext + 0.0002, y: (yb + top) / 2, mat: MAT.soleEdge, slot: SLOT.edge });
      out.push({ d: ext, y: top - 0.0035, mat: MAT.soleEdge, slot: SLOT.edge });
      // the welt: a leather strip on edge, its top a ledge with the welt stitch, its own grooved edge
      out.push({ d: ext + 0.0001, y: top - 0.0033, mat: MAT.leather, slot: SLOT.edge });
      out.push({ d: ext, y: top - 0.0003, mat: MAT.leather, slot: SLOT.edge, seam: [99, along, 0, 3] });
      // the welt stitch: a row ~2 mm in from the ledge's edge (forefoot; the heel's welt is a narrow, unstitched lip)
      out.push({ d: ext - 0.0006, y: top, mat: MAT.leather, slot: SLOT.edge, seam: [fore > 0.3 ? 0.4 : 99, along, 1, 0] });
      out.push({ d: 0.0005, y: top, mat: MAT.leather, slot: SLOT.edge, seam: [fore > 0.3 ? (ext - 0.0006) * 1000 : 99, along, 1, 0] });
      return out;
    }
    // driver
    const heelWrap = smooth((z0 + 0.04 - z) / 0.04);
    const ext = 0.0014, top = bed + 0.0022 + 0.02 * heelWrap;
    return [
      { d: ext - 0.0012, y: yb, mat: MAT.outsole, slot: SLOT.outsole },
      { d: ext, y: yb + 0.0012, mat: MAT.outsole, slot: SLOT.outsole },
      { d: ext, y: top - 0.0012, mat: MAT.outsole, slot: SLOT.outsole },
      { d: ext - 0.0008, y: top, mat: MAT.outsole, slot: SLOT.outsole },
    ];
  };
  // rings: one column of profile vertices per outline point; the last ring meets the upper
  const ring = (pts: V3[], i: number, side: 1 | -1): number[] => {
    const Q = pts[i]!, n = sideN(pts, i), z = Q[2];
    // every profile segment gets intermediate rows (the same count on every ring, so the rings stay a grid), so a tall
    // wall can follow the upper's bulge above the feather
    const P0 = prof(z, side, i), P: Prof[] = [P0[0]!];
    for (let k = 1; k < P0.length; k++) {
      const a = P0[k - 1]!, b = P0[k]!, m = mb.res.soleSub;
      for (let s = 1; s <= m; s++) { const u = s / (m + 1); P.push({ d: a.d + (b.d - a.d) * u, y: a.y + (b.y - a.y) * u, mat: b.mat, slot: b.slot, seam: a.seam && b.seam ? [a.seam[0] + (b.seam[0] - a.seam[0]) * u, a.seam[1] + (b.seam[1] - a.seam[1]) * u, b.seam[2], b.seam[3]] : undefined }); }
      P.push(b);
    }
    const ids: number[] = [];
    // a wall that climbs above the feather stays outside the upper: where the last bulges past the feather line (the
    // heel's curve, the toe box) the wall follows it, clear of the leather by its own thickness
    const clear = (q: Prof): number => {
      if (q.y < Q[1] - 0.0015) return q.d;
      const hit = last.rayHit([Q[0] + n[0] * 0.03, q.y, Q[2] + n[2] * 0.03], [Q[0] - n[0] * 0.02, q.y, Q[2] - n[2] * 0.02], 0);
      if (!hit) return q.d;
      const s = (hit[0] - Q[0]) * n[0] + (hit[2] - Q[2]) * n[2];
      return Math.max(q.d, s + 0.0026 + Math.max(0, q.d) * 0.5);
    };
    const pos = P.map((q) => { const dd = clear(q); return [Q[0] + n[0] * dd, q.y, Q[2] + n[2] * dd] as V3; });
    // the top edge tucks into the upper's outer face at its height
    const yTop = P[P.length - 1]!.y;
    const from: V3 = [Q[0] + n[0] * 0.012, yTop, Q[2] + n[2] * 0.012], to: V3 = [Q[0] - n[0] * 0.03, yTop, Q[2] - n[2] * 0.03];
    const hit = last.rayHit(from, to, 0);
    const tuck = hit ? last.offset(hit, 0.0018) : pos[pos.length - 1]!;
    for (let k = 0; k < P.length; k++) {
      const a = pos[Math.max(0, k - 1)]!, b = pos[Math.min(P.length - 1, k + 1)]!;
      const dd = (b[0] - a[0]) * n[0] + (b[2] - a[2]) * n[2], dy = b[1] - a[1];
      const l = Math.sqrt(dd * dd + dy * dy) || 1;
      const nn = unit(add(scl(n, dy / l), [0, -dd / l, 0]));
      ids.push(mb.v(pos[k]!, k === 0 ? unit(add(nn, [0, -1, 0])) : nn, P[k]!.mat, P[k]!.slot, [Q[0], Q[2]], P[k]!.seam ?? [99, 0, 0, 0]));
    }
    const last2 = P[P.length - 1]!;
    ids.push(mb.v(tuck, unit(add(n, [0, 1.2, 0])), last2.mat, last2.slot, [Q[0], Q[2]], [99, 0, 0, 0]));
    return ids;
  };
  const ringsL = lat.map((_, i) => ring(lat, i, 1));
  const ringsM = med.map((_, i) => (i === 0 ? ringsL[0]! : i === H ? ringsL[H]! : ring(med, i, -1)));
  const strip = (R: number[][], flip: boolean) => {
    for (let i = 0; i < R.length - 1; i++) for (let k = 0; k < R[i]!.length - 1; k++) {
      const a = R[i]![k]!, b = R[i + 1]![k]!, c = R[i + 1]![k + 1]!, e = R[i]![k + 1]!;
      if (flip) mb.quad(a, e, c, b); else mb.quad(a, b, c, e);
    }
  };
  // orientation: lateral rings run heel -> toe along +z with the wall facing +x: (b - a) x (e - a) should face out
  const facing = (R: number[][], pts: V3[]) => {
    const i = Math.floor(R.length / 2), k = 1;
    const a = mb.pos(R[i]![k]!), b = mb.pos(R[i + 1]![k]!), e = mb.pos(R[i]![k + 1]!);
    const u = sub(b, a), v = sub(e, a), c: V3 = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]];
    const n = sideN(pts, i);
    return c[0] * n[0] + c[2] * n[2] > 0;
  };
  strip(ringsL, !facing(ringsL, lat));
  strip(ringsM, !facing(ringsM, med));
  // the bottom: rows across between the halves
  const rowIds: number[][] = [];
  for (let k = 0; k <= H; k++) {
    const a = mb.pos(ringsL[k]![0]!), b = mb.pos(ringsM[k]![0]!);
    const row: number[] = [];
    for (let m = 0; m <= Mc; m++) {
      if (m === 0) { row.push(ringsL[k]![0]!); continue; }
      if (m === Mc) { row.push(ringsM[k]![0]!); continue; }
      if (k === 0 || k === H) { row.push(ringsL[k]![0]!); continue; }
      const p = lerp3(a, b, m / Mc);
      p[1] = bottom(p[2]);
      row.push(mb.v(p, [0, -1, 0], prog === "chelsea" ? MAT.leatherSole : MAT.outsole, SLOT.outsole, [p[0], p[2]], [99, 0, 0, 0]));
    }
    rowIds.push(row);
  }
  for (let k = 0; k < H; k++) for (let m = 0; m < Mc; m++) {
    const a = rowIds[k]![m]!, b = rowIds[k + 1]![m]!, c = rowIds[k + 1]![m + 1]!, e = rowIds[k]![m + 1]!;
    // seen from below (-y): lateral (m 0) is +x, rows run +z
    mb.quad(a, b, c, e);
  }
  {
    // make the bottom face down: check one quad
    const k = Math.floor(H / 2), m = Math.floor(Mc / 2);
    const a = mb.pos(rowIds[k]![m]!), b = mb.pos(rowIds[k + 1]![m]!), e = mb.pos(rowIds[k]![m + 1]!);
    const u = sub(b, a), v = sub(e, a), ny = u[2] * v[0] - u[0] * v[2];
    if (ny > 0) { const I = mb.I; const n0 = I.length - H * Mc * 6; for (let t = n0; t < I.length; t += 3) { const tmp = I[t + 1]!; I[t + 1] = I[t + 2]!; I[t + 2] = tmp; } }
  }
  // ---------------------------------------------------------------- program extras
  let heelContact = z0 + 0.02;
  if (prog === "chelsea") heelContact = buildHeelBlock(last, lat, med, zBreast, bottom, mb);
  if (prog === "driver") { heelContact = z0 + 0.03; if (mb.res.nubS > 0) buildNubs(last, lat, med, bottom, mb); }
  const outline = [...lat, ...med.slice(1, -1).reverse()];
  return { heelContact, toeTip: z1, heelBack: z0, outline, bottom };
}

/** A stacked-leather block heel: leather lifts (the shader rings them by height) on a rubber top lift; its sides
 *  taper a little toward the floor; a straight breast. Returns the heel's floor contact (z, its back edge). */
function buildHeelBlock(last: Last, lat: V3[], med: V3[], zBreast: number, bottom: (z: number) => number, mb: MeshBuilder): number {
  const pick = (pts: V3[]) => { const out: V3[] = []; for (const p of pts) { if (p[2] > zBreast) break; out.push(p); } return out; };
  const hl = pick(lat), hm = pick(med);
  const n = Math.min(hl.length, hm.length);
  const N = mb.res.heelN;
  const L2 = resample(hl.slice(0, n), N + 1), M2 = resample(hm.slice(0, n), N + 1);
  L2[N] = [L2[N]![0], L2[N]![1], zBreast]; M2[N] = [M2[N]![0], M2[N]![1], zBreast];
  const floor = last.floor;
  const loop = [...L2, ...M2.slice(0, N).reverse().slice(0, N)]; // lateral heel->breast, medial breast->heel(back excluded)
  // loop: 0 = back, N = lateral breast, N+1.. = medial (breast -> back)
  const cx = (L2[0]![0] + M2[0]![0]) / 2, cz = (L2[0]![2] + zBreast) / 2;
  const inset = (p: V3, s: number): V3 => { const d = unit([p[0] - cx, 0, (p[2] - cz) * 0.6]); return [p[0] - d[0] * s, p[1], p[2] - d[2] * s]; };
  const levels = [
    { y: (z: number) => bottom(z) + 0.0003, s: 0.0007, mat: MAT.stacked, slot: SLOT.edge },
    { y: () => floor + 0.0062, s: 0.0026, mat: MAT.stacked, slot: SLOT.edge },
    { y: () => floor + 0.0058, s: 0.0031, mat: MAT.outsole, slot: SLOT.outsole },
    { y: () => floor + 0.0007, s: 0.0031, mat: MAT.outsole, slot: SLOT.outsole },
    { y: () => floor, s: 0.0038, mat: MAT.outsole, slot: SLOT.outsole },
  ];
  const ids = loop.map((p0) => levels.map((lv) => {
    const p = inset([p0[0], 0, p0[2]], lv.s); p[1] = lv.y(p0[2]);
    const out = unit([p0[0] - cx, 0, (p0[2] - cz) * 0.6]);
    return mb.v(p, out, lv.mat, lv.slot, [p[0], p[1] - floor], [99, 0, 0, 3]);
  }));
  // the sides (breast excluded: loop index N -> N+1 is across the breast)
  const facingOut = (i: number) => {
    const a = mb.pos(ids[i]![1]!), b = mb.pos(ids[(i + 1) % ids.length]![1]!), e = mb.pos(ids[i]![2]!);
    const u = sub(b, a), v = sub(e, a); const c: V3 = [u[1] * v[2] - u[2] * v[1], 0, u[0] * v[1] - u[1] * v[0]];
    const o = sub(a, [cx, a[1], cz]);
    return c[0] * o[0] + c[2] * o[2] > 0;
  };
  const flip = !facingOut(Math.floor(N / 2));
  for (let i = 0; i < ids.length; i++) {
    if (i === N) continue;
    const j = (i + 1) % ids.length;
    for (let k = 0; k < levels.length - 1; k++) { const a = ids[i]![k]!, b = ids[j]![k]!, c = ids[j]![k + 1]!, e = ids[i]![k + 1]!; if (flip) mb.quad(a, e, c, b); else mb.quad(a, b, c, e); }
  }
  // the breast: a flat face between the lateral and medial breast columns (own vertices, facing +z)
  {
    const a = ids[N]!, b = ids[N + 1]!;
    const brA = a.map((i) => mb.v(mb.pos(i), [0, 0, 1], MAT.stacked, SLOT.edge, [mb.pos(i)[0], mb.pos(i)[1] - floor], [99, 0, 0, 3]));
    const brB = b.map((i) => mb.v(mb.pos(i), [0, 0, 1], MAT.stacked, SLOT.edge, [mb.pos(i)[0], mb.pos(i)[1] - floor], [99, 0, 0, 3]));
    for (let k = 0; k < levels.length - 1; k++) { mb.quad(brA[k]!, brA[k + 1]!, brB[k + 1]!, brB[k]!); mb.quad(brA[k]!, brB[k]!, brB[k + 1]!, brA[k + 1]!); }
  }
  // the top lift's tread face: a fan to the centre (facing down)
  {
    const c = mb.v([cx, floor, cz], [0, -1, 0], MAT.outsole, SLOT.outsole, [cx, 0], [99, 0, 0, 0]);
    const k = levels.length - 1;
    const rim = ids.map((r) => { const p = mb.pos(r[k]!); return mb.v(p, [0, -1, 0], MAT.outsole, SLOT.outsole, [p[0], 0], [99, 0, 0, 0]); });
    for (let i = 0; i < rim.length; i++) { const j = (i + 1) % rim.length; mb.tri(c, rim[i]!, rim[j]!); mb.tri(c, rim[j]!, rim[i]!); }
  }
  return mb.pos(ids[0]![levels.length - 1]!)[2];
}

/** Rubber nubs (gommini): low domes on a staggered grid inside the outline, and a ring of them up the heel's wrap. */
function buildNubs(last: Last, lat: V3[], med: V3[], bottom: (z: number) => number, mb: MeshBuilder): void {
  const r = 0.0036, h = 0.0026, pitch = 0.0105;
  const halfAt = (z: number): [number, number] => {
    const find = (pts: V3[]) => { for (let i = 1; i < pts.length; i++) if (pts[i]![2] >= z) { const a = pts[i - 1]!, b = pts[i]!; const t = (z - a[2]) / (b[2] - a[2] || 1); return a[0] + (b[0] - a[0]) * t; } return pts[pts.length - 1]![0]; };
    return [find(lat), find(med)];
  };
  const dome = (c: V3, up: V3) => {
    // a squashed hemisphere of rubber standing on the sole along `up`
    const t1 = unit(Math.abs(up[1]) > 0.9 ? [1, 0, 0] : [0, 1, 0]);
    const ax = unit([up[1] * t1[2] - up[2] * t1[1], up[2] * t1[0] - up[0] * t1[2], up[0] * t1[1] - up[1] * t1[0]]);
    const ay: V3 = [up[1] * ax[2] - up[2] * ax[1], up[2] * ax[0] - up[0] * ax[2], up[0] * ax[1] - up[1] * ax[0]];
    const S = mb.res.nubS, R = mb.res.nubR, rows: number[][] = [];
    for (let k = 0; k <= R; k++) {
      const a = (k / R) * Math.PI / 2, rr = r * dcos(a), hh = h * dsin(a);
      const row: number[] = [];
      for (let s = 0; s < S; s++) {
        const b = (s / S) * 2 * Math.PI;
        const dir = add(scl(ax, dcos(b)), scl(ay, dsin(b)));
        const p = add(c, add(scl(dir, rr), scl(up, hh)));
        const nn = unit(add(scl(dir, dcos(a) * h), scl(up, dsin(a) * r)));
        row.push(mb.v(p, nn, MAT.outsole, SLOT.outsole, [p[0], p[2]], [99, 0, 0, 0]));
        if (k === R) break;
      }
      rows.push(row);
    }
    for (let k = 0; k < R; k++) for (let s = 0; s < S; s++) {
      const s1 = (s + 1) % S;
      if (k === R - 1) mb.tri(rows[k]![s]!, rows[k]![s1]!, rows[R]![0]!);
      else mb.quad(rows[k]![s]!, rows[k]![s1]!, rows[k + 1]![s1]!, rows[k + 1]![s]!);
    }
  };
  const zA = lat[0]![2] + 0.008, zB = lat[lat.length - 1]![2] - 0.008;
  let row = 0;
  for (let z = zA; z <= zB; z += pitch * 0.866, row++) {
    const [xl, xm] = halfAt(z);
    const off = row % 2 ? pitch / 2 : 0;
    for (let x = xm + 0.006 + off; x <= xl - 0.006; x += pitch) {
      const c: V3 = [x, bottom(z), z];
      dome(c, [0, -1, 0]);
    }
  }
  // round the heel's wrap: a row of nubs on the back, facing out
  const zc = lat[0]![2];
  for (let k = -3; k <= 3; k++) {
    const a = k * 0.32;
    const dir: V3 = [dsin(a), 0, -dcos(a)];
    const y = last.floor + last.bed(zc + 0.01) + 0.004;
    const from: V3 = add([0, y, zc + 0.02], scl(dir, 0.06));
    const hit = last.rayHit(from, [0, y, zc + 0.02], 0);
    if (hit) dome(last.offset(hit, 0.0031), dir);
  }
  void len;
}
