// Watches: one generative program (keel.character@1 jewellery.watch). The case (shape, diameter, thickness, lug-to-lug
// and lug width are ranges of a few primitives), the dial, the hands, a strap (leather, metal link, mesh, rubber, NATO)
// and a smart or digital face. Where it sits is fitted, never authored: the case on the wrist's dorsal surface above the
// wrist crease (its back plane lying on the highest point of the skin under its footprint), the strap an offset curve
// of the wrist's section at the case, its length the wrist's perimeter plus a seeded comfort ease, and over or under the
// sleeve by the clothing stack (a sleeve covering the watch is either worn over, the strap on the sleeve's surface, or
// the watch is hidden under the cuff).
// Wrist space: origin at the wrist crease on the forearm's axis; +s up the forearm toward the elbow, the section plane
// spanned by `across` (right-handed with the axis) and `dorsal` (out of the back of the wrist).
import { choiceStream } from "../../species.ts";
import { fnv1a32 } from "@keel-engine/core";
import { add, append, arc, crs, dot, empty, extrude, flatShade, frameOf, gem, lathe, len, nrm, part, scl, slab, sphere, sub, toWorld, tube, dirToWorld, type Frame, type MeshArrays, type Part, type V3 } from "./geom.ts";
import { fitWrap,type WrapFitRecipe } from "../../wrap-fit.ts";
import { JEWELLERY_METALS, GRAMS, type JewelleryMetal } from "./materials.ts";
import { OWNER, finding, type JewelleryFinding } from "./diagnose.ts";
import { P_SMART, P_WATCH, P_WATCH_LEFT, METAL_W, WATCH_CASE_MM, ageBandOf, pickW, seedAge, type Sex } from "./priors.ts";

export const WATCH_KINDS = ["analogue", "smart", "digital"] as const;
export type WatchKind = (typeof WATCH_KINDS)[number];
export const CASE_SHAPES = ["round", "cushion", "tank", "tonneau"] as const;
export type CaseShape = (typeof CASE_SHAPES)[number];
export const STRAP_KINDS = ["leather", "metal-link", "mesh", "rubber", "nato"] as const;
export type StrapKind = (typeof STRAP_KINDS)[number];
export const DIAL_STYLES = ["minimal", "baton", "dive", "chrono", "roman"] as const;
export type DialStyle = (typeof DIAL_STYLES)[number];
export const BEZELS = ["thin", "fluted", "coin", "dive"] as const;
export type Bezel = (typeof BEZELS)[number];
export const WORN = ["skin", "over-cuff", "under-cuff"] as const;
export type Worn = (typeof WORN)[number];

export const DIAL_COLOURS = {
  black: [0.012, 0.012, 0.014], white: [0.75, 0.74, 0.7], navy: [0.012, 0.03, 0.12], silver: [0.55, 0.55, 0.56], green: [0.015, 0.1, 0.05],
  champagne: [0.62, 0.48, 0.28], salmon: [0.7, 0.36, 0.28], slate: [0.08, 0.09, 0.1],
} as const satisfies Record<string, V3>;
export type DialColour = keyof typeof DIAL_COLOURS;
export const STRAP_COLOURS = {
  black: [0.012, 0.011, 0.012], brown: [0.12, 0.055, 0.025], tan: [0.3, 0.16, 0.07], navy: [0.012, 0.025, 0.09], grey: [0.1, 0.1, 0.11], white: [0.6, 0.6, 0.58], olive: [0.04, 0.06, 0.02],
  red: [0.45, 0.03, 0.04], pink: [0.7, 0.3, 0.4], teal: [0.02, 0.2, 0.2],
} as const satisfies Record<string, V3>;
export type StrapColour = keyof typeof STRAP_COLOURS;

/** Named variants as ranges of the one primitive (metres). */
export const WATCH_RANGES = {
  diameter: { petite: [0.026, 0.032], mid: [0.033, 0.038], standard: [0.039, 0.042], large: [0.043, 0.048] },
  thickness: [0.0055, 0.014],
  lugWidth: [0.012, 0.024],
  smartHeight: [0.036, 0.047],
  strapThick: { leather: [0.0024, 0.004], "metal-link": [0.0025, 0.004], mesh: [0.0013, 0.0022], rubber: [0.0028, 0.0045], nato: [0.0013, 0.002] },
} as const;

export interface WatchSpec {
  readonly kind: WatchKind;
  readonly side: "L" | "R";
  readonly shape: CaseShape;
  readonly metal: JewelleryMetal;
  /** case width across the 3 / 9 axis for round, or the short side (m) */
  readonly diameter: number;
  readonly thickness: number;
  readonly lugWidth: number;
  readonly bezel: Bezel;
  readonly dial: DialStyle;
  readonly dialColour: DialColour;
  readonly strap: StrapKind;
  readonly strapColour: StrapColour;
  readonly strapThick: number;
  /** how snugly the strap's inside fits: 0 skin-tight .. 1 loose (fraction of its range) */
  readonly ease: number;
  /** the clothing stack's choice when a sleeve covers the watch */
  readonly cuff: "over" | "under";
  /** the distal edge's distance up from the wrist crease (m) */
  readonly offset: number;
  readonly wrap?: WrapFitRecipe;
  readonly crown: "plain" | "onion";
  readonly date: boolean;
}

const canon = (v: unknown): string => JSON.stringify(v, (_k, x) => (typeof x === "number" ? +x.toFixed(6) : x));
export const watchKey = (w: WatchSpec | null): string => fnv1a32(canon(w ? [w.kind, w.side, w.shape, w.diameter, w.thickness, w.lugWidth, w.bezel, w.dial, w.strap, w.strapThick, w.ease, w.offset, w.crown, w.date,...(w.wrap?[w.wrap.padding??0,w.wrap.minInner??0,w.wrap.maxInner??null]:[])] : null)).toString(16).padStart(8, "0");
export const watchMaterialKey = (w: WatchSpec | null): string => fnv1a32(canon(w ? [w.metal, w.dialColour, w.strapColour, w.cuff] : null)).toString(16).padStart(8, "0");

const S = (seed: unknown, f: string) => choiceStream(seed, f);
const snap2 = (v: number) => Math.round(v / 0.002) * 0.002;

/** A seeded watch or null (none worn). Each primitive draws its own stream. */
export function seedWatch(seed: unknown, ctx: { frame: Sex; age?: number }): WatchSpec | null {
  const frame = ctx.frame, band = ageBandOf(ctx.age ?? seedAge(S(seed, "jewellery.age")));
  if (S(seed, "jewellery.watch").f() >= P_WATCH[frame][band]) return null;
  const kr = S(seed, "jewellery.watch.kind"), smart = kr.f() < P_SMART[band].value;
  const kind: WatchKind = smart ? "smart" : kr.f() < (frame === "m" ? 0.1 : 0.04) ? "digital" : "analogue";
  const side: "L" | "R" = S(seed, "jewellery.watch.side").f() < P_WATCH_LEFT.value ? "L" : "R";
  const cr = S(seed, "jewellery.watch.case"), [dlo, dhi] = WATCH_CASE_MM[frame];
  const diameter = kind === "smart" ? +(0.032 + 0.008 * cr.f() + (frame === "m" ? 0.004 : 0)).toFixed(4) : +((dlo + (dhi - dlo) * cr.f()) / 1000).toFixed(4);
  const shape: CaseShape = kind === "smart" ? "cushion" : kind === "digital" ? (cr.f() < 0.5 ? "cushion" : "round") : pickW(cr, [["round", 0.7], ["cushion", 0.1], ["tank", frame === "f" ? 0.14 : 0.06], ["tonneau", 0.1]] as const);
  const thickness = +(kind === "smart" ? 0.0105 + 0.002 * cr.f() : kind === "digital" ? 0.012 + 0.002 * cr.f() : 0.0065 + 0.0055 * cr.f() * (diameter > 0.04 ? 1 : 0.7)).toFixed(4);
  const lugWidth = Math.min(WATCH_RANGES.lugWidth[1], Math.max(WATCH_RANGES.lugWidth[0], snap2(diameter * 0.5)));
  const mr = S(seed, "jewellery.metal");
  const metal = kind === "smart" ? (mr.f() < 0.5 ? "silver" : mr.f() < 0.5 ? "gunmetal" : "titanium") : pickW(mr, METAL_W[frame].value as readonly (readonly [JewelleryMetal, number])[]);
  const sr = S(seed, "jewellery.watch.strap");
  const strap: StrapKind = kind === "smart" ? pickW(sr, [["rubber", 0.5], ["nato", 0.12], ["metal-link", 0.14], ["mesh", 0.12], ["leather", 0.12]] as const) : kind === "digital" ? "rubber"
    : pickW(sr, [["leather", frame === "f" ? 0.4 : 0.42], ["metal-link", 0.3], ["mesh", frame === "f" ? 0.12 : 0.04], ["rubber", 0.1], ["nato", 0.1]] as const);
  const colours = Object.keys(STRAP_COLOURS) as StrapColour[];
  const strapColour: StrapColour = strap === "metal-link" || strap === "mesh" ? "grey" : pickW(sr, colours.map((c) => [c, c === "black" ? 4 : c === "brown" ? 3 : c === "tan" ? 2 : c === "navy" ? 1.4 : c === "white" ? (frame === "f" ? 1.6 : 0.5) : c === "pink" ? (frame === "f" ? 1 : 0.1) : 0.6] as const));
  const [tlo, thi] = WATCH_RANGES.strapThick[strap];
  const dr = S(seed, "jewellery.watch.dial");
  const dial: DialStyle = pickW(dr, [["minimal", 0.2], ["baton", 0.34], ["dive", frame === "m" ? 0.2 : 0.06], ["chrono", frame === "m" ? 0.14 : 0.04], ["roman", frame === "f" ? 0.22 : 0.1]] as const);
  const dialColour: DialColour = pickW(dr, [["black", 0.28], ["white", 0.26], ["navy", 0.14], ["silver", 0.1], ["green", 0.06], ["champagne", 0.08], ["salmon", 0.03], ["slate", 0.05]] as const);

  return {
    kind, side, shape, metal, diameter, thickness, lugWidth, bezel: dial === "dive" ? "dive" : pickW(dr, [["thin", 0.55], ["fluted", 0.2], ["coin", 0.25]] as const),
    dial, dialColour, strap, strapColour, strapThick: +(tlo + (thi - tlo) * sr.f()).toFixed(4), ease: +S(seed, "jewellery.watch.ease").f().toFixed(3), cuff: "under",
    offset: +(0.002 + 0.012 * S(seed, "jewellery.watch.offset").f()).toFixed(4), crown: dr.f() < 0.2 ? "onion" : "plain", date: dr.f() < 0.5,
  };
}

// ---------------------------------------------------------------- the wrist

/** An elliptical section of the wrist in the plane across the forearm's axis (wrist space). */
export interface WristSection { readonly cx: number; readonly cz: number; readonly a: number; readonly b: number }
export interface WristModel {
  /** the skin's section at s (m up the forearm from the crease) */
  skin(s: number): WristSection;
  /** the outermost garment's section at s where a sleeve covers it (absent: bare) */
  sleeve?(s: number): WristSection | null;
  /** the sleeve's end: s (up from the crease) above which it covers; Infinity: no sleeve; 0: to the crease */
  readonly cuffS: number;
  readonly cuffThick: number;
}
export const ellipsePerimeter = (a: number, b: number): number => Math.PI * (3 * (a + b) - Math.sqrt((3 * a + b) * (a + 3 * b)));
/** A plain wrist from its circumference (ANSUR-style: width/depth ~ 1.34), tapering up the forearm. */
export function wristFromCircumference(c: number, o: { taper?: number; sleeve?: { thick: number; cuffS: number } | null } = {}): WristModel {
  // perimeter(a, 0.75 a) = c  =>  solve a by bisection
  let lo = 0.01, hi = 0.06;
  for (let i = 0; i < 40; i++) { const m = (lo + hi) / 2; if (ellipsePerimeter(m, m * 0.75) < c) lo = m; else hi = m; }
  const a0 = (lo + hi) / 2, k = o.taper ?? 0.5;
  const skin = (s: number): WristSection => { const g = 1 + k * Math.max(0, s - 0.0) * 1.0; return { cx: 0, cz: 0, a: a0 * g, b: a0 * 0.75 * g }; };
  const sl = o.sleeve;
  return { skin, ...(sl ? { sleeve: (s: number): WristSection | null => { const x = skin(s); return s >= -0.005 ? { ...x, a: x.a + sl.thick, b: x.b + sl.thick } : null; } } : {}), cuffS: sl ? sl.cuffS : Infinity, cuffThick: sl?.thick ?? 0 };
}
/** The wrist's perimeter at s (skin). */
export const wristPerimeter = (w: WristModel, s: number): number => { const e = w.skin(s); return ellipsePerimeter(e.a, e.b); };

// ---------------------------------------------------------------- the fit

export interface WatchFit {
  readonly spec: WatchSpec;
  readonly worn: Worn;
  /** the case's frame in wrist space: origin on the case back's centre, x along the forearm (the crown's side), y the 12 o'clock side (across), z out of the wrist */
  readonly frame: Frame;
  /** the dorsal clearance of the case back over the section under it (m) */
  readonly gapAtApex: number;
  readonly minBackGap: number;
  /** the strap's loop in wrist space, lug to lug through the palmar side */
  readonly strapPath: readonly V3[];
  readonly strapLength: number;
  readonly innerPerimeter: number;
  readonly wristPerimeter: number;
  readonly strapClear: { readonly min: number; readonly max: number; readonly byLayer: { readonly skin: number; readonly cuff?: number } };
  /** where in s the case lies (distal edge to proximal edge) */
  readonly caseS: readonly [number, number];
  /** 0..1: how much of the case a sleeve hides (an under-cuff watch) */
  readonly hidden: number;
  readonly section: WristSection;
  readonly pitch: number;
  readonly fits: boolean;
}

function caseLength(spec: WatchSpec): { along: number; across: number; lug: number } {
  const D = spec.diameter;
  if (spec.kind === "smart") { const h = Math.max(D + 0.004, spec.diameter * 1.15); return { along: D, across: h, lug: h + 0.002 }; }
  switch (spec.shape) {
    case "tank": return { along: D * 0.78, across: D * 1.18, lug: D * 1.22 };
    case "tonneau": return { along: D * 0.88, across: D * 1.1, lug: D * 1.3 };
    case "cushion": return { along: D, across: D, lug: D * 1.22 };
    default: return { along: D, across: D, lug: D * 1.18 + 0.0035 };
  }
}

/** Point on a section's offset ellipse at angle th from the dorsal apex (th > 0 toward +across), offset o outward. */
function sectionPoint(e: WristSection, th: number, o: number): V3 {
  // (an offset curve of the ellipse: the point on the ellipse plus o along its outward normal)
  const px = e.a * Math.sin(th), pz = e.b * Math.cos(th);
  const nx = Math.sin(th) / e.a, nz = Math.cos(th) / e.b, l = Math.hypot(nx, nz) || 1;
  return [e.cx + px + (nx / l) * o, 0, e.cz + pz + (nz / l) * o];
}

/** Condition a seeded watch on the wearer's wrist: case width within 0.40..0.80 of the wrist's width at the case, lug width within
 *  0.40..0.64 of the case. The strap is measured against the section it wraps (skin, or the cuff when worn over it), so with
 *  ease <= 1 its fit lies in 1.01..1.08 by construction. */
export function conformWatch(spec: WatchSpec, wrist: WristModel): WatchSpec {
  const width = 2 * wrist.skin(spec.offset + 0.01).a;
  const diameter = +Math.min(0.8 * width, Math.max(0.4 * width, spec.diameter)).toFixed(4);
  const lugWidth = +Math.min(0.64 * diameter, Math.max(0.4 * diameter, spec.lugWidth)).toFixed(4);
  return diameter === spec.diameter && lugWidth === spec.lugWidth ? spec : { ...spec, diameter, lugWidth };
}

export function fitWatch(spec: WatchSpec, wrist: WristModel): WatchFit {
  const L = caseLength(spec);
  // along the forearm: the distal edge `offset` above the crease
  const s0 = spec.offset, sC = s0 + L.along / 2, s1 = s0 + L.along;
  // sleeve over or under: a sleeve whose end is distal of the case's proximal edge covers some of it
  const covers = wrist.cuffS < Math.max(s1, sC + spec.lugWidth / 2) && wrist.sleeve;
  const worn: Worn = !covers ? "skin" : spec.cuff === "over" ? "over-cuff" : "under-cuff";
  const sec = (s: number): WristSection => (worn === "over-cuff" && wrist.sleeve ? wrist.sleeve(s) ?? wrist.skin(s) : wrist.skin(s));
  const apex = sec(sC), wrap=fitWrap(Math.max(apex.a,apex.b),spec.wrap);
  const hidden = worn === "under-cuff" ? Math.max(0, Math.min(1, (s1 - wrist.cuffS) / L.along)) : 0;
  // the case back plane: z = z0 + p (s - sC) over x (along the forearm); the highest skin under the footprint sets z0
  const top = (s: number, y: number): number => {
    const height = (e: WristSection) => {
      const k = 1 - ((y - e.cx) / e.a) ** 2;
      return k <= 0 ? -Infinity : e.cz + e.b * Math.sqrt(k);
    };
    const skin = wrist.skin(s), sleeve = worn === "over-cuff" ? wrist.sleeve?.(s) : null;
    return Math.max(height(skin), sleeve ? height(sleeve) : -Infinity);
  };
  const dz = (top(s1, sec(s1).cx) - top(s0, sec(s0).cx)) / L.along;
  const pitch = Math.atan(dz);
  let z0 = -Infinity;
  for (let i = 0; i <= 8; i++) for (let j = -6; j <= 6; j++) {
    const s = s0 + (L.along * i) / 8, y = (L.across / 2) * (j / 6) * 0.95;
    z0 = Math.max(z0, top(s, y) - dz * (s - sC));
  }
  z0 += 0.0004+wrap.padding;
  const cz = z0, gapAtApex = cz - top(sC, apex.cx);
  let minGap = Infinity;
  for (let i = 0; i <= 8; i++) for (let j = -6; j <= 6; j++) { const s = s0 + (L.along * i) / 8, y = (L.across / 2) * (j / 6) * 0.9; minGap = Math.min(minGap, z0 + dz * (s - sC) - top(s, y)); }
  // the frame: x along the forearm toward the hand for a left wrist (the crown at 3 toward the hand), toward the elbow for a right
  // (wrist space: +s is up the forearm, so "toward the hand" is -s). Wrist space axes: X across, Y along s, Z dorsal.
  const ax = spec.side === "L" ? -1 : 1;
  const xw: V3 = nrm([0, ax, dz * ax * 0]);   // (pitch applied below)
  const frame0 = frameOf([apex.cx, sC, cz], [0, 0, 1], [0, 1, 0]);
  void xw; void frame0;
  const cp = Math.cos(pitch), sp = Math.sin(pitch);
  // z axis tilted by the pitch about X: the back plane rises with s
  const z: V3 = nrm([0, -sp, cp]), x: V3 = nrm([0, ax * cp, ax * sp]), y: V3 = crs(z, x);
  const frame: Frame = { o: [apex.cx, sC, cz], x, y, z };
  // the strap: an offset curve of the section at the case's centre, lug bar to lug bar through the palmar side
  const e = sec(sC), per = ellipsePerimeter(e.a, e.b);
  const t = spec.strapThick, lugZ = Math.min(0.006, spec.thickness * 0.38);
  const ease = 0.012 + 0.06 * spec.ease * (spec.strap === "metal-link" || spec.strap === "mesh" ? 1.1 : 1);   // fraction of the perimeter the strap's inside is longer than the wrist
  const gap = (per * ease) / (2 * Math.PI)+wrap.padding;
  const off = t / 2 + gap;
  // lug bars at +-lug/2 along the across axis on the case's back plane level (z = lugZ above the back): find their theta on the section
  const half = L.lug / 2 - 0.0016;
  let th0 = 0.2;
  { let acc = 0, th = 0; const dth = 0.002; while (acc < half && th < Math.PI) { const dx = e.a * Math.cos(th), dzz = e.b * Math.sin(th); acc += Math.hypot(dx, dzz) * dth; th += dth; } th0 = th; }
  // Sample both layers across the ribbon's width, including the edge of a cuff.
  // The band follows a single curve in the pitched case plane; each section
  // records its offset from that plane so both edges clear the same surface.
  const halfWidth = spec.lugWidth / 2;
  const widthSteps = Math.max(1, Math.ceil(spec.lugWidth / 0.002));
  const across = Array.from({ length: widthSteps + 1 }, (_, i) => (2 * i / widthSteps - 1) * halfWidth);
  const cuff = (wrist.cuffS - sC) / cp;
  if (covers && cuff > -halfWidth && cuff < halfWidth) across.push(cuff);
  const layers = across.flatMap(offset => {
    const s = sC + offset * cp;
    const skin = wrist.skin(s);
    const sleeve = worn === "over-cuff" ? wrist.sleeve?.(s) : null;
    const zOffset = offset * sp;
    const base = { name: "skin" as const, section: skin, zOffset };
    return sleeve ? [base, { name: "cuff" as const, section: sleeve, zOffset }] : [base];
  });
  const support = (section: WristSection, nx: number, nz: number) =>
    section.cx * nx + section.cz * nz + Math.hypot(section.a * nx, section.b * nz);
  const N = 96, path: V3[] = [];
  let cmin = Infinity, cmax = -Infinity;
  const minima = { skin: Infinity, cuff: Infinity };
  for (let i = 0; i <= N; i++) {
    const th = th0 + (i / N) * (Math.PI * 2 - 2 * th0);
    const u = Math.min(i, N - i) / N * (Math.PI * 2 - 2 * th0);
    const lift = (lugZ * 0.9 + 0.0006) * Math.exp(-u / 0.35) * (Math.cos(th) > 0 ? 1 : 0.4);
    const length = Math.hypot(Math.sin(th) / e.a, Math.cos(th) / e.b);
    const nx = Math.sin(th) / e.a / length, nz = Math.cos(th) / e.b / length;
    const core = support(e, nx, nz);
    const outer = { skin: -Infinity, cuff: -Infinity };
    for (const { name, section, zOffset } of layers) {
      outer[name] = Math.max(outer[name], support(section, nx, nz) - zOffset * nz);
    }
    const envelope = Math.max(core, outer.skin, outer.cuff);
    const p = sectionPoint(e, th, off + lift + envelope - core);
    path.push([p[0], sC, p[2]]);
    const inner = p[0] * nx + p[2] * nz - t / 2;
    const clearance = inner - envelope;
    minima.skin = Math.min(minima.skin, inner - outer.skin);
    minima.cuff = Math.min(minima.cuff, inner - outer.cuff);
    cmin = Math.min(cmin, clearance);
    cmax = Math.max(cmax, clearance);
  }
  let strapLength = 0;
  for (let i = 1; i < path.length; i++) strapLength += len(sub(path[i]!, path[i - 1]!));
  return {
    spec, worn, frame, gapAtApex, minBackGap: minGap, strapPath: path, strapLength, innerPerimeter: per + 2 * Math.PI * gap, wristPerimeter: ellipsePerimeter(e.a, e.b),
    strapClear: { min: cmin, max: cmax, byLayer: Number.isFinite(minima.cuff) ? minima : { skin: minima.skin } }, caseS: [s0, s1], hidden, section: e, pitch,fits:wrap.fits,
  };
}

// ---------------------------------------------------------------- geometry (watch space)

/** Watch space: x the 3 o'clock side (crown), y 12 o'clock, z out of the dial; origin at the case back's centre. */
export interface WatchClockParts { readonly hands:Part[]; readonly digits:Part[][] }
export interface WatchParts { readonly parts: readonly Part[]; readonly mass: number; readonly clock?:WatchClockParts }

/** Fit a watch to skin and conceal it when the cuff overlaps its rigid case or strap.
 * The guard leaves room for cloth and watch to move on their own bind frames. */
export function fitWatchUnderSleeve(spec: WatchSpec, wrist: WristModel): { fit: WatchFit; hidden: boolean } {
  const fittedSpec = conformWatch({ ...spec, cuff: "under" }, wrist);
  const fit = fitWatch(fittedSpec, wrist);
  const strapEnd = (fit.caseS[0] + fit.caseS[1] + fittedSpec.lugWidth) * .5;
  const covered = Boolean(wrist.sleeve) && wrist.cuffS < Math.max(fit.caseS[1], strapEnd) + .003;
  return { fit, hidden: !fit.fits || covered };
}

function caseOutline(spec: WatchSpec): { poly: [number, number][]; Rx: number; Ry: number } {
  const L = caseLength(spec), Rx = L.along / 2, Ry = L.across / 2, poly: [number, number][] = [];
  const n = 40;
  for (let i = 0; i < n; i++) {
    const a = (i / n) * Math.PI * 2, c = Math.cos(a), s = Math.sin(a);
    let x = c * Rx, y = s * Ry;
    if (spec.kind === "smart" || spec.shape === "tank") { const k = 4.5; x = Math.sign(c) * Math.abs(c) ** (2 / k) * Rx; y = Math.sign(s) * Math.abs(s) ** (2 / k) * Ry; }
    else if (spec.shape === "cushion") { const k = 3; x = Math.sign(c) * Math.abs(c) ** (2 / k) * Rx; y = Math.sign(s) * Math.abs(s) ** (2 / k) * Ry; }
    else if (spec.shape === "tonneau") { x = c * Rx * (1 - 0.09 * (1 - Math.abs(s))); y = s * Ry; }
    poly.push([x, y]);
  }
  return { poly, Rx, Ry };
}
const offsetPoly = (p: readonly [number, number][], d: number): [number, number][] => p.map(([x, y], i) => {
  const a = p[(i - 1 + p.length) % p.length]!, b = p[(i + 1) % p.length]!, nx = b[1] - a[1], ny = -(b[0] - a[0]), l = Math.hypot(nx, ny) || 1;
  return [x + (nx / l) * d, y + (ny / l) * d];
});
/** A closed prism with a tapered side: rings of the outline at z levels (insets), side normals from the outline. */
function loft(rings: readonly { poly: readonly [number, number][]; z: number }[], capTop = true, capBottom = false): MeshArrays {
  const out = empty(), m = rings[0]!.poly.length;
  for (const r of rings) r.poly.forEach(([x, y]) => out.pos.push(x, y, r.z));
  for (let ri = 0; ri < rings.length; ri++) for (let i = 0; i < m; i++) {
    const a = rings[ri]!.poly[(i - 1 + m) % m]!, b = rings[ri]!.poly[(i + 1) % m]!, nx = b[1] - a[1], ny = -(b[0] - a[0]), l = Math.hypot(nx, ny) || 1;
    const next = rings[Math.min(rings.length - 1, ri + 1)]!, prev = rings[Math.max(0, ri - 1)]!, dr = (next.poly[i]![0] - prev.poly[i]![0]) * (nx / l) + (next.poly[i]![1] - prev.poly[i]![1]) * (ny / l), dzz = next.z - prev.z;
    const nn = nrm([nx / l * (dzz || 1e-6), ny / l * (dzz || 1e-6), -dr]);
    out.nor.push(...nn);
  }
  for (let ri = 0; ri + 1 < rings.length; ri++) for (let i = 0; i < m; i++) { const j = (i + 1) % m, a = ri * m + i, b = ri * m + j, c = (ri + 1) * m + i, d = (ri + 1) * m + j; out.ix.push(a, b, c, b, d, c); }
  const cap = (ri: number, up: boolean) => {
    const c0 = out.pos.length / 3, z = rings[ri]!.z;
    out.pos.push(0, 0, z); out.nor.push(0, 0, up ? 1 : -1);
    for (let i = 0; i < m; i++) { out.pos.push(rings[ri]!.poly[i]![0], rings[ri]!.poly[i]![1], z); out.nor.push(0, 0, up ? 1 : -1); }
    for (let i = 0; i < m; i++) { const a = c0 + 1 + i, b = c0 + 1 + ((i + 1) % m); out.ix.push(...(up ? [c0, a, b] : [c0, b, a])); }
  };
  if (capTop) cap(rings.length - 1, true);
  if (capBottom) cap(0, false);
  return out;
}
const inset = (poly: [number, number][], d: number) => offsetPoly(poly, -d);

export function watchParts(spec: WatchSpec, fit: WatchFit, options:{liveClock?:boolean}={}): WatchParts {
  const parts: Part[] = [], T = spec.thickness, D = spec.diameter;
  const clock=options.liveClock?{hands:[],digits:[]} as WatchClockParts:undefined;
  const { poly, Rx, Ry } = caseOutline(spec);
  const metalRgb = JEWELLERY_METALS[spec.metal].rgb;
  void metalRgb;
  // --- the case: back plate, mid case, bezel
  const caseM = empty();
  append(caseM, loft([
    { poly: inset(poly, 0.0022), z: 0 }, { poly: inset(poly, 0.0022), z: 0.0012 }, { poly: inset(poly, 0.0008), z: 0.0022 }, { poly: poly, z: 0.0034 },
    { poly: poly, z: T - 0.0026 }, { poly: inset(poly, 0.0004), z: T - 0.0012 }, { poly: inset(poly, 0.0009), z: T - 0.0003 },
  ], false, true));
  parts.push(part("metal", caseM));
  // the bezel's face ring (flat top, a fluted / coin edge as a ring of small ridges), the crystal's rim
  const bz = spec.kind === "smart" ? 0.0007 : spec.bezel === "dive" ? 0.0036 : spec.bezel === "thin" ? 0.0022 : 0.0034;
  const bez = empty();
  const outer = inset(poly, 0.0009), innerP = inset(poly, 0.0009 + bz);
  { const m = outer.length, base = bez.pos.length / 3; for (const [p, z] of [[outer, T - 0.0003], [innerP, T - 0.0003], [innerP, T - 0.0014]] as const) for (const [x, y] of p) { bez.pos.push(x, y, z); bez.nor.push(0, 0, 1); }
    for (let i = 0; i < m; i++) { const j = (i + 1) % m; bez.ix.push(base + i, base + j, base + m + i, base + j, base + m + j, base + m + i); bez.ix.push(base + m + i, base + m + j, base + 2 * m + i, base + m + j, base + 2 * m + j, base + 2 * m + i); } }
  parts.push(part("metal", bez));
  if (spec.bezel === "fluted" || spec.bezel === "coin") {
    const n = spec.bezel === "coin" ? 90 : 48;
    for (let k = 0; k < n; k++) { const a = (k / n) * Math.PI * 2, c = Math.cos(a), s = Math.sin(a), x = c * (Rx - 0.0006), y = s * (Ry - 0.0006); const t = empty(); append(t, tube([[x, y, T - 0.0014], [x, y, T + 0.0002]], 0.00014 * (spec.bezel === "coin" ? 1 : 1.6), 4)); parts.push(part("metal", t)); }
  }
  // --- the dial, markers, hands (analogue) / the screen and its face (smart, digital)
  const dialZ = T - 0.0016, dr = Math.min(Rx, Ry) - 0.0009 - bz;
  const dialPoly = inset(poly, 0.0009 + bz + 0.0003);
  const faceRgb = DIAL_COLOURS[spec.dialColour];
  if (spec.kind === "smart") {
    const m = empty(); append(m, loft([{ poly: dialPoly, z: T - 0.0014 }, { poly: dialPoly, z: T - 0.0006 }], true, false));
    parts.push(part("screen", m, [0.003, 0.003, 0.004]));
    smartFace(parts,spec,Rx,Ry,T-.0006,clock);
  } else if (spec.kind === "digital") {
    const m = empty(); append(m, loft([{ poly: dialPoly, z: dialZ }, { poly: dialPoly, z: dialZ + 0.0002 }], true, false));
    parts.push(part("dial", m, [0.32, 0.36, 0.3]));
    digitalFace(parts,Rx,Ry,dialZ+.0002,clock);
  } else {
    const m = empty(); append(m, loft([{ poly: dialPoly, z: dialZ }, { poly: dialPoly, z: dialZ + 0.0002 }], true, false));
    parts.push(part("dial", m, faceRgb));
    analogueFace(parts,spec,Rx,Ry,dr,dialZ+.0002,clock);
  }
  // --- the crystal: a domed glass over the dial (a flat sapphire for smart)
  const cr = empty();
  if (spec.kind === "smart") append(cr, loft([{ poly: dialPoly, z: T - 0.0006 }, { poly: inset(dialPoly, 0.0004), z: T + 0.0005 }], true, false));
  else append(cr, loft([{ poly: dialPoly, z: T - 0.0014 }, { poly: inset(dialPoly, 0.0003), z: T - 0.0004 }, { poly: inset(dialPoly, 0.0035), z: T + 0.0004 }], true, false));
  parts.push(part("glass", cr));
  // --- the crown at 3 and (chronograph) two pushers
  const crown = empty(), cd = Math.max(0.0022, D * 0.075), cz = T * 0.52;
  append(crown, tube([[Rx - 0.0004, 0, cz], [Rx + 0.0007, 0, cz]], cd * 0.5, 10, { caps: true }));
  if (spec.crown === "onion") append(crown, rotY90(lathe([[0, 0], [cd * 0.7, 0.0004], [cd * 1.15, 0.0016], [cd * 1.05, 0.0034], [cd * 0.7, 0.0045], [0, 0.0048]], 14), [Rx + 0.0007, 0, cz]));
  else append(crown, rotY90(lathe([[0, 0], [cd * 0.6, 0], [cd * 0.62, 0.0007], [cd * 0.55, 0.0014], [cd * 0.6, 0.0022], [cd * 0.6, 0.0036], [0, 0.0036]], 16), [Rx + 0.0007, 0, cz]));
  parts.push(part("metal", crown));
  if (spec.dial === "chrono" && spec.kind === "analogue") for (const sy of [1, -1]) { const p = empty(); append(p, tube([[Rx - 0.0004, sy * D * 0.2, cz], [Rx + 0.0009, sy * D * 0.2, cz]], 0.0007, 8, { caps: true })); parts.push(part("metal", p)); }
  // --- lugs: four curved horns from the case to the lug bars; the strap's bars between them
  const lw = spec.lugWidth, lh = fit.strapPath.length ? 0 : 0;
  void lh;
  const lugSpan = caseLength(spec).lug / 2;
  for (const sy of [1, -1]) for (const sx of [1, -1]) {
    const x = sx * (lw / 2 + 0.0017), y0 = sy * (Ry * 0.8), y1 = sy * (lugSpan - 0.0006);
    const path: V3[] = [];
    for (let i = 0; i <= 10; i++) { const t = i / 10; path.push([x, y0 + (y1 - y0) * t, Math.max(0.0014, T * 0.62 * (1 - t * t * 0.72) + 0.0014)]); }
    const m = empty(); append(m, tube(path, (i: number, t: number) => 0.0016 * (1 - 0.35 * t), 8, { caps: true, ry: 1.25, up: [1, 0, 0] }));
    parts.push(part("metal", m));
  }
  for (const sy of [1, -1]) { const m = empty(); append(m, tube([[-lw / 2 - 0.001, sy * (lugSpan - 0.0016), Math.max(0.0016, T * 0.3)], [lw / 2 + 0.001, sy * (lugSpan - 0.0016), Math.max(0.0016, T * 0.3)]], 0.00055, 6, { caps: true })); parts.push(part("metal", m)); }
  // --- the strap: from lug bar to lug bar along the fitted loop (wrist space), expressed in watch space
  const toWatch = (p: V3): V3 => { const d = sub(p, fit.frame.o); return [dot(d, fit.frame.x), dot(d, fit.frame.y), dot(d, fit.frame.z)]; };
  const path = fit.strapPath.map(toWatch);
  const pinY=lugSpan-.0016,pinZ=Math.max(.0016,T*.3);
  const start=path[0]![1]>=0?1:-1;
  const near:V3=[0,start*pinY,pinZ],far:V3=[0,-start*pinY,pinZ];
  if(spec.strap==="metal-link"){
    // Finish the measured bracelet with solid end links at its spring bars.
    // The individual cast links on the wrapped run use their usual pitch.
    parts.push(part("metal",ribbon([near,path[0]!],lw,spec.strapThick)));
    parts.push(part("metal",ribbon([path[path.length-1]!,far],lw,spec.strapThick)));
  }else{path.unshift(near);path.push(far);}
  parts.push(...strapParts(spec, path, lw));
  const mass = GRAMS(Math.PI * Rx * Ry * T * 0.5, JEWELLERY_METALS[spec.metal].density) + (spec.strap === "metal-link" ? 28 : spec.strap === "mesh" ? 14 : 6) * (lw / 0.02);
  return {parts,mass,clock};
}
function rotY90(m: MeshArrays, at: V3): MeshArrays {
  // lathe about z -> about +x (z -> x, x -> -z... a rotation about y by +90): (x, y, z) -> (z, y, -x)
  const o = empty();
  for (let i = 0; i < m.pos.length; i += 3) { o.pos.push(m.pos[i + 2]! + at[0], m.pos[i + 1]! + at[1], -m.pos[i]! + at[2]); o.nor.push(m.nor[i + 2]!, m.nor[i + 1]!, -m.nor[i]!); }
  o.ix = m.ix.slice();
  return o;
}

function analogueFace(parts: Part[], spec: WatchSpec, Rx: number, Ry: number, dr: number, z: number, clock?:WatchClockParts): void {
  const light: V3 = spec.dialColour === "white" || spec.dialColour === "champagne" || spec.dialColour === "silver" || spec.dialColour === "salmon" ? [0.02, 0.02, 0.024] : [0.82, 0.8, 0.74];
  const lume: V3 = spec.dial === "dive" ? [0.55, 0.85, 0.65] : light;
  const mk = empty();
  const R = Math.min(Rx, Ry) * 0.86;
  const n = 12;
  for (let k = 0; k < n; k++) {
    const a = Math.PI / 2 - (k / n) * Math.PI * 2, c = Math.cos(a), s = Math.sin(a), major = k % 3 === 0;
    const r1 = R, len = spec.dial === "minimal" ? (major ? 0.0035 : 0) : spec.dial === "dive" ? 0.0036 : major ? 0.0045 : 0.0034, w = spec.dial === "dive" ? 0.0021 : spec.dial === "roman" ? (major ? 0.0014 : 0.0006) : major ? 0.0011 : 0.0007;
    if (len === 0) continue;
    if (spec.dial === "dive") { const m = empty(); append(m, sphere([c * (r1 - len / 2), s * (r1 - len / 2), z + 0.0001], w * 0.9, 6, 0.25)); append(mk, m); continue; }
    const poly: [number, number][] = [[-w / 2, 0], [w / 2, 0], [w / 2, len], [-w / 2, len]];
    const e = extrude(poly, 0.00026);
    const base = mk.pos.length / 3;
    for (let i = 0; i < e.pos.length; i += 3) {
      const px = e.pos[i]!, py = e.pos[i + 1]!, pz = e.pos[i + 2]!;
      // the marker's local y runs radially outward from (r1 - len) toward r1 at angle a
      const rad = r1 - len + py;
      mk.pos.push(c * rad - s * px, s * rad + c * px, z + 0.00013 + pz);
      mk.nor.push(c * e.nor[i + 1]! - s * e.nor[i]!, s * e.nor[i + 1]! + c * e.nor[i]!, e.nor[i + 2]!);
    }
    for (const ix of e.ix) mk.ix.push(ix + base);
  }
  parts.push(part("enamel", mk, lume));
  // a date window at 3
  if (spec.date && spec.dial !== "minimal") { const dw = empty(); append(dw, extrude([[-0.0016, -0.0011], [0.0016, -0.0011], [0.0016, 0.0011], [-0.0016, 0.0011]], 0.0002)); const m2 = empty(); for (let i = 0; i < dw.pos.length; i += 3) { m2.pos.push(dw.pos[i]! + R * 0.62, dw.pos[i + 1]!, z + 0.0001 + dw.pos[i + 2]!); m2.nor.push(dw.nor[i]!, dw.nor[i + 1]!, dw.nor[i + 2]!); } m2.ix = dw.ix.slice(); parts.push(part("enamel", m2, [0.78, 0.78, 0.76])); }
  // sub-dials (chronograph): three small recessed discs
  if (spec.dial === "chrono") for (const [sx, sy] of [[-0.34, 0], [0.34, 0], [0, -0.36]] as const) { const m = empty(); append(m, lathe([[0, 0], [R * 0.2, 0], [R * 0.2, 0.0001], [R * 0.19, 0.00025], [0, 0.00025]], 20)); const o = empty(); for (let i = 0; i < m.pos.length; i += 3) { o.pos.push(m.pos[i]! + sx * R, m.pos[i + 1]! + sy * R, z + 0.0001 + m.pos[i + 2]!); o.nor.push(m.nor[i]!, m.nor[i + 1]!, m.nor[i + 2]!); } o.ix = m.ix.slice(); parts.push(part("dial", o, [0.004, 0.004, 0.006].map((v, i) => v + (DIAL_COLOURS[spec.dialColour][i]! * 0.5)) as unknown as V3)); }
  // hands: hour, minute (10:08), seconds; a spindle
  const hand = (ang: number,L:number,w:number,tail:number,zz:number) => {
    const hands=empty();
    const c = Math.cos(ang), s = Math.sin(ang), poly: [number, number][] = [[-w / 2, -tail], [w / 2, -tail], [w * 0.28, L * 0.82], [0, L], [-w * 0.28, L * 0.82]];
    const e = extrude(poly, 0.00022), base = hands.pos.length / 3;
    for (let i = 0; i < e.pos.length; i += 3) { const px = e.pos[i]!, py = e.pos[i + 1]!; hands.pos.push(c * py - s * px, s * py + c * px, zz + e.pos[i + 2]!); hands.nor.push(c * e.nor[i + 1]! - s * e.nor[i]!, s * e.nor[i + 1]! + c * e.nor[i]!, e.nor[i + 2]!); }
    for (const ix of e.ix) hands.ix.push(ix + base);
    return part("metal",hands);
  };
  const H=Math.PI/2-(clock?0:(10+8/60)/12*Math.PI*2),Mn=Math.PI/2-(clock?0:8/60*Math.PI*2);
  const sec=empty(),a=Math.PI/2-(clock?0:36/60*Math.PI*2),c=Math.cos(a),s=Math.sin(a);
  append(sec,tube([[-c*R*.18,-s*R*.18,z+.0009],[c*R*.8,s*R*.8,z+.0009]],.00014,4,{caps:true}));
  (clock?.hands??parts).push(hand(H,R*.52,.0017,.0012,z+.0004),hand(Mn,R*.8,.0012,.0014,z+.0006),
    part("enamel",sec,spec.dial==="dive"?[.75,.2,.1]:[.7,.12,.08]));
  const sp = empty(); append(sp, lathe([[0, 0], [0.0007, 0], [0.0007, 0.0011], [0, 0.0011]], 10)); const sp2 = empty(); for (let i = 0; i < sp.pos.length; i += 3) { sp2.pos.push(sp.pos[i]!, sp.pos[i + 1]!, z + 0.0002 + sp.pos[i + 2]!); sp2.nor.push(sp.nor[i]!, sp.nor[i + 1]!, sp.nor[i + 2]!); } sp2.ix = sp.ix.slice(); parts.push(part("metal", sp2));
}
function smartFace(parts: Part[], spec: WatchSpec, Rx: number, Ry: number, z: number, clock?:WatchClockParts): void {
  // an analogue-style face with a complication ring and a time readout, in bright flat colours on the black glass
  const R = Math.min(Rx, Ry) * 0.9, m = empty();
  for (const [r, a1, rgb] of [[R * 0.86, 4.2, [0.9, 0.06, 0.2]], [R * 0.74, 3.2, [0.35, 0.9, 0.1]], [R * 0.62, 2.4, [0.1, 0.8, 0.9]]] as const) {
    const p = empty(); append(p, tube(arc([0, 0, z + 0.00008], [1, 0, 0], [0, 1, 0], r, Math.PI / 2, Math.PI / 2 - a1, 30), 0.00055, 6, { caps: true }));
    parts.push(part("enamel", p, rgb as unknown as V3));
  }
  void m;
  digitalFace(parts,Rx*.62,Ry*.4,z+.0001,clock,[.92,.92,.95],.75);
}
const SEG: Record<string, number[]> = { "0": [1, 1, 1, 0, 1, 1, 1], "1": [0, 0, 1, 0, 0, 1, 0], "2": [1, 0, 1, 1, 1, 0, 1], "3": [1, 0, 1, 1, 0, 1, 1], "4": [0, 1, 1, 1, 0, 1, 0], "5": [1, 1, 0, 1, 0, 1, 1], "6": [1, 1, 0, 1, 1, 1, 1], "7": [1, 0, 1, 0, 0, 1, 0], "8": [1, 1, 1, 1, 1, 1, 1], "9": [1, 1, 1, 1, 0, 1, 1] };
export function watchClockTime(date:Date) {
  const hour=date.getHours(),minute=date.getMinutes(),second=date.getSeconds();
  const digits=String(hour).padStart(2,"0")+String(minute).padStart(2,"0");
  return {hour,minute,second,digits,segments:Array.from(digits,d=>SEG[d]!),
    angles:[-(hour%12+minute/60+second/3600)*Math.PI/6,-(minute+second/60)*Math.PI/30,-second*Math.PI/30]};
}

function digitalFace(parts:Part[],Rx:number,Ry:number,z:number,clock?:WatchClockParts,rgb:V3=[.03,.035,.03],k=1):void {
  // 10:08 in seven-segment bars: a-g = top, upper-left, upper-right, middle, lower-left, lower-right, bottom
  const h = Math.min(Ry * 0.55, Rx * 0.62) * k, w = h * 0.55, t = h * 0.1, m = empty();
  const seg = (cx:number,cy:number,horizontal:boolean,m:MeshArrays) => {
    const L = horizontal ? w * 0.72 : h * 0.4, poly: [number, number][] = horizontal ? [[-L / 2, 0], [-L / 2 + t, t / 2], [L / 2 - t, t / 2], [L / 2, 0], [L / 2 - t, -t / 2], [-L / 2 + t, -t / 2]] : [[0, -L / 2], [t / 2, -L / 2 + t], [t / 2, L / 2 - t], [0, L / 2], [-t / 2, L / 2 - t], [-t / 2, -L / 2 + t]];
    const e = extrude(poly, 0.00018), base = m.pos.length / 3;
    for (let i = 0; i < e.pos.length; i += 3) { m.pos.push(e.pos[i]! + cx, e.pos[i + 1]! + cy, z + 0.0001 + e.pos[i + 2]!); m.nor.push(e.nor[i]!, e.nor[i + 1]!, e.nor[i + 2]!); }
    for (const ix of e.ix) m.ix.push(ix + base);
  };
  const digits = ["1", "0", "0", "8"], pitch = w * 1.35, x0 = -pitch * 1.5 - pitch * 0.12;
  digits.forEach((d, i) => {
    const cx = x0 + i * pitch + (i >= 2 ? pitch * 0.24 : 0), s = SEG[d]!;
    const pos: [number, number, boolean][] = [[0, h / 2, true], [-w / 2, h / 4, false], [w / 2, h / 4, false], [0, 0, true], [-w / 2, -h / 4, false], [w / 2, -h / 4, false], [0, -h / 2, true]];
    if(clock)clock.digits.push(pos.map(([px,py,hz])=>{
      const segment=empty();seg(cx+px,py,hz,segment);
      return part("enamel",segment,rgb);
    }));
    else pos.forEach(([px,py,hz],j)=>{if(s[j])seg(cx+px,py,hz,m);});
  });
  for (const dy of [h * 0.14, -h * 0.14]) { const e = empty(); append(e, sphere([x0 + pitch * 1.62, dy, z + 0.0002], t * 0.55, 4)); append(m, e); }
  parts.push(part("enamel", m, rgb));
}

// ---------------------------------------------------------------- straps

/** A strap ribbon along a path (watch space): width `w` along the forearm (x), thickness t across the path's normal. */
export function ribbon(path: readonly V3[], w: number, t: number, o: { wAt?: (u: number) => number; bevel?: number } = {}): MeshArrays {
  const out = empty(), m = path.length, bevel = o.bevel ?? Math.min(t * 0.35, w * 0.12);
  const frames: { n: V3; b: V3 }[] = path.map((p, i) => {
    const a = path[Math.max(0, i - 1)]!, c = path[Math.min(m - 1, i + 1)]!, tan = nrm(sub(c, a)), x: V3 = [1, 0, 0];
    const nn = nrm(crs(x, tan)), n: V3 = dot(nn, [0, 0, 1]) < 0 && false ? scl(nn, -1) : nn;
    return { n, b: x };
  });
  // the section: a chamfered rectangle (w along x, t along n)
  const sec = (hw: number): [number, number][] => [[-hw + bevel, -t / 2], [hw - bevel, -t / 2], [hw, -t / 2 + bevel], [hw, t / 2 - bevel], [hw - bevel, t / 2], [-hw + bevel, t / 2], [-hw, t / 2 - bevel], [-hw, -t / 2 + bevel]];
  const K = 8;
  for (let i = 0; i < m; i++) {
    const hw = (o.wAt ? o.wAt(i / (m - 1)) : w) / 2, S = sec(hw);
    for (let k = 0; k < K; k++) {
      const [sx, sn] = S[k]!, p = add(path[i]!, add(scl(frames[i]!.b, sx), scl(frames[i]!.n, sn)));
      const pa = S[(k + 1) % K]!, pb = S[(k + K - 1) % K]!, ex = pa[0] - pb[0], en = pa[1] - pb[1], l = Math.hypot(ex, en) || 1;
      const nv = add(scl(frames[i]!.b, en / l), scl(frames[i]!.n, -ex / l));
      out.pos.push(...p); out.nor.push(...nv);
    }
  }
  for (let i = 0; i + 1 < m; i++) for (let k = 0; k < K; k++) { const a = i * K + k, b = i * K + ((k + 1) % K), c = (i + 1) * K + k, d = (i + 1) * K + ((k + 1) % K); out.ix.push(a, c, b, b, c, d); }
  return out;
}
function strapParts(spec: WatchSpec, path: readonly V3[], lw: number): Part[] {
  const out: Part[] = [], t = spec.strapThick, rgb = STRAP_COLOURS[spec.strapColour];
  // the loop is lug bar -> palmar -> lug bar; strap normals point outward from the wrist, i.e. toward the sign the ribbon's n has
  const taper = (u: number) => lw * (1 - 0.22 * Math.sin(Math.PI * u) * (spec.strap === "leather" ? 1 : 0) - (spec.strap === "leather" ? 0 : 0));
  if (spec.strap === "leather" || spec.strap === "rubber" || spec.strap === "nato") {
    const m = ribbon(path, lw, t, { wAt: spec.strap === "leather" ? (u) => lw * (1 - 0.2 * Math.sin(Math.PI * u) ** 2) : () => lw, bevel: spec.strap === "nato" ? t * 0.2 : t * 0.35 });
    out.push(part(spec.strap === "leather" ? "leather" : spec.strap === "rubber" ? "rubber" : "fabric", m, rgb));
    void taper;
    if (spec.strap === "leather") {
      // stitching along both edges (the top face is the outside: the ribbon's +n side)
      for (const sx of [-1, 1]) { const stitch = empty(); const pts = path.map((p, i) => { const a = path[Math.max(0, i - 1)]!, c = path[Math.min(path.length - 1, i + 1)]!, n = nrm(crs([1, 0, 0], nrm(sub(c, a)))); const u = i / (path.length - 1), hw = lw * (1 - 0.2 * Math.sin(Math.PI * u) ** 2) / 2; return add(p, add([sx * (hw - 0.0013), 0, 0], scl(n, t / 2 + 0.00004))); }); append(stitch, tube(pts, 0.00011, 4)); out.push(part("enamel", stitch, [rgb[0] * 2.4 + 0.04, rgb[1] * 2.2 + 0.035, rgb[2] * 2 + 0.03] as unknown as V3)); }
    }
    if (spec.strap === "rubber") for (let i = 4; i < path.length - 4; i += 3) { const r = empty(); const a = path[i]!, p0 = path[Math.max(0, i - 1)]!, p1 = path[Math.min(path.length - 1, i + 1)]!, n = nrm(crs([1, 0, 0], nrm(sub(p1, p0)))); append(r, tube([add(a, [-lw * 0.43, 0, 0]), add(a, [lw * 0.43, 0, 0])].map((p) => add(p, scl(n, t / 2 - 0.00005))), 0.00022, 5, { caps: true })); out.push(part("rubber", r, scl(rgb, 0.86) as unknown as V3)); }
    if (spec.strap === "nato") { for (let k = 0; k < 2; k++) { const u0 = 0.4 + 0.1 * k; const i = Math.floor(path.length * u0); const kp = empty(); const a = path[i]!, n = nrm(crs([1, 0, 0], nrm(sub(path[i + 1]!, path[i - 1]!)))); append(kp, ribbon([add(a, scl(n, 0.0004)), add(path[i + 2]!, scl(n, 0.0004))], lw + 0.001, t + 0.0009)); out.push(part("fabric", kp, scl(rgb, 0.8) as unknown as V3)); } }
    // the buckle (a leather strap's tang buckle at the palmar centre)
    if (spec.strap === "leather") {
      const mid = path[path.length >> 1]!, n = nrm(crs([1, 0, 0], nrm(sub(path[(path.length >> 1) + 1]!, path[(path.length >> 1) - 1]!)))), frame = frameOf(add(mid, scl(n, t / 2 + 0.0003)), n, [1, 0, 0]);
      const b = empty(); const w2 = lw * 0.5 + 0.0014, h = 0.0044;
      for (const [px, py, qx, qy] of [[-w2, -h, w2, -h], [-w2, h, w2, h], [-w2, -h, -w2, h], [w2, -h, w2, h]] as const) append(b, tube([toWorld(frame, [px, py, 0.0008]), toWorld(frame, [qx, qy, 0.0008])], 0.00032, 5, { caps: true }));
      append(b, tube([toWorld(frame, [-w2, 0, 0.0008]), toWorld(frame, [w2 * 0.2, 0, 0.0008])], 0.00018, 4, { caps: true }));
      out.push(part("metal", b));
    }
  } else if (spec.strap === "metal-link") {
    // a three-link bracelet: centre links with pins, a clasp plate at the palmar centre
    const total=path.reduce((sum,p,i)=>i?sum+len(sub(p,path[i-1]!)):0,0);
    const n=Math.max(1,Math.round(total/.0062)),pitch=total/n;
    const seg = (u: number): { p: V3; n: V3 } => { let acc = 0; for (let i = 1; i < path.length; i++) { const d = len(sub(path[i]!, path[i - 1]!)); if (acc + d >= u || i === path.length - 1) { const f = d ? (u - acc) / d : 0, p = add(path[i - 1]!, scl(sub(path[i]!, path[i - 1]!), Math.max(0, Math.min(1, f)))); return { p, n: nrm(crs([1, 0, 0], nrm(sub(path[i]!, path[i - 1]!)))) }; } acc += d; } return { p: path[path.length - 1]!, n: [0, 0, 1] }; };
    const links = empty();
    for (let k = 0; k < n; k++) {
      const a = seg((k + 0.5) * pitch), p1 = seg(k * pitch + 0.0004).p, p2 = seg((k + 1) * pitch - 0.0004).p, tan = nrm(sub(p2, p1));
      const fr = frameOf(a.p, a.n, [1, 0, 0]);
      const cw = lw * 0.5, sw = (lw - cw) / 2 - 0.0002;
      // the three columns: centre wide, outer two narrow, slightly offset in length
      for (const [cx, cwid, off] of [[0, cw, 0], [-(cw + sw) / 2 - 0.0001, sw, 0.0012], [(cw + sw) / 2 + 0.0001, sw, 0.0012]] as const) {
        const m = slab(cwid, pitch - 0.0007, t * 0.98, 0.0006, 2, 0.35);
        // slab: w along x, h along y (the strap's direction), thickness z (outward)
        const tf = { o: add(a.p, scl(tan, off)), x: [1, 0, 0] as V3, y: tan, z: a.n };
        const pm = empty(); for (let i = 0; i < m.pos.length; i += 3) { const q = toWorld(tf, [m.pos[i]! + cx, m.pos[i + 1]!, m.pos[i + 2]!]), nn2 = dirToWorld(tf, [m.nor[i]!, m.nor[i + 1]!, m.nor[i + 2]!]); pm.pos.push(...q); pm.nor.push(...nn2); } pm.ix = m.ix.slice();
        append(links, pm);
      }
      void fr;
    }
    out.push(part("metal", links));
  } else {
    // mesh: a fine milanese weave: a dense flat ribbon plus a ridge pattern of fine diagonal wires
    const m = ribbon(path, lw, t, { bevel: t * 0.3 });
    out.push(part("metal", m));
    const tot = path.reduce((s, p, i) => (i ? s + len(sub(p, path[i - 1]!)) : 0), 0), nW = Math.floor(tot / 0.0012);
    const ridge = empty();
    for (let k = 0; k < nW; k += 2) { let acc = 0, idx = 1; const target = (k * tot) / nW; while (idx < path.length - 1 && acc + len(sub(path[idx]!, path[idx - 1]!)) < target) { acc += len(sub(path[idx]!, path[idx - 1]!)); idx++; } const p = path[idx]!, n = nrm(crs([1, 0, 0], nrm(sub(path[Math.min(path.length - 1, idx + 1)]!, path[idx - 1]!)))); const o = add(p, scl(n, t / 2)); append(ridge, tube([add(o, [-lw * 0.48, 0, 0]), add(o, [lw * 0.48, 0, 0])], 0.0002, 4, { caps: true })); }
    out.push(part("metal", ridge));
  }
  return out;
}

// ---------------------------------------------------------------- diagnose

export function diagnoseWatch(fit: WatchFit, wrist: WristModel): JewelleryFinding[] {
  const s = fit.spec, it = `${s.side}.watch.${s.kind}`, out: JewelleryFinding[] = [];
  // sits on the wrist: the case back's lowest gap to the skin >= -0.2 mm (no sinking), the centre's within 2.5 mm (no floating)
  out.push(finding("watch.case-not-sunk", it, fit.minBackGap * 1000, -0.2, "mm", OWNER.watch, { note: "case back plane against the highest skin under the footprint" }));
  out.push(finding("watch.case-not-floating", it, fit.gapAtApex * 1000, 2.6, "mm", OWNER.watch, { max: true, note: "the case back's gap at the wrist's apex" }));
  // the strap: its inside longer than the wrist by 1..9 % (snug to comfortable), clear of the skin, not floating off it
  const ratio = fit.innerPerimeter / fit.wristPerimeter;
  out.push(finding("watch.strap-fit-min", it, ratio, 1.0, "count", OWNER.strap, { note: `inner/wrist ${ratio.toFixed(3)}` }));
  out.push(finding("watch.strap-fit-max", it, ratio, 1.12, "count", OWNER.strap, { max: true }));
  out.push(finding("watch.strap-clear-of-skin", it, fit.strapClear.min * 1000, -0.2, "mm", OWNER.strap));
  out.push(finding("watch.strap-not-floating", it, fit.strapClear.max * 1000, 9, "mm", OWNER.strap, { max: true, note: "includes the strap rising to the lug bars" }));
  // size against the wrist and the band
  const widthRatio = s.diameter / (2 * wrist.skin(fit.caseS[0] + 0.01).a);
  out.push(finding("watch.diameter-vs-wrist-min", it, widthRatio, 0.36, "count", OWNER.watch));
  out.push(finding("watch.diameter-vs-wrist-max", it, widthRatio, 0.86, "count", OWNER.watch, { max: true, note: `case ${(s.diameter * 1000).toFixed(1)} mm on a wrist ${(2 * wrist.skin(0.02).a * 1000).toFixed(0)} mm wide` }));
  out.push(finding("watch.lug-width-vs-case", it, s.lugWidth / s.diameter, 0.38, "count", OWNER.watch, { note: "lug width / case" }));
  out.push(finding("watch.lug-width-vs-case-max", it, s.lugWidth / s.diameter, 0.66, "count", OWNER.watch, { max: true }));
  out.push(finding("watch.thickness-in-band", it, s.thickness >= WATCH_RANGES.thickness[0] - 1e-6 && s.thickness <= WATCH_RANGES.thickness[1] + 1e-6 ? 1 : 0, 1, "bool", OWNER.seed));
  // the case clear of the hand: its distal edge above the crease
  out.push(finding("watch.case-clear-of-hand", it, fit.caseS[0] * 1000, 1.5, "mm", OWNER.watch, { note: "distal edge above the wrist crease" }));
  // layer: over the cuff means the accessory layer over the outer; under the cuff means below it and (partly) hidden
  const stack = fit.worn === "over-cuff" || fit.worn === "skin" ? "accessory" : "under-outer";
  out.push(finding("watch.layer", it, (fit.worn === "over-cuff" ? stack === "accessory" : fit.worn === "under-cuff" ? stack === "under-outer" : true) ? 1 : 0, 1, "bool", OWNER.layer, { note: fit.worn }));
  out.push(finding("watch.sleeve-hides-case", it, fit.worn === "under-cuff" ? fit.hidden : 0, 0.75, "count", OWNER.watch, { max: true, note: "an under-cuff watch the sleeve hides more than three quarters of is an invisible watch" }));
  return out;
}
export { flatShade, gem };
