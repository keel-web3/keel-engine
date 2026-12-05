// [tattoo] Troubleshooting: diagnose rules over a tattoo set on its charts, with optional measurements the renderer makes
// on the real skinned mesh (stretch, clothing, layer). Every finding names its rule, its piece, its value against the
// band, and the file:line of the rule, so a red seed sheet points at the code to fix.
import { STYLE_BANDS } from "./design.ts";
import { acrossAt, chartOf, type Chart } from "./regions.ts";
import { chartSideOf, footprint, footprintOverlap, type TattooSet } from "./place.ts";

export type TattooRule = "scale.band" | "outside" | "seam" | "crease" | "overlap" | "stretch" | "area" | "clothing" | "layer" | "dropped";
export interface TattooFinding {
  readonly rule: TattooRule;
  readonly piece: number;
  readonly other?: number;
  readonly status: "amber" | "red";
  readonly value: number;
  readonly band: readonly [number, number];
  readonly message: string;
  readonly at: string;
}
/** Per-piece measurements a renderer makes on its mesh (all optional). */
export interface TattooMeasure {
  /** the chart map's stretch over the piece's footprint on the skinned surface: worst singular-value ratio, and the
   *  worst area ratio (chart mm^2 over surface mm^2), over the poses measured */
  readonly stretch?: number;
  readonly area?: readonly [number, number];
  /** share of the piece's skin under a garment whose surface sits inside the skin there (the ink shows through) */
  readonly showThrough?: number;
  /** what the ink is drawn on: anything but "skin" is wrong */
  readonly layer?: string;
}

export const STRETCH_AMBER = 1.25, STRETCH_RED = 1.5;
export const AREA_AMBER: readonly [number, number] = [0.8, 1.25], AREA_RED: readonly [number, number] = [0.67, 1.5];
const GAP = 6;

function here(): string {
  const l = new Error().stack?.split("\n")[2] ?? "";
  const m = l.match(/([^/\s(]+\.ts):(\d+)/);
  return m ? `${m[1]}:${m[2]}` : "diagnose.ts";
}

export function diagnoseTattoos(set: TattooSet | null, charts: readonly Chart[], measure: readonly (TattooMeasure | undefined)[] = []): TattooFinding[] {
  const out: TattooFinding[] = [];
  if (!set) return out;
  const F = (f: Omit<TattooFinding, "at">) => out.push({ ...f, at: here() });
  set.pieces.forEach((p, i) => {
    const chart = chartOf(charts, p.chart, chartSideOf(p));
    if (!chart) { F({ rule: "outside", piece: i, status: "red", value: 0, band: [0, 0], message: `no ${p.chart} chart for side ${p.side}` }); return; }
    const band = STYLE_BANDS[p.style].size;
    const big = p.wrap ? p.size[1] : Math.max(p.size[0], p.size[1]);
    if (!p.wrap && (big < band[0] || big > band[1])) {
      const off = big < band[0] ? band[0] / big : big / band[1];
      F({ rule: "scale.band", piece: i, status: off > 1.15 ? "red" : "amber", value: big, band, message: `${p.style} ${p.motif}: ${big.toFixed(1)} mm outside its ${band[0]}..${band[1]} mm band` });
    }
    const f = footprint(p);
    if (f.v0 < -0.5 || f.v1 > chart.length + 0.5) {
      F({ rule: "seam", piece: i, status: "red", value: f.v0 < 0 ? f.v0 : f.v1 - chart.length, band: [0, chart.length], message: `crosses the ${p.chart} chart's end (into the next part's chart: the ink would be cut there)` });
    }
    const A = acrossAt(chart, p.centre[0]);
    if (chart.kind === "plane" && (f.u0 < -A / 2 - 0.5 || f.u1 > A / 2 + 0.5)) {
      F({ rule: "outside", piece: i, status: "red", value: Math.max(-A / 2 - f.u0, f.u1 - A / 2), band: [-A / 2, A / 2], message: `leaves the ${p.chart} plane's width` });
    }
    if (chart.kind === "cylinder" && !p.wrap && f.u1 - f.u0 > A * 0.95) {
      F({ rule: "seam", piece: i, status: "red", value: f.u1 - f.u0, band: [0, A * 0.95], message: `wider than the limb round (${(f.u1 - f.u0).toFixed(0)} of ${A.toFixed(0)} mm): it would overlap itself at the seam` });
    }
    if (!p.composition) for (const c of chart.creases) {
      const ov = Math.min(f.v1, c.v1) - Math.max(f.v0, c.v0);
      if (ov > 0) F({ rule: "crease", piece: i, status: ov > 3 ? "red" : "amber", value: ov, band: [0, 0], message: `${ov.toFixed(1)} mm into the ${c.name} crease (v ${c.v0.toFixed(0)}..${c.v1.toFixed(0)} mm): it will fold there` });
    }
    for (let j = i + 1; j < set.pieces.length; j++) {
      const q = set.pieces[j]!;
      if (q.chart !== p.chart || chartSideOf(q) !== chartSideOf(p)) continue;
      if (p.composition && p.composition === q.composition) continue;
      const ov = footprintOverlap(f, footprint(q), chart.kind === "cylinder" ? A : Infinity);
      if (ov > 0) F({ rule: "overlap", piece: i, other: j, status: "red", value: ov, band: [-Infinity, -GAP], message: `overlaps piece ${j} by ${ov.toFixed(1)} mm` });
      else if (ov > -GAP) F({ rule: "overlap", piece: i, other: j, status: "amber", value: ov, band: [-Infinity, -GAP], message: `only ${(-ov).toFixed(1)} mm from piece ${j} (< ${GAP} mm)` });
    }
    const m = measure[i];
    if (m?.stretch !== undefined && m.stretch > STRETCH_AMBER) F({ rule: "stretch", piece: i, status: m.stretch > STRETCH_RED ? "red" : "amber", value: m.stretch, band: [1, STRETCH_AMBER], message: `the chart stretches ${m.stretch.toFixed(2)}x over this piece on the skinned surface` });
    if (m?.area) {
      const [lo, hi] = m.area;
      if (lo < AREA_AMBER[0] || hi > AREA_AMBER[1]) F({ rule: "area", piece: i, status: lo < AREA_RED[0] || hi > AREA_RED[1] ? "red" : "amber", value: lo < AREA_AMBER[0] ? lo : hi, band: AREA_AMBER, message: `area distortion ${lo.toFixed(2)}..${hi.toFixed(2)}` });
    }
    if (m?.showThrough !== undefined && m.showThrough > 0.01) F({ rule: "clothing", piece: i, status: "red", value: m.showThrough, band: [0, 0.01], message: `${(m.showThrough * 100).toFixed(1)} % of its covered skin is outside the garment above it: the ink shows through the clothes` });
    if (m?.layer !== undefined && m.layer !== "skin") F({ rule: "layer", piece: i, status: "red", value: 0, band: [0, 0], message: `drawn on "${m.layer}", not the skin layer` });
  });
  set.dropped.forEach((d) => F({ rule: "dropped", piece: -1, status: "amber", value: 0, band: [0, 0], message: `a ${d.style} piece for ${d.region} was dropped: ${d.why}` }));
  return out;
}

/** The messages a catalogue generator's validate returns (red first). */
export const tattooMessages = (f: readonly TattooFinding[]): string[] =>
  f.slice().sort((a, b) => (a.status === b.status ? 0 : a.status === "red" ? -1 : 1)).map((x) => `${x.status} ${x.rule}${x.piece >= 0 ? ` #${x.piece}` : ""}: ${x.message} (${x.at})`);

// ---------------------------------------------------------------- distortion on a mesh

export type P3 = readonly [number, number, number];
/** One triangle's map from its surface (3D) to its chart coords (same units): singular values s1 >= s2. */
export function triangleStretch(a: P3, b: P3, c: P3, ua: readonly [number, number], ub: readonly [number, number], uc: readonly [number, number]): { s1: number; s2: number } {
  const e1 = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], e2 = [c[0] - a[0], c[1] - a[1], c[2] - a[2]];
  const l1 = Math.hypot(e1[0]!, e1[1]!, e1[2]!);
  if (l1 < 1e-12) return { s1: 1, s2: 1 };
  const t1 = e1.map((x) => x / l1);
  const x2 = e2[0]! * t1[0]! + e2[1]! * t1[1]! + e2[2]! * t1[2]!;
  const r = [e2[0]! - x2 * t1[0]!, e2[1]! - x2 * t1[1]!, e2[2]! - x2 * t1[2]!], y2 = Math.hypot(r[0]!, r[1]!, r[2]!);
  if (y2 < 1e-12) return { s1: 1, s2: 1 };
  // surface coords: e1 = (l1, 0), e2 = (x2, y2); chart deltas d1, d2; M [l1 x2; 0 y2] = [d1 d2]
  const d1 = [ub[0] - ua[0], ub[1] - ua[1]], d2 = [uc[0] - ua[0], uc[1] - ua[1]];
  const m1 = [d1[0]! / l1, d1[1]! / l1], m2 = [(d2[0]! - m1[0]! * x2) / y2, (d2[1]! - m1[1]! * x2) / y2];
  const E = m1[0]! * m1[0]! + m1[1]! * m1[1]!, Fq = m1[0]! * m2[0]! + m1[1]! * m2[1]!, G = m2[0]! * m2[0]! + m2[1]! * m2[1]!;
  const tr = E + G, dt = Math.sqrt(Math.max(0, (E - G) * (E - G) + 4 * Fq * Fq));
  return { s1: Math.sqrt(Math.max(0, (tr + dt) / 2)), s2: Math.sqrt(Math.max(0, (tr - dt) / 2)) };
}
/**
 * The worst stretch (s1 / s2) and the area ratio range (s1 s2) of the triangles a predicate keeps (a piece's footprint),
 * area-weighted percentiles so one sliver triangle never decides it: p98 for the stretch, p2 / p98 for the area.
 */
export function meshStretch(pos: ArrayLike<number>, index: ArrayLike<number>, uv: ArrayLike<number>, keep: (uvCentroid: readonly [number, number]) => boolean): { stretch: number; area: [number, number]; n: number } {
  const st: [number, number][] = [], ar: [number, number][] = [];
  for (let t = 0; t + 2 < index.length; t += 3) {
    const i = index[t]!, j = index[t + 1]!, k = index[t + 2]!;
    const ua: [number, number] = [uv[i * 2]!, uv[i * 2 + 1]!], ub: [number, number] = [uv[j * 2]!, uv[j * 2 + 1]!], uc: [number, number] = [uv[k * 2]!, uv[k * 2 + 1]!];
    if (!keep([(ua[0] + ub[0] + uc[0]) / 3, (ua[1] + ub[1] + uc[1]) / 3])) continue;
    const a: P3 = [pos[i * 3]!, pos[i * 3 + 1]!, pos[i * 3 + 2]!], b: P3 = [pos[j * 3]!, pos[j * 3 + 1]!, pos[j * 3 + 2]!], c: P3 = [pos[k * 3]!, pos[k * 3 + 1]!, pos[k * 3 + 2]!];
    const { s1, s2 } = triangleStretch(a, b, c, ua, ub, uc);
    if (s2 <= 1e-9) continue;
    const area = 0.5 * Math.hypot((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]), (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]), (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
    st.push([s1 / s2, area]); ar.push([s1 * s2, area]);
  }
  const pct = (xs: [number, number][], q: number) => {
    if (!xs.length) return 1;
    const s = xs.slice().sort((x, y) => x[0] - y[0]), tot = s.reduce((acc, x) => acc + x[1], 0);
    let acc = 0;
    for (const [v, w] of s) { acc += w; if (acc >= q * tot) return v; }
    return s[s.length - 1]![0];
  };
  return { stretch: pct(st, 0.98), area: [pct(ar, 0.02), pct(ar, 0.98)], n: st.length };
}
