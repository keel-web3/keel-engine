// Footwear: each program's pattern, drawn on the last the way a shoe designer draws on the side and top of a last:
// the topline (collar), the lacing opening, and the panels (vamp, quarters, toe cap, eyestays, counter, saddle,
// collar, gores, apron) as regions with an edge, a layer (which lies over which) and a stitch rule. Distances are on
// the last's surface; the builder offsets each layer by its leather's thickness, so overlays have a real lapped edge.
import { spline, smooth, type Last, type V3 } from "./last.ts";
import { MAT } from "./mesh.ts";

/** Where a point of the upper is, for the panel rules. */
export interface Here {
  /** the point on the last */
  readonly p: V3;
  /** +1 the lateral half, -1 the medial half */
  readonly side: 1 | -1;
  /** 0 collar (cut edge above), 1 eyestay (cut edge: the lacing opening), 2 front (welded centre line above) */
  readonly seg: 0 | 1 | 2;
  /** distance up the meridian to the top edge / from the feather (m) */
  readonly sTop: number; readonly sBot: number;
  /** distance along its row from the heel's back (m) */
  readonly su: number;
  /** height over the footbed (m) */
  readonly hb: number;
}

export interface Panel {
  readonly name: string;
  /** stacking: 0 the base; higher lies over lower; -1 recessed (an elastic gore) */
  readonly layer: number;
  readonly mat: number;
  readonly slot: number;
  /** stitch rows on the stitched side of its edge (0 none, 1, 2, 3 hand stitch) */
  readonly rows: number;
  /** +1 the stitches are on the panel, -1 on the leather around it */
  readonly stitchSide: 1 | -1;
  /** signed distance to the panel's edge, + inside (m) */
  sd(h: Here): number;
  /** distance along its edge (m) for the stitch dashes */
  along(h: Here): number;
}

export interface Design {
  readonly laced: boolean;
  /** the collar topline's height (y, ankle frame) at angle th around the leg (0 back, pi front) */
  collarY(th: number): number;
  /** half the lacing gap (laced) */
  readonly gap: number;
  /** the throat (laced: where the opening closes; slip-on: unused) */
  readonly zThroat: number;
  /** the leather shell's thickness and the lining's offset (m), per point */
  thickness(h: Here): number;
  lining(h: Here): number;
  readonly panels: readonly Panel[];
  /** meridian rows */
  readonly rows: number;
  /** the forefoot's bend limit at the ball crease (rad) */
  readonly maxBend: number;
  readonly upperMat: number;
}

const S = { upper: 0, overlay: 1, accent: 2, cup: 3, outsole: 4, lace: 5, lining: 6, thread: 7, metal: 8, edge: 9 } as const;
export { S as SLOT };

export function designFor(last: Last): Design {
  const { foot: F, g } = last;
  const L = F.length, back = F.back;
  const zAt = (t: number) => -back + t * L;
  const [, zc, , rz] = last.leg(0);
  const legFront = zc + rz;
  if (g.closure === "maryjane") {
    // a mary-jane on any closed last: the topline cut low round an open instep (the vamp over the toes and the
    // metatarsals, a heel counter behind), bound at its edge; one buckled strap crosses the instep (details.ts closures)
    const collarK: [number, number][] = [[0, -0.011], [0.6, -0.017], [1.3, -0.029], [1.9, -0.034], [2.5, -0.035], [3.1416, -0.033]];
    const panels: Panel[] = [
      { name: "binding", layer: 1, mat: MAT.leather, slot: S.accent, rows: 1, stitchSide: 1,
        sd: (h) => (h.seg === 0 ? 0.0055 - h.sTop : -1), along: (h) => h.su },
      { name: "backstay", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
        sd: (h) => (h.p[2] < zc - 0.3 * rz ? 0.0065 - Math.abs(h.p[0]) : -1), along: (h) => h.p[1] },
      { name: "toecap", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 1, stitchSide: 1,
        sd: (h) => h.p[2] - (zAt(0.84) + 0.02 * (h.p[0] / 0.045) * (h.p[0] / 0.045)), along: (h) => h.p[0] * h.side + h.hb },
    ];
    return {
      laced: false, gap: 0, zThroat: legFront, panels, rows: 34, maxBend: 0.6, upperMat: MAT.leather,
      collarY: (th) => spline(collarK, th),
      thickness: () => 0.0022,
      lining: () => 0,
    };
  }
  if (g.program === "sneaker") {
    // a platform low-top's throat opens wider: its lace crossings must zigzag side-on, not close into a zip slit
    const gap = (g.sole >= 0.03 ? 0.0135 : 0.0105) * (L / 0.25);
    const zThroat = zAt(0.69);
    const collarK: [number, number][] = [[0, -0.003], [0.4, -0.009], [1.15, -0.018], [1.7, -0.017], [2.25, -0.009], [3.1416, 0.002]];
    const zTC = zAt(0.815);
    const collarBand = 0.019;
    const panels: Panel[] = [
      { name: "toecap", layer: 1, mat: MAT.perforated, slot: S.upper, rows: 2, stitchSide: 1,
        sd: (h) => h.p[2] - (zTC + 0.026 * (h.p[0] / 0.045) * (h.p[0] / 0.045) + 0.01 * smooth((0.012 - h.hb) / 0.012)), along: (h) => h.p[0] * h.side + h.hb },
      { name: "eyestay", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
        sd: (h) => h.seg === 2 ? -1 : Math.min(0.016 - h.sTop, h.p[2] - (legFront - 0.004), zThroat - 0.002 - h.p[2]), along: (h) => h.p[2] + h.p[1] },
      { name: "saddle", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
        sd: (h) => Math.min(zAt(0.6) - 0.42 * h.hb - h.p[2], h.p[2] - (zAt(0.4) - 0.22 * h.hb), h.sTop - 0.004), along: (h) => h.hb },
      { name: "counter", layer: 2, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
        sd: (h) => Math.min(zAt(0.2) + 0.55 * (0.024 - h.hb) * (0.024 - h.hb) / 0.024 - 0.004 - h.p[2], h.sTop - collarBand + 0.004), along: (h) => h.hb },
      { name: "collar", layer: 1, mat: MAT.leather, slot: S.accent, rows: 1, stitchSide: 1,
        sd: (h) => h.seg === 0 ? collarBand - h.sTop : -1, along: (h) => h.su },
      { name: "heeltab", layer: 2, mat: MAT.leather, slot: S.accent, rows: 1, stitchSide: 1,
        sd: (h) => h.seg === 0 && h.p[2] < zc - 0.6 * rz ? Math.min(0.011 - Math.abs(h.p[0]), 0.034 - h.sTop, h.sTop - 0.006) : -1, along: (h) => h.p[1] },
    ];
    const pad = (h: Here) => (h.seg === 0 ? smooth(1 - h.sTop / 0.02) * smooth(h.sTop / 0.003 + 0.25) : 0);
    // the tongue lies under the eyestays: the upper is lifted by its thickness there
    const overTongue = (h: Here) => (h.seg === 1 || (h.seg === 0 && h.p[2] > legFront - 0.012) ? 0.0035 * smooth(1 - h.sTop / 0.02) : 0);
    return {
      laced: true, gap, zThroat, panels, rows: 38, maxBend: 0.7, upperMat: MAT.leather,
      collarY: (th) => spline(collarK, th) + 0.003 * smooth(1 - th / 0.8),
      thickness: (h) => 0.0021 + 0.0042 * pad(h) + overTongue(h),
      lining: (h) => -0.0026 * pad(h) + overTongue(h),
    };
  }
  if (g.program === "chelsea") {
    const top = g.shaft;
    const zg = zc + 0.002, yGb = -0.012;
    const goreHalf = (y: number) => 0.0215 * smooth((y - yGb) / (top - yGb)) + 0.0045 * smooth((y - yGb) / 0.03);
    const panels: Panel[] = [
      { name: "gore", layer: -1, mat: MAT.elastic, slot: S.accent, rows: 2, stitchSide: -1,
        sd: (h) => (Math.abs(h.p[0]) > 0.012 && h.p[1] > yGb - 0.004 ? goreHalf(h.p[1]) - Math.abs(h.p[2] - zg) : -Math.min(0.02, Math.abs(h.p[2] - zg) + Math.max(0, yGb - h.p[1]))), along: (h) => h.p[1] },
      { name: "backstay", layer: 1, mat: MAT.leather, slot: S.upper, rows: 2, stitchSide: 1,
        sd: (h) => (h.p[2] < zc - 0.3 * rz ? 0.0075 - Math.abs(h.p[0]) : -1), along: (h) => h.p[1] },
      { name: "quarter", layer: 1, mat: MAT.leather, slot: S.upper, rows: 2, stitchSide: 1,
        sd: (h) => {
          const u = smooth((yGb - h.p[1]) / Math.max(0.005, yGb - (last.floor + last.bed(h.p[2]) + 0.006)));
          const zq = zg + 0.01 + 0.05 * u * (2 - u);
          return Math.min(zq - h.p[2], Math.abs(h.p[2] - zg) - goreHalf(h.p[1]) + (h.p[1] > yGb ? 0 : 1));
        }, along: (h) => h.p[1] - h.p[2] * 0.5 },
    ];
    return {
      laced: false, gap: 0, zThroat: legFront, panels, rows: 64, maxBend: 0.5, upperMat: MAT.leather,
      collarY: (th) => top + 0.004 * (1 - smooth(th / 1.0)) - 0.005 * smooth(1 - Math.abs(th - 1.6) / 0.9) + 0.003 * smooth((th - 2.3) / 0.8),
      thickness: (h) => 0.0023,
      lining: () => 0,
    };
  }
  if (g.program === "hightop" || g.program === "combat") {
    // a laced shaft over the ankle: the sneaker's lacing run up the leg, a padded collar band round the top
    const boot = g.program === "combat";
    const gap = (boot ? 0.0115 : 0.0105) * (L / 0.25);
    const zThroat = zAt(boot ? 0.71 : 0.69);
    const top = g.shaft;
    const collarK: [number, number][] = boot
      ? [[0, 0.004], [0.8, 0.001], [1.6, -0.002], [2.4, -0.004], [3.1416, -0.006]]
      : [[0, 0.006], [0.7, 0.003], [1.5, -0.002], [2.3, -0.004], [3.1416, -0.005]];
    const zTC = zAt(boot ? 0.83 : 0.815);
    const band = boot ? 0.014 : 0.02;
    const [, zcA, , rzA] = last.leg(0.005);
    const panels: Panel[] = [
      boot
        ? { name: "toecap", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
            sd: (h) => h.p[2] - (zTC + 0.018 * (h.p[0] / 0.045) * (h.p[0] / 0.045)), along: (h) => h.p[0] * h.side + h.hb }
        : { name: "toecap", layer: 1, mat: MAT.perforated, slot: S.upper, rows: 2, stitchSide: 1,
            sd: (h) => h.p[2] - (zTC + 0.026 * (h.p[0] / 0.045) * (h.p[0] / 0.045) + 0.01 * smooth((0.012 - h.hb) / 0.012)), along: (h) => h.p[0] * h.side + h.hb },
      { name: "eyestay", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
        sd: (h) => h.seg === 2 ? -1 : h.seg === 1 ? Math.min(0.017 - h.sTop, zThroat - 0.002 - h.p[2]) : Math.min(0.017 - h.sTop, h.p[2] - (legFront - 0.006)), along: (h) => h.p[2] + h.p[1] },
      { name: "counter", layer: 2, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
        sd: (h) => Math.min(zAt(0.22) + 0.5 * (0.03 - h.hb) * (0.03 - h.hb) / 0.03 - 0.004 - h.p[2], 0.05 - h.hb), along: (h) => h.hb },
      { name: "collar", layer: 1, mat: MAT.leather, slot: S.accent, rows: 1, stitchSide: 1,
        sd: (h) => h.seg === 0 ? band - h.sTop : -1, along: (h) => h.su },
      { name: boot ? "backstay" : "patch", layer: 2, mat: MAT.leather, slot: S.accent, rows: 1, stitchSide: 1,
        sd: boot
          ? (h) => (h.seg === 0 && h.p[2] < zcA - 0.5 * rzA ? 0.008 - Math.abs(h.p[0]) : -1)
          // the ankle patch: a round badge over the medial ankle bone
          : (h) => (h.side < 0 ? 0.017 - Math.hypot(h.p[1] - 0.004, h.p[2] - zcA) : -1),
        along: (h) => boot ? h.p[1] : Math.atan2(h.p[1] - 0.004, h.p[2] - zcA) * 0.017 },
    ];
    const pad = (h: Here) => (h.seg === 0 ? smooth(1 - h.sTop / (band + 0.006)) * smooth(h.sTop / 0.003 + 0.25) : 0);
    const overTongue = (h: Here) => (h.seg === 1 || (h.seg === 0 && h.p[2] > legFront - 0.012) ? 0.0035 * smooth(1 - h.sTop / 0.02) : 0);
    return {
      laced: true, gap, zThroat, panels, rows: boot ? 52 : 46, maxBend: boot ? 0.55 : 0.65, upperMat: MAT.leather,
      collarY: (th) => top + spline(collarK, th),
      thickness: (h) => (boot ? 0.0025 : 0.0021) + (boot ? 0.003 : 0.004) * pad(h) + overTongue(h),
      lining: (h) => -(boot ? 0.002 : 0.0026) * pad(h) + overTongue(h),
    };
  }
  if (g.program === "runner") {
    // an engineered-mesh upper with welded (unstitched) overlays: a toe bumper, the eyestay, an external heel clip and
    // a sweeping side stripe; a padded collar with a raised heel tab
    const gap = 0.0095 * (L / 0.25);
    const zThroat = zAt(0.67);
    const collarK: [number, number][] = [[0, 0.004], [0.35, -0.006], [1.1, -0.018], [1.7, -0.018], [2.3, -0.01], [3.1416, 0.001]];
    const stripe = (h: Here) => {
      // a band rising from the midfoot's low side up to the lacing, thinning as it climbs
      const u = (h.p[2] - zAt(0.3)) / (zAt(0.62) - zAt(0.3));
      if (h.seg === 2 || u < 0 || u > 1) return -1;
      const yc = 0.008 + 0.034 * u * u * (1.6 - 0.6 * u);
      return Math.min(0.0058 - 0.0024 * u - Math.abs(h.hb - yc), u / 0.06 * 0.004, (1 - u) / 0.1 * 0.004);
    };
    const panels: Panel[] = [
      { name: "bumper", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 0, stitchSide: 1,
        sd: (h) => Math.min(h.p[2] - zAt(0.8), 0.011 - h.hb + 0.006 * smooth((h.p[2] - zAt(0.9)) / 0.02)), along: (h) => h.su },
      { name: "eyestay", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 0, stitchSide: 1,
        sd: (h) => h.seg === 2 ? -1 : Math.min(0.013 - h.sTop, h.p[2] - (legFront - 0.002), zThroat - 0.002 - h.p[2]), along: (h) => h.p[2] + h.p[1] },
      { name: "stripe", layer: 2, mat: MAT.leather, slot: S.accent, rows: 0, stitchSide: 1, sd: stripe, along: (h) => h.p[2] },
      { name: "heelclip", layer: 2, mat: MAT.cupRubber, slot: S.accent, rows: 0, stitchSide: 1,
        sd: (h) => Math.min(zAt(0.14) - 0.25 * h.hb - h.p[2], 0.028 - h.hb), along: (h) => h.hb },
      { name: "collar", layer: 1, mat: MAT.textile, slot: S.overlay, rows: 0, stitchSide: 1,
        sd: (h) => h.seg === 0 ? 0.017 - h.sTop : -1, along: (h) => h.su },
    ];
    const pad = (h: Here) => (h.seg === 0 ? smooth(1 - h.sTop / 0.024) * smooth(h.sTop / 0.003 + 0.25) : 0);
    const overTongue = (h: Here) => (h.seg === 1 || (h.seg === 0 && h.p[2] > legFront - 0.012) ? 0.003 * smooth(1 - h.sTop / 0.02) : 0);
    return {
      laced: true, gap, zThroat, panels, rows: 38, maxBend: 0.8, upperMat: MAT.textile,
      collarY: (th) => spline(collarK, th) + 0.006 * smooth(1 - th / 0.45),
      thickness: (h) => 0.0017 + 0.005 * pad(h) + overTongue(h),
      lining: (h) => -0.003 * pad(h) + overTongue(h),
    };
  }
  if (g.program === "slipon") {
    // a canvas slip-on: one vamp over the instep, elastic V gores either side of it, a quarter round the back, a bound
    // collar
    const collarK: [number, number][] = [[0, -0.009], [0.5, -0.014], [1.3, -0.022], [2.0, -0.02], [2.6, -0.01], [3.1416, -0.004]];
    const zg = legFront + 0.006;
    const panels: Panel[] = [
      { name: "gore", layer: -1, mat: MAT.elastic, slot: S.accent, rows: 2, stitchSide: -1,
        sd: (h) => (h.seg === 0 && Math.abs(h.p[0]) > 0.008 ? Math.min(0.0015 + 0.0055 * smooth(1 - h.sTop / 0.024) - Math.abs(h.p[2] - zg), 0.024 - h.sTop) : -1), along: (h) => h.sTop },
      { name: "quarter", layer: 1, mat: MAT.textile, slot: S.upper, rows: 2, stitchSide: 1,
        sd: (h) => zg - 0.004 - h.p[2] - 0.15 * Math.max(0, 0.02 - h.hb), along: (h) => h.hb },
      { name: "foxing", layer: 2, mat: MAT.textile, slot: S.overlay, rows: 1, stitchSide: 1,
        sd: (h) => Math.min(zAt(0.16) - h.p[2], 0.03 - h.hb), along: (h) => h.hb },
      { name: "binding", layer: 1, mat: MAT.textile, slot: S.accent, rows: 1, stitchSide: 1,
        sd: (h) => (h.seg === 0 ? 0.0055 - h.sTop : -1), along: (h) => h.su },
    ];
    const pad = (h: Here) => (h.seg === 0 && h.p[2] < zg - 0.01 ? smooth(1 - h.sTop / 0.014) : 0);
    return {
      laced: false, gap: 0, zThroat: legFront, panels, rows: 34, maxBend: 0.85, upperMat: MAT.textile,
      collarY: (th) => spline(collarK, th),
      thickness: (h) => 0.0019 + 0.0028 * pad(h),
      lining: (h) => -0.0015 * pad(h),
    };
  }
  if (g.program === "blockboot") {
    // an ankle boot on a block heel: a vamp seamed across the instep, a quarter with a back seam strip, an inside zip
    const top = g.shaft;
    const [, zcz] = last.leg(0.01);
    const zVamp = (h: Here) => legFront + 0.012 + 0.012 * smooth((0.02 - h.hb) / 0.02);
    const panels: Panel[] = [
      { name: "vamp", layer: 1, mat: MAT.leather, slot: S.upper, rows: 2, stitchSide: 1,
        sd: (h) => h.p[2] - zVamp(h), along: (h) => h.p[1] },
      { name: "backstay", layer: 1, mat: MAT.leather, slot: S.overlay, rows: 2, stitchSide: 1,
        sd: (h) => (h.p[2] < zcz - 0.3 * rz ? 0.006 - Math.abs(h.p[0]) : -1), along: (h) => h.p[1] },
      { name: "zip", layer: 2, mat: MAT.metal, slot: S.metal, rows: 0, stitchSide: 1,
        sd: (h) => (h.side < 0 && h.p[1] > -0.03 ? Math.min(0.0018 - Math.abs(h.p[2] - (zcz + 0.002)), h.p[1] + 0.03) : -1), along: (h) => h.p[1] },
      { name: "zipTape", layer: 1, mat: MAT.textile, slot: S.accent, rows: 2, stitchSide: 1,
        sd: (h) => (h.side < 0 && h.p[1] > -0.032 ? Math.min(0.0045 - Math.abs(h.p[2] - (zcz + 0.002)), h.p[1] + 0.032) : -1), along: (h) => h.p[1] },
    ];
    return {
      laced: false, gap: 0, zThroat: legFront, panels, rows: 64, maxBend: 0.45, upperMat: MAT.leather,
      collarY: (th) => top + 0.003 * (1 - smooth(th / 1.0)) - 0.004 * smooth(1 - Math.abs(th - 1.6) / 0.9) + 0.002 * smooth((th - 2.3) / 0.8),
      thickness: () => 0.0022,
      lining: () => 0,
    };
  }
  // driver / loafer: the moccasin apron
  const loafer = g.program === "loafer";
  const az = zAt(0.78), bz = 0.105 * (L / 0.25), ax = 0.031 * (L / 0.25);
  const collarK: [number, number][] = loafer
    ? [[0, -0.013], [0.6, -0.02], [1.3, -0.026], [1.9, -0.024], [2.6, -0.014], [3.1416, -0.006]]
    : [[0, -0.016], [0.6, -0.021], [1.3, -0.027], [1.9, -0.026], [2.6, -0.02], [3.1416, -0.016]];
  const apronR = (h: Here) => {
    const dx = Math.abs(h.p[0] - 0.4 * (last.edges(h.p[2])[0] + last.edges(h.p[2])[1])) / ax, dz = (h.p[2] - az) / bz;
    const db = dz < 0 ? -(h.p[2] - az) / (az - zAt(0.585)) : dz;
    const ux = dx * dx * Math.sqrt(dx), uz = dz < 0 ? db * db * db * db : dz * dz * Math.sqrt(dz);
    return 1 - (ux + uz);
  };
  const panels: Panel[] = [
    { name: "apron", layer: 1, mat: MAT.leather, slot: S.upper, rows: 3, stitchSide: 1,
      sd: (h) => (h.hb > 0.012 ? apronR(h) * 0.022 : Math.min(-0.001, (h.hb - 0.012))), along: (h) => h.p[2] + h.p[0] * h.side },
    { name: "binding", layer: 1, mat: MAT.leather, slot: S.accent, rows: 1, stitchSide: 1,
      sd: (h) => (h.seg === 0 ? 0.0075 - h.sTop : -1), along: (h) => h.su },
  ];
  if (loafer) {
    // the saddle (penny) strap across the vamp behind the apron, its slot cut out over the centre
    const zs = az - bz * 0.86;
    panels.push({ name: "saddle", layer: 2, mat: MAT.leather, slot: S.accent, rows: 1, stitchSide: 1,
      sd: (h) => {
        if (h.hb < 0.013) return Math.min(-0.001, h.hb - 0.013);
        const band = 0.0085 - Math.abs(h.p[2] - zs + 0.004 * (h.p[0] / 0.03) * (h.p[0] / 0.03));
        const ex = h.p[0] / 0.0115, ez = (h.p[2] - zs) / 0.0032;
        return Math.min(band, (Math.sqrt(ex * ex + ez * ez) - 1) * 0.0032);
      }, along: (h) => h.p[0] });
  }
  return {
    laced: false, gap: 0, zThroat: legFront, panels, rows: 34, maxBend: loafer ? 0.75 : 0.9, upperMat: loafer ? MAT.leather : MAT.suede,
    collarY: (th) => spline(collarK, th),
    thickness: (h) => (loafer ? 0.0022 : 0.002) + (apronR(h) > 0 && h.hb > 0.012 ? 0.0012 * smooth(apronR(h) * 0.022 / 0.002) : 0),
    lining: () => 0,
  };
}
