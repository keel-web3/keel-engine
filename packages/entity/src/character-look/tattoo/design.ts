// [tattoo] Designs: motif grammars per style family. Every design is generated here from its spec (style, motif,
// seed, palette, line weight) out of primitives (strokes, fills, dots); nothing traces existing artwork or any artist's
// flash. A grammar draws in its own unit space and the result is fitted into the piece's size in millimetres; line
// widths stay physical (needle sizes), so a small piece of a bold style simply reads bolder, as it does on skin.
import type { Stream } from "@keel-engine/core";
import { publishedStream } from "../../species.ts";
import { PALETTES, type InkName, type PaletteName } from "./ink.ts";
import { SCRIPT_PAIRS, SCRIPT_WORDS, scriptWord } from "./script.ts";
import {
  add, bez, boundsOf, circle, ellipse, fitBox, lerp2, mul, norm, perp, polar, qbez, resample, ribbon, rot, spline, sub, taper, xf, xfPt,
  type FillPrim, type Prim, type V2,
} from "./geom.ts";

export const STYLES = ["traditional", "fineline", "script", "blackwork", "tribal", "geometric", "floral", "japanese", "minimal"] as const;
export type TattooStyle = (typeof STYLES)[number];

export const MOTIFS = {
  traditional: ["rose", "dagger", "swallow", "anchor", "heart"],
  fineline: ["sprig", "constellation", "moon-phases", "line-wave", "line-flower"],
  script: ["word", "pair", "underline"],
  blackwork: ["mandala", "band", "moon", "mountains", "filigree"],
  tribal: ["band", "blades", "armband"],
  geometric: ["nested", "dot-mandala", "polyhedron", "lattice"],
  floral: ["rose", "peony", "leaves", "vine"],
  japanese: ["koi", "waves", "peony", "clouds"],
  minimal: ["heart", "star", "moon", "arrow", "wave", "sun", "mountain"],
} as const satisfies Record<TattooStyle, readonly string[]>;
export type Motif = (typeof MOTIFS)[TattooStyle][number];

/** Each style's physical size band (mm, the design's larger side), default line weight (mm) and palettes. */
export const STYLE_BANDS: Readonly<Record<TattooStyle, { readonly size: readonly [number, number]; readonly line: readonly [number, number]; readonly palettes: readonly PaletteName[]; readonly wrapMotifs?: readonly string[] }>> = {
  traditional: { size: [45, 170], line: [1.0, 1.3], palettes: ["traditional", "traditional-blue", "traditional-warm", "black-grey"] },
  fineline: { size: [20, 110], line: [0.3, 0.45], palettes: ["fine-black", "fine-black", "fine-red"] },
  script: { size: [35, 170], line: [0.35, 0.6], palettes: ["fine-black"] },
  blackwork: { size: [35, 220], line: [0.6, 1.0], palettes: ["black-only"], wrapMotifs: ["band"] },
  tribal: { size: [60, 320], line: [0.8, 1.2], palettes: ["black-only"], wrapMotifs: ["band", "armband"] },
  geometric: { size: [30, 160], line: [0.4, 0.6], palettes: ["black-only", "black-grey"] },
  floral: { size: [35, 200], line: [0.5, 0.8], palettes: ["black-grey", "botanical-muted", "botanical-pink"] },
  japanese: { size: [120, 420], line: [1.3, 1.7], palettes: ["japanese-koi", "japanese-peony"], wrapMotifs: ["waves", "clouds"] },
  minimal: { size: [8, 40], line: [0.5, 0.8], palettes: ["fine-black", "fine-red"] },
};

export interface DesignSpec {
  readonly style: TattooStyle;
  readonly motif: string;
  /** u32: the grammar's own stream */
  readonly seed: number;
  readonly palette: PaletteName;
  /** outline needle width, mm */
  readonly line: number;
}
export interface Design {
  readonly spec: DesignSpec;
  /** the box it was fitted to (mm) */
  readonly w: number;
  readonly h: number;
  readonly prims: readonly Prim[];
  /** a band that closes round the limb (its width is the circumference at its centre) */
  readonly wrap: boolean;
  /** the style's heavy outer outline (mm added round the whole inked silhouette by the raster; 0 none) */
  readonly rim?: number;
}

/**
 * How each style is *tattooed*, as against what it depicts: the line-weight hierarchy and the shading technique.
 *  - rim: a bold outer outline round the whole silhouette, heavier than the inner lines (traditional; japanese keeps
 *    its ground open to the wind bars, so no rim there)
 *  - pepper: black shading packed as needle dots (whip / pepper), never a smooth airbrush ramp
 *  - solidColour: colour laid in solid (traditional's limited palette), the shading done in black only
 *  - wobble: the hand: a smooth displacement field (mm) over the whole design, so lines never read as vector
 *  - taperEnds: open single-needle strokes thin out where the hand lifts (fine line, minimal, floral)
 */
export const STYLE_RENDER: Readonly<Record<TattooStyle, { rim: number; pepper: number; solidColour: boolean; wobble: number; taperEnds: boolean }>> = {
  traditional: { rim: 1.1, pepper: 0.85, solidColour: true, wobble: 0.07, taperEnds: false },
  japanese: { rim: 0, pepper: 0, solidColour: false, wobble: 0.08, taperEnds: false },
  tribal: { rim: 0, pepper: 0, solidColour: false, wobble: 0.05, taperEnds: false },
  blackwork: { rim: 0, pepper: 0, solidColour: false, wobble: 0.04, taperEnds: false },
  fineline: { rim: 0, pepper: 0, solidColour: false, wobble: 0.06, taperEnds: true },
  script: { rim: 0, pepper: 0, solidColour: false, wobble: 0.04, taperEnds: false },
  geometric: { rim: 0, pepper: 0, solidColour: false, wobble: 0.015, taperEnds: false },
  floral: { rim: 0, pepper: 0, solidColour: false, wobble: 0.07, taperEnds: true },
  minimal: { rim: 0, pepper: 0, solidColour: false, wobble: 0.1, taperEnds: true },
};
const BLACKS: ReadonlySet<InkName> = new Set(["black", "grey"]);
function hh(x: number, y: number, s: number): number {
  let h = Math.imul(x | 0, 374761393) ^ Math.imul(y | 0, 668265263) ^ Math.imul(s | 0, 2246822519);
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
}
function vn(x: number, y: number, s: number): number {
  const xi = Math.floor(x), yi = Math.floor(y), fx = x - xi, fy = y - yi, sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
  const a = hh(xi, yi, s), b = hh(xi + 1, yi, s), c = hh(xi, yi + 1, s), d = hh(xi + 1, yi + 1, s);
  return a + (b - a) * sx + (c - a) * sy + (a - b - c + d) * sx * sy;
}
/** Subdivide segments longer than `step` mm (the vertices stay, so corners stay sharp). */
function densify(pts: readonly V2[], step: number, closed: boolean): V2[] {
  const out: V2[] = [], n = pts.length, m = closed ? n : n - 1;
  for (let i = 0; i < m; i++) {
    const a = pts[i]!, b = pts[(i + 1) % n]!, k = Math.max(1, Math.ceil(Math.hypot(b[0] - a[0], b[1] - a[1]) / step));
    for (let j = 0; j < k; j++) out.push(lerp2(a, b, j / k));
  }
  if (!closed && n) out.push(pts[n - 1]!);
  return out;
}
/** The style's hand and technique over a fitted design (mm space): one displacement field for every primitive, so a
 *  fill and its outline move together. */
function finish(prims: readonly Prim[], style: TattooStyle, seed: number): Prim[] {
  const R = STYLE_RENDER[style], s0 = (seed ^ 0x5bd1e995) | 0;
  const wob = (q: V2): V2 => R.wobble <= 0 ? q : [q[0] + R.wobble * 2 * (vn(q[0] / 7, q[1] / 7, s0) - 0.5) + R.wobble * (vn(q[0] / 2.2, q[1] / 2.2, s0 + 5) - 0.5), q[1] + R.wobble * 2 * (vn(q[0] / 7, q[1] / 7, s0 + 1) - 0.5) + R.wobble * (vn(q[0] / 2.2, q[1] / 2.2, s0 + 6) - 0.5)];
  return prims.map((p): Prim => {
    if (p.k === "stroke") {
      const pts = R.wobble > 0 ? densify(p.pts, 1, !!p.closed).map(wob) : p.pts.slice();
      let w = p.w;
      if (typeof w !== "number" && w.length !== pts.length) { const src = w; w = pts.map((_, i) => src[Math.min(src.length - 1, Math.round((i / Math.max(1, pts.length - 1)) * (src.length - 1)))]!); }
      if (R.taperEnds && !p.closed && typeof w === "number" && pts.length > 3) w = taper(pts.length, w, 0.4, Math.min(0.3, 2.5 / pts.length), Math.min(0.3, 2.5 / pts.length));
      return { ...p, pts, w };
    }
    if (p.k === "fill") {
      const polys = R.wobble > 0 ? p.polys.map((q) => densify(q, 1, true).map(wob)) : p.polys;
      let sh = p.shade;
      if (sh && R.solidColour && !BLACKS.has(p.ink) && p.ink !== "skin") sh = undefined;                  // colour goes in solid
      else if (sh && R.pepper > 0 && BLACKS.has(p.ink) && !(sh.stipple && sh.stipple > 0) && Math.abs(sh.d1 - sh.d0) > 3 && Math.min(sh.a0, sh.a1) < 0.35) sh = { ...sh, stipple: R.pepper }; // (only a fade to skin is peppered; a near-solid black stays packed solid) // black shade packed as pepper
      return sh === p.shade ? { ...p, polys } : { ...p, polys, shade: sh };
    }
    if (p.k === "dots") return { ...p, pts: R.wobble > 0 ? p.pts.map(wob) : p.pts };
    return p;
  });
}

type Ctx = { r: Stream; lw: number; inks: readonly InkName[]; w: number; h: number; spec: DesignSpec };
const ink = (c: Ctx, i: number): InkName => c.inks[Math.min(i, c.inks.length - 1)]!;
const has = (c: Ctx, i: InkName) => c.inks.includes(i);
const outline = (poly: readonly V2[], w: number, i: InkName = "black", closed = true): Prim => ({ k: "stroke", pts: poly, w, ink: i, closed });
const fill = (polys: readonly (readonly V2[])[], i: InkName, o: Partial<Omit<FillPrim, "k" | "polys" | "ink">> = {}): FillPrim => ({ k: "fill", polys, ink: i, ...o });
/** A soft shade from an edge: alpha a0 at d0 along dir, fading to a1 at d1. */
const dot = (a: V2, b: V2): number => a[0] * b[0] + a[1] * b[1];
const shade = (dir: V2, d0: number, d1: number, a0: number, a1: number, stipple = 0): FillPrim["shade"] => ({ dir: norm(dir), d0, d1, a0, a1, stipple });

// ---------------------------------------------------------------- shared shapes (unit space)

/** A petal / leaf lobe from base b toward angle t: length l, half-width hw (closed polygon). */
function lobe(b: V2, t: number, l: number, hw: number, bulge = 0.55, tipK = 0.0, n = 10): V2[] {
  const d = polar(1, t), p = perp(d), tip = add(b, mul(d, l));
  const c1 = add(add(b, mul(d, l * 0.25)), mul(p, hw * 1.3)), c2 = add(add(b, mul(d, l * bulge + 0.35 * l * (1 - bulge))), mul(p, hw * (1 + tipK)));
  const c3 = add(add(b, mul(d, l * bulge + 0.35 * l * (1 - bulge))), mul(p, -hw * (1 + tipK))), c4 = add(add(b, mul(d, l * 0.25)), mul(p, -hw * 1.3));
  return [...bez(b, c1, c2, tip, n), ...bez(tip, c3, c4, b, n).slice(1, -1)];
}
/** A heart outline (unit ~ 1 wide), centred. */
function heartPoly(n = 24): V2[] {
  const out: V2[] = [];
  for (let i = 0; i < n * 2; i++) {
    const t = (i / (n * 2)) * Math.PI * 2;
    out.push([0.5 * Math.pow(Math.sin(t), 3), (13 * Math.cos(t) - 5 * Math.cos(2 * t) - 2 * Math.cos(3 * t) - Math.cos(4 * t)) / 32 + 0.05]);
  }
  return out;
}
function star(c: V2, R: number, rr: number, n: number, a0 = Math.PI / 2): V2[] {
  const out: V2[] = [];
  for (let i = 0; i < n * 2; i++) out.push(add(c, polar(i % 2 ? rr : R, a0 + (i * Math.PI) / n)));
  return out;
}
function leaf(b: V2, t: number, l: number, hw: number, lw: number, i: InkName, veinInk: InkName = "black", vein = true, fillInk: InkName | null = null, shadeA = 0.45): Prim[] {
  const poly = lobe(b, t, l, hw, 0.45, -0.2);
  const out: Prim[] = [];
  if (fillInk) out.push(fill([poly], fillInk, { shade: shade(polar(1, t), 0, l, 0.95, 0.55) }));
  // a shade along one half (the leaf's fold)
  const half = [b, ...bez(b, add(add(b, mul(polar(1, t), l * 0.25)), mul(perp(polar(1, t)), -hw * 1.3)), add(add(b, mul(polar(1, t), l * 0.7)), mul(perp(polar(1, t)), -hw)), add(b, mul(polar(1, t), l)), 8)];
  if (shadeA > 0) out.push(fill([half], fillInk ? "black" : "grey", { alpha: shadeA, shade: shade(perp(polar(1, t)), 0, -hw, 0.9, 0.0, fillInk ? 0 : 0.6) }));
  out.push(outline(poly, lw, i));
  if (vein) out.push({ k: "stroke", pts: qbez(b, add(add(b, mul(polar(1, t), l * 0.5)), mul(perp(polar(1, t)), hw * 0.15)), add(b, mul(polar(1, t), l * 0.88))), w: taper(13, lw * 0.6, 0.3, 0, 0.5), ink: veinInk });
  return out;
}
/** A rose head seen from above: an inner cup spiral and rings of petals; `mode` picks traditional (flat colour, skin
 *  highlights), shaded (black and grey whip) or japanese (bold outline, flat colour, black shading at the bases). */
function roseHead(c: Ctx, cx: V2, R: number, mode: "trad" | "shade" | "jp", petalInk: InkName, rings = 2): Prim[] {
  const r = c.r, out: Prim[] = [];
  const n0 = 5 + (r.f() < 0.5 ? 0 : 1), a0 = r.f() * Math.PI * 2;
  const lw = c.lw;
  const shadeInk: InkName = mode === "shade" ? "grey" : "black";
  const petal = (b: V2, t: number, l: number, hw: number) => lobe(b, t, l, hw, 0.62, 0.12);
  // outer rings first (they sit under the inner)
  for (let ring = rings; ring >= 1; ring--) {
    const n = n0 + (rings - ring);
    const rr = R * (0.18 + 0.32 * (ring - 1));
    for (let i = 0; i < n; i++) {
      const t = a0 + (i + ring * 0.5) * ((Math.PI * 2) / n) + (r.f() - 0.5) * 0.25;
      const b = add(cx, polar(rr, t));
      const l = R * (0.55 + 0.12 * ring) * (0.9 + r.f() * 0.2), hw = R * (0.38 + 0.06 * ring);
      const poly = petal(b, t, l, hw);
      out.push(fill([poly], "skin"));
      if (mode !== "shade") out.push(fill([poly], petalInk, { shade: shade(polar(1, t), rr, rr + l, 1, mode === "jp" ? 0.95 : 0.85) }));
      // the petal's base in shadow (where it tucks under the next ring)
      if (mode === "trad") {
        // traditional: a solid black wedge where the petal tucks under the next ring (a hard edge), then a pepper fade
        out.push(fill([poly], "black", { shade: shade(polar(1, t), rr + l * 0.16, rr + l * 0.16 + 1.2, 1, 0) }));
        out.push(fill([poly], "black", { shade: shade(polar(1, t), rr + l * 0.16, rr + l * 0.5, 0.9, 0, 0.85) }));
      } else out.push(fill([poly], shadeInk, { alpha: mode === "shade" ? 0.95 : 0.92, shade: shade(polar(1, t), rr - R * 0.05, rr + l * (mode === "shade" ? 0.75 : 0.45), 1, 0, mode === "shade" ? 0.55 : 0) }));
      if (mode === "trad" && r.f() < 0.55) {
        // the open skin of a highlight: a thin crescent along the petal's rolled lip, off to one side
        const tip = add(add(b, mul(polar(1, t), l * 0.74)), mul(perp(polar(1, t)), hw * (r.f() < 0.5 ? 0.35 : -0.35)));
        out.push(fill([ellipse(tip, hw * 0.28, l * 0.045, 16, t + Math.PI / 2 + (r.f() - 0.5) * 0.6)], "skin"));
      }
      out.push(outline(poly, lw));
    }
  }
  // the cup: a closed bud with a spiral of rolled petal edges
  const cup = ellipse(cx, R * 0.34, R * 0.3, 32, a0);
  out.push(fill([cup], "skin"));
  if (mode !== "shade") out.push(fill([cup], petalInk, { shade: shade([0, 1], -R * 0.3, R * 0.3, 1, 0.8) }));
  out.push(fill([cup], shadeInk, { alpha: 0.9, shade: shade([0.3, -1], -R * 0.1, R * 0.3, 0, 1, mode === "shade" ? 0.5 : 0) }));
  if (mode === "trad") out.push(fill([ellipse(add(cx, [R * 0.03, R * 0.02]), R * 0.13, R * 0.11, 20, a0)], "black"));   // the dark core
  const sp: V2[] = [];
  for (let i = 0; i <= 40; i++) { const t = a0 + i * 0.32, rr = R * 0.3 * (1 - i / 46); sp.push(add(cx, [rr * Math.cos(t) * 1.05, rr * Math.sin(t) * 0.92])); }
  out.push({ k: "stroke", pts: sp, w: taper(sp.length, lw * 0.85, 0.35, 0.05, 0.3), ink: "black" });
  out.push(outline(cup, lw));
  return out;
}

// ---------------------------------------------------------------- AMERICAN TRADITIONAL

function tradRose(c: Ctx): Prim[] {
  const out: Prim[] = [];
  const red = has(c, "red") ? "red" : ink(c, 1);
  const green = has(c, "green") ? "green" : has(c, "blue") ? "black" : ink(c, 2);
  const r = c.r;
  for (const k of [-1, 1]) if (r.f() < 0.85) out.push(...leaf([k * 30, -18], -Math.PI / 2 + k * (0.9 + r.f() * 0.4), 36, 11, c.lw, "black", "black", true, green, 0.5));
  out.push(...roseHead(c, [0, 0], 34, "trad", red));
  return out;
}
function tradDagger(c: Ctx): Prim[] {
  const out: Prim[] = [], lw = c.lw;
  const blade: V2[] = [[-6, 18], [6, 18], [5, -58], [0, -78], [-5, -58]];
  out.push(fill([blade], "skin"), fill([blade], "black", { alpha: 1, shade: shade([1, 0], 0, 1.2, 1, 0) }));
  out.push({ k: "stroke", pts: [[0, 16], [0, -72]], w: lw * 0.5, ink: "black" });
  out.push(outline(blade, lw));
  const guard: V2[] = [...bez([-22, 22], [-26, 30], [-18, 26], [-10, 22], 6), ...bez([10, 22], [18, 26], [26, 30], [22, 22], 6), ...bez([22, 22], [24, 14], [16, 16], [10, 18], 6), ...bez([-10, 18], [-16, 16], [-24, 14], [-22, 22], 6)];
  const gi = has(c, "yellow") ? "yellow" : ink(c, 1);
  out.push(fill([guard], "skin"), fill([guard], gi, { shade: shade([0, 1], 14, 30, 0.75, 1) }), outline(guard, lw));
  const grip: V2[] = [[-5, 22], [5, 22], [6, 50], [-6, 50]];
  const gr = has(c, "red") ? "red" : has(c, "brown") ? "brown" : "black";
  out.push(fill([grip], "skin"), fill([grip], gr), fill([grip], "black", { alpha: 0.7, shade: shade([1, 0], -6, 6, 0, 1) }));
  for (let y = 25; y < 49; y += 4) out.push({ k: "stroke", pts: [[-5.5, y], [5.5, y + 2.5]], w: lw * 0.55, ink: "black" });
  out.push(outline(grip, lw));
  const pom = circle([0, 56], 7, 24);
  out.push(fill([pom], "skin"), fill([pom], gi), fill([circle([-2, 58], 2.2, 12)], "skin"), outline(pom, lw));
  // a rose or a banner across the blade, sometimes; a drop of red at the tip, sometimes
  if (c.r.f() < 0.5 && has(c, "red")) { const d = [...bez([0, -79], [-4, -86], [-3, -92], [0, -92], 6), ...bez([0, -92], [3, -92], [4, -86], [0, -79], 6)]; out.push(fill([d], "red"), outline(d, lw * 0.8)); }
  if (c.r.f() < 0.55) out.push(...xf(roseHead(c, [0, 0], 34, "trad", has(c, "red") ? "red" : ink(c, 1), 1), { s: 0.55, t: [0, -10] }));
  return out;
}
function tradSwallow(c: Ctx): Prim[] {
  const out: Prim[] = [], lw = c.lw;
  const back: InkName = has(c, "blue") ? "blue" : "black", throat: InkName = has(c, "red") ? "red" : ink(c, 1), belly: InkName | null = has(c, "yellow") ? "yellow" : null;
  // side view, flying right: long swept wings from the shoulder, a deep forked tail
  const wing = (k: number): V2[] => {
    const root: V2 = [4, k * 4], tip: V2 = [-34, k * 62];
    const lead = bez(root, [10, k * 30], [-6, k * 54], tip, 14);
    // the trailing edge: four feather scallops back to the body
    const trail: V2[] = [];
    for (let f = 0; f < 4; f++) {
      const a = lerp2(tip, [-14, k * 6], f / 4), b2 = lerp2(tip, [-14, k * 6], (f + 1) / 4);
      trail.push(...qbez(a, add(lerp2(a, b2, 0.5), [-4, -k * 2]), b2, 5).slice(f ? 1 : 0));
    }
    return [...lead, ...trail.slice(1)];
  };
  const body: V2[] = [...bez([-26, 2], [-14, 13], [16, 14], [30, 6], 12), ...bez([30, 6], [36, 4], [40, 1], [44, 0], 4), ...bez([44, 0], [38, -3], [34, -6], [28, -7], 4), ...bez([28, -7], [10, -14], [-14, -9], [-26, 2], 12)];
  const tail: V2[] = [[-22, 4], ...bez([-26, 6], [-44, 10], [-58, 18], [-70, 26], 8), ...bez([-70, 26], [-56, 10], [-50, 4], [-44, 0], 6), ...bez([-44, 0], [-52, -6], [-58, -12], [-70, -22], 6), ...bez([-70, -22], [-54, -12], [-40, -6], [-22, -2], 8)];
  for (const k of [1, -1]) {
    const w = wing(k);
    out.push(fill([w], "skin"), fill([w], back, { shade: shade([0, k], 0, 60, 0.85, 1) }));
    out.push(fill([w], "black", { alpha: 0.85, shade: shade([1, 0], -30, 4, 0, 0.9) }));
    for (let f = 1; f < 4; f++) { const a = lerp2([-34, k * 62], [-14, k * 6], f / 4); out.push({ k: "stroke", pts: qbez(a, add(lerp2(a, [4, k * 6], 0.4), [0, k * 6]), lerp2(a, [4, k * 4], 0.7)), w: taper(13, lw * 0.75, 0.2, 0, 0.6), ink: "skin" }); }   // (a gap of open skin between feather tiers)
    out.push(outline(w, lw));
  }
  out.push(fill([tail], "skin"), fill([tail], back), fill([tail], "black", { alpha: 0.8, shade: shade([1, 0], -70, -30, 0, 0.9) }), outline(tail, lw));
  out.push(fill([body], "skin"), fill([body], back));
  const bellyP: V2[] = [...bez([-20, -2], [-4, -10], [18, -9], [30, -5], 10), ...bez([30, -5], [18, 1], [-4, 2], [-20, -2], 10)];
  out.push(fill([bellyP], "skin"));
  if (belly) out.push(fill([bellyP], belly, { alpha: 0.6 }));
  out.push(fill([ellipse([31, -2], 6, 4.2, 18, 0.2)], throat));
  out.push(outline(body, lw), fill([circle([33, 3.5], 1.9, 12)], "black"), fill([circle([33.5, 4], 0.6, 8)], "skin"));
  out.push({ k: "stroke", pts: [[-20, -2], ...bez([-20, -2], [-4, -10], [18, -9], [30, -5], 10)], w: lw * 0.5, ink: "black" });
  return out;
}
function tradAnchor(c: Ctx): Prim[] {
  const out: Prim[] = [], lw = c.lw;
  const shank: V2[] = [[-4, 44], [4, 44], [4, -40], [-4, -40]];
  const stock: V2[] = [[-24, 36], [24, 36], [24, 30], [-24, 30]];
  const ring = circle([0, 52], 8, 28), ringIn = circle([0, 52], 4.5, 20);
  const arm = (k: number): V2[] => { const o = bez([0, -40], [k * 22, -46], [k * 34, -34], [k * 38, -14], 12); return ribbon(o, taper(o.length, 7, 0.9, 0, 0)); };
  const fluke = (k: number): V2[] => [[k * 38, -2], [k * 46, -20], [k * 36, -16], [k * 30, -24]];
  const steel = "black";
  const parts = [ring, shank, stock, arm(-1), arm(1), fluke(-1), fluke(1)];
  for (const p of parts) out.push(fill([p], "skin"));
  // (solid black on the shadow side, a hard step to open skin on the lit side: traditional's whip-free shading)
  for (const p of parts) out.push(fill(p === ring ? [ring, ringIn] : [p], steel, { alpha: 1, shade: shade([1, 0], -2, 2.5, 1, 0) }));
  out.push(fill([ringIn], "skin"));
  for (const p of [...parts, ringIn]) out.push(outline(p, lw));
  // a rope wound down the shank (in the palette's second ink)
  const rope: V2[] = [];
  for (let i = 0; i <= 60; i++) { const y = 46 - i * 1.5, x = 9 * Math.sin(i * 0.38) * (1 - i / 90); rope.push([x + (i > 40 ? (i - 40) * 0.8 : 0), y]); }
  out.push({ k: "stroke", pts: rope, w: lw * 2.2, ink: "black" }, { k: "stroke", pts: rope, w: lw * 1.1, ink: has(c, "yellow") ? "yellow" : has(c, "red") ? "red" : "skin" });
  return out;
}
function banner(c: Ctx, w: number, y: number, word: string): Prim[] {
  const lw = c.lw, h = 14, out: Prim[] = [];
  const top = bez([-w / 2, y + h / 2], [-w / 4, y + h / 2 + 6], [w / 4, y + h / 2 - 6], [w / 2, y + h / 2], 16);
  const bot = bez([w / 2, y - h / 2], [w / 4, y - h / 2 - 6], [-w / 4, y - h / 2 + 6], [-w / 2, y - h / 2], 16);
  const body = [...top, ...bot];
  const tail = (k: number): V2[] => [[k * w / 2, y + h / 2 - 3], [k * (w / 2 + 16), y + h / 2 - 6], [k * (w / 2 + 9), y - 2], [k * (w / 2 + 16), y - h / 2 - 4], [k * w / 2, y - h / 2 - 1]];
  for (const k of [-1, 1]) out.push(fill([tail(k)], "skin"), fill([tail(k)], "black", { alpha: 0.5 }), outline(tail(k), lw));
  out.push(fill([body], "skin"), outline(body, lw));
  const s = scriptWord(word, { xh: h * 0.5, thin: 0.6, swell: Math.max(1.4, lw * 1.2), slant: 0.12, track: 0.02, ink: "black", jitter: 0 });
  const k = Math.min(1, (w * 0.8) / Math.max(1, s.width));
  out.push(...xf(s.prims, { s: k, t: [-s.width * k / 2, y - h * 0.22] }));
  return out;
}
function tradHeart(c: Ctx): Prim[] {
  const out: Prim[] = [], lw = c.lw;
  const h = heartPoly(80).map((p) => mul(p, 70) as V2);
  const red = has(c, "red") ? "red" : ink(c, 1);
  out.push(fill([h], "skin"), fill([h], red), fill([h], "black", { alpha: 0.8, shade: shade([0.4, -1], -10, 34, 0, 1) }));
  out.push(fill([ellipse([-14, 16], 8, 4.5, 16, 0.5)], "skin"));
  out.push(outline(h, lw));
  if (c.r.f() < 0.5) for (const k of [-1, 1]) out.push(...leaf([k * 32, 22], Math.PI / 2 - k * 0.9, 26, 8, lw, "black", "black", true, has(c, "green") ? "green" : "black", 0.5));
  const word = SCRIPT_WORDS[Math.floor(c.r.f() * SCRIPT_WORDS.length)]!;
  out.push(...banner(c, 86, -4, word));
  return out;
}

// ---------------------------------------------------------------- FINE LINE

function fineSprig(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [], lw = c.lw;
  const bend = (r.f() - 0.5) * 30;
  const stem = bez([0, -50], [bend, -20], [-bend * 0.6, 20], [bend * 0.3, 52], 30);
  out.push({ k: "stroke", pts: stem, w: lw, ink: ink(c, 0) });
  const n = 6 + Math.floor(r.f() * 5);
  for (let i = 1; i < n; i++) {
    const t = i / n, p = stem[Math.floor(t * (stem.length - 1))]!, q = stem[Math.min(stem.length - 1, Math.floor(t * (stem.length - 1)) + 1)]!;
    const d = Math.atan2(q[1] - p[1], q[0] - p[0]), side = i % 2 ? 1 : -1;
    const ang = d + side * (0.7 + r.f() * 0.3);
    const l = 8 + 8 * Math.sin(t * Math.PI) + r.f() * 5, wr = 0.2 + r.f() * 0.2, bulge = 0.35 + r.f() * 0.3;
    out.push(outline(lobe(p, ang, l, l * wr, bulge, -0.3 + r.f() * 0.25, 12), lw, ink(c, 0)));
    if (r.f() < 0.7) out.push({ k: "stroke", pts: [p, add(p, mul(polar(1, ang), l * 0.7))], w: lw * 0.8, ink: ink(c, 0) });
  }
  // a small bud or flower at the tip
  const tip = stem[stem.length - 1]!;
  const np = 5 + Math.floor(r.f() * 2), a0 = r.f() * 6.283;
  for (let i = 0; i < np; i++) { const a = a0 + (i / np) * 6.283; out.push(outline(lobe(add(tip, [0, 7]), a, 10 + r.f() * 2, 4.2, 0.6, 0.1, 12), lw, ink(c, 0))); }
  out.push({ k: "dots", pts: Array.from({ length: 5 }, (_, i): V2 => add(add(tip, [0, 7]), polar(1.6, i * 1.257))), r: lw * 0.9, ink: ink(c, 0) });
  return out;
}
function fineConstellation(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [], n = 6 + Math.floor(r.f() * 4);
  const pts: V2[] = [];
  let p: V2 = [-40, (r.f() - 0.5) * 20];
  for (let i = 0; i < n; i++) { pts.push(p); p = add(p, polar(10 + r.f() * 14, (r.f() - 0.5) * 1.6)); }
  out.push({ k: "stroke", pts, w: c.lw * 0.75, ink: ink(c, 0), alpha: 0.85 });
  if (n > 6) out.push({ k: "stroke", pts: [pts[2]!, add(pts[2]!, polar(14, 1.6 + r.f()))], w: c.lw * 0.75, ink: ink(c, 0), alpha: 0.85 });
  for (const q of pts) {
    const R = 1.6 + r.f() * 1.8;
    out.push(outline(star(q, R, R * 0.28, 4, 0), c.lw * 0.8, ink(c, 0)), { k: "dots", pts: [q], r: c.lw * 0.9, ink: ink(c, 0) });
  }
  for (let i = 0; i < 6; i++) out.push({ k: "dots", pts: [[(r.f() - 0.5) * 90, (r.f() - 0.5) * 40]], r: 0.25 + r.f() * 0.2, ink: ink(c, 0) });
  return out;
}
function fineMoonPhases(c: Ctx): Prim[] {
  const out: Prim[] = [], n = 5, R = 7;
  for (let i = 0; i < n; i++) {
    const x = (i - (n - 1) / 2) * R * 2.8, ph = i / (n - 1);
    const disc = circle([x, 0], R, 40);
    out.push(outline(disc, c.lw, "black"));
    // (the dark share in needle dots, the way a fine-line artist shades a moon; black ages better than red here)
    if (i === 2) { out.push(fill([disc], "black", { shade: shade([1, 1], -R * 1.5 + x, R * 1.5 + x, 0.75, 0.35, 0.95) })); continue; }
    // the lit share as a filled crescent
    const k = Math.cos(ph * Math.PI) * R;
    const cres: V2[] = [...circle([x, 0], R, 20, -Math.PI / 2, Math.PI / 2).map((p): V2 => [i < 2 ? 2 * x - p[0] : p[0], p[1]]), ...circle([x, 0], 1, 20, Math.PI / 2, -Math.PI / 2).map((p): V2 => [x + (p[0] - x) * Math.abs(k) * (i < 2 ? -1 : 1), p[1] * R])];
    out.push(fill([cres], "black", { shade: shade([i < 2 ? 1 : -1, 0], -R + (i < 2 ? x : -x), R + (i < 2 ? x : -x), 0.85, 0.5, 0.9) }));
  }
  return out;
}
function fineLineWave(c: Ctx): Prim[] {
  // one great wave: a crest that rises and curls over into a spiral, inner lines following its face, a small sun
  const r = c.r, out: Prim[] = [], lw = c.lw;
  const crest = spline([[-46, -10], [-26, -8], [-8, 0], [8, 16], [22, 26], [32, 22], [34, 12], [28, 8], [23, 12], [25, 16]], 10);
  out.push({ k: "stroke", pts: crest, w: lw, ink: ink(c, 0) });
  for (let k = 1; k <= 3; k++) { const f = spline([[-46 + k * 8, -10 - k * 3.5], [-24 + k * 5, -9 - k * 3], [-6 + k * 4, -2 - k * 3], [8 + k * 2, 10 - k * 4], [18, 18 - k * 5]], 8); out.push({ k: "stroke", pts: f, w: taper(f.length, lw, 0.3, 0, 0.5), ink: ink(c, 0) }); }
  out.push({ k: "stroke", pts: [[-48, -24], [48, -24]], w: lw, ink: ink(c, 0) });
  out.push(outline(circle([-24 + r.f() * 8, 22], 6, 32), lw, ink(c, 0)));
  return out;
}
function fineLineFlower(c: Ctx): Prim[] {
  const r = c.r;
  // one continuous line: up the stem, a leaf loop, then five petal loops round the head and back down into the stem
  const head: V2 = [0, 18], n = 5, pts: V2[] = [[0, -50], [1.5, -32], [-10, -22], [-14, -12], [-4, -16], [0, -4], [0, 8]];
  for (let i = 0; i < n; i++) {
    const t = -Math.PI / 2 + ((i + 0.5) / n) * Math.PI * 2 + (r.f() - 0.5) * 0.2, L = 13 + r.f() * 2;
    pts.push(add(head, polar(L * 0.55, t - 0.42)), add(head, polar(L, t)), add(head, polar(L * 0.55, t + 0.42)), add(head, polar(2.5, t + 0.63)));
  }
  pts.push(add(head, [0, -2]));
  return [{ k: "stroke", pts: spline(pts, 8), w: c.lw, ink: ink(c, 0) }, { k: "dots", pts: [head], r: c.lw * 1.6, ink: ink(c, 0) }];
}

// ---------------------------------------------------------------- SCRIPT

function scriptMotif(c: Ctx): Prim[] {
  const r = c.r, m = c.spec.motif;
  const words = m === "pair" ? [...SCRIPT_PAIRS[Math.floor(r.f() * SCRIPT_PAIRS.length)]!].join(" ") : SCRIPT_WORDS[Math.floor(r.f() * SCRIPT_WORDS.length)]!;
  const o = { xh: 6, thin: Math.max(0.3, c.lw * 0.65), swell: c.lw * 2.8, slant: 0.18 + r.f() * 0.12, track: 0.04, ink: ink(c, 0), jitter: 0.05 };
  const s = scriptWord(words, o, r);
  const out = xf(s.prims, { t: [-s.width / 2, 0] });
  if (m === "underline") {
    const u = bez([-s.width * 0.45, -3], [-s.width * 0.1, -6], [s.width * 0.2, -1], [s.width * 0.5, -4], 20);
    out.push({ k: "stroke", pts: u, w: taper(u.length, o.swell * 0.6, 0.2, 0.1, 0.5), ink: o.ink });
  }
  return out;
}

// ---------------------------------------------------------------- BLACKWORK

function blackMandala(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [], lw = c.lw;
  const n = [8, 10, 12, 16][Math.floor(r.f() * 4)]!;
  out.push(fill([circle([0, 0], 50, 96)], "black"));
  // negative space: rings of petals cut back to skin with solid black left between
  const ringR = [44, 32, 20];
  for (let k = 0; k < ringR.length; k++) {
    const R = ringR[k]!, m = k === 0 ? n : k === 1 ? n : n / 2;
    for (let i = 0; i < m; i++) {
      const t = (i + (k % 2) * 0.5) * ((Math.PI * 2) / m);
      const p = lobe(polar(R - 10, t), t, k === 0 ? 14 : 11, k === 0 ? 4.6 : 3.8, 0.55, 0.1, 10);
      out.push(fill([p], "skin"));
      out.push(fill([lobe(polar(R - 8, t), t, (k === 0 ? 14 : 11) * 0.65, (k === 0 ? 4.6 : 3.8) * 0.45, 0.55, 0.1, 8)], "black"));
    }
  }
  out.push(fill([circle([0, 0], 8, 40)], "skin"), fill([star([0, 0], 7, 3, n / 2)], "black"));
  // a beaded rim of dots outside
  const dots: V2[] = []; const rad: number[] = [];
  for (let i = 0; i < n * 3; i++) { dots.push(polar(55, (i / (n * 3)) * Math.PI * 2)); rad.push(i % 3 === 0 ? 1.5 : 0.8); }
  out.push({ k: "dots", pts: dots, r: rad, ink: "black" });
  for (let i = 0; i < n; i++) out.push(outline(lobe(polar(50, (i + 0.5) * ((Math.PI * 2) / n)), (i + 0.5) * ((Math.PI * 2) / n), 9, 3.5, 0.5, 0, 8), lw, "black"));
  return out;
}
/** A band round the limb: width = the circumference (the units tile exactly round it), height h. */
function blackBand(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [], W = c.w, H = c.h;
  const unit = H * (0.9 + r.f() * 0.5), n = Math.max(3, Math.round(W / unit)), u = W / n;
  out.push(fill([[[-W / 2, H / 2], [W / 2, H / 2], [W / 2, H / 2 - H * 0.12], [-W / 2, H / 2 - H * 0.12]]], "black"));
  out.push(fill([[[-W / 2, -H / 2], [W / 2, -H / 2], [W / 2, -H / 2 + H * 0.12], [-W / 2, -H / 2 + H * 0.12]]], "black"));
  const kind = Math.floor(r.f() * 3);
  for (let i = 0; i < n; i++) {
    const x = -W / 2 + (i + 0.5) * u;
    if (kind === 0) { // diamonds with a negative core
      const d: V2[] = [[x, H * 0.34], [x + u * 0.45, 0], [x, -H * 0.34], [x - u * 0.45, 0]];
      out.push(fill([d], "black"), fill([[[x, H * 0.12], [x + u * 0.16, 0], [x, -H * 0.12], [x - u * 0.16, 0]]], "skin"));
    } else if (kind === 1) { // alternating triangles (teeth)
      out.push(fill([[[x - u / 2, H * 0.38], [x + u / 2, H * 0.38], [x, 0.02 * H]]], "black"), fill([[[x, -0.02 * H], [x + u / 2, -H * 0.38], [x - u / 2, -H * 0.38]]], "black"));
    } else { // circles and dots
      out.push(fill([circle([x, 0], Math.min(u, H) * 0.3, 28)], "black"), fill([circle([x, 0], Math.min(u, H) * 0.12, 16)], "skin"), { k: "dots", pts: [[x + u / 2, 0]], r: Math.min(u, H) * 0.06, ink: "black" });
    }
  }
  return out;
}
function blackMoon(c: Ctx): Prim[] {
  const out: Prim[] = [];
  const outer = circle([0, 0], 40, 96), inner = circle([15, 9], 34, 96);
  // solid along the outer rim, stippled away toward the inner edge (dotwork fade), a fine negative line inside
  out.push(fill([outer, inner], "black", { shade: shade([0.86, 0.5], -40, -4, 1, 0.3, 0.6) }));
  out.push(fill([outer, inner], "black", { alpha: 1, shade: shade([0.86, 0.5], -40, -18, 1, 0.0) }));
  out.push({ k: "stroke", pts: circle([0, 0], 36.5, 60, 2.15, 4.55), w: c.lw * 0.7, ink: "skin" });
  for (let i = 0; i < 3; i++) { const p: V2 = [26 + c.r.f() * 14, -26 + i * 22]; out.push(fill([star(p, 4.5 + c.r.f() * 2.5, 1.1, 4, 0)], "black")); }
  out.push({ k: "dots", pts: Array.from({ length: 7 }, (): V2 => [18 + c.r.f() * 30, -38 + c.r.f() * 76]), r: 0.7, ink: "black" });
  return out;
}
function blackMountains(c: Ctx): Prim[] {
  // three ranges: the far one stippled grey, the middle solid with carved snow, the near one solid; a sun of solid black
  // with negative rays, all inside a circle frame line
  const r = c.r, out: Prim[] = [];
  const range = (y0: number, hMax: number, step: number): V2[] => { const p: V2[] = [[-46, y0]]; let x = -46; while (x < 46) { x += step * (0.7 + r.f() * 0.6); const xc = Math.min(46, x), env = Math.cos((xc / 46) * Math.PI / 2); p.push([xc, y0 + hMax * env * (0.45 + r.f() * 0.55)]); } p.push([46, y0]); return p; };
  out.push(fill([circle([12 - r.f() * 24, 22], 11, 48)], "black"));
  for (let i = 0; i < 12; i++) { const a = (i / 12) * Math.PI * 2; out.push({ k: "stroke", pts: [polar(13, a), polar(17, a)].map((p): V2 => add(p, [0, 22])), w: c.lw * 0.8, ink: "black" }); }
  const far = range(-6, 34, 14);
  out.push(fill([[...far, [46, -30], [-46, -30]]], "black", { alpha: 1, shade: shade([0, 1], -30, 30, 0.9, 0.25, 0.75) }));
  const mid = range(-16, 36, 18);
  out.push(fill([[...mid, [46, -30], [-46, -30]]], "black"));
  // snow caps: a notch of skin under each tall peak, cut from the solid
  for (let i = 1; i < mid.length - 1; i++) if (mid[i]![1] > 4) { const pk = mid[i]!, l = mid[i - 1]!, rr = mid[i + 1]!, k = 0.28; const a = lerp2(pk, l, k), b = lerp2(pk, rr, k); out.push(fill([[add(pk, [0, -1.2]), add(a, [0, -0.8]), lerp2(a, b, 0.3), add(lerp2(a, b, 0.5), [0, -3]), lerp2(a, b, 0.7), add(b, [0, -0.8])]], "skin")); }
  const near = range(-26, 14, 10);
  out.push(fill([[...near, [46, -30], [-46, -30]]], "black"), fill([[[-46, -27], [46, -27], [46, -28.5], [-46, -28.5]]], "skin"));
  out.push(outline(circle([0, 0], 50, 96), c.lw, "black"));
  return out;
}
function blackFiligree(c: Ctx): Prim[] {
  // mirrored scrolls: each side a tapered C-scroll ending in a spiral, a smaller counter-scroll below, leaves on the
  // stems; a pointed finial on the axis
  const r = c.r, out: Prim[] = [];
  const spiral = (o: V2, k: number, R: number, a0: number, turns: number): V2[] => { const p: V2[] = []; for (let i = 0; i <= 40; i++) { const t = i / 40, a = a0 + k * t * turns * Math.PI * 2, rr = R * (1 - 0.82 * t); p.push(add(o, polar(rr, a))); } return p; };
  const A = 0.9 + r.f() * 0.3;
  for (const k of [-1, 1]) {
    const s1 = [...bez([0, -44], [k * 6, -30], [k * 30, -26], [k * 32, -4], 18), ...spiral([k * 22, -4], -k, 10, k > 0 ? 0 : Math.PI, A).slice(1)];
    out.push(fill([ribbon(s1, taper(s1.length, 4.6, 0.12, 0.05, 0.55))], "black"));
    const s2 = [...bez([0, -8], [k * 4, 8], [k * 20, 16], [k * 24, 30], 14), ...spiral([k * 17, 30], k, 7, k > 0 ? 0 : Math.PI, A * 0.9).slice(1)];
    out.push(fill([ribbon(s2, taper(s2.length, 3.6, 0.12, 0.05, 0.55))], "black"));
    for (const [t, sz] of [[0.35, 7], [0.6, 6]] as const) { const p = s1[Math.floor(t * 18)]!; out.push(fill([lobe(p, k > 0 ? -0.2 : Math.PI + 0.2, sz, sz * 0.32, 0.55, -0.1, 8)], "black")); }
    out.push({ k: "dots", pts: [[k * 34, 14], [k * 30, 20], [k * 8, 40]], r: [1.1, 0.8, 1.0], ink: "black" });
  }
  out.push(fill([[[0, 52], [4.5, 36], [2, 10], [0, -50], [-2, 10], [-4.5, 36]]], "black"), fill([[[0, 44], [1.6, 36], [0, 22], [-1.6, 36]]], "skin"));
  out.push(fill([circle([0, -50], 3.2, 20)], "black"));
  return out;
}
// ---------------------------------------------------------------- TRIBAL (Polynesian-inspired geometry; neo-tribal blades)

function tribalBand(c: Ctx): Prim[] {
  // a band of solid black (about two thirds black) carved with negative space, as tribal work is: spearhead teeth cut
  // in from both edges (staggered half a unit), a flowing cut along the middle, and an eye of skin in each unit; the
  // armband variant carves interlocking crescents instead of teeth
  const r = c.r, out: Prim[] = [], W = c.w, H = c.h;
  const n = Math.max(5, Math.round(W / (H * (0.62 + r.f() * 0.25)))), u = W / n, rim = H * 0.09;
  out.push(fill([[[-W / 2, H / 2], [W / 2, H / 2], [W / 2, -H / 2], [-W / 2, -H / 2]]], "black"));
  const arm = c.spec.motif === "armband";
  for (let i = 0; i < n; i++) {
    const x = -W / 2 + i * u, dt = (r.f() - 0.5) * H * 0.14, dw = (r.f() - 0.5) * u * 0.14, db = (r.f() - 0.5) * H * 0.14;
    if (!arm) {
      const top: V2[] = [[x + u * 0.12 - dw, H / 2 - rim], ...qbez([x + u * 0.12 - dw, H / 2 - rim], [x + u * 0.42, H * 0.22], [x + u * 0.5, H * 0.04 + dt], 8).slice(1), ...qbez([x + u * 0.5, H * 0.04 + dt], [x + u * 0.58, H * 0.22], [x + u * 0.88 + dw, H / 2 - rim], 8).slice(1)];
      out.push(fill([top], "skin"), fill([ellipse([x + u * 0.5, -H * 0.24], u * (0.06 + r.f() * 0.05), H * 0.07, 14)], "skin"));
      if (i < n - 1) {
        // the bottom teeth sit between the top ones (staggered half a unit), so the black between them zigzags
        const xb = x + u / 2;
        const bot: V2[] = [[xb + u * 0.12, -H / 2 + rim], ...qbez([xb + u * 0.12, -H / 2 + rim], [xb + u * 0.42, -H * 0.22], [xb + u * 0.5, -H * 0.04 + db], 8).slice(1), ...qbez([xb + u * 0.5, -H * 0.04 + db], [xb + u * 0.58, -H * 0.22], [xb + u * 0.88, -H / 2 + rim], 8).slice(1)];
        out.push(fill([bot], "skin"), fill([ellipse([xb + u * 0.5, H * 0.24], u * 0.09, H * 0.07, 14)], "skin"));
      }
    } else {
      // a crescent cut sweeping from the top rim down through the middle, its tail curling back up
      const s0 = bez([x + u * 0.1, H / 2 - rim * 1.2], [x + u * 0.6, H * 0.35], [x + u * 0.95, -H * 0.05], [x + u * 0.55, -H * 0.3], 18);
      out.push(fill([ribbon(s0, taper(s0.length, H * 0.13, 0.05, 0.1, 0.6))], "skin"));
      const s1 = bez([x + u * 0.9, -H / 2 + rim * 1.2], [x + u * 0.4, -H * 0.35], [x + u * 0.05, H * 0.05], [x + u * 0.45, H * 0.3], 18);
      out.push(fill([ribbon(s1, taper(s1.length, H * 0.09, 0.05, 0.1, 0.6))], "skin"));
    }
  }
  if (!arm) {
    // the middle cut: a thin wave of skin the length of the band
    const mid: V2[] = []; for (let i = 0; i <= n * 12; i++) { const x = -W / 2 + (i / (n * 12)) * W; mid.push([x, H * 0.035 * Math.sin((x / u) * Math.PI * 2)]); }
    out.push(fill([ribbon(mid, mid.map(() => H * 0.045))], "skin"));
  }
  return out;
}
function tribalBlades(c: Ctx): Prim[] {
  // neo-tribal: a central spear and pairs of sweeping blades, exactly mirrored, each a crescent mass with a sharp tip
  // and a thin carved line of skin along its inner curve
  const r = c.r, out: Prim[] = [];
  const n = 3 + Math.floor(r.f() * 2);
  const blades = Array.from({ length: n }, (_, i) => ({ y: 34 - i * (78 / n), L: 50 - i * 7 + r.f() * 8, up: 0.12 + r.f() * 0.25 - i * 0.12, w: 12 - i * 1.6 + r.f() * 2, curl: 0.9 + r.f() * 0.5 }));
  for (const k of [-1, 1]) for (const b of blades) {
    const p0: V2 = [k * 3, b.y], dir: V2 = norm([k, b.up]);
    const p3 = add(p0, add(mul(dir, b.L), [0, b.L * b.curl * 0.5]));
    const s = bez(p0, add(p0, mul(dir, b.L * 0.45)), add(p3, [-k * b.L * 0.25, -b.L * 0.15]), p3, 28);
    out.push(fill([ribbon(s, taper(s.length, b.w * 1.25, 0.0, 0.05, 0.6))], "black"));
    // the negative space: a lens of open skin carved along the blade's inner curve
    const cut = s.slice(Math.floor(s.length * 0.18), Math.floor(s.length * 0.68)).map((p, j, a) => { const q = a[Math.min(a.length - 1, j + 1)]!, pp = a[Math.max(0, j - 1)]!; return add(p, mul(norm(perp(sub(q, pp))), -k * b.w * 0.08)); });
    out.push(fill([ribbon(cut, taper(cut.length, b.w * 0.32, 0.0, 0.45, 0.45))], "skin"));
  }
  const spine = bez([0, 58], [-3, 25], [3, -25], [0, -62], 40);
  out.push(fill([ribbon(spine, taper(spine.length, 12, 0.0, 0.3, 0.5))], "black"));
  out.push({ k: "stroke", pts: spine.slice(8, 32), w: taper(24, 1.2, 0.1, 0.3, 0.3), ink: "skin" });
  return out;
}
// ---------------------------------------------------------------- GEOMETRIC / DOTWORK

function stippleCircle(c: Ctx, R0: number, R1: number, dens0: number, dens1: number, out: Prim[]) {
  const pts: V2[] = [], rs: number[] = [];
  for (let ring = R0; ring < R1; ring += 1.1) {
    const t = (ring - R0) / Math.max(1e-6, R1 - R0), dens = dens0 + (dens1 - dens0) * t;
    const n = Math.floor(2 * Math.PI * ring * dens);
    for (let i = 0; i < n; i++) { const a = (i / n) * Math.PI * 2 + c.r.f() * 0.2; pts.push(polar(ring + (c.r.f() - 0.5) * 0.6, a)); rs.push(0.32 + c.r.f() * 0.12); }
  }
  if (pts.length) out.push({ k: "dots", pts, r: rs, ink: "black" });
}
function geoNested(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [], lw = c.lw;
  const tri = (R: number, a: number): V2[] => [0, 1, 2].map((i) => polar(R, a + (i * Math.PI * 2) / 3));
  const hex = (R: number, a: number): V2[] => [0, 1, 2, 3, 4, 5].map((i) => polar(R, a + (i * Math.PI) / 3));
  out.push(outline(circle([0, 0], 48, 120), lw), outline(hex(46, Math.PI / 6), lw));
  out.push(outline(tri(46, Math.PI / 2), lw), outline(tri(46, -Math.PI / 2), lw));
  out.push(outline(circle([0, 0], 23, 80), lw));
  out.push(fill([circle([0, 0], 10, 40)], "black"));
  if (has(c, "grey") || r.f() < 0.6) {
    // dotwork gradient in the six star points
    for (let i = 0; i < 6; i++) {
      const a = Math.PI / 2 + (i * Math.PI) / 3, p0 = polar(46, a), p1 = polar(23, a - Math.PI / 6), p2 = polar(23, a + Math.PI / 6);
      out.push(fill([[p0, polar(26.5, a - 0.52), polar(26.5, a + 0.52)]], "black", { shade: shade(polar(1, a), 24, 46, 0.95, 0.1, 0.9) }));
      void p1; void p2;
    }
  }
  // an even dot ring: two rows, the dots shrinking outward
  for (const [R2, rr, n] of [[52, 1.1, 72], [56.5, 0.7, 84]] as const) out.push({ k: "dots", pts: Array.from({ length: n }, (_, i): V2 => polar(R2, (i / n) * 6.283 + (R2 > 54 ? Math.PI / n : 0))), r: rr, ink: "black" });
  return out;
}
function geoDotMandala(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [], n = 12 + 4 * Math.floor(r.f() * 3);
  for (let k = 0; k < 7; k++) {
    const R = 8 + k * 7, m = n * (1 + Math.floor(k / 3));
    const pts: V2[] = [], rs: number[] = [];
    for (let i = 0; i < m; i++) { pts.push(polar(R, (i + (k % 2) * 0.5) * ((Math.PI * 2) / m))); rs.push(0.6 + 1.6 * Math.sin((k / 6) * Math.PI) * (i % 2 ? 0.6 : 1)); }
    out.push({ k: "dots", pts, r: rs, ink: "black" });
  }
  for (let i = 0; i < n; i++) out.push(outline(lobe([0, 0], (i * Math.PI * 2) / n, 30, 4, 0.5, 0, 10), c.lw, "black"));
  stippleCircle(c, 0, 6, 1.4, 1.0, out);
  return out;
}
function geoPolyhedron(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [], lw = c.lw;
  // an icosahedron's wireframe in a seeded orientation, projected (back edges dotted)
  const p = (1 + Math.sqrt(5)) / 2;
  const V: [number, number, number][] = [[-1, p, 0], [1, p, 0], [-1, -p, 0], [1, -p, 0], [0, -1, p], [0, 1, p], [0, -1, -p], [0, 1, -p], [p, 0, -1], [p, 0, 1], [-p, 0, -1], [-p, 0, 1]];
  const ax = r.f() * Math.PI, ay = r.f() * Math.PI;
  const P = V.map(([x, y, z]) => { const y1 = y * Math.cos(ax) - z * Math.sin(ax), z1 = y * Math.sin(ax) + z * Math.cos(ax); const x2 = x * Math.cos(ay) + z1 * Math.sin(ay), z2 = -x * Math.sin(ay) + z1 * Math.cos(ay); return [x2 * 24, y1 * 24, z2] as const; });
  for (let i = 0; i < 12; i++) for (let j = i + 1; j < 12; j++) {
    const d = Math.hypot(V[i]![0] - V[j]![0], V[i]![1] - V[j]![1], V[i]![2] - V[j]![2]);
    if (Math.abs(d - 2) > 1e-6) continue;
    const a: V2 = [P[i]![0], P[i]![1]], b: V2 = [P[j]![0], P[j]![1]], back = P[i]![2] + P[j]![2] < 0;
    if (!back) out.push({ k: "stroke", pts: [a, b], w: lw, ink: "black" });
    else { const pts: V2[] = []; for (let t = 0; t <= 1.0001; t += 0.06) pts.push(lerp2(a, b, t)); out.push({ k: "dots", pts, r: lw * 0.55, ink: "black" }); }
  }
  out.push(outline(circle([0, 0], 52, 120), lw * 0.8));
  // an even dot ring, the dots shrinking outward (never a scatter)
  for (const [R2, rr, n] of [[52.5, 1.0, 80], [56.5, 0.65, 92], [60, 0.4, 104]] as const) out.push({ k: "dots", pts: Array.from({ length: n }, (_, i): V2 => polar(R2, (i / n) * 6.283)), r: rr, ink: "black" });
  return out;
}
function geoLattice(c: Ctx): Prim[] {
  const out: Prim[] = [], lw = c.lw;
  const R = 9;
  for (let q = -3; q <= 3; q++) for (let s = -3; s <= 3; s++) {
    const x = (q + s / 2) * R * Math.sqrt(3), y = s * R * 1.5;
    if (Math.hypot(x, y) > 45) continue;
    const hx = [0, 1, 2, 3, 4, 5].map((i) => add([x, y], polar(R, Math.PI / 6 + (i * Math.PI) / 3)));
    out.push(outline(hx, lw));
    // one dotwork gradient across the whole lattice (dense at the bottom, open at the top), not per-cell noise
    out.push(fill([hx.map((p) => add([x, y], mul(sub(p, [x, y]), 0.8)))], "black", { shade: shade([0, 1], -45, 45, 0.95, 0.0, 0.9) }));
  }
  return out;
}

// ---------------------------------------------------------------- FLORAL / BOTANICAL

function floralRose(c: Ctx): Prim[] {
  const out: Prim[] = [];
  const col = c.inks.find((i) => i === "deep-red" || i === "pink") ?? null;
  for (const k of [-1, 1]) out.push(...leaf([k * 28, -22], -Math.PI / 2 + k * (0.8 + c.r.f() * 0.5), 34, 10, c.lw, "black", "black", true, null, 0.6));
  const stem = bez([0, -30], [4, -50], [-6, -70], [2, -90], 16);
  out.push({ k: "stroke", pts: stem, w: c.lw * 1.2, ink: "black" });
  out.push(...roseHead(c, [0, 0], 32, col ? "trad" : "shade", col ?? "grey", 2).filter((p) => !(p.k === "fill" && p.ink === "skin" && p.polys[0]!.length < 20)));
  return out;
}
/** A peony: many broad petals with ruffled (scalloped) lips in three tiers, the front tier cupped toward the viewer, so it
 *  never reads as the rose's spiral. Shaded dark at each petal's base. */
function peonyHead(c: Ctx, cx: V2, R: number, col: InkName | null): Prim[] {
  const r = c.r, out: Prim[] = [], lw = c.lw;
  const petal = (b: V2, t: number, Rp: number, half: number, sc: number): V2[] => {
    const tipL = add(b, polar(Rp * 0.92, t + half)), tipR = add(b, polar(Rp * 0.92, t - half)), poly: V2[] = [b];
    poly.push(...qbez(b, add(b, polar(Rp * 0.55, t + half * 1.5)), tipL, 8).slice(1));
    for (let i = 1; i < 24; i++) { const s = i / 24, a = t + half - 2 * half * s; poly.push(add(b, polar(Rp * (0.9 + 0.1 * Math.abs(Math.sin(s * Math.PI * sc)) + (r.f() - 0.5) * 0.012), a))); }
    poly.push(...qbez(tipR, add(b, polar(Rp * 0.55, t - half * 1.5)), b, 8).slice(0, -1));
    return poly;
  };
  const draw = (poly: V2[], b: V2, t: number, Rp: number) => {
    out.push(fill([poly], "skin"));
    if (col) out.push(fill([poly], col, { shade: shade(polar(1, t), dot(b, polar(1, t)), dot(b, polar(1, t)) + Rp, 1, 0.55) }));
    out.push(fill([poly], "black", { alpha: 1, shade: shade(polar(1, t), dot(b, polar(1, t)), dot(b, polar(1, t)) + Rp * 0.45, 0.85, 0, 0.45) }));
    out.push(outline(poly, lw));
    out.push({ k: "stroke", pts: qbez(add(b, polar(Rp * 0.35, t)), add(b, polar(Rp * 0.55, t + 0.08)), add(b, polar(Rp * 0.72, t - 0.04)), 6), w: lw * 0.45, ink: "black", alpha: 0.7 });
  };
  const ctr = add(cx, [0, -R * 0.05]);
  const a0 = r.f() * 0.5;
  for (let i = 0; i < 8; i++) { const t = a0 + (i / 8) * Math.PI * 2 + (r.f() - 0.5) * 0.15, Rp = R * (0.84 + r.f() * 0.2); draw(petal(ctr, t, Rp, 0.42, 2), ctr, t, Rp); }
  for (let i = 0; i < 6; i++) { const t = a0 + 0.3 + (i / 6) * Math.PI * 2, Rp = R * (0.64 + r.f() * 0.12); draw(petal(ctr, t, Rp, 0.5, 2), ctr, t, Rp); }
  // the cupped front: three petals rising from below the centre and folding up and outward
  const fb = add(cx, [0, -R * 0.32]);
  for (const t of [Math.PI / 2 - 0.75, Math.PI / 2 + 0.75, Math.PI / 2]) draw(petal(fb, t, R * 0.62, 0.4, 1.5), fb, t, R * 0.62);
  out.push({ k: "dots", pts: Array.from({ length: 6 }, (_, i): V2 => add(ctr, polar(R * 0.08, (i / 6) * 6.283))), r: lw * 0.6, ink: "black" });
  return out;
}
function floralPeony(c: Ctx): Prim[] {
  const out: Prim[] = [], lw = c.lw;
  const col = c.inks.find((i) => i === "pink" || i === "deep-red") ?? null;
  for (const k of [-1, 1]) out.push(...leaf([k * 36, -30], -Math.PI / 2 + k * 1.15, 34, 12, lw, "black", "black", true, has(c, "green") && col ? "green" : null, 0.55));
  out.push(...peonyHead(c, [0, 2], 42, col));
  return out;
}
function floralLeaves(c: Ctx): Prim[] {
  const r = c.r, out: Prim[] = [];
  const stem = bez([-6, -55], [10, -20], [-12, 20], [4, 55], 30);
  out.push({ k: "stroke", pts: stem, w: c.lw, ink: "black" });
  const n = 7 + Math.floor(r.f() * 4), fillInk = has(c, "green") ? "green" : null;
  for (let i = 0; i < n; i++) {
    const t = 0.08 + (i / n) * 0.9, p = stem[Math.floor(t * (stem.length - 1))]!, side = i % 2 ? 1 : -1;
    out.push(...leaf(p, Math.PI / 2 + side * (0.75 + r.f() * 0.35), 15 + 8 * Math.sin(t * Math.PI), 5, c.lw * 0.8, "black", "black", true, fillInk, 0.45));
  }
  return out;
}
function floralVine(c: Ctx): Prim[] {
  // one long S of stem with tendrils, leaves alternating along it, and two blossoms set off the stem on short stalks
  const r = c.r, out: Prim[] = [], lw = c.lw;
  const amp = 14 + r.f() * 6;
  const vine = bez([-58, -amp * 0.4], [-25, amp * 1.6], [25, -amp * 1.6], [58, amp * 0.4], 60);
  out.push({ k: "stroke", pts: vine, w: taper(vine.length, lw * 1.1, 0.4, 0.1, 0.3), ink: "black" });
  const col = c.inks.find((i) => i === "pink" || i === "deep-red") ?? null, green = has(c, "green") ? "green" : null;
  const dirAt = (i: number) => { const p = vine[Math.max(0, i - 1)]!, q = vine[Math.min(vine.length - 1, i + 1)]!; return Math.atan2(q[1] - p[1], q[0] - p[0]); };
  for (let i = 4, side = 1; i < vine.length - 3; i += 6, side = -side) {
    if (Math.abs(i - 18) < 4 || Math.abs(i - 42) < 4) continue;
    out.push(...leaf(vine[i]!, dirAt(i) + side * (0.7 + r.f() * 0.3), 11 + r.f() * 4, 4, lw * 0.8, "black", "black", true, green, 0.4));
  }
  for (const [i, k] of [[12, 1], [50, -1]] as const) { const p = vine[i]!, a = dirAt(i) + k * 1.3; const t = spline([p, add(p, polar(6, a)), add(p, add(polar(9, a), polar(3, a + k * 1.6))), add(p, add(polar(7, a), polar(4, a + k * 2.4)))], 6); out.push({ k: "stroke", pts: t, w: taper(t.length, lw * 0.6, 0.2, 0, 0.8), ink: "black" }); }
  for (const [i, k, s] of [[18, 1, 0.42], [42, -1, 0.36]] as const) {
    const p = vine[i]!, a = dirAt(i) + k * Math.PI / 2, head = add(p, polar(8, a));
    out.push({ k: "stroke", pts: [p, head], w: lw * 0.9, ink: "black" });
    out.push(...xf(roseHead(c, [0, 0], 30, col ? "trad" : "shade", col ?? "grey", 2), { s, t: head }));
  }
  return out;
}

// ---------------------------------------------------------------- JAPANESE-STYLE LARGE PIECES

/** The black background with wind bars cut into it as tapered skin-coloured streaks (a large piece's ground). */
function windGround(c: Ctx, W: number, H: number, out: Prim[]) {
  // the ground is a soft-cornered blob with a wandering edge, never a box: a superellipse whose radius breathes
  const ph = c.r.f() * 6.283, ph2 = c.r.f() * 6.283, blob: V2[] = [];
  for (let i = 0; i < 96; i++) {
    const a = (i / 96) * Math.PI * 2, ca = Math.cos(a), sa = Math.sin(a), e = 2 / 3.2;
    const k = 1 + 0.06 * Math.sin(3 * a + ph) + 0.035 * Math.sin(7 * a + ph2);
    blob.push([Math.sign(ca) * Math.abs(ca) ** e * (W / 2 + 2) * k, Math.sign(sa) * Math.abs(sa) ** e * (H / 2 + 2) * k]);
  }
  out.push(fill([blob], "black", { alpha: 0.96, shade: shade([0, 1], H / 2 - H * 0.22, H / 2 + 2, 0.96, 0, 0.7) }));
  const n = Math.max(4, Math.round(H / 14)), tilt = 0.35 + c.r.f() * 0.3;
  for (let i = 0; i < n; i++) {
    const y = -H / 2 + ((i + 0.3 + c.r.f() * 0.4) / n) * H * 1.2;
    const x0 = -W / 2 - 10 + c.r.f() * W * 0.3, len = W * (0.5 + c.r.f() * 0.6);
    const s = bez([x0, y], [x0 + len * 0.3, y + len * tilt * 0.4], [x0 + len * 0.7, y + len * tilt * 0.5], [x0 + len, y + len * tilt * 0.35 + (c.r.f() - 0.5) * 6], 30);
    out.push(fill([ribbon(s, taper(s.length, 2.2 + c.r.f() * 2.6, 0.05, 0.5, 0.4))], "skin"));
  }
}
/** Rows of breaking waves (scallops, back rows first, each overlapping the one behind). */
function waveField(c: Ctx, W: number, y0: number, y1: number, R: number, out: Prim[], wInk: InkName) {
  const rows: number[] = [];
  for (let y = y1 - R; y > y0 - R; y -= R * 0.85) rows.push(y);
  rows.forEach((y, j) => {
    for (let x = -W / 2 - R + (j % 2) * R; x < W / 2 + R * 2; x += R * 1.9) {
      const xr = x + (c.r.f() - 0.5) * R * 0.2;
      const arc = circle([xr, y], R, 22, 0, Math.PI);
      const poly: V2[] = [...arc, [xr - R, y - R * 2], [xr + R, y - R * 2]];
      out.push(fill([poly], "skin"));
      out.push(fill([poly], wInk, { shade: shade([0, 1], y - R, y + R, 1, 0.35) }));
      for (let k = 1; k <= 3; k++) out.push({ k: "stroke", pts: circle([xr, y], R * (1 - k * 0.22), 16, 0.25, Math.PI - 0.25), w: c.lw * 0.45, ink: "black" });
      out.push({ k: "stroke", pts: arc, w: c.lw, ink: "black" });
      // a crest curl and spray on some
      if (c.r.f() < 0.25) { const tip = add(arc[16]!, [0, 0]); out.push({ k: "stroke", pts: spline([tip, add(tip, [-R * 0.2, R * 0.35]), add(tip, [R * 0.15, R * 0.5]), add(tip, [R * 0.25, R * 0.3])], 6), w: c.lw * 0.7, ink: "black" }); }
    }
  });
}
function koi(c: Ctx, L: number, col: InkName, at: V2, ang: number): Prim[] {
  const r = c.r, out: Prim[] = [], lw = c.lw;
  // the spine in the fish's own frame: head at +y, a seeded S-bend down to the tail
  const b = (r.f() < 0.5 ? 1 : -1) * (0.24 + r.f() * 0.1);
  const sp = bez([0, L * 0.5], [L * b, L * 0.2], [-L * b * 1.3, -L * 0.15], [L * b * 0.6, -L * 0.42], 48);
  const N = sp.length - 1;
  const hw = sp.map((_, i) => { const t = i / N; return L * (t < 0.1 ? 0.06 + 0.9 * t : t < 0.45 ? 0.15 : 0.15 * Math.max(0.16, 1 - (t - 0.45) / 0.55 * 1.05)); });
  const nrm = (i: number): V2 => norm(perp(sub(sp[Math.min(N, i + 1)]!, sp[Math.max(0, i - 1)]!)));
  const left = sp.map((p, i) => add(p, mul(nrm(i), hw[i]!))), right = sp.map((p, i) => sub(p, mul(nrm(i), hw[i]!)));
  const nose = qbez(right[0]!, add(sp[0]!, mul(norm(sub(sp[0]!, sp[3]!)), L * 0.05)), left[0]!, 8);
  const body: V2[] = [...left, ...right.slice().reverse(), ...nose.slice(1, -1)];
  // the tail: two flowing lobes
  const e = sp[N]!, ed = norm(sub(sp[N]!, sp[N - 4]!)), en = perp(ed);
  const lobe2 = (k: number): V2[] => [...bez(e, add(add(e, mul(ed, L * 0.14)), mul(en, k * L * 0.08)), add(add(e, mul(ed, L * 0.32)), mul(en, k * L * 0.32)), add(add(e, mul(ed, L * 0.46)), mul(en, k * L * 0.22)), 14), ...bez(add(add(e, mul(ed, L * 0.46)), mul(en, k * L * 0.22)), add(add(e, mul(ed, L * 0.32)), mul(en, k * L * 0.08)), add(add(e, mul(ed, L * 0.22)), mul(en, k * L * 0.02)), add(e, mul(ed, L * 0.16)), 8).slice(1)];
  const fin = (i: number, k: number, l: number): V2[] => { const p = k > 0 ? left[i]! : right[i]!, d = norm(sub(sp[i + 4]!, sp[i]!)), n2 = mul(nrm(i), k); return [p, ...bez(p, add(p, mul(n2, l * 0.7)), add(add(p, mul(n2, l)), mul(d, l * 0.6)), add(p, mul(d, l * 0.9)), 10).slice(1)]; };
  const dorsal: V2[] = [...left.slice(16, 30), ...left.slice(16, 30).reverse().map((p, j) => add(p, mul(nrm(29 - j), L * 0.05 * Math.sin((j / 13) * Math.PI))))];
  const parts = [lobe2(1), lobe2(-1), fin(9, 1, L * 0.24), fin(9, -1, L * 0.24), fin(30, -1, L * 0.14), fin(30, 1, L * 0.11), dorsal];
  const P = (q: V2) => add(rot(q, ang), at);
  const T = (poly: readonly V2[]) => poly.map(P);
  for (const p of parts) {
    const pp = T(p);
    out.push(fill([pp], "skin"), fill([pp], col, { alpha: 0.85 }), fill([pp], "black", { alpha: 0.55, shade: shade(rot(ed, ang), -L, L * 0.6, 0.9, 0.1) }));
    for (let k = 1; k < 6; k++) out.push({ k: "stroke", pts: [P(p[0]!), P(lerp2(p[Math.floor(p.length / 2)]!, p[Math.floor(p.length / 2) - 1]!, 0.5) ? lerp2(p[0]!, p[Math.min(p.length - 1, Math.floor(k * p.length / 6))]!, 0.92) : p[0]!)], w: taper(2, lw * 0.4, 0.3, 0, 1), ink: "black", alpha: 0.75 });
    out.push(outline(pp, lw));
  }
  const bd = T(body);
  out.push(fill([bd], "skin"), fill([bd], col));
  // scales: overlapping arcs opening toward the head, rows along the spine, shaded at their lower rims
  for (let i = 8; i < N - 6; i += 3) {
    const rowW = hw[i]!, m = Math.max(2, Math.round((rowW * 2) / (L * 0.06)));
    for (let k = 0; k < m; k++) {
      const f = -1 + (2 * (k + 0.5 + ((i / 3) % 2 ? 0.5 : 0))) / (m + 0.5);
      if (Math.abs(f) > 0.92) continue;
      const q = add(sp[i]!, mul(nrm(i), f * rowW * 0.95)), d = norm(sub(sp[i - 2]!, sp[i + 2]!));
      const a0 = Math.atan2(d[1], d[0]), sr = L * 0.033;
      const arcP = circle(q, sr, 10, a0 + Math.PI / 2 + 0.25, a0 + Math.PI * 1.5 - 0.25);
      out.push({ k: "stroke", pts: T(arcP), w: lw * 0.5, ink: "black" });
      out.push(fill([T([...arcP, q])], "black", { alpha: 0.4 }));
    }
  }
  // the head plain, shaded at the gill line; an eye and two barbels
  out.push(fill([bd], "black", { alpha: 0.6, shade: shade(rot(nrm(20), ang), -L * 0.15, L * 0.15, 0.0, 0.7) }));
  out.push(outline(bd, lw));
  const gill = qbez(left[7]!, add(sp[9]!, mul(norm(sub(sp[9]!, sp[0]!)), L * 0.02)), right[7]!, 10);
  out.push({ k: "stroke", pts: T(gill), w: lw * 0.8, ink: "black" });
  for (const k of [1, -1]) {
    const eye = add(sp[3]!, mul(nrm(3), k * hw[3]! * 0.55));
    out.push(fill([T(circle(eye, L * 0.016, 12))], "black"), fill([T(circle(add(eye, [L * 0.004, L * 0.004]), L * 0.005, 8))], "skin"));
    const bb = spline([add(sp[0]!, mul(nrm(0), k * hw[0]! * 0.6)), add(add(sp[0]!, mul(norm(sub(sp[0]!, sp[3]!)), L * 0.05)), mul(nrm(0), k * L * 0.07)), add(add(sp[0]!, mul(norm(sub(sp[0]!, sp[3]!)), L * 0.02)), mul(nrm(0), k * L * 0.13))], 6);
    out.push({ k: "stroke", pts: T(bb), w: taper(bb.length, lw * 0.8, 0.15, 0, 0.7), ink: "black" });
  }
  return out;
}
function cloudBand(c: Ctx, W: number, y: number, h: number, out: Prim[]) {
  const n = Math.max(3, Math.round(W / (h * 1.1)));
  for (let i = 0; i < n; i++) {
    const cx: V2 = [-W / 2 + ((i + 0.5) / n) * W + (c.r.f() - 0.5) * h * 0.2, y + (c.r.f() - 0.5) * h * 0.2];
    const lobes = [circle(add(cx, [-h * 0.28, -h * 0.05]), h * 0.26, 26), circle(add(cx, [0, h * 0.08]), h * 0.34, 30), circle(add(cx, [h * 0.3, -h * 0.04]), h * 0.24, 26)];
    for (const p of lobes) out.push(fill([p], "skin"));
    for (const p of lobes) out.push(fill([p], "grey", { shade: shade([0, -1], -cx[1] - h * 0.1, -cx[1] + h * 0.35, 0, 1, 0.4) }));
    for (const p of lobes) out.push({ k: "stroke", pts: p, w: c.lw * 0.9, ink: "black", closed: true });
    for (const k of [-1, 1]) out.push({ k: "stroke", pts: circle(add(cx, [k * h * 0.15, h * 0.04]), h * 0.1, 14, 0.3, 3.4), w: c.lw * 0.55, ink: "black" });
  }
}
function japanese(c: Ctx): Prim[] {
  const out: Prim[] = [], m = c.spec.motif;
  // a 100-wide box at the piece's aspect
  const W = 100, H = 100 * (c.h / Math.max(1, c.w));
  const wInk: InkName = has(c, "blue") ? "blue" : has(c, "teal") ? "teal" : "grey";
  const R = Math.max(4.5, Math.min(W, H) * 0.075);
  if (m === "waves") { waveField(c, W, -H / 2, H / 2, R, out, wInk); return out; }
  if (m === "clouds") { windGround(c, W, H, out); for (let y = -H / 2 + H / 6; y < H / 2; y += H / 3) cloudBand(c, W, y, Math.min(H / 3.2, 22), out); return out; }
  windGround(c, W, H, out);
  waveField(c, W, -H / 2, -H / 2 + H * 0.3, R, out, wInk);
  if (m === "koi") {
    const col: InkName = has(c, "orange") && c.r.f() < 0.5 ? "orange" : has(c, "red") ? "red" : ink(c, 1);
    const L = Math.min(W * 1.0, H * 0.78);
    // swimming on a diagonal, never square to the frame
    out.push(...koi(c, L * 0.66, col, [-W * 0.1, -H * 0.02], (c.r.f() < 0.5 ? 1 : -1) * (0.35 + c.r.f() * 0.25)));
    cloudBand(c, W, H / 2 - Math.min(H * 0.08, 10), Math.min(H * 0.16, 18), out);
  } else {
    const col: InkName = has(c, "pink") ? "pink" : "red";
    const Rf = Math.min(W, H) * 0.3;
    for (const k of [-1, 1]) out.push(...leaf([k * Rf * 0.7, -Rf * 0.5 + H * 0.06], -Math.PI / 2 + k * 0.9, Rf * 1.05, Rf * 0.32, c.lw, "black", "black", true, has(c, "green") ? "green" : has(c, "teal") ? "teal" : null, 0.55));
    out.push(...peonyHead(c, [0, H * 0.08], Rf, col));
    if (H > W * 1.4) out.push(...xf(peonyHead(c, [0, 0], Rf, col), { s: 0.55, t: [-W * 0.22, H * 0.36] }));
    cloudBand(c, W, H / 2 - Math.min(H * 0.06, 8), Math.min(H * 0.12, 14), out);
  }
  return out;
}

// ---------------------------------------------------------------- MINIMAL

function minimal(c: Ctx): Prim[] {
  const lw = c.lw, i0 = ink(c, 0);
  switch (c.spec.motif) {
    case "heart": return [outline(heartPoly(80).map((p) => mul(p, 20) as V2), lw, i0)];
    case "star": return [outline(star([0, 0], 10, 4.2, 5), lw, i0)];
    case "moon": {
      // one clean crescent: the outer arc where it is outside the inner disc, then the inner arc back between the same tips
      const R = 10, d = 4.5, R2 = 8.6, xi = (R * R - R2 * R2 + d * d) / (2 * d), yi = Math.sqrt(Math.max(0, R * R - xi * xi));
      const aO = Math.atan2(yi, xi), aI = Math.atan2(yi, xi - d);
      return [outline([...circle([0, 0], R, 48, aO, Math.PI * 2 - aO), ...circle([d, 0], R2, 40, Math.PI * 2 - aI, aI)], lw, i0)];
    }
    case "arrow": return [{ k: "stroke", pts: [[-16, 0], [16, 0]], w: lw, ink: i0 }, { k: "stroke", pts: [[11, 4], [16, 0], [11, -4]], w: lw, ink: i0 }, { k: "stroke", pts: [[-16, 3], [-12, 0], [-16, -3]], w: lw, ink: i0 }, { k: "stroke", pts: [[-12, 3], [-8, 0], [-12, -3]], w: lw, ink: i0 }];
    case "wave": return [{ k: "stroke", pts: spline([[-16, -3], [-9, -2], [-2, 1], [4, 6], [10, 9], [14, 7], [14, 3], [11, 2], [9, 4]], 10), w: lw, ink: i0 }, { k: "stroke", pts: spline([[-16, -6.5], [-6, -5.5], [4, -4], [14, -2]], 8), w: lw, ink: i0 }];
    case "sun": { const out: Prim[] = [outline(circle([0, 0], 5, 32), lw, i0)]; for (let i = 0; i < 12; i++) { const a = (i * Math.PI) / 6; out.push({ k: "stroke", pts: [polar(7.5, a), polar(i % 2 ? 9.5 : 11, a)], w: lw, ink: i0 }); } return out; }
    default: return [outline([[-12, -5], [-3, 7], [1, 2], [5, 8], [13, -5]], lw, i0, false), outline(circle([7, 9], 1.6, 14), lw, i0)];
  }
}

// ---------------------------------------------------------------- the generator

const GRAMMAR: Readonly<Record<TattooStyle, (c: Ctx) => Prim[]>> = {
  traditional: (c) => ({ rose: tradRose, dagger: tradDagger, swallow: tradSwallow, anchor: tradAnchor, heart: tradHeart } as Record<string, (c: Ctx) => Prim[]>)[c.spec.motif]?.(c) ?? tradRose(c),
  fineline: (c) => ({ sprig: fineSprig, constellation: fineConstellation, "moon-phases": fineMoonPhases, "line-wave": fineLineWave, "line-flower": fineLineFlower } as Record<string, (c: Ctx) => Prim[]>)[c.spec.motif]?.(c) ?? fineSprig(c),
  script: scriptMotif,
  blackwork: (c) => ({ mandala: blackMandala, band: blackBand, moon: blackMoon, mountains: blackMountains, filigree: blackFiligree } as Record<string, (c: Ctx) => Prim[]>)[c.spec.motif]?.(c) ?? blackMandala(c),
  tribal: (c) => (c.spec.motif === "blades" ? tribalBlades(c) : tribalBand(c)),
  geometric: (c) => ({ nested: geoNested, "dot-mandala": geoDotMandala, polyhedron: geoPolyhedron, lattice: geoLattice } as Record<string, (c: Ctx) => Prim[]>)[c.spec.motif]?.(c) ?? geoNested(c),
  floral: (c) => ({ rose: floralRose, peony: floralPeony, leaves: floralLeaves, vine: floralVine } as Record<string, (c: Ctx) => Prim[]>)[c.spec.motif]?.(c) ?? floralRose(c),
  japanese,
  minimal,
};

/** Does this style + motif close round a limb (a band; a wrap-around background)? */
export const isWrap = (style: TattooStyle, motif: string): boolean => (STYLE_BANDS[style].wrapMotifs ?? []).includes(motif);

/**
 * The design for a spec, fitted to w x h mm. Bands draw directly in millimetres (their units tile the circumference
 * exactly); everything else draws in its own unit space and is fitted (aspect kept), centred.
 */
export function designOf(spec: DesignSpec, w: number, h: number): Design {
  const r = publishedStream(spec.seed >>> 0, `tattoo.design.${spec.style}.${spec.motif}`);
  const inks = PALETTES[spec.palette];
  const wrap = isWrap(spec.style, spec.motif);
  const ctx: Ctx = { r, lw: spec.line, inks, w, h, spec };
  const raw = GRAMMAR[spec.style](ctx);
  const rim = STYLE_RENDER[spec.style].rim, fin = (ps: readonly Prim[]) => finish(ps, spec.style, spec.seed);
  if (wrap && spec.style !== "japanese") return { spec, w, h, prims: fin(raw), wrap, rim: 0 };
  if (spec.style === "japanese") {
    // (a large piece fills its box: drawn at the box's aspect in a 100-wide space; scale to the box exactly, then crop)
    const k = w / 100;
    return { spec, w, h, prims: fin(xf(raw, { s: k })), wrap, rim: wrap ? 0 : rim };
  }
  const { prims } = fitBox(raw, w, h);
  return { spec, w, h, prims: fin(prims), wrap, rim };
}

/** The bounds of what the design actually inks (mm), for diagnostics. */
export const designBounds = (d: Design) => boundsOf(d.prims.filter((p) => !(p.k === "fill" && p.ink === "skin")));
export { resample, xfPt, rot };
