// Footwear: OPEN construction (sandals, slides, flip-flops, mules). The foot shows, so there is no shell upper: a
// FOOTBED slab cut from the last's footprint (its top is the last's bottom, where the foot stands; a thin leather sole
// on a heel block, a foam slab, or a platform wedge), and STRAPS laid over the last:
//   - a band is a set of plane sections of the last (rays from a point inside it, in each plane), a grid of points on
//     the f = level surface with real thickness; points that would fall below the footbed are tucked down into the
//     slab, so every strap is anchored in the sole the way a sandal's straps are lasted under the insole;
//   - narrow straps are bands of three planes; a wide band (slide, mule vamp, platform straps) has more; rings round the
//     ankle and the shin are closed bands in horizontal planes about the leg;
//   - lines (a flip-flop's Y, a gladiator's spines) are swept strips draped on the last.
// The straps carry the upper's panel distances (psd) so the shader gives them the base upper material and colour
// (panel 0 marks the accent straps); the slab and heel use the sole's own materials.
import { dcos, dsin } from "@keel-engine/core/dmath";
import { add, cross, dot, len, lerp3, resample, scl, smooth, sub, unit, type Last, type V3 } from "./last.ts";
import { MAT, PANELS, type MeshBuilder } from "./mesh.ts";
import { SLOT } from "./design.ts";
import { buildHeelBlock, type SoleInfo } from "./sole.ts";
import { blob, sweep } from "./details.ts";
import { THONG_POST } from "./barefoot.ts";

export interface OpenInfo extends SoleInfo {
  /** the topmost strap ring / footbed rim (for trouser hems) and its height over the floor at the back */
  collar: V3[];
  collarBack: number;
  maxBend: number;
}

const PI = Math.PI;
const BASE: number[] = Array.from({ length: PANELS }, () => -20);
const ACCENT: number[] = BASE.map((v, k) => (k === 0 ? 20 : v));
/** a thong's stem: the base colour (no panel), tagged in the last panel's distance so binding and checks find it */
export const POST_TAG = -7;
const POST_PSD: number[] = BASE.map((v, k) => (k === PANELS - 1 ? POST_TAG : v));
/** the straps' inner face, relative to the last (the last carries a few mm of ease over the foot: a strap sits on it,
 *  pressed in a little) */
const LVL = -0.0016;

type Plane = { c: V3; u: V3; v: V3 };
/** a strap's lift off f = LVL by its height over the footbed: pressed in low on the foot's sides, clear of the skin
 *  over the instep, the ankle bones and the leg, where the last's dome and leg tube are close to the skin (measured on
 *  the anatomy feet: footwear test "open straps clear the foot") */
const ease = (h: number) => 0.0055 * smooth((h - 0.012) / 0.034);

export function buildOpen(last: Last, mb: MeshBuilder): OpenInfo {
  const g = last.g, F = last.foot, L = F.length, prog = g.program;
  const zAt = (t: number) => -F.back + t * L;
  const zcl = (z: number) => Math.max(last.z0 + 1e-4, Math.min(last.z1 - 1e-4, z));
  const yBed = (z: number) => last.floor + last.bed(zcl(z));
  const zBreast = -F.back + 0.27 * L, crease = last.crease;
  const heeled = prog === "mule" || prog === "strappy";
  const foam = prog === "slide" || prog === "flipflop";
  mb.panels = [[1, SLOT.accent, MAT.leather]];
  mb.base = [SLOT.upper, MAT.leather];

  // ------------------------------------------------------------------------------------------ the footbed slab
  const H = mb.res.soleH, Mc = Math.max(2, mb.res.soleM);
  const z0 = last.z0, z1 = last.z1;
  const spring = (z: number) => { const zs = crease + 0.012; if (z <= zs) return 0; const u = (z - zs) / (z1 + 0.006 - zs); return g.spring * u * u; };
  const rim = foam ? 0.0022 : 0.0012;
  const bottom = (z: number): number => {
    let y = last.floor + spring(z);
    if (heeled) {
      // a thin sole: under the heel seat and up the waist it is a plate 7 mm under the footbed (the heel carries it)
      const w = 1 - smooth((z - zBreast) / (crease - 0.018 - zBreast));
      y += w * Math.max(0, last.bed(zcl(z)) - 0.007);
    } else if (foam) y += 0.003 * smooth((z0 + 0.03 - z) / 0.034);
    return y;
  };
  const outset = (z: number) => (foam ? 0.0048 : prog === "platform" ? 0.004 : 0.003) + 0.0015 * smooth((z - (z1 - 0.05)) / 0.04);
  // the outline: plan edges at stations dense toward the heel and the toe, offset outward
  const zs: number[] = [];
  for (let i = 0; i <= H; i++) zs.push(z0 + (z1 - z0) * (1 - dcos(PI * i / H)) / 2);
  const rawL: V3[] = zs.map((z, i) => { const [xl, xm] = last.edges(zcl(z)); return [i === 0 || i === H ? (xl + xm) / 2 : xl, 0, z]; });
  const rawM: V3[] = zs.map((z, i) => { const [xl, xm] = last.edges(zcl(z)); return [i === 0 || i === H ? (xl + xm) / 2 : xm, 0, z]; });
  const off = (pts: V3[], s: 1 | -1): { p: V3[]; n: V3[] } => {
    const p: V3[] = [], n: V3[] = [];
    pts.forEach((q, i) => {
      let nn: V3;
      if (i === 0) nn = [0, 0, -1];
      else if (i === pts.length - 1) nn = [0, 0, 1];
      else { const t = unit(sub(pts[i + 1]!, pts[i - 1]!)); nn = unit([s * t[2], 0, -s * t[0]]); }
      const e = outset(q[2]);
      p.push([q[0] + nn[0] * e, 0, q[2] + nn[2] * e]); n.push(nn);
    });
    return { p, n };
  };
  const OL = off(rawL, 1), OM = off(rawM, -1);
  OM.p[0] = OL.p[0]!; OM.p[H] = OL.p[H]!;
  const lat = OL.p, med = OM.p;
  const wallMat = foam || prog === "platform" ? MAT.cupRubber : MAT.soleEdge, wallSlot = foam || prog === "platform" ? SLOT.cup : SLOT.edge;
  const topMat = foam ? MAT.cupRubber : MAT.leather, topSlot = foam ? SLOT.cup : SLOT.lining;
  const N3 = (i: number): V3 => [mb.N[i * 3]!, mb.N[i * 3 + 1]!, mb.N[i * 3 + 2]!];
  // a quad wound to face its vertices' normals (the parts here are built in several orientations)
  const qf = (a: number, b: number, c: number, d: number) => {
    const fn = cross(sub(mb.pos(c), mb.pos(a)), sub(mb.pos(d), mb.pos(b)));
    const want = add(add(N3(a), N3(b)), add(N3(c), N3(d)));
    if (dot(fn, want) >= 0) mb.quad(a, b, c, d); else mb.quad(a, d, c, b);
  };
  // wall columns: bottom corner (shared with the bottom), up the edge, the rim's rounded top (shared with the top)
  const column = (P: V3, n: V3, along: number): number[] => {
    const z = P[2], yb = bottom(z), yt = yBed(z) + rim, r = Math.min(0.0016, (yt - yb) * 0.3), r2 = Math.min(0.0018, (yt - yb) * 0.3);
    const prof: [number, number, number, number][] = [
      [-r, yb, MAT.outsole, SLOT.outsole], [-r * 0.3, yb + r * 0.7, MAT.outsole, SLOT.outsole], [0, yb + r, wallMat, wallSlot],
      [0.0002, (yb + yt) / 2, wallMat, wallSlot], [0, yt - r2, wallMat, wallSlot], [-r2 * 0.3, yt - r2 * 0.3, topMat, topSlot], [-r2, yt, topMat, topSlot],
    ];
    const ids: number[] = [];
    for (let k = 0; k < prof.length; k++) {
      const [d, y, m, sl] = prof[k]!;
      const a = prof[Math.max(0, k - 1)]!, b = prof[Math.min(prof.length - 1, k + 1)]!;
      const dd = b[0] - a[0], dy = b[1] - a[1], l = Math.hypot(dd, dy) || 1;
      let nn = unit(add(scl(n, dy / l), [0, -dd / l, 0]));
      if (k === 0) nn = unit(add(nn, [0, -1.5, 0])); else if (k === prof.length - 1) nn = unit(add(nn, [0, 1.5, 0]));
      ids.push(mb.v([P[0] + n[0] * d, y, P[2] + n[2] * d], nn, m, sl, [along, y - last.floor], [99, along * 1000, 0, 1]));
    }
    return ids;
  };
  let acc = 0;
  const colL = lat.map((p, i) => { if (i) acc += len(sub(p, lat[i - 1]!)); return column(p, OL.n[i]!, acc); });
  acc = 0;
  const colM = med.map((p, i) => { if (i) acc += len(sub(p, med[i - 1]!)); return i === 0 ? colL[0]! : i === H ? colL[H]! : column(p, OM.n[i]!, acc); });
  for (const C of [colL, colM]) for (let i = 0; i < H; i++) for (let k = 0; k < C[i]!.length - 1; k++) qf(C[i]![k]!, C[i + 1]![k]!, C[i + 1]![k + 1]!, C[i]![k + 1]!);
  // the top (the footbed the foot stands on: the last's bottom, a rolled rim at the edge) and the bottom (tread)
  const K = colL[0]!.length - 1;
  const across = (k: number, top: boolean): number[] => {
    const a = colL[k]![top ? K : 0]!, b = colM[k]![top ? K : 0]!;
    const pa = mb.pos(a), pb = mb.pos(b), row = [a];
    for (let m = 1; m < Mc; m++) {
      if (k === 0 || k === H) { row.push(a); continue; }
      const u = m / Mc, p = lerp3(pa, pb, u), e = Math.abs(2 * u - 1);
      if (top) {
        p[1] = yBed(p[2]) + rim * smooth((e - 0.7) / 0.3) * 0.6;
        row.push(mb.v(p, [0, 1, 0], topMat, topSlot, [p[0], p[2]]));
      } else {
        p[1] = bottom(p[2]);
        row.push(mb.v(p, [0, -1, 0], MAT.outsole, SLOT.outsole, [p[0], p[2]]));
      }
    }
    row.push(b);
    return row;
  };
  for (const top of [true, false]) {
    const rows = zs.map((_, k) => across(k, top));
    for (let k = 0; k < H; k++) for (let m = 0; m < Mc; m++) qf(rows[k]![m]!, rows[k + 1]![m]!, rows[k + 1]![m + 1]!, rows[k]![m + 1]!);
  }
  let heelContact = z0 + 0.02;
  if (heeled) heelContact = buildHeelBlock(last, lat, med, zBreast, bottom, mb, prog === "strappy" ? 0.0075 : 0.003, MAT.leather);

  // ------------------------------------------------------------------------------------------ straps
  const AN = Math.max(8, Math.round(56 * mb.res.along));
  const tuckY = (z: number) => yBed(z) - 0.0025;
  /** the points of one plane section: rays from c in the plane (u cos a + v sin a), hits on f = LVL; points under the
   *  footbed tucked into the slab */
  const section = (pl: Plane, a0: number, a1: number, n: number, closed: boolean): { p: V3[]; n: V3[] } => {
    const P: V3[] = [], Nn: V3[] = [];
    let lastN: V3 = [0, 1, 0];
    for (let i = 0; i < n; i++) {
      const a = closed ? a0 + (a1 - a0) * i / n : a0 + (a1 - a0) * i / (n - 1);
      const dir = unit(add(scl(pl.u, dcos(a)), scl(pl.v, dsin(a))));
      const hit = last.rayHit(add(pl.c, scl(dir, 0.11)), pl.c, LVL);
      if (!hit) { P.push(P.length ? P[P.length - 1]! : pl.c); Nn.push(lastN); continue; }
      let q = hit, nn = last.normal(hit);
      if (q[1] < yBed(q[2]) + 0.0032) { q = [q[0], tuckY(q[2]), q[2]]; nn = unit([nn[0], 0.2, nn[2]]); }
      else q = add(q, scl(nn, ease(q[1] - yBed(q[2]))));
      lastN = nn; P.push(q); Nn.push(nn);
    }
    return { p: P, n: Nn };
  };
  /** a band of plane sections with thickness th (outer face, inner face, side walls, end caps) */
  const band = (planes: Plane[], a0: number, a1: number, th: number, accent = false, closed = false, n = AN) => {
    const psd = accent ? ACCENT : BASE;
    const S = planes.map((pl) => section(pl, a0, a1, n, closed));
    const J = planes.length;
    const outer: number[][] = [], inner: number[][] = [];
    const width = len(sub(planes[J - 1]!.c, planes[0]!.c)) || 0.01;
    for (let j = 0; j < J; j++) {
      const ro: number[] = [], ri: number[] = [];
      let along = 0;
      // the stitch rows run ~2 mm in from the long edges: distance 0 on the edge planes, past the row on the rest
      const edge = j === 0 || j === J - 1 ? 0 : Math.min(9, width * 1000 / 2);
      for (let i = 0; i < n; i++) {
        const p = S[j]!.p[i]!, nn = S[j]!.n[i]!;
        if (i) along += len(sub(p, S[j]!.p[i - 1]!));
        // the outer face eases off at the long edges (a skived, rounded strap edge)
        const e = J > 2 && (j === 0 || j === J - 1) ? 0.55 : 1;
        ro.push(mb.v(add(p, scl(nn, th * e)), nn, MAT.leather, SLOT.upper, [along, j / Math.max(1, J - 1) * width], [edge, along * 1000, 1, 1], psd));
        ri.push(mb.v(add(p, scl(nn, 0.0002)), scl(nn, -1), MAT.lining, SLOT.lining, [along, j * 0.01], [99, 0, 0, 0], psd));
      }
      outer.push(ro); inner.push(ri);
    }
    const I = closed ? n : n - 1;
    for (let j = 0; j < J - 1; j++) for (let i = 0; i < I; i++) {
      const i1 = (i + 1) % n;
      qf(outer[j]![i]!, outer[j + 1]![i]!, outer[j + 1]![i1]!, outer[j]![i1]!);
      qf(inner[j]![i]!, inner[j + 1]![i]!, inner[j + 1]![i1]!, inner[j]![i1]!);
    }
    // side walls: own vertices facing out of the band's edge planes
    for (const [j, s] of [[0, -1], [J - 1, 1]] as const) {
      const pn = unit(sub(planes[Math.min(J - 1, 1)]!.c, planes[0]!.c));
      const wn = scl(pn, s);
      const o = outer[j]!.map((id) => mb.v(mb.pos(id), wn, MAT.leather, SLOT.upper, [0, 0], [0, 0, 0, 1], psd));
      const q = inner[j]!.map((id) => mb.v(mb.pos(id), wn, MAT.leather, SLOT.upper, [0, 0], [0, 0, 0, 1], psd));
      for (let i = 0; i < I; i++) { const i1 = (i + 1) % n; qf(o[i]!, o[i1]!, q[i1]!, q[i]!); }
    }
    if (!closed) for (const i of [0, n - 1]) for (let j = 0; j < J - 1; j++) {
      const a = mb.pos(outer[j]![i]!), b = mb.pos(outer[j]![Math.max(0, Math.min(n - 1, i === 0 ? 1 : n - 2))]!);
      const cn = unit(sub(a, b));
      const ids = [outer[j]![i]!, outer[j + 1]![i]!, inner[j + 1]![i]!, inner[j]![i]!].map((id) => mb.v(mb.pos(id), cn, MAT.leather, SLOT.upper, [0, 0], [0, 0, 0, 1], psd));
      qf(ids[0]!, ids[1]!, ids[2]!, ids[3]!);
    }
    return S;
  };
  /** planes across the foot at z (tilted forward by tau about the lateral axis), spread over width w */
  const centreAt = (z: number, h: number): V3 => { const [xl, xm] = last.edges(zcl(z)); return [(xl + xm) / 2, yBed(z) + h, z]; };
  const across3 = (z: number, w: number, tau: number, J: number, h = 0.008): Plane[] => {
    const v: V3 = [0, dcos(tau), dsin(tau)], nrm: V3 = [0, -dsin(tau), dcos(tau)];
    const out: Plane[] = [];
    for (let j = 0; j < J; j++) { const s = (j / (J - 1) - 0.5) * w; out.push({ c: add(centreAt(z, h), scl(nrm, s)), u: [1, 0, 0], v }); }
    return out;
  };
  const SIDE = 0.42;
  const strapAcross = (z: number, w: number, tau: number, accent = false, J = 3) => band(across3(z, w, tau, J), -SIDE, PI + SIDE, 0.0026, accent);
  /** a wide band between z0 and z1 (its planes' tilt eased from t0 to t1) */
  const wide = (za: number, zb: number, ta: number, tb: number, J: number, th: number, accent = false) => {
    const planes: Plane[] = [];
    for (let j = 0; j < J; j++) {
      const u = j / (J - 1), tau = ta + (tb - ta) * u, z = za + (zb - za) * u;
      planes.push({ c: centreAt(z, 0.008), u: [1, 0, 0], v: [0, dcos(tau), dsin(tau)] });
    }
    return band(planes, -SIDE, PI + SIDE, th, accent);
  };
  /** a ring round the leg at height y (w wide), closed */
  const ring = (y: number, w: number, accent = false): V3[] => {
    const planes: Plane[] = [];
    for (let j = 0; j < 3; j++) { const yy = y + (j / 2 - 0.5) * w; const [cx, cz] = last.leg(yy); planes.push({ c: [cx, yy, cz], u: [1, 0, 0], v: [0, 0, 1] }); }
    const S = band(planes, 0, 2 * PI, 0.0024, accent, true, Math.max(10, Math.round(40 * mb.res.along)));
    return S[1]!.p;
  };
  /** a strip draped along points on the last (each projected onto f = LVL, lifted by half the thickness) */
  const line = (pts: V3[], w: number, th: number, accent = false, tuckEnd = false, lift: (u: number) => number = () => 0, raw?: (u: number) => number) => {
    const n = Math.max(6, Math.round(34 * mb.res.along));
    const R = resample(pts, n);
    const path: V3[] = [], ups: V3[] = [];
    R.forEach((p, k) => {
      // onto the last from outside: along the ray from the section's centre (a Newton projection of a point deep in
      // the toe box could land on the bottom, under the foot)
      const c = centreAt(p[2], 0.008), dir = unit(sub(p, c));
      // (up the leg, well clear of the footbed, a projection is the right foot of the point)
      let q = p[1] - yBed(p[2]) > 0.03 ? last.project(p, LVL, 12) : last.rayHit(add(c, scl(dir, 0.12)), c, LVL) ?? last.project(p, LVL, 12);
      let nn = last.normal(q);
      q = add(q, scl(nn, ease(q[1] - yBed(q[2])) + lift(k / (n - 1))));
      if (tuckEnd && k === n - 1) { q = [q[0], tuckY(q[2]), q[2]]; nn = ups[k - 1] ?? nn; }
      // (a pinned stretch keeps to the given points: where a strap leaves a post, not the last's surface)
      const rw = raw ? raw(k / (n - 1)) : 0;
      if (rw > 0) { q = lerp3(q, p, rw); nn = unit(lerp3(nn, [0, 1, 0], rw)); }
      path.push(add(q, scl(nn, th / 2))); ups.push(nn);
    });
    sweep(mb, path, ups, () => w, () => th, MAT.leather, SLOT.upper, false, true, accent ? ACCENT : BASE);
    return path;
  };
  const buckle = (p: V3, n: V3, along: V3) => {
    // a rectangular metal frame over the strap, its prong across
    const a = unit(sub(along, scl(n, dot(along, n)))), b = cross(n, a), c = add(p, scl(n, 0.0032));
    const hw = 0.0058, hh = 0.0045;
    const corners = [[1, 1], [-1, 1], [-1, -1], [1, -1], [1, 1]].map(([s, t]) => add(c, add(scl(a, s! * hh), scl(b, t! * hw))));
    const path = resample(corners, 17);
    sweep(mb, path, path.map(() => n), () => 0.0013, () => 0.0013, MAT.metal, SLOT.metal, true);
    sweep(mb, [add(c, scl(a, -hh)), add(c, scl(a, hh * 0.9))], [n, n], () => 0.0009, () => 0.0009, MAT.metal, SLOT.metal, true);
  };
  /** the back strap: up the heel's back centre from the slab to height y */
  const backStrap = (y: number, w: number) => {
    const pts: V3[] = [];
    const zc = last.leg(0)[1];
    for (let k = 0; k <= 16; k++) {
      const yy = tuckY(z0 + 0.01) + (y - tuckY(z0 + 0.01)) * k / 16;
      const h = last.rayHit([0, yy, z0 - 0.08], [0, yy, zc + 0.01], LVL);
      if (h) pts.push(h);
    }
    if (pts.length > 2) { pts[0] = [pts[0]![0], tuckY(pts[0]![2]), pts[0]![2] + 0.001]; line(pts, w, 0.0026); }
  };

  let collar: V3[] = [];
  let collarY = yBed(z0) + rim;
  const ballZ = crease + 0.004;
  if (prog === "slide") {
    // one wide padded band over the instep and the forefoot's back
    wide(zAt(0.52), zAt(0.74), -0.08, 0.12, Math.max(4, Math.round(9 * mb.res.rows + 2)), 0.0036);
  } else if (prog === "mule") {
    // the closed-toe vamp: planes fanned from the ball's top round the toe (vertical behind, tipping forward over it)
    const A: V3 = centreAt(ballZ - 0.012, 0.004);
    const J = Math.max(6, Math.round(16 * mb.res.rows + 2));
    const planes: Plane[] = [];
    for (let j = 0; j < J; j++) { const tau = 0.32 + 1.45 * smooth(j / (J - 1)); planes.push({ c: A, u: [1, 0, 0], v: [0, dcos(tau), dsin(tau)] }); }
    band(planes, -SIDE, PI + SIDE, 0.0024);
  } else if (prog === "flipflop") {
    // the thong: a POST up through the cleft between the first and second toes (a flat cord, thin across the cleft,
    // anchored in the footbed), and from its top a Y of two straps back over the forefoot to the sole's sides just
    // behind the ball (the medial one over the first metatarsal head, the lateral one across the dorsum). The foot's
    // own cleft (FootSpec.toeGap, measured on the toes) places it; the visible foot parts round it (barefoot thong).
    const tg = F.toeGap;
    const zg0 = tg ? tg.base[2] : ballZ + 0.026 * (L / 0.25);
    const [xl0, xm0] = last.edges(zcl(zg0));
    const xg = tg ? tg.base[0] : xm0 + 0.4 * (xl0 - xm0);
    const zg = zg0;
    // (no measured cleft: the toes' top is the last's toe box less its ease over the foot)
    const boxTop = last.rayHit([xg, yBed(zg) + 0.2, zg], [xg, yBed(zg) + 0.002, zg], LVL);
    const yTop = tg ? Math.max(tg.top[1] + 0.0012, yBed(zg) + 0.012) : Math.max(yBed(zg) + 0.012, (boxTop ? boxTop[1] : yBed(zg) + 0.03) - 0.006);
    const hull = F.hull, HC = 0.003, hgrid = new Map<string, number>();
    if (hull) for (let i = 0; i < hull.length; i += 3) {
      const k = `${Math.floor(hull[i]! / HC)},${Math.floor(hull[i + 2]! / HC)}`;
      hgrid.set(k, Math.max(hgrid.get(k) ?? -Infinity, hull[i + 1]!));
    }
    // (the skin's top under a point from the 3 mm cells round it; a plain 9 mm max floats a strap off the foot's
    // falling sides, over the first metatarsal head)
    const skinTop = (x: number, z: number, fall = 0.4): number | null => {
      if (!hull) return null;
      // (each cell's top counts less the further its nearest edge is from the point: a side falling away at fall:1;
      // the medial strap crosses the first metatarsal head's falling side, the lateral one the flatter dorsum)
      const cx = Math.floor(x / HC), cz = Math.floor(z / HC); let y = -Infinity;
      for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) {
        const v = hgrid.get(`${cx + a},${cz + b}`); if (v === undefined) continue;
        const dx = a < 0 ? x - cx * HC : a > 0 ? (cx + 1) * HC - x : 0, dz = b < 0 ? z - cz * HC : b > 0 ? (cz + 1) * HC - z : 0;
        y = Math.max(y, v - fall * Math.hypot(dx, dz));
      }
      return Number.isFinite(y) ? y : null;
    };
    // the knot stands level with the skin the straps first cross (the first metatarsal head and the toes' bases
    // stand above the cleft): from there the straps fall back to the slab instead of climbing on edge up the big toe
    let yKnot = yTop;
    for (const s of [1, -1] as const) {
      const zEnd = s > 0 ? crease - 0.036 : crease - 0.012, [el, em] = last.edges(zcl(zEnd)), ex = s > 0 ? el : em;
      for (let u = 0.05; u <= 0.3; u += 0.05) { const y = skinTop(xg + (ex - xg) * u, zg + (zEnd - zg) * u); if (y !== null) yKnot = Math.max(yKnot, y - 0.0025); }
    }
    const base: V3 = [xg, yBed(zg) - 0.003, zg];
    // the post leans back a little into the straps' pull
    const top: V3 = [xg, yKnot, zg - 0.0035];
    const postPath: V3[] = [];
    for (let k = 0; k <= 6; k++) { const u = k / 6; postPath.push([xg, base[1] + (top[1] - base[1]) * u, zg - 0.0035 * u * u]); }
    // a moulded rubber stem, the straps' own colour: thin across the cleft, swelling above the toes into the plug that
    // holds the straps (and a little where it leaves the footbed), never a pin with a bead on it
    const yToes = tg ? tg.top[1] : yTop - 0.0012;
    const stemTh = (k: number) => { const y = postPath[k]![1]; return THONG_POST.thick + (0.005 - THONG_POST.thick) * smooth((y - yToes) / 0.003) + 0.0012 * smooth((base[1] + 0.004 - y) / 0.004); };
    const stemW = (k: number) => { const y = postPath[k]![1]; return THONG_POST.wide + 0.0015 * smooth((y - yToes) / 0.003); };
    sweep(mb, postPath, postPath.map(() => [1, 0, 0] as V3), stemW, stemTh, MAT.leather, SLOT.upper, true, true, POST_PSD);
    // the plug over the post where the straps meet: a flattened rubber boss, wider than the stem
    blob(mb, add(top, [0, 0.0004, -0.0018]), [0.0042, 0, 0], [0, 0.0017, 0], [0, 0, 0.0075], MAT.leather, SLOT.upper);
    // the straps lie on the FOOT over its top (its measured points, FootSpec.hull: the toes' bases and the first
    // metatarsal head stand above the last's toe box) and on the last down the sides to the slab
    const STH = 0.0028, SW = 0.0105;
    for (const s of [1, -1] as const) {
      // the strap ends on the slab's sides: laterally further back (the fifth metatarsal head is behind the first)
      const zEnd = s > 0 ? crease - 0.036 : crease - 0.012;
      const [el, em] = last.edges(zcl(zEnd));
      const end: V3 = [s > 0 ? el : em, tuckY(zEnd), zEnd];
      const start: V3 = add(top, [s * 0.0012, -0.0008, -0.002]);
      const n = Math.max(8, Math.round(34 * mb.res.along)), top1 = (x: number, z: number) => skinTop(x, z, s < 0 ? 0.4 : 0);
      const path: V3[] = [], ups: V3[] = [];
      for (let k = 0; k < n; k++) {
        const u = k / (n - 1), p = lerp3(start, end, u);
        // on the last (down the side): the ray from the section's centre through the point, eased off the skin
        const c = centreAt(p[2], 0.008), dir = unit(sub(add(p, [0, 0.01, 0]), c));
        let q = last.rayHit(add(c, scl(dir, 0.12)), c, LVL) ?? last.project(p, LVL, 12);
        let nn = last.normal(q);
        q = add(q, scl(nn, ease(q[1] - yBed(q[2])) + 0.0012 + STH / 2));
        // on the foot (over the top): its height there plus the strap's half thickness
        const yt = top1(p[0], p[2]);
        const wl = smooth((u - 0.5) / 0.35);
        if (yt !== null) {
          const e = 0.0012, gx = ((top1(p[0] + e, p[2]) ?? yt) - (top1(p[0] - e, p[2]) ?? yt)) / (2 * e), gz = ((top1(p[0], p[2] + e) ?? yt) - (top1(p[0], p[2] - e) ?? yt)) / (2 * e);
          const nf = unit([-gx * 0.5, 1, -gz * 0.5]);
          const qf: V3 = [p[0], yt + 0.0005 + STH / 2, p[2]];
          q = lerp3(qf, q, wl); nn = unit(lerp3(nf, nn, wl));
          // never under the foot's top over it
          if (q[1] < yt + 0.0004 + STH / 2 && wl < 0.9) q = [q[0], yt + 0.0004 + STH / 2, q[2]];
        }
        if (k === 0) { q = start; nn = [0, 1, 0]; }
        if (k === 1) ups[0] = nn;
        if (k === n - 1) { q = end; nn = ups[k - 1] ?? nn; }
        path.push(q); ups.push(nn);
      }
      // a strap is a taut band, not a contour line: smooth it (positions and ups), keeping it off the skin it rides
      // (the smoothed line is pushed back over every point's floor: the skin's top + clearance where on the foot)
      // (with no measured foot, the last's own surface is the floor over the top)
      const floorAt = path.map((q, k) => { const yt = top1(q[0], q[2]); return !k || k >= n - 1 || k / (n - 1) >= 0.85 ? -Infinity : yt !== null ? yt + 0.0007 + STH / 2 : k > 1 && q[1] - yBed(q[2]) > 0.01 ? q[1] - 0.0005 : -Infinity; });
      for (let it = 0; it < 12; it++) {
        const P2 = path.map((q) => [...q] as V3), U2 = ups.map((q) => [...q] as V3);
        for (let k = 1; k < n - 1; k++) {
          for (let j = 0; j < 3; j++) { P2[k]![j] = (path[k - 1]![j]! + 2 * path[k]![j]! + path[k + 1]![j]!) / 4; U2[k]![j] = (ups[k - 1]![j]! + 2 * ups[k]![j]! + ups[k + 1]![j]!) / 4; }
          if (P2[k]![1] < floorAt[k]!) P2[k]![1] = floorAt[k]!;
        }
        for (let k = 1; k < n - 1; k++) { path[k] = P2[k]!; ups[k] = unit(U2[k]!); }
      }
      // (a little narrower where it leaves the plug, full width over the foot)
      sweep(mb, path, ups, (k) => SW * (0.8 + 0.2 * smooth(k / (0.3 * (n - 1)))), () => STH, MAT.leather, SLOT.upper, false, true, BASE);
    }
  } else if (prog === "strappy") {
    // a toe band, a slim strap over the instep, an ankle ring with its buckle, a back strap up to it
    strapAcross(ballZ + 0.028 * (L / 0.25), 0.017, 0.5, false, 4);
    strapAcross(zAt(0.5), 0.0085, -0.45);
    const yR = 0.021;
    collar = ring(yR, 0.0085);
    collarY = yR;
    backStrap(yR, 0.011);
    const [cx, cz, rx] = last.leg(yR);
    const h = last.rayHit([cx + rx + 0.05, yR, cz + 0.004], [cx, yR, cz + 0.004], LVL);
    if (h) buckle(h, last.normal(h), [0, 0, 1]);
  } else if (prog === "platform") {
    // two wide straps (toes, instep) and an ankle ring with a buckle, on the wedge
    wide(ballZ + 0.008, ballZ + 0.036 * (L / 0.25), 0.15, 0.55, 5, 0.003);
    wide(zAt(0.55), zAt(0.64), -0.05, 0.05, 4, 0.003);
    const yR = 0.02;
    collar = ring(yR, 0.011);
    collarY = yR;
    backStrap(yR, 0.014);
    const [cx, cz, rx] = last.leg(yR);
    const h = last.rayHit([cx + rx + 0.05, yR, cz + 0.004], [cx, yR, cz + 0.004], LVL);
    if (h) buckle(h, last.normal(h), [0, 0, 1]);
  } else if (prog === "gladiator") {
    // a toe loop, straps across the forefoot and the instep, an ankle ring and rings up the shin, a spine up the front
    // from the toe strap to the top ring and one up the back from the heel
    const zT = ballZ + 0.03 * (L / 0.25);
    strapAcross(zT, 0.01, 0.45, true);
    strapAcross(zAt(0.6), 0.012, -0.1);
    strapAcross(zAt(0.43), 0.012, -0.55);
    const tops = [0.014, 0.042, 0.07, Math.min(g.shaft - 0.008, 0.1)];
    tops.forEach((y, k) => { const r = ring(y, k === 0 ? 0.011 : 0.009, k === 0); if (k === tops.length - 1) collar = r; });
    collarY = tops[tops.length - 1]!;
    // the front spine: over the instep's centre, then up the shin's front
    const sp: V3[] = [];
    for (let k = 0; k <= 14; k++) { const z = zT - (zT - zAt(0.42)) * k / 14; const c = centreAt(z, 0); const h = last.rayHit([c[0], last.floor + 0.25, z], [c[0], yBed(z) + 0.001, z], LVL); if (h) sp.push(h); }
    for (let y = 0.01; y <= collarY + 0.001; y += 0.006) { const [cx, cz, , rz] = last.leg(y); const h = last.rayHit([cx, y, cz + rz + 0.06], [cx, y, cz], LVL); if (h) sp.push(h); }
    // keep the spine monotone up the foot (the instep trace and the leg trace meet near the ankle's front)
    const spine: V3[] = [];
    for (const p of sp) if (!spine.length || p[1] > spine[spine.length - 1]![1] - 0.0005) spine.push(p);
    if (spine.length > 3) line(spine, 0.01, 0.0026, true);
    backStrap(collarY, 0.012);
  }
  if (!collar.length) collar = lat.map((p) => [p[0], yBed(p[2]) + rim, p[2]] as V3);
  void scl;
  return {
    heelContact, toeTip: z1, heelBack: z0, outline: [...lat, ...med.slice(1, -1).reverse()], bottom,
    collar, collarBack: collarY - last.floor, maxBend: heeled || prog === "platform" ? 0.45 : 0.85,
  };
}
