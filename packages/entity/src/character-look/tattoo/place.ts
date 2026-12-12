// [tattoo] The recipe field (keel.character@1 look.tattoos) and the seeded layout: who has tattoos, how many, where,
// which style, how big (from the region's measured surface), placed so pieces avoid joint creases and each other.
// Pure and deterministic: every draw comes from its own choiceStream(seed, "look.tattoos.<...>"), so pinning one piece
// or one field never moves another.
import { fnv1a32 } from "@keel-engine/core";
import type { Stream } from "@keel-engine/core";
import { publishedStream } from "../../species.ts";
import { MOTIFS, STYLES, STYLE_BANDS, isWrap, type TattooStyle } from "./design.ts";
import { PALETTE_NAMES, type PaletteName } from "./ink.ts";
import { MULTI, REGION_WEIGHTS, STYLE_BY_AGE, STYLE_FRAME, STYLE_REGION, TAIL, ageBandOf, prevalence } from "./priors.ts";
import { REGIONS, REGION_IDS, acrossAt, chartOf, regionExtent, regionOf, type Chart, type ChartId, type RegionId, type Side } from "./regions.ts";

export interface TattooPiece {
  readonly style: TattooStyle;
  readonly motif: string;
  readonly designSeed: number;
  readonly palette: PaletteName;
  /** outline needle width, mm */
  readonly line: number;
  readonly region: RegionId;
  readonly chart: ChartId;
  readonly side: Side;
  /** centre on the chart: [v along, u across] mm */
  readonly centre: readonly [number, number];
  /** [w across, h along] mm before rotation (a wrap piece's w is the circumference at its centre) */
  readonly size: readonly [number, number];
  /** radians, the design's +y from the chart's -v (toward proximal) */
  readonly rotation: number;
  /** years since it was inked */
  readonly age: number;
  /** a sleeve composition id (pieces of one sleeve may cross creases and overlap); null: a single piece */
  readonly composition: string | null;
  /** closes round the limb (bands, sleeves): sampled by angle, never cut by the seam */
  readonly wrap: boolean;
}
export interface TattooSet {
  readonly version: "keel.tattoo@1";
  readonly pieces: readonly TattooPiece[];
  /** pieces the layout could not fit (the region was too small or full): reported by diagnose, never hidden */
  readonly dropped: readonly { readonly region: RegionId; readonly style: TattooStyle; readonly why: string }[];
}
export interface TattooContext {
  readonly frame: "f" | "m";
  /** the person's age, years (default 30) */
  readonly age?: number;
  /** the population ink multiplier (the owner's knob; default 1.0 = Pew 2023 as-is) */
  readonly ink?: number;
  /** the body's charts (measured or proportionCharts) */
  readonly charts: readonly Chart[];
}

// ---------------------------------------------------------------- determinism helpers

const S = (seed: unknown, f: string): Stream => publishedStream(seed, `look.tattoos.${f}`);
/** The collection's spread on the "has ink" draw: consecutive token ids sweep the prevalence evenly (the look engine's way). */
function spreadU(seed: unknown, field: string, r: Stream): number {
  if (typeof seed !== "number" || !Number.isSafeInteger(seed)) return r.f();
  const v = seed * 0.7548776662466927 + fnv1a32(field) / 4294967296;
  return v - Math.floor(v);
}
function pickW<T extends string>(w: Readonly<Partial<Record<T, number>>>, u: number): T {
  const e = (Object.entries(w) as [T, number][]).filter(([, x]) => x > 0);
  const tot = e.reduce((s, [, x]) => s + x, 0);
  let acc = 0;
  for (const [k, x] of e) { acc += x / tot; if (u < acc) return k; }
  return e[e.length - 1]![0];
}
const r3 = (x: number) => Math.round(x * 1000) / 1000;

// ---------------------------------------------------------------- footprints

/** A piece's footprint on its chart: the axis-aligned bound (v, u mm) of its rotated rectangle. */
export function footprint(p: Pick<TattooPiece, "centre" | "size" | "rotation">): { v0: number; v1: number; u0: number; u1: number } {
  const c = Math.abs(Math.cos(p.rotation)), s = Math.abs(Math.sin(p.rotation));
  const hv = (p.size[1] * c + p.size[0] * s) / 2, hu = (p.size[0] * c + p.size[1] * s) / 2;
  return { v0: p.centre[0] - hv, v1: p.centre[0] + hv, u0: p.centre[1] - hu, u1: p.centre[1] + hu };
}
/** Overlap (mm, >0 overlapping) of two footprints on one cylinder chart of circumference C (u wraps) or a plane (C = Infinity). */
export function footprintOverlap(a: ReturnType<typeof footprint>, b: ReturnType<typeof footprint>, C: number): number {
  const ov = Math.min(a.v1, b.v1) - Math.max(a.v0, b.v0);
  if (ov <= 0) return ov;
  let best = -Infinity;
  for (const k of Number.isFinite(C) ? [-1, 0, 1] : [0]) {
    const o = Math.min(a.u1, b.u1 + k * C) - Math.max(a.u0, b.u0 + k * C);
    best = Math.max(best, o);
  }
  return Math.min(ov, best);
}

// ---------------------------------------------------------------- layout

const GAP = 6;   // mm between separate pieces (unverified: an artist's breathing room)

function sizeFor(style: TattooStyle, ext: { along: number; across: number }, r: Stream, aspect: number): [number, number] {
  const [lo, hi] = STYLE_BANDS[style].size;
  // a seeded fill of the region (small styles fill little of it, large ones most), clamped to the style's band
  const fillK = style === "minimal" ? 0.15 + r.f() * 0.25 : style === "japanese" ? 0.85 + r.f() * 0.12 : 0.35 + r.f() * 0.45;
  let h = Math.min(ext.along, ext.across * aspect) * fillK;
  let big = Math.max(h, h / aspect);
  if (big > hi) h *= hi / big;
  big = Math.max(h, h / aspect);
  if (big < lo) h *= lo / big;
  return [h / aspect, h];
}
/** Each motif's natural aspect (h / w) before fitting: long designs run along a limb. */
function aspectOf(style: TattooStyle, motif: string, r: Stream): number {
  if (style === "script") return motif === "pair" ? 0.22 : 0.28;
  if (style === "traditional") return motif === "dagger" ? 2.2 : motif === "swallow" ? 0.85 : 1.05;
  if (style === "fineline") return motif === "sprig" || motif === "line-flower" ? 2.0 : motif === "constellation" ? 0.55 : motif === "moon-phases" ? 0.2 : 0.5;
  if (style === "floral") return motif === "vine" ? 0.35 : motif === "leaves" ? 2.0 : 1.1;
  if (style === "blackwork") return motif === "mountains" ? 0.55 : motif === "filigree" ? 1.6 : 1;
  if (style === "tribal") return motif === "blades" ? 1.3 : 0.35;
  if (style === "geometric") return 1;
  if (style === "minimal") return motif === "arrow" ? 0.3 : 1;
  return 1.2 + r.f() * 0.4;
}

function stylesFor(region: RegionId, frame: "f" | "m", age: number): Partial<Record<TattooStyle, number>> {
  const base = STYLE_BY_AGE[ageBandOf(age)], lean = STYLE_FRAME[frame], w: Partial<Record<TattooStyle, number>> = {};
  for (const s of STYLES) { const fit = STYLE_REGION[s][region] ?? 0; if (fit > 0) w[s] = base[s] * lean[s] * fit; }
  return w;
}

/** A piece's motif for its style and region (bands only where they can close round the limb). */
function motifFor(style: TattooStyle, region: RegionId, r: Stream): string {
  const reg = regionOf(region);
  const all = MOTIFS[style] as readonly string[];
  const ok = all.filter((m) => (reg.uWrap ? (style === "japanese" ? true : isWrap(style, m)) : !isWrap(style, m) || style === "japanese"));
  const list = ok.length ? ok : all;
  return list[Math.floor(r.f() * list.length)]!;
}

export interface PlaceOpts { readonly tries?: number }

/** Place one piece of `style` in `region` (on `side`), avoiding creases and `placed` pieces; null if it cannot fit. */
export function placePiece(seed: unknown, i: number, style: TattooStyle, region: RegionId, side: Side, ctx: TattooContext, placed: readonly TattooPiece[], age: number): TattooPiece | { dropped: string } {
  const reg = regionOf(region);
  const chartSide: Side = reg.chart === "neck" || reg.chart === "torso-front" || reg.chart === "torso-back" ? "C" : side;
  const chart = chartOf(ctx.charts, reg.chart, chartSide);
  if (!chart) return { dropped: `no ${reg.chart} chart` };
  const r = S(seed, `${i}.layout`);
  const motif = motifFor(style, region, S(seed, `${i}.motif`));
  const band = STYLE_BANDS[style];
  const palette = band.palettes[Math.floor(S(seed, `${i}.palette`).f() * band.palettes.length)]!;
  const line = r3(band.line[0] + (band.line[1] - band.line[0]) * S(seed, `${i}.line`).f());
  const designSeed = fnv1a32(`${String(seed)}/${i}/design`);
  const ext = regionExtent(reg, chart);
  const wrapDesign = isWrap(style, motif) && !!reg.uWrap;
  const composition = reg.sleeve ? `sleeve:${reg.chart}.${chartSide}` : null;
  // u on the torso / neck charts: a sided zone is mirrored to the person's side
  const uSign = chartSide === "C" && reg.sided && side === "L" ? -1 : 1;
  const uLo = reg.u[0], uHi = reg.u[1];
  let size: [number, number];
  let rotation = 0;
  if (reg.uWrap) {
    const vMid = ext.vMid, C = acrossAt(chart, vMid);
    const h = style === "japanese" || reg.sleeve ? ext.along : Math.min(ext.along, (style === "tribal" ? 55 : 38) + r.f() * 30);
    // (a japanese sleeve leaves the inner arm open: a real half sleeve rarely closes there)
    size = [r3(style === "japanese" ? C * 0.9 : C), r3(h)];
  } else {
    const aspect = aspectOf(style, motif, r);
    const along = reg.alongAxis && aspect < 0.8;   // long designs (script, a vine) turn to run along the limb
    const e = along ? { along: ext.across, across: ext.along } : ext;
    size = sizeFor(style, e, r, aspect).map(r3) as [number, number];
    if (along) rotation = Math.PI / 2 * (S(seed, `${i}.flip`).f() < 0.5 ? 1 : -1);
    else rotation = r3((r.f() - 0.5) * (reg.chart === "torso-front" || reg.chart === "torso-back" || reg.chart === "neck" ? 0.2 : 0.12));
  }
  const tries = 32;
  for (let shrink = 0; shrink < 5; shrink++) {
    const k = Math.pow(0.86, shrink);
    const sz: [number, number] = reg.uWrap ? [size[0], r3(size[1] * k)] : [r3(size[0] * k), r3(size[1] * k)];
    if (!reg.uWrap) { const big = Math.max(sz[0], sz[1]); if (big < band.size[0] - 1e-6) break; }
    let best: TattooPiece | null = null, bestScore = Infinity;
    for (let t = 0; t < tries; t++) {
      const fv = reg.v[0] + (reg.v[1] - reg.v[0]) * (t === 0 ? 0.5 : r.f());
      const fu = reg.uWrap ? 0 : uLo + (uHi - uLo) * (t === 0 ? 0.5 : r.f());
      const v = fv * chart.length, A = acrossAt(chart, v), u = fu * A * uSign;
      const cand: TattooPiece = { style, motif, designSeed, palette, line, region, chart: reg.chart, side: chartSide === "C" ? (reg.sided ? side : "C") : side, centre: [r3(v), r3(u)], size: sz, rotation, age, composition, wrap: wrapDesign || !!reg.uWrap };
      const f = footprint(cand);
      // inside the zone's along-limb span, and (planes) inside the chart's width
      const zv0 = reg.v[0] * chart.length, zv1 = reg.v[1] * chart.length;
      if (f.v0 < Math.min(zv0, cand.centre[0]) - 0.5 || f.v1 > Math.max(zv1, cand.centre[0]) + 0.5) continue;
      if (f.v0 < -0.5 || f.v1 > chart.length + 0.5) continue;
      if (chart.kind === "plane" && (f.u0 < -acrossAt(chart, v) / 2 || f.u1 > acrossAt(chart, v) / 2)) continue;
      if (!reg.uWrap && chart.kind === "cylinder" && f.u1 - f.u0 > A * 0.6) continue;    // (wraps over half the limb: unreadable)
      // creases: a sleeve may run through them, nothing else
      if (!composition && chart.creases.some((c) => f.v1 > c.v0 && f.v0 < c.v1)) continue;
      // other pieces on this chart and side
      let clash = false;
      for (const q of placed) {
        if (q.chart !== cand.chart || chartSideOf(q) !== chartSideOf(cand)) continue;
        if (composition && q.composition === composition) continue;
        const C = chart.kind === "cylinder" ? acrossAt(chart, v) : Infinity;
        if (footprintOverlap(footprint(q), f, C) > -GAP) { clash = true; break; }
      }
      if (clash) continue;
      const score = Math.abs(fv - (reg.v[0] + reg.v[1]) / 2) + Math.abs(fu - (uLo + uHi) / 2) * 0.5;
      if (score < bestScore) { bestScore = score; best = cand; }
    }
    if (best) return best;
    if (reg.uWrap && !reg.sleeve) continue;
    if (reg.sleeve) break;
  }
  return { dropped: "no room (creases, other pieces or the region's size)" };
}
export const chartSideOf = (p: Pick<TattooPiece, "chart" | "side">): Side => (p.chart === "neck" || p.chart === "torso-front" || p.chart === "torso-back" ? "C" : p.side);

/** The seeded tattoos of a person (null: no ink), given their frame, age and charts. */
export function seedTattoos(seed: unknown, ctx: TattooContext): TattooSet | null {
  const age = ctx.age ?? 30, ink = ctx.ink ?? 1;
  const p = Math.min(0.95, prevalence(ctx.frame, age) * ink);
  if (spreadU(seed, "look.tattoos.any", S(seed, "any")) >= p) return null;
  // count: one, or more than one (Pew), then a geometric tail
  const rc = S(seed, "count");
  let n = 1;
  if (rc.f() < Math.min(0.95, MULTI.p * Math.sqrt(ink))) { n = 2; while (n < TAIL.max && rc.f() < TAIL.p) n++; }
  const pieces: TattooPiece[] = [], dropped: { region: RegionId; style: TattooStyle; why: string }[] = [];
  const years = Math.max(0, age - 16);
  for (let i = 0; i < n; i++) {
    const region = pickW(REGION_WEIGHTS[ctx.frame], S(seed, `${i}.region`).f());
    const sw = stylesFor(region, ctx.frame, age);
    if (!Object.keys(sw).length) continue;
    const style = pickW(sw, S(seed, `${i}.style`).f());
    const side: Side = S(seed, `${i}.side`).f() < 0.58 ? "L" : "R";   // (unverified: a mild lean to the non-dominant arm)
    // a person's pieces were inked over the years: the first is the oldest
    const pieceAge = r3(years * (1 - Math.pow(S(seed, `${i}.age`).f(), 1.4)) * (n > 1 ? 1 - i / (n * 1.5) : 1));
    const pc = placePiece(seed, i, style, region, side, ctx, pieces, pieceAge);
    if ("dropped" in pc) dropped.push({ region, style, why: pc.dropped });
    else pieces.push(pc);
  }
  // (largest first in render order: nothing to sort by area, the shader composites ink by max density)
  return { version: "keel.tattoo@1", pieces, dropped };
}

// ---------------------------------------------------------------- the recipe field: pins, round trip, stage keys

/** Explicit values: null (no ink), a whole set, or per-piece field pins over the seeded pieces. A piece that is not
 *  complete (a catalogue recipe's `{ style, region }`, or a pin past the seeded count) is placed from what it names:
 *  the placer fits the rest (motif, size, centre) on the charts, around the pieces before it. */
export type TattooPins = null | TattooSet | { readonly pieces: readonly (Partial<TattooPiece> | null)[]; readonly add?: readonly (Partial<TattooPiece> | TattooPiece)[] };
export function tattoosOf(seed: unknown, ctx: TattooContext, pins?: TattooPins): TattooSet | null {
  if (pins === null) return null;
  if (pins && "version" in pins && pins.pieces.every((p) => isPiece(p))) return pins;
  const seeded = pins && "version" in pins ? null : seedTattoos(seed, ctx);
  if (!pins) return seeded;
  const base = seeded?.pieces ?? [];
  const pieces: TattooPiece[] = [], dropped = [...(seeded?.dropped ?? [])];
  const asks = [...pins.pieces.map((pin, i) => [pin, base[i]] as const), ...base.slice(pins.pieces.length).map((b) => [undefined, b] as const), ...(("add" in pins && pins.add) || []).map((a) => [a, undefined] as const)];
  asks.forEach(([pin, b], i) => {
    if (pin === null) return;   // (a pinned null removes that seeded piece)
    // (a pin that moves a seeded piece to another region or style without its own placement re-places it)
    const moved = !!b && !!pin && pin.centre === undefined && ((pin.region !== undefined && pin.region !== b.region) || (pin.style !== undefined && pin.style !== b.style));
    const want = { ...(b && !moved ? b : {}), ...(pin ?? {}) } as Partial<TattooPiece>;
    if (isPiece(want)) { pieces.push(want); return; }
    const r = S(seed, `pin.${i}`);
    const style = want.style ?? pickW(stylesFor(want.region ?? "forearm-outer", ctx.frame, ctx.age ?? 30), r.f());
    const region = want.region ?? pickW(REGION_WEIGHTS[ctx.frame], r.f());
    const side: Side = want.side ?? (r.f() < 0.58 ? "L" : "R");
    const pc = placePiece(seed, 100 + i, style, region, side, ctx, pieces, want.age ?? r3(Math.max(0, (ctx.age ?? 30) - 16) * r.f() * 0.6));
    if ("dropped" in pc) { dropped.push({ region, style, why: pc.dropped }); return; }
    const { style: _s, region: _r, side: _d, age: _a, ...rest } = want;
    pieces.push({ ...pc, ...rest } as TattooPiece);
  });
  return { version: "keel.tattoo@1", pieces, dropped };
}
function isPiece(p: Partial<TattooPiece>): p is TattooPiece {
  return ["style", "motif", "designSeed", "palette", "line", "region", "chart", "side", "centre", "size", "rotation", "age", "composition", "wrap"].every((k) => (p as Record<string, unknown>)[k] !== undefined);
}

const ORDER = ["style", "motif", "designSeed", "palette", "line", "region", "chart", "side", "centre", "size", "rotation", "age", "composition", "wrap"] as const;
/** Canonical JSON (fixed key order): the bytes a recipe stores. */
export function encodeTattoos(t: TattooSet | null): string {
  if (t === null) return "null";
  const pc = t.pieces.map((p) => "{" + ORDER.map((k) => JSON.stringify(k) + ":" + JSON.stringify(p[k])).join(",") + "}");
  const dr = t.dropped.map((d) => `{"region":${JSON.stringify(d.region)},"style":${JSON.stringify(d.style)},"why":${JSON.stringify(d.why)}}`);
  return `{"version":"keel.tattoo@1","pieces":[${pc.join(",")}],"dropped":[${dr.join(",")}]}`;
}
export function decodeTattoos(s: string): TattooSet | null {
  const o = JSON.parse(s) as TattooSet | null;
  if (o === null) return null;
  if (o.version !== "keel.tattoo@1") throw new Error(`tattoos: unknown version ${String((o as { version?: unknown }).version)}`);
  for (const p of o.pieces) {
    if (!STYLES.includes(p.style)) throw new Error(`tattoos: unknown style ${p.style}`);
    if (!REGION_IDS.includes(p.region)) throw new Error(`tattoos: unknown region ${p.region}`);
    if (!PALETTE_NAMES.includes(p.palette)) throw new Error(`tattoos: unknown palette ${p.palette}`);
  }
  return { version: o.version, pieces: o.pieces.map((p) => Object.fromEntries(ORDER.map((k) => [k, p[k]])) as unknown as TattooPiece), dropped: o.dropped ?? [] };
}
const h8 = (s: string) => fnv1a32(s).toString(16).padStart(8, "0");
/** Stage keys (§6): a placement change never re-runs a grammar; an age change never re-places. */
export function tattooStages(t: TattooSet | null): { design: string; ink: string; place: string } {
  const ps = t?.pieces ?? [];
  const design = h8(ps.map((p) => `${p.style}|${p.motif}|${p.designSeed}|${p.line}|${p.size[0]}x${p.size[1]}`).join(";"));
  const ink = design + h8(ps.map((p) => `${p.palette}|${p.age}`).join(";"));
  const place = h8(ps.map((p) => `${p.region}|${p.chart}|${p.side}|${p.centre[0]},${p.centre[1]}|${p.rotation}|${p.wrap}`).join(";"));
  return { design, ink, place };
}
export { REGIONS };
