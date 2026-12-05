// Footwear: the LAST. A shoemaker builds every shoe over a last, a foot-shaped form with the fit allowances built in
// (toe room, a snug heel, the ball's girth) and the shoe's pitch (heel height, toe spring) set into its bottom. Here the
// last is a signed distance field derived from a FootSpec and the program's sole stack:
//   - plan:  a footprint outline (the feather line): elliptical heel, the waist pinched on the medial (arch) side, the
//            ball line oblique (1st metatarsal head forward of the 5th), a toe of the program's shape, the toe tip a
//            little medial (inflare);
//   - floor: the footbed under the foot (the film's soleProfile formula: the heel seat down the shank to the ball, then
//            the toe spring), so the ankle's lift matches the seat fit's number exactly;
//   - top:   a dome over the plan (straight side walls for the bottom centimetre, then rounding over the instep and the
//            toe box), its height profile from the foot's instep;
//   - leg:   an elliptic tube up from the ankle (malleoli, Achilles), smooth-unioned in: the collar of a low shoe hugs it,
//            a boot's shaft is cut from it.
// Shells are offsets of the field (the upper's outer face is f = thickness), so walls have a real, even thickness.
// Plain float64 arithmetic in a fixed order; trig and powers only through @keel-engine/core/dmath.
import { dcos, dpow } from "@keel-engine/core/dmath";
import { profileAt, type FootSpec } from "./foot.ts";
import { OPEN_PROGRAMS, type ShoeGeometry } from "./recipe.ts";

export type V3 = [number, number, number];
export const clamp01 = (x: number) => (x < 0 ? 0 : x > 1 ? 1 : x);
export const smooth = (x: number) => { const t = clamp01(x); return t * t * (3 - 2 * t); };
export const smin = (a: number, b: number, k: number) => { const h = clamp01(0.5 + 0.5 * (b - a) / k); return b + (a - b) * h - k * h * (1 - h); };
export const smax = (a: number, b: number, k: number) => -smin(-a, -b, k);
export const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
export const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
export const scl = (a: V3, s: number): V3 => [a[0] * s, a[1] * s, a[2] * s];
export const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
export const cross = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
export const len = (a: V3) => Math.sqrt(dot(a, a));
export const unit = (a: V3): V3 => { const l = len(a); return l > 0 ? [a[0] / l, a[1] / l, a[2] / l] : [0, 1, 0]; };
export const lerp3 = (a: V3, b: V3, t: number): V3 => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];

/** Catmull-Rom through (t, v) knots (sorted t), clamped at the ends. */
export function spline(knots: readonly (readonly [number, number])[], t: number): number {
  const n = knots.length;
  if (t <= knots[0]![0]) return knots[0]![1];
  if (t >= knots[n - 1]![0]) return knots[n - 1]![1];
  let i = 0;
  while (i < n - 2 && t > knots[i + 1]![0]) i++;
  const k0 = knots[Math.max(0, i - 1)]!, k1 = knots[i]!, k2 = knots[i + 1]!, k3 = knots[Math.min(n - 1, i + 2)]!;
  const u = (t - k1[0]) / (k2[0] - k1[0]);
  const m1 = (k2[1] - k0[1]) / (k2[0] - k0[0]) * (k2[0] - k1[0]), m2 = (k3[1] - k1[1]) / (k3[0] - k1[0]) * (k2[0] - k1[0]);
  const u2 = u * u, u3 = u2 * u;
  return (2 * u3 - 3 * u2 + 1) * k1[1] + (u3 - 2 * u2 + u) * m1 + (-2 * u3 + 3 * u2) * k2[1] + (u3 - u2) * m2;
}

export interface Last {
  readonly foot: FootSpec;
  readonly g: ShoeGeometry;
  /** heel back and toe tip of the last (z) */
  readonly z0: number; readonly z1: number;
  /** the floor (y) under the shoe standing flat; the ankle at y 0 */
  readonly floor: number;
  /** the footbed's height over the floor at z */
  bed(z: number): number;
  /** the ankle's lift over the floor (the footbed under it): the seat fit's `footwearLift` */
  readonly lift: number;
  /** the ball line (z) where the forefoot flexes (on the shoe's centre line), and its obliquity (dz per dx toward medial) */
  readonly crease: number; readonly creaseSlope: number;
  /** plan half-widths at z: lateral (+x) and medial edges (x), and the centre offset */
  edges(z: number): [number, number];
  /** the leg tube's ellipse at height y (centre x, z; half-axes) */
  leg(y: number): [number, number, number, number];
  /** signed distance (negative inside) */
  f(x: number, y: number, z: number): number;
  grad(p: V3): V3;
  /** the surface normal at a point on (or near) f = 0, from a wider stencil (smooth across the lookup grids' cells) */
  normal(p: V3): V3;
  /** a shell point: p (on f = 0) moved `t` along the normal. The field is exact on f = 0 but not a true distance off
   *  it (the dome is a height field), so shells are normal offsets, not level sets */
  offset(p: V3, t: number): V3;
  /** Newton-project p onto the level set f = level along the gradient */
  project(p: V3, level?: number, iters?: number): V3;
  /** march from `from` toward `to` (outside -> inside) and return the crossing of f = level */
  rayHit(from: V3, to: V3, level?: number): V3 | null;
}

/** The footbed of a last for this foot and stack: the film's soleProfile (heel seat -> ball, then the toe spring). */
export function footbed(foot: FootSpec, g: ShoeGeometry) {
  const L = foot.length, back = foot.back;
  const toeAllow = g.toe === "almond" ? 0.021 : g.toe === "square" ? 0.015 : 0.013;
  const z0 = -back - 0.0015, z1 = L - back + toeAllow * (L / 0.25);
  const seat = -back + 0.035, ball = -back + 0.72 * L;
  const heel = Math.max(g.sole, g.heel);
  const zs = ball + 0.2 * (z1 - ball);
  const bed = (z: number) => {
    let b = heel + (g.sole - heel) * smooth((z - seat) / (ball - seat));
    if (z > zs) { const u = (z - zs) / (z1 - zs); b += g.spring * u * u; }
    return b;
  };
  return { z0, z1, seat, ball, bed, lift: bed(0) };
}

/** The last's plan and stance figures, cheap (no field): the footbed, the floor and the plan outline's edges. The
 *  morph stage (fit.ts) warps a canonical shoe with these, without building the person's last. */
export function lastPlan(foot: FootSpec, g: ShoeGeometry) {
  const L = foot.length, back = foot.back, ah = foot.ankle;
  const { z0, z1, ball, bed, lift } = footbed(foot, g);
  const span = z1 - z0;
  const floor = -ah - lift;
  const prof = foot.profile;
  const legFront0 = (foot.leg.z ?? -0.006 * (L / 0.25)) + foot.leg.rz;
  // ---------------------------------------------------------------- plan
  const BW = foot.ballWidth + 0.002, HW = foot.heelWidth - 0.001;
  const latMax = 0.47 * BW, medMax = 0.53 * BW, hw = HW / 2;
  const tAt = (z: number) => (z - z0) / span;
  const tl = tAt(-back + 0.645 * L), tm = tAt(-back + 0.735 * L), th = 0.12;
  const [eL, eM] = g.toe === "almond" ? [1.55, 2.3] : g.toe === "square" ? [3.4, 4.6] : [1.95, 3.0];
  const lateralK: [number, number][] = [[th, hw], [0.3, 0.79 * latMax], [0.45, 0.875 * latMax], [tl - 0.06, 0.975 * latMax], [tl, latMax]];
  const medialK: [number, number][] = [[th, hw], [0.3, 0.7 * medMax], [0.45, 0.72 * medMax], [0.6, 0.9 * medMax], [tm - 0.04, 0.985 * medMax], [tm, medMax]];
  const cTip = -(g.toe === "almond" ? 0.07 : g.toe === "square" ? 0.04 : 0.09) * BW;
  const cH = foot.centre?.heel ?? 0, cB = foot.centre?.ball ?? 0;
  const cOff = (t: number) => cH + (cB - cH) * smooth((t - 0.1) / 0.55) + cTip * smooth((t - 0.6) / 0.4);
  const heelCap = (t: number) => { const r = (th - t) / th; return hw * Math.sqrt(Math.max(0, 1 - r * r)); };
  const toeCurve = (t: number, tb: number, wmax: number, e: number) => {
    const u = clamp01((t - tb) / (1 - tb));
    const a = 1 - dpow(u, e);
    return a <= 0 ? 0 : wmax * dpow(a, 1 / e);
  };
  const halfW = (t: number, lateral: boolean) => {
    if (t <= 0 || t >= 1) return 0;
    if (t < th) return heelCap(t);
    if (lateral) return t > tl ? toeCurve(t, tl, latMax, eL) : spline(lateralK, t);
    return t > tm ? toeCurve(t, tm, medMax, eM) : spline(medialK, t);
  };
  // a measured foot: never inside it (+ 1.5 mm ease; the toe allowance is the design's)
  const fitW = (z: number, lateral: boolean, c: number, w: number) => {
    if (!prof) return w;
    const m = lateral ? profileAt(prof, prof.lat, z) - c : profileAt(prof, prof.med, z) + c;
    return m > 0 ? Math.max(w, m + 0.0015) : w;
  };
  const edges = (z: number): [number, number] => { const t = tAt(z), c = cOff(t); return [c + fitW(z, true, c, halfW(t, true)), c - fitW(z, false, c, halfW(t, false))]; };
  return { L, back, ah, z0, z1, ball, bed, lift, span, floor, prof, legFront0, BW, HW, latMax, medMax, hw, tAt, cOff, halfW, edges };
}

export function buildLast(foot: FootSpec, g: ShoeGeometry): Last {
  const { L, back, ah, z0, z1, ball, bed, lift, span, floor, prof, legFront0, BW, HW, latMax, medMax, hw, tAt, cOff, halfW, edges } = lastPlan(foot, g);
  // the outline polygon (lateral heel -> toe, medial toe -> heel), cosine-clustered at the tips
  const K = 200;
  const poly: [number, number][] = [];
  for (let k = 0; k <= K; k++) { const t = 0.5 - 0.5 * dcos(Math.PI * k / K); const z = z0 + t * span; poly.push([edges(z)[0], z]); }
  for (let k = K - 1; k >= 1; k--) { const t = 0.5 - 0.5 * dcos(Math.PI * k / K); const z = z0 + t * span; poly.push([edges(z)[1], z]); }
  // signed plan distance on a grid (bilinear lookups)
  const cell = 0.0006 * (L / 0.25);
  const gx0 = -0.75 * BW, gz0 = z0 - 0.025, nx = Math.ceil(1.5 * BW / cell) + 1, nz = Math.ceil((span + 0.05) / cell) + 1;
  const grid = new Float64Array(nx * nz);
  {
    const np = poly.length;
    // per segment: a, d, 1/|d|^2
    const sx = new Float64Array(np), sz = new Float64Array(np), dx = new Float64Array(np), dz = new Float64Array(np), il = new Float64Array(np);
    for (let i = 0; i < np; i++) { const a = poly[i]!, b = poly[(i + 1) % np]!; sx[i] = a[0]; sz[i] = a[1]; dx[i] = b[0] - a[0]; dz[i] = b[1] - a[1]; const l2 = dx[i]! * dx[i]! + dz[i]! * dz[i]!; il[i] = l2 > 0 ? 1 / l2 : 0; }
    for (let j = 0; j < nz; j++) {
      const z = gz0 + j * cell;
      const [xl, xm] = z > z0 && z < z1 ? edges(z) : [0, 0];
      for (let i = 0; i < nx; i++) {
        const x = gx0 + i * cell;
        // far from the outline only the sign and a lower bound matter (the field is clamped to 8 mm): a cheap bound
        // first, the exact distance near the outline (segments whose z span is within reach)
        const inZ = z > z0 && z < z1;
        const hb = inZ ? Math.min(Math.abs(x - xl), Math.abs(x - xm), z - z0, z1 - z) : Math.max(z0 - z, z - z1, 0) + Math.max(0, Math.abs(x) - 0.2);
        if (hb > 0.02) { grid[j * nx + i] = inZ && x < xl && x > xm ? -hb : Math.max(hb, 0.02); continue; }
        let best = Infinity;
        for (let s = 0; s < np; s++) {
          const pz = z - sz[s]!;
          if (pz * pz > best && (z - sz[s]! - dz[s]!) * (z - sz[s]! - dz[s]!) > best && pz * (pz - dz[s]!) > 0) continue;
          const px = x - sx[s]!;
          let h = (px * dx[s]! + pz * dz[s]!) * il[s]!; h = h < 0 ? 0 : h > 1 ? 1 : h;
          const qx = px - dx[s]! * h, qz = pz - dz[s]! * h, d2 = qx * qx + qz * qz;
          if (d2 < best) best = d2;
        }
        const inside = z > z0 && z < z1 && x < xl && x > xm;
        grid[j * nx + i] = inside ? -Math.sqrt(best) : Math.sqrt(best);
      }
    }
  }
  const planD = (x: number, z: number) => {
    let fi = (x - gx0) / cell, fj = (z - gz0) / cell;
    if (fi < 0 || fj < 0 || fi > nx - 1.001 || fj > nz - 1.001) {
      // outside the grid: distance to the grid's box plus the nearest stored value (a safe overestimate)
      const ci = fi < 0 ? 0 : fi > nx - 1 ? nx - 1 : fi, cj = fj < 0 ? 0 : fj > nz - 1 ? nz - 1 : fj;
      const ex = (fi - ci) * cell, ez = (fj - cj) * cell;
      return grid[Math.floor(cj) * nx + Math.floor(ci)]! + Math.sqrt(ex * ex + ez * ez);
    }
    const i = Math.floor(fi), j = Math.floor(fj); fi -= i; fj -= j;
    const a = grid[j * nx + i]!, b = grid[j * nx + i + 1]!, c = grid[(j + 1) * nx + i]!, d = grid[(j + 1) * nx + i + 1]!;
    return (a * (1 - fi) + b * fi) * (1 - fj) + (c * (1 - fi) + d * fi) * fj;
  };
  // ---------------------------------------------------------------- top dome
  const I = foot.instep + 0.004;
  const boxK = g.toe === "almond" ? 0.9 : g.toe === "square" ? 1.02 : 1;
  const Dk: [number, number][] = [[0, 0.3], [0.035, 0.5], [0.1, 0.7], [0.22, 0.93], [0.34, 0.97], [0.48, 0.88], [0.6, 0.76], [0.7, 0.63], [0.8, 0.52], [0.88, 0.45]];
  const D = (t: number) => {
    if (t <= 0 || t >= 1) return 0;
    let v = spline(Dk, t) * I;
    if (t > 0.6) v *= 1 + (boxK - 1) * smooth((t - 0.6) / 0.25);
    if (t > 0.88) { const r = (t - 0.88) / 0.12; v *= Math.sqrt(Math.max(0, 1 - r * r)); }
    if (t < 0.035) { const r = (0.035 - t) / 0.035; v *= Math.sqrt(Math.max(0, 1 - r * r)) * 0.6 + 0.4 * (1 - r); }
    // a measured foot raises the dome where the foot is taller (ahead of the leg: behind it the leg tube holds the
    // ankle, and a low collar must find the leg there, not a dome)
    if (prof) { const z = z0 + t * span, m = profileAt(prof, prof.top, z) * smooth((z - legFront0) / 0.02); if (m > 0) v = Math.max(v, m + 0.004); }
    return v;
  };
  const ytop = (x: number, z: number) => {
    const t = tAt(z), d = D(t), b = bed(z);
    // a measured foot's heel is a near-vertical cup: a taller straight wall round the heel
    const wall = prof ? Math.min(0.011 + 0.02 * (1 - smooth((t - 0.22) / 0.2)), (0.38 + 0.3 * (1 - smooth((t - 0.22) / 0.2))) * d) : Math.min(0.011, 0.38 * d);
    const [xl, xm] = edges(z), c = cOff(t);
    const w = x >= c ? xl - c : c - xm;
    const xn = w > 1e-6 ? Math.abs(x - c) / w : 2;
    if (xn >= 1) return floor + b + wall;
    const p = 2.1 + 0.9 * (1 - smooth(t / 0.55));
    const dome = dpow(1 - dpow(xn, p), 1 / p);
    return floor + b + wall + (d - wall) * dome;
  };
  // the dome and its slope on the plan grid (bilinear lookups: f stays cheap)
  const topG = new Float64Array(nx * nz), slopeG = new Float64Array(nx * nz);
  for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) {
    const x = gx0 + i * cell, z = gz0 + j * cell, h = 0.0002;
    topG[j * nx + i] = ytop(x, z);
    const gx = (ytop(x + h, z) - ytop(x - h, z)) / (2 * h), gz = (ytop(x, z + h) - ytop(x, z - h)) / (2 * h);
    slopeG[j * nx + i] = Math.min(gx * gx + gz * gz, 8);
  }
  const lookup = (G: Float64Array, x: number, z: number) => {
    let fi = (x - gx0) / cell, fj = (z - gz0) / cell;
    fi = fi < 0 ? 0 : fi > nx - 1.001 ? nx - 1.001 : fi; fj = fj < 0 ? 0 : fj > nz - 1.001 ? nz - 1.001 : fj;
    const i = Math.floor(fi), j = Math.floor(fj); fi -= i; fj -= j;
    return (G[j * nx + i]! * (1 - fi) + G[j * nx + i + 1]! * fi) * (1 - fj) + (G[(j + 1) * nx + i]! * (1 - fi) + G[(j + 1) * nx + i + 1]! * fi) * fj;
  };
  // ---------------------------------------------------------------- leg tube (ellipse per height; ease for the collar)
  const zc = foot.leg.z ?? -0.006 * (L / 0.25), xc = foot.leg.x ?? 0, shaftTop = g.shaft + 0.05;
  const flare = g.program === "chelsea" || g.program === "blockboot" ? 0.06 : g.program === "combat" ? 0.035 : g.program === "hightop" ? 0.02 : 0;
  const LP = prof?.leg;
  const legAt = (col: readonly number[], y: number) => {
    const Yk = LP!.y, n = Yk.length;
    if (y <= Yk[0]!) return col[0]!;
    if (y >= Yk[n - 1]!) return col[n - 1]!;
    let i = 0; while (i < n - 2 && y > Yk[i + 1]!) i++;
    const u = (y - Yk[i]!) / (Yk[i + 1]! - Yk[i]!);
    return col[i]! + (col[i + 1]! - col[i]!) * u;
  };
  const leg = (y: number): [number, number, number, number] => {
    const up = y > 0.03 ? (y - 0.03) * flare : 0;
    if (LP) {
      // the measured section (foot and leg at this height), eased; an ellipse round its extents
      const x0 = legAt(LP.x0, y), x1 = legAt(LP.x1, y), q0 = legAt(LP.z0, y), q1 = legAt(LP.z1, y);
      const ek = 1.06, ea = 0.003;
      return [(x0 + x1) / 2, (q0 + q1) / 2, (x1 - x0) / 2 * ek + ea + up, (q1 - q0) / 2 * ek + ea + up * 0.8];
    }
    const mal = 1 + (g.shaft > 0.02 ? 0.035 : 0.1) * smooth(1 - Math.abs(y) / 0.03);
    // below the malleoli the leg narrows into the heel (no ledge where its end meets the heel's cup)
    const low = y < -0.012 ? 0.78 + 0.22 * smooth((y - (-ah + 0.018)) / (-0.012 - (-ah + 0.018))) : 1;
    return [xc, zc - 0.004 * smooth(y / 0.08), ((foot.leg.rx + 0.0025) * mal + up) * low, ((foot.leg.rz + 0.003) * mal + up * 0.8) * (0.5 + 0.5 * low)];
  };
  const yLow = LP ? LP.y[0]! : -ah + 0.018;
  // a low-cut topline hugs the heel and Achilles behind the section's middle (the rear half's own, narrower extents,
  // less ease: the smooth union with the foot adds its own few mm); ahead, the malleoli and the instep keep the ease
  const hug = g.shaft < 0.02 && !!LP?.bx0 && !!LP?.bx1;
  const fLeg = (x: number, y: number, z: number) => {
    let [cx, cz, rx, rz] = leg(y);
    if (hug) {
      const w = smooth((cz - z) / (0.6 * rz));
      if (w > 0) {
        const b0 = legAt(LP!.bx0!, y), b1 = legAt(LP!.bx1!, y), rr = (b1 - b0) / 2 * 1.025 + 0.0012;
        cx += ((b0 + b1) / 2 - cx) * w; rx += (Math.min(rx, rr) - rx) * w; rz += ((rz - 0.003) / 1.06 * 1.025 + 0.0012 - rz) * w;
      }
    }
    const qx = (x - cx) / rx, qz = (z - cz) / rz;
    const k0 = Math.sqrt(qx * qx + qz * qz), k1 = Math.sqrt(qx * qx / (rx * rx) + qz * qz / (rz * rz));
    const d2 = k1 > 0 ? k0 * (k0 - 1) / k1 : -Math.min(rx, rz);
    return smax(smax(d2, yLow - y, 0.01), y - shaftTop, 0.002);
  };
  // under its widest section the leg tube (malleoli, Achilles) overhangs the narrower heel: the counter would undercut
  // into a down-facing pocket. Behind the leg's middle, the widest section drops to the footbed with a slight lean
  // (a heel counter's wall), so the quarter runs down from the collar without the pocket.
  let yW = yLow, wMax = -1;
  for (let y = yLow; y <= Math.min(0.02, shaftTop); y += 0.002) { const r = leg(y)[2]; if (r > wMax) { wMax = r; yW = y; } }
  const lean = 0.2, dropOn = yW > yLow + 0.004, openBed = OPEN_PROGRAMS.has(g.program);
  const fDrop = (x: number, y: number, z: number) => {
    if (!dropOn || y >= yW) return 1;
    const [, cz] = leg(yW);
    const d = fLeg(x, yW, z) + (yW - y) * lean;
    // (an open shoe has no sole round the heel to hide it in: there the wall stops at the footbed)
    return smax(smax(d, z - cz, 0.006), (openBed ? floor + bed(z) : floor + 0.004) - y, 0.004);
  };
  // ---------------------------------------------------------------- the field
  const rb = 0.0045;
  const fFoot = (x: number, y: number, z: number) => {
    const a = planD(x, z), b = floor + bed(z) - y;
    const qa = a + rb, qb = b + rb;
    const ri = Math.min(Math.max(qa, qb), 0) + Math.sqrt(Math.max(qa, 0) * Math.max(qa, 0) + Math.max(qb, 0) * Math.max(qb, 0)) - rb;
    const gt = (y - lookup(topG, x, z)) / Math.sqrt(1 + lookup(slopeG, x, z));
    return smax(ri, gt, 0.004);
  };
  const kU = 0.016;
  const fRaw = (x: number, y: number, z: number) => smin(fFoot(x, y, z), Math.min(fLeg(x, y, z), fDrop(x, y, z)), kU);
  // ---------------------------------------------------------------- the measured foot's own points
  // Wherever the measured foot's midfoot stands outside the form above (or within the ease of it), the last swells over
  // it: the field is lowered by a smooth bump round each such point (Gaussian, 12 mm), by as much as the point needs to
  // sit HE inside (the field is near a distance there, so the surface moves out by about that much, faired).
  const HE = 0.0015, HS = 0.012;
  const hc: number[] = [];
  // (heeled lasts only: the steep pitch is where the plan and the dome stop describing the foot)
  if (foot.hull && g.heel - g.sole > 0.025) {
    const Hp = foot.hull;
    for (let i = 0; i + 2 < Hp.length; i += 3) {
      const x = Hp[i]!, y = Hp[i + 1]!, z = Hp[i + 2]!;
      // the midfoot (the arch and the instep under a steep pitch); the toes have the toe box's own allowance
      if (y > -0.02 || z > ball - 0.012) continue;
      const v = fRaw(x, y, z);
      if (v < -HE) continue;
      hc.push(x, y, z, v + HE);
    }
  }
  let hb0 = [Infinity, Infinity, Infinity], hb1 = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < hc.length; i += 4) for (let a = 0; a < 3; a++) { hb0[a] = Math.min(hb0[a]!, hc[i + a]! - 3 * HS); hb1[a] = Math.max(hb1[a]!, hc[i + a]! + 3 * HS); }
  const fForm = hc.length === 0 ? fRaw : (x: number, y: number, z: number) => {
    const v = fRaw(x, y, z);
    if (x < hb0[0]! || y < hb0[1]! || z < hb0[2]! || x > hb1[0]! || y > hb1[1]! || z > hb1[2]!) return v;
    let m = 0;
    for (let i = 0; i < hc.length; i += 4) {
      const dx = x - hc[i]!, dy = y - hc[i + 1]!, dz = z - hc[i + 2]!, d2 = (dx * dx + dy * dy + dz * dz) / (HS * HS);
      if (d2 < 9) { const b = hc[i + 3]! * Math.exp(-d2); if (b > m) m = b; }
    }
    return v - m;
  };
  // ---------------------------------------------------------------- the smoothed field
  // The parts above meet in creases (the leg tube and the dome, the heel cup and the wall) and the dome is a height
  // field, not a distance. Sampled on a 1.5 mm grid, clamped to a band round the surface and blurred (two binomial
  // passes, ~2 mm), the last becomes one smooth form: creases become fillets, the shells and curve traces behave.
  const gc = 0.0015, band = 0.008;
  let bx0 = Infinity, bx1 = -Infinity;
  for (const [x] of poly) { if (x < bx0) bx0 = x; if (x > bx1) bx1 = x; }
  for (let y = yLow; y <= shaftTop; y += 0.01) { const [cx, , rx] = leg(y); bx0 = Math.min(bx0, cx - rx); bx1 = Math.max(bx1, cx + rx); }
  const ox = bx0 - 0.014, oy = floor - 0.012, oz = z0 - 0.02;
  const GX = Math.ceil((bx1 + 0.014 - ox) / gc) + 1, GY = Math.ceil((shaftTop + 0.014 - oy) / gc) + 1, GZ = Math.ceil((z1 + 0.016 - oz) / gc) + 1;
  let F = new Float64Array(GX * GY * GZ), T = new Float64Array(GX * GY * GZ);
  for (let k = 0; k < GZ; k++) for (let j = 0; j < GY; j++) for (let i = 0; i < GX; i++) {
    const v = fForm(ox + i * gc, oy + j * gc, oz + k * gc);
    F[(k * GY + j) * GX + i] = v < -band ? -band : v > band ? band : v;
  }
  const sx = 1, sy = GX, sz = GX * GY;
  // one binomial [1 4 6 4 1] pass along an axis (edges clamped)
  // one binomial [1 4 6 4 1] pass along an axis (edges clamped)
  const line = new Float64Array(Math.max(GX, GY, GZ) + 4);
  const blur = (stride: number, n: number, starts: number[]) => {
    for (const base of starts) {
      for (let c = 0; c < n; c++) line[c + 2] = F[base + c * stride]!;
      line[0] = line[1] = line[2]!; line[n + 2] = line[n + 3] = line[n + 1]!;
      for (let c = 0; c < n; c++) T[base + c * stride] = (line[c]! + 4 * line[c + 1]! + 6 * line[c + 2]! + 4 * line[c + 3]! + line[c + 4]!) * 0.0625;
    }
    const t = F; F = T; T = t;
  };
  const startsX: number[] = [], startsY: number[] = [], startsZ: number[] = [];
  for (let k = 0; k < GZ; k++) for (let j = 0; j < GY; j++) startsX.push((k * GY + j) * GX);
  for (let k = 0; k < GZ; k++) for (let i = 0; i < GX; i++) startsY.push(k * GY * GX + i);
  for (let j = 0; j < GY; j++) for (let i = 0; i < GX; i++) startsZ.push(j * GX + i);
  for (let pass = 0; pass < 2; pass++) { blur(sx, GX, startsX); blur(sy, GY, startsY); blur(sz, GZ, startsZ); }
  const f = (x: number, y: number, z: number) => {
    let fx = (x - ox) / gc, fy = (y - oy) / gc, fz = (z - oz) / gc;
    if (fx < 0 || fy < 0 || fz < 0 || fx >= GX - 1 || fy >= GY - 1 || fz >= GZ - 1) return Math.max(fForm(x, y, z), band * 0.5);
    const i = Math.floor(fx), j = Math.floor(fy), k = Math.floor(fz); fx -= i; fy -= j; fz -= k;
    const b0 = (k * GY + j) * GX + i;
    const c00 = F[b0]! + (F[b0 + 1]! - F[b0]!) * fx, c10 = F[b0 + sy]! + (F[b0 + sy + 1]! - F[b0 + sy]!) * fx;
    const c01 = F[b0 + sz]! + (F[b0 + sz + 1]! - F[b0 + sz]!) * fx, c11 = F[b0 + sz + sy]! + (F[b0 + sz + sy + 1]! - F[b0 + sz + sy]!) * fx;
    const c0 = c00 + (c10 - c00) * fy, c1 = c01 + (c11 - c01) * fy;
    return c0 + (c1 - c0) * fz;
  };
  const grad = (p: V3): V3 => {
    const h = 0.00008;
    return [(f(p[0] + h, p[1], p[2]) - f(p[0] - h, p[1], p[2])) / (2 * h), (f(p[0], p[1] + h, p[2]) - f(p[0], p[1] - h, p[2])) / (2 * h), (f(p[0], p[1], p[2] + h) - f(p[0], p[1], p[2] - h)) / (2 * h)];
  };
  const normal = (p: V3): V3 => {
    const h = 0.0016, a = (dx: number, dy: number, dz: number) => f(p[0] + dx, p[1] + dy, p[2] + dz);
    return unit([a(h, 0, 0) - a(-h, 0, 0), a(0, h, 0) - a(0, -h, 0), a(0, 0, h) - a(0, 0, -h)]);
  };
  const offset = (p: V3, t: number): V3 => { const n = normal(p); return [p[0] + n[0] * t, p[1] + n[1] * t, p[2] + n[2] * t]; };
  const project = (p: V3, level = 0, iters = 14): V3 => {
    let q: V3 = [p[0], p[1], p[2]];
    // far from the surface the smoothed field is clamped (flat): walk in on the raw field first
    for (let i = 0; i < 24 && Math.abs(f(q[0], q[1], q[2])) > band * 0.9; i++) {
      const h = 0.0002, v = fRaw(q[0], q[1], q[2]);
      const n: V3 = [(fRaw(q[0] + h, q[1], q[2]) - fRaw(q[0] - h, q[1], q[2])) / (2 * h), (fRaw(q[0], q[1] + h, q[2]) - fRaw(q[0], q[1] - h, q[2])) / (2 * h), (fRaw(q[0], q[1], q[2] + h) - fRaw(q[0], q[1], q[2] - h)) / (2 * h)];
      const g2 = dot(n, n); if (g2 < 1e-12) break;
      let st = v / g2; const sl = Math.abs(st) * Math.sqrt(g2); if (sl > 0.01) st *= 0.01 / sl;
      q = [q[0] - n[0] * st, q[1] - n[1] * st, q[2] - n[2] * st];
    }
    for (let i = 0; i < iters; i++) {
      const v = f(q[0], q[1], q[2]) - level;
      if (Math.abs(v) < 2e-7) break;
      const n = grad(q), g2 = dot(n, n);
      if (g2 < 1e-12) break;
      let s = v / g2;
      const step = Math.abs(s) * Math.sqrt(g2);
      if (step > 0.01) s *= 0.01 / step;
      q = [q[0] - n[0] * s, q[1] - n[1] * s, q[2] - n[2] * s];
    }
    return q;
  };
  const rayHit = (from: V3, to: V3, level = 0): V3 | null => {
    const fa = f(from[0], from[1], from[2]) - level;
    const N = 96;
    let prev = from, pv = fa;
    for (let i = 1; i <= N; i++) {
      const q = lerp3(from, to, i / N), v = f(q[0], q[1], q[2]) - level;
      if ((pv > 0) !== (v > 0)) {
        let a = prev, b = q, va = pv;
        for (let k = 0; k < 40; k++) { const m = lerp3(a, b, 0.5), vm = f(m[0], m[1], m[2]) - level; if ((vm > 0) === (va > 0)) { a = m; va = vm; } else b = m; }
        return lerp3(a, b, 0.5);
      }
      prev = q; pv = v;
    }
    return null;
  };
  return {
    foot, g, z0, z1, floor, bed, lift, crease: ball - 0.004, creaseSlope: 0.32, edges, leg, f, grad, normal, offset, project, rayHit,
  };
}

/** Trace the curve f = 0, g = 0 from `start` (on both), heading along `hint`, `step` apart, until `stop` or `max` points. */
export function traceCurve(last: Last, g: (p: V3) => number, start: V3, hint: V3, step: number, stop: (p: V3, i: number) => boolean, max = 2000): V3[] {
  const gg = (p: V3): V3 => { const h = 0.00008; return [(g([p[0] + h, p[1], p[2]]) - g([p[0] - h, p[1], p[2]])) / (2 * h), (g([p[0], p[1] + h, p[2]]) - g([p[0], p[1] - h, p[2]])) / (2 * h), (g([p[0], p[1], p[2] + h]) - g([p[0], p[1], p[2] - h])) / (2 * h)]; };
  const correct = (p: V3): V3 => {
    let q = p;
    for (let it = 0; it < 6; it++) {
      const a = last.f(q[0], q[1], q[2]), b = g(q);
      if (Math.abs(a) < 1e-7 && Math.abs(b) < 1e-7) break;
      const n1 = last.grad(q), n2 = gg(q);
      const m11 = dot(n1, n1), m12 = dot(n1, n2), m22 = dot(n2, n2), det = m11 * m22 - m12 * m12;
      if (Math.abs(det) < 1e-14) break;
      const ca = (a * m22 - b * m12) / det, cb = (b * m11 - a * m12) / det;
      q = [q[0] - n1[0] * ca - n2[0] * cb, q[1] - n1[1] * ca - n2[1] * cb, q[2] - n1[2] * ca - n2[2] * cb];
    }
    return q;
  };
  const out: V3[] = [correct(start)];
  let dir = unit(hint);
  for (let i = 0; i < max; i++) {
    const p = out[out.length - 1]!;
    let t = unit(cross(last.grad(p), gg(p)));
    if (dot(t, dir) < 0) t = scl(t, -1);
    dir = t;
    const q = correct(add(p, scl(t, step)));
    // lost the surface (left the last's neighbourhood or failed to converge): end the curve here
    if (Math.abs(last.f(q[0], q[1], q[2])) > 0.001 || len(sub(q, p)) > 3 * step) break;
    out.push(q);
    if (stop(q, i)) break;
  }
  return out;
}

/** Resample a polyline to n points evenly by arc length (with optional landmark-free uniform spacing). */
export function resample(pts: readonly V3[], n: number): V3[] {
  const acc = [0];
  for (let i = 1; i < pts.length; i++) acc.push(acc[i - 1]! + len(sub(pts[i]!, pts[i - 1]!)));
  const total = acc[acc.length - 1]!;
  const out: V3[] = [];
  let j = 0;
  for (let k = 0; k < n; k++) {
    const s = n === 1 ? 0 : total * k / (n - 1);
    while (j < acc.length - 2 && acc[j + 1]! < s) j++;
    const seg = acc[j + 1]! - acc[j]!;
    out.push(lerp3(pts[j]!, pts[j + 1]!, seg > 0 ? (s - acc[j]!) / seg : 0));
  }
  return out;
}
export const arcLength = (pts: readonly V3[]) => { let s = 0; for (let i = 1; i < pts.length; i++) s += len(sub(pts[i]!, pts[i - 1]!)); return s; };
