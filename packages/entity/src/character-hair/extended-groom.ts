import type { EXTENDED_CUTS, EXTENDED_TIES, HairStyle, V3 } from "./recipe.ts";

type Point = [number, number, number];
type Scalp = (point: Point) => { p: V3; n: V3 };
type Kind = (typeof EXTENDED_CUTS)[number] | (typeof EXTENDED_TIES)[number];

export interface ExtendedGroom {
  readonly kind: Kind;
  readonly samples: number;
  /** Multiplier for strand and scalp-paint density at the actual root. */
  readonly density: (root: V3) => number;
  /** Root groups for strand interpolation across a centre part. */
  readonly part?: (root: V3) => number;
  readonly gathers?: readonly V3[];
  /** Guide point from the planted scalp root (t=0) to the tip (t=1). */
  readonly guide: (root: V3, normal: V3, t: number) => Point;
}

const clamp = (v: number, min = 0, max = 1) => Math.min(max, Math.max(min, v));
function smooth(a: number, b: number, v: number) {
  const t = clamp((v - a) / (b - a));
  return t * t * (3 - 2 * t);
}
const mix = (a: number, b: number, t: number) => a + (b - a) * t;
const lerp = (a: V3, b: V3, t: number): Point => [mix(a[0], b[0], t), mix(a[1], b[1], t), mix(a[2], b[2], t)];
const offset = (p: V3, n: V3, h: number): Point => [p[0] + n[0] * h, p[1] + n[1] * h, p[2] + n[2] * h];
const roundTo = (value: number, step: number) => Math.round(value / step) * step;
const TAU = 2 * Math.PI;

/** A normalized head-space meridian with a render-owned projection onto the fitted head. */
function scalpChart(ell: { c: V3; r: V3 }, scalpOf: Scalp) {
  const { c, r } = ell;
  const coords = (p: V3): [number, number] => {
    const x = (p[0] - c[0]) / r[0], y = (p[1] - c[1]) / r[1], z = (p[2] - c[2]) / r[2];
    return [x / Math.max(1, Math.hypot(x, y, z)), Math.atan2(z, y)];
  };
  const surface = (x: number, angle: number, lift: number): Point => {
    const px = clamp(x, -.985, .985), ring = Math.sqrt(1 - px * px);
    const hit = scalpOf([c[0] + r[0] * px, c[1] + r[1] * ring * Math.cos(angle), c[2] + r[2] * ring * Math.sin(angle)]);
    return offset(hit.p, hit.n, lift);
  };
  return { coords, surface };
}

type Chart = ReturnType<typeof scalpChart>;

// The three interleaved lobes share an axis and taper from the gather to the ends.
function plait(u: number, lane: number, radius: number, turns: number): Point {
  const a = TAU * (u * turns + lane / 3);
  const r = radius * smooth(0, .11, u) * (1 - .70 * u);
  return [r * Math.sin(a), r * .25 * Math.sin(a * 2), r * Math.cos(a) * .73];
}

function hawkGroom(s: HairStyle, c: V3, mohawk: boolean): ExtendedGroom {
  const centre = (p: V3) => 1 - smooth(mohawk ? .010 : .012, mohawk ? .022 : .053, Math.abs(p[0] - c[0]));
  return {
    kind: mohawk ? "mohawk" : "fauxhawk",
    samples: 12,
    density: p => mix(mohawk ? .22 : .72, 1, centre(p)),
    guide(p, n, t) {
      const spine = centre(p), front = smooth(c[2] - .073, c[2] + .046, p[2]);
      const rear = smooth(c[1] - .06, c[1] + .015, p[1]);
      const ridge = mix(s.length.back, s.length.top, Math.max(front, rear));
      const l = mix(s.length.sides * .69, ridge, spine) * t;
      const raised = offset(p, n, l * mix(1, .64, spine));
      return [raised[0] + (c[0] - p[0]) * spine * .42 * t,
        raised[1] + l * spine * (mohawk ? .34 : .29),
        raised[2] - l * spine * (mohawk ? .13 : .39)];
    },
  };
}

function gatheredGroom(s: HairStyle, chart: Chart, kind: "pigtails" | "braided-pigtails" | "french-braid"): ExtendedGroom {
  const french = kind === "french-braid", braided = kind !== "pigtails";
  const angle = french ? -1.60 : -.98;
  const point = (side: number) => chart.surface(french ? 0 : .72 * side, angle, french ? .016 : .018);
  const gathers = french ? [point(0)] : [point(-1), point(1)];
  return {
    kind, samples: braided ? 34 : 24, density: () => 1,
    part: french ? undefined : p => chart.coords(p)[0] < 0 ? -1 : 1,
    gathers,
    guide(p, _n, t) {
      if (t === 0) return [...p];
      const [x, a] = chart.coords(p), side = x < 0 ? -1 : 1;
      const gather = gathers[french || side === -1 ? 0 : 1]!;
      const seam = french ? .63 : .45;
      if (t < seam) {
        const u = t / seam, k = smooth(0, 1, u);
        // The French braid takes adjacent hair in along the centre line as it
        // descends. The paired style gathers out toward its own high band.
        const feeding = french ? smooth(0, .53, u) : k;
        const endX = french ? 0 : .72 * side;
        const along = mix(a, angle, k);
        const lift = french ? .003 + .013 * feeding : .003 + .015 * k;
        const rib = french ? .0026 * Math.cos(along * 26) * Math.sin(Math.PI * u) * feeding : 0;
        return lerp(p, chart.surface(mix(x, endX, feeding), along, lift + rib), smooth(0, .12, u));
      }
      const u = (t - seam) / (1 - seam);
      const drop = clamp(s.length.back * (french ? .36 : .42), .10, french ? .21 : .25);
      const lane = (Math.floor((x + 1) * 8 + (a + Math.PI) * 3) % 3 + 3) % 3;
      const wave = braided ? plait(u, lane, french ? .009 : .008, french ? 5 : 6) : [0, 0, 0];
      const fan = braided ? 0 : (x - side * .38) * .029 * Math.sin(Math.PI * u);
      return [gather[0] + side * (french ? 0 : .028 * smooth(0, .48, u)) + wave[0]! + fan,
        gather[1] - drop * u + wave[1]!,
        gather[2] - (french ? .026 : .048) * smooth(0, french ? .78 : .39, u) + wave[2]! + (braided ? 0 : .008 * Math.sin(u * 11) * u)];
    },
  };
}

function cornrowGroom(chart: Chart): ExtendedGroom {
  const step = .196;
  const lane = (x: number) => clamp(roundTo(x, step), -.92, .92);
  return {
    kind: "cornrows", samples: 24,
    density(p) {
      const [x] = chart.coords(p);
      return .08 + .92 * (1 - smooth(.044, .093, Math.abs(x - lane(x))));
    },
    guide(p, _n, t) {
      if (t === 0) return [...p];
      const [x, a] = chart.coords(p), u = smooth(0, .36, t);
      const along = mix(a, Math.min(a, -1.48), t * .91);
      const wave = along * 36 + x * 12;
      const braid = chart.surface(mix(x, lane(x), u) + .017 * Math.sin(wave) * u, along,
        .0034 + (.0030 + .0011 * Math.cos(wave * 2)) * u);
      return lerp(p, braid, smooth(0, .13, t));
    },
  };
}

function boxBraidGroom(s: HairStyle, chart: Chart): ExtendedGroom {
  const col = .285, row = .44;
  return {
    kind: "box-braids", samples: 30,
    density(p) {
      const [x, a] = chart.coords(p);
      const dx = Math.abs(x - roundTo(x, col)) / col, da = Math.abs(a - roundTo(a, row)) / row;
      return .16 + .84 * (1 - smooth(.39, .49, Math.max(dx, da)));
    },
    guide(p, _n, t) {
      if (t === 0) return [...p];
      const [x, a] = chart.coords(p);
      const laneX = clamp(roundTo(x, col), -.9, .9), laneA = roundTo(a, row);
      const side = x < 0 ? -1 : 1;
      const front = smooth(-.68, .98, laneA);
      const partX = side * Math.min(.94, Math.max(Math.abs(laneX), .13) + .10 * front);
      const anchorA = laneA <= -.68 ? Math.max(-1.95, laneA) : -.68 + .29 * front;
      const anchor = chart.surface(partX, anchorA, .010);
      if (t < .38) {
        const u = smooth(0, .38, t);
        const braid = chart.surface(mix(x, partX, u), mix(a, anchorA, u), mix(.003, .010, u));
        return lerp(p, braid, smooth(0, .06, t));
      }
      const u = (t - .38) / .62;
      const lane = ((Math.floor((x - laneX) * 25 + (a - laneA) * 4) % 3) + 3) % 3;
      const wave = plait(u, lane, .0048, 5);
      const rowOffset = ((laneA + 2) * .013 - .009) * smooth(0, .45, u);
      const hang = clamp(s.length.back * (.63 + .04 * Math.cos(laneX * 19 + laneA * 13)), .12, .19);
      const rear = chart.surface(partX, -1.50, .022);
      const sweep = smooth(0, .36, u);
      return [anchor[0] + side * (.022 + rowOffset) * sweep + wave[0],
        anchor[1] - hang * Math.pow(u, 1.19) + wave[1],
        mix(anchor[2], Math.min(anchor[2] - .020, rear[2] - rowOffset), sweep) + wave[2]];
    },
  };
}

/** Static custom guides for an explicit extended style. All published styles
 *  keep their existing guide and simulation path. */
export function extendedGroom(s: HairStyle, ell: { c: V3; r: V3 }, scalpOf: Scalp): ExtendedGroom | undefined {
  if (s.cut === "mohawk" || s.cut === "fauxhawk") return hawkGroom(s, ell.c, s.cut === "mohawk");
  if (s.cut === "cornrows") return cornrowGroom(scalpChart(ell, scalpOf));
  if (s.cut === "box-braids") return boxBraidGroom(s, scalpChart(ell, scalpOf));
  if (s.tie === "pigtails" || s.tie === "braided-pigtails" || s.tie === "french-braid") {
    return gatheredGroom(s, scalpChart(ell, scalpOf), s.tie);
  }
  return undefined;
}
