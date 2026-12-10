// MouthMarks (mouth.marks@1): the face engineer's mouth-landmark interface (SKYWAY human.ts, read through
// driver.mouthMarks()), mirrored here as a type so KEEL's mouth, lip-sync and expression code builds against it without
// importing SKYWAY. Head space at rest (jaw closed), metres, measured on the final mesh after face variety. Contours run
// from the right commissure (-x) to the left (+x), MOUTH_N points evenly spaced in x. Fields are only ever added; a change
// of meaning is a new version. The face engineer owns the mesh; this module owns nothing on it.
export type V3 = readonly [number, number, number];

export const MOUTH_N = 17;

export interface Commissure { readonly p: V3; /** vertex index on the head mesh (-1: the stub) */ readonly i: number; /** outward surface normal */ readonly n: V3 }

export interface MouthMarks {
  readonly version: "mouth.marks@1";
  readonly commissure: { readonly L: Commissure; readonly R: Commissure };
  /** the midline point where the closed lips meet */
  readonly stomion: V3;
  /** vermilion borders (skin / red line), MOUTH_N points R -> L */
  readonly outerUpper: readonly V3[];
  readonly outerLower: readonly V3[];
  /** the wet / contact lines; at rest both ARE the seam (same positions, gap 0); their vertex indices are each lip's own
   *  vertex nearest the seam point, so an opening pulls them apart */
  readonly innerUpper: readonly V3[];
  readonly innerLower: readonly V3[];
  /** the closed lips' contact line on the surface */
  readonly seam: readonly V3[];
  /** closed loop, 2*MOUTH_N-2 points: upper R -> L, then lower L -> R; ~8 mm behind the seam where the interior shell
   *  meets the lips' inner skin */
  readonly cavityRing: readonly V3[];
  /** the jaw hinge (driver.ts JAW_B): pivot and rotation axis (+x: a positive angle opens); w: per-vertex jaw weight */
  readonly jaw: { readonly pivot: V3; readonly axis: V3; readonly w?: Float32Array };
  /** the interior shell as an ellipsoid: centre, radii, axis-aligned in head space, rigid on the head bone; fitted to sit
   *  >= 1.5 mm inside the skin everywhere (so it is small: read r, never assume a size) */
  readonly cavity: { readonly c: V3; readonly r: V3 };
  /** depth from each lip's outer surface back to the cavity ring plane, at the contours' MOUTH_N stations, R -> L */
  readonly lipDepth: { readonly upper: readonly number[]; readonly lower: readonly number[] };
}

const lerp = (a: number, b: number, t: number) => a + (b - a) * t;

/** A stub of the interface from the base head's own landmarks (driver.ts LIP_L / LIP_C, the placeholder mouth bag),
 *  scaled in x by mouthK (the face's mouth width against the base's). Only for tests and isolated studio builds: the
 *  live path always passes the face engineer's measured marks. */
export function stubMouthMarks(mouthK = 1): MouthMarks {
  const cx = 0.0245 * mouthK, cy = -0.0456, cz = 0.102;        // the left commissure (LIP_L)
  const st: V3 = [0, -0.0451, 0.112];                             // the stomion (LIP_C)
  const row = (dy: number, dz: number, bow = 0): V3[] => Array.from({ length: MOUTH_N }, (_, k) => {
    const u = -1 + (2 * k) / (MOUTH_N - 1), au = Math.abs(u), x = u * cx;
    // the lips' arc: forward at the midline, back to the commissure; the height runs from the seam to the corner
    const z = lerp(st[2], cz, au * au), y = lerp(st[1], cy, au * au) + dy * (1 - au * au) + bow * Math.sin(Math.PI * au) * (1 - au);
    return [x, y, z + dz * (1 - au * au)];
  });
  const seam = row(0, 0), outerUpper = row(0.0075, -0.001, 0.0012), outerLower = row(-0.0095, -0.0015);
  const innerUpper = seam, innerLower = seam;
  const back = (q: V3): V3 => [q[0] * 0.92, q[1], q[2] - 0.008];
  const up = row(0.0035, -0.008).map(back), lo = row(-0.004, -0.008).map(back);
  const cavityRing = [...up, ...lo.slice(1, MOUTH_N - 1).reverse()];
  const prof = (d0: number) => Array.from({ length: MOUTH_N }, (_, k) => d0 + 0.004 * (1 - Math.abs(-1 + (2 * k) / (MOUTH_N - 1)) ** 2));
  const lipDepth = { upper: prof(0.008), lower: prof(0.009) };
  return {
    version: "mouth.marks@1",
    commissure: { L: { p: [cx, cy, cz], i: -1, n: [0.6, 0, 0.8] }, R: { p: [-cx, cy, cz], i: -1, n: [-0.6, 0, 0.8] } },
    stomion: st, outerUpper, outerLower, innerUpper, innerLower, seam, cavityRing,
    jaw: { pivot: [0, -0.004, -0.006], axis: [1, 0, 0] },
    // the interior shell (the face engineer's, fitted inside the skin): small, behind the lips. The arch's back teeth lie
    // outside it, inside the head; mouth/diagnose classifies each tooth as seen-through-the-shell or hidden behind it
    cavity: { c: [0, -0.047, 0.094], r: [0.019 * mouthK, 0.011, 0.016] },
    lipDepth,
  };
}

/** Inside test of the cavity ellipsoid: the depth (m, approx.) a point lies inside its surface (negative: outside). */
export function cavityDepth(m: MouthMarks, p: V3): number {
  const { c, r } = m.cavity;
  const q = Math.hypot((p[0] - c[0]) / r[0], (p[1] - c[1]) / r[1], (p[2] - c[2]) / r[2]);
  return (1 - q) * Math.min(r[0], r[1], r[2]);
}

/** The lips' inner surface z at head-space x at rest: the seam's z less the lip depth (upper or lower), interpolated
 *  between the contour stations; null outside the commissures. */
export function lipInnerZ(m: MouthMarks, x: number, upper: boolean): number | null {
  const s = m.seam, d = upper ? m.lipDepth.upper : m.lipDepth.lower;
  const n = s.length;
  if (n < 2 || x < s[0]![0] || x > s[n - 1]![0]) return null;
  for (let k = 0; k < n - 1; k++) {
    const a = s[k]!, b = s[k + 1]!;
    if (x >= a[0] && x <= b[0]) {
      const t = (x - a[0]) / Math.max(1e-9, b[0] - a[0]);
      return a[2] + (b[2] - a[2]) * t - ((d[k] ?? 0) + ((d[k + 1] ?? 0) - (d[k] ?? 0)) * t);
    }
  }
  return null;
}
