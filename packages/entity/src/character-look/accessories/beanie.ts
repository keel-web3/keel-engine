// Beanies (SYSTEM.md section 12, DESIGN.md 3.2; owner priority). A knit shell over the head and its hair: the hair
// compresses under the knit (more the tighter the stretch), strands leave at the edge and the nape, the knit tents over
// the ears when it covers them, and nothing pokes through (hair stays inside the knit's inner surface above the edge).
// The shell is read from the head model (skin + hair volume, SYSTEM section 8 bands), so a head of any circumference gets
// its own beanie. Rib pitch and knit thickness are real (mm), the cuff is a folded double layer with a rolled edge.
// Kinds: cuffed (the classic), watch (no cuff), slouch (a sack falling back), fisherman (short, above the ears), pom.
import { choiceStream } from "../../species.ts";
import { pickW } from "../jewellery/priors.ts";
import {
  ACCESSORY_LAYER, OWNER_AC, add, clamp, dirOf, finding, fingerprint, fixWinding, recomputeNormals, mix, nrm, part, rmf, scl, smooth, sphere, surfaceGrid, sub, weld,
  type AccessoryBuild, type Finding, type HeadModel, type MeshArrays, type Part, type V3,
} from "./common.ts";
import { pWear, type Cluster, type Sex } from "./priors.ts";
import { knitParams, seedYarn, type KnitParams, type Yarn } from "./knit.ts";

export const BEANIE_KINDS = ["cuffed", "watch", "slouch", "fisherman", "pom"] as const;
export type BeanieKind = (typeof BEANIE_KINDS)[number];
export type BeanieKnit = "rib" | "chunky-rib" | "jersey";
export const BEANIE_COLOURS: Readonly<Record<string, V3>> = {
  black: [0.03, 0.03, 0.034], charcoal: [0.1, 0.104, 0.114], "grey-marl": [0.24, 0.24, 0.25], cream: [0.68, 0.62, 0.5], navy: [0.025, 0.05, 0.14],
  burgundy: [0.2, 0.02, 0.05], forest: [0.025, 0.14, 0.07], mustard: [0.55, 0.32, 0.03], pink: [0.7, 0.22, 0.36], cobalt: [0.02, 0.07, 0.4], rust: [0.3, 0.07, 0.02],
};
export interface BeanieSpec {
  readonly kind: BeanieKind; readonly knit: BeanieKnit; readonly colour: string;
  /** relaxed circumference (m); the fit stretches it over the head (S: retail 85-92 % of the head, stretch 8-15 %, U) */
  readonly circ: number;
  /** folded cuff height (m), 0 for none (S: retail cuffs 6-8 cm) */
  readonly cuff: number;
  /** rib repeat (m): 2x2 rib is 4-7 mm (U) */
  readonly pitch: number;
  /** knit thickness (m): the surface table's fabric.knit is 1.5 mm; chunky 3 mm (U) */
  readonly knitT: number;
  /** extra length beyond the crown that falls back (m), 0 none; slouch 0.07-0.13 (U) */
  readonly slouch: number;
  /** pom radius (m), 0 none (U 3-4.5 cm) */
  readonly pom: number;
  /** over the ears or above them */
  readonly ears: "covered" | "above";
  /** wear height: the edge lifted (+) or pulled down (-) (m, +-0.012) */
  readonly lift: number;
  /** the yarn (sheen, fuzz, heathering in the knit shader); absent: wool */
  readonly yarn?: Yarn;
}
const S = (seed: unknown, f: string) => choiceStream(seed, f);
const KIND_W: Readonly<Record<Sex, readonly (readonly [BeanieKind, number])[]>> = {
  f: [["cuffed", 0.4], ["watch", 0.12], ["slouch", 0.14], ["fisherman", 0.12], ["pom", 0.22]],
  m: [["cuffed", 0.5], ["watch", 0.22], ["slouch", 0.08], ["fisherman", 0.15], ["pom", 0.05]],
};
const COLOUR_W: readonly (readonly [string, number])[] = [["black", 0.34], ["charcoal", 0.14], ["grey-marl", 0.1], ["cream", 0.07], ["navy", 0.09], ["burgundy", 0.05], ["forest", 0.04], ["mustard", 0.04], ["pink", 0.04], ["cobalt", 0.04], ["rust", 0.05]];
/** A seeded beanie or null. `headCirc` (m) sizes it (the person's head band); `cold` raises the odds (weather prior, default 1). */
export function seedBeanie(seed: unknown, ctx: { frame: Sex; headCirc: number; cluster?: Cluster; cold?: number; hasHair?: boolean }): BeanieSpec | null {
  const cl = ctx.cluster ?? "none";
  if (S(seed, "accessories.beanie").f() >= Math.min(0.95, pWear("beanie", ctx.frame, cl) * (ctx.cold ?? 1))) return null;
  const r = S(seed, "accessories.beanie.build"), kind = pickW(r, KIND_W[ctx.frame]);
  const knit: BeanieKnit = kind === "fisherman" ? "chunky-rib" : r.f() < 0.08 ? "jersey" : r.f() < 0.15 ? "chunky-rib" : "rib";
  const stretch = 0.08 + 0.07 * r.f();
  return {
    kind, knit, colour: pickW(r, COLOUR_W), circ: +(ctx.headCirc * (1 - stretch)).toFixed(4),
    cuff: kind === "cuffed" || kind === "pom" ? +(0.06 + 0.02 * r.f()).toFixed(4) : kind === "fisherman" ? +(0.04 + 0.015 * r.f()).toFixed(4) : kind === "slouch" && r.f() < 0.4 ? 0.04 : 0,
    pitch: knit === "chunky-rib" ? +(0.008 + 0.003 * r.f()).toFixed(4) : knit === "jersey" ? 0.0022 : +(0.0045 + 0.0025 * r.f()).toFixed(4),
    knitT: knit === "chunky-rib" ? +(0.0042 + 0.0008 * r.f()).toFixed(4) : knit === "jersey" ? 0.002 : +(0.0027 + 0.0007 * r.f()).toFixed(4),
    slouch: kind === "slouch" ? +(0.07 + 0.06 * r.f()).toFixed(4) : 0, pom: kind === "pom" ? +(0.03 + 0.014 * r.f()).toFixed(4) : 0,
    ears: kind === "fisherman" ? "above" : kind === "watch" || kind === "cuffed" ? (r.f() < 0.45 ? "covered" : "above") : r.f() < 0.5 ? "covered" : "above",
    lift: +((r.f() - 0.5) * 0.02).toFixed(4),
    yarn: seedYarn(seed),
  };
}

export type BeanieLod = "hero" | "near" | "mid";
export const beanieKey = (s: BeanieSpec, h: HeadModel, lod: BeanieLod = "hero"): string =>
  fingerprint("beanie@2", [s.kind, s.knit, s.circ, s.cuff, s.pitch, s.knitT, s.slouch, s.pom, s.ears, s.lift], { head: h.bands.head, hl: h.bands.headLength, hb: h.bands.headBreadth, lm: h.lm, hair: hairSig(h) }, lod);
export const beanieMaterialKey = (s: BeanieSpec): string => fingerprint("beanie.material@2", s.colour, s.knit, s.yarn ?? "wool", s.kind);
const hairSig = (h: HeadModel) => [h.hair(0, 1), h.hair(1.57, 0.4), h.hair(3.1, -0.1), h.hair(3.1, 0.9)].map((x) => +x.toFixed(4));

export interface BeanieInfo {
  readonly stretch: number; readonly hairCompress: number;
  /** the edge's elevation by azimuth: strands leave the knit below it */
  readonly edgeEl: (az: number) => number;
  /** radius of the knit's inner and outer surface by direction (above the edge) */
  readonly inner: (az: number, el: number) => number; readonly outer: (az: number, el: number) => number;
  /** the edge line as points in head space (where hair exits) */
  readonly exit: readonly V3[];
  readonly crownEl: number;
}
export type BeanieBuild = AccessoryBuild<BeanieSpec> & { readonly info: BeanieInfo };

/** Edge height above the head origin (m) at azimuth az (front 0): a nearly level brim, 1-3 cm above the brows in front, over or just
 *  above the ear tops at the sides, and only slightly lower at the nape (S: product photos, knit pattern sizing pages). */
function edgeY(s: BeanieSpec, h: HeadModel, az: number): number {
  const L = h.lm, fish = s.kind === "fisherman", cov = s.ears === "covered";
  const front = L.brow + (fish ? 0.03 : 0.021) + s.lift;
  const side = fish ? L.earTop + 0.014 + s.lift : cov ? Math.min(front, L.earTop - 0.006) + s.lift : Math.max(front, L.earTop + 0.004) + s.lift;
  const back = front - (fish ? 0.012 : cov ? 0.02 : 0.012);
  const t = Math.abs(((az + Math.PI) % (Math.PI * 2) + Math.PI * 2) % (Math.PI * 2) - Math.PI) / Math.PI;
  return t < 0.5 ? mix(front, side, smooth(0.0, 0.5, t)) : mix(side, back, smooth(0.5, 1.0, t));
}
/** Elevation at which the shell (radius R(az, el)) is at height y above the origin. */
function elAtHeight(h: HeadModel, az: number, y: number): number {
  let el = Math.asin(clamp(y / 0.1, -1, 1));
  for (let i = 0; i < 8; i++) el = Math.asin(clamp(y / h.skin(az, el), -1, 1));
  return el;
}
/** The ear tenting the knit over a covered ear: a gentle, wide flattening (capped at 3.5 mm), radius of the ear's outer surface at (az, el). */
function earBump(h: HeadModel, az: number, el: number): number {
  let best = 0;
  for (const [E, s] of [[h.L, 1], [h.R, -1]] as const) {
    const dn = Math.hypot(E.p[0], E.p[1], E.p[2]) || 1, aze = Math.atan2(E.p[0], E.p[2]), ele = Math.asin(E.p[1] / dn), r0 = h.skin(aze, ele); void s;
    const dx = ((az - aze) * r0 * Math.cos(el)) / (E.w / 2 + 0.014), dy = ((el - ele) * r0) / (E.h / 2 + 0.012);
    const q = dx * dx + dy * dy;
    if (q < 1) best = Math.max(best, (1 - q) ** 0.9 * Math.min(0.0035, E.stand * 0.42 + 0.001));
  }
  return best;
}
const hash2 = (a: number, b: number): number => { const x = Math.sin(a * 127.1 + b * 311.7) * 43758.5453; return x - Math.floor(x); };

/** A Part carrying a per-vertex ambient-occlusion term (the cotton shader's `ao` attribute): ribs read as ribs, valleys darker. */
export type KnitPart = Part & { ao?: number[]; knit?: number[]; knitSpec?: KnitParams };

export function fitBeanie(spec: BeanieSpec, head: HeadModel, o: { lod?: BeanieLod; compress?: number } = {}): BeanieBuild {
  const lod = o.lod ?? "hero", hasCuff = spec.cuff > 0.02, K = spec.knitT, jersey = spec.knit === "jersey";
  const wales0 = Math.max(12, Math.round(head.bands.head / spec.pitch));
  const NA = lod === "hero" ? 168 : lod === "near" ? 120 : 64;
  const crownEl = spec.slouch > 0 ? 0.85 : Math.PI / 2 - 0.0005;
  // two passes: the stretch sets the hair compression, the compression sets the shell, the shell sets the stretch
  let cf = 0.55, stretch = 0.1;
  const shellInner = (az: number, el: number, c: number) => Math.max(head.skin(az, el) + head.hair(az, el) * (1 - c), head.skin(az, el) + earBump(head, az, el) * (spec.ears === "covered" ? 1 : 0));
  const rowRing = (y: number) => {
    let p = 0, q: V3 | null = null;
    for (let i = 0; i <= 120; i++) { const az = (i / 120) * Math.PI * 2, el = elAtHeight(head, az, y), r = shellInner(az, el, cf), d = dirOf(az, el); const c: V3 = [d[0] * r, d[1] * r, d[2] * r]; if (q) p += Math.hypot(c[0] - q[0], c[2] - q[2]); q = c; }
    return p;
  };
  for (let it = 0; it < 3; it++) {
    const yRow = mix(head.lm.brow, head.lm.earTop, 0.35) + spec.lift;
    stretch = rowRing(yRow) / spec.circ - 1;
    cf = o.compress ?? clamp(0.3 + 2.2 * stretch, 0.3, 0.8);
  }
  const edgeMemo = new Map<number, number>();
  const edgeEl = (az: number) => { const k = Math.round(az * 1e6); let v = edgeMemo.get(k); if (v === undefined) { v = elAtHeight(head, az, edgeY(spec, head, az)); edgeMemo.set(k, v); } return v; };
  const inner = (az: number, el: number) => shellInner(az, el, cf);
  const T0 = hasCuff ? 2.5 * K : K * 1.15;   // thickness at the brim: a doubled knit at a cuff
  // ---- knit relief: ribs (knit columns / purl grooves) decreasing toward the crown, the stitch V inside each knit column
  const stitchH = spec.pitch * (jersey ? 1.0 : 0.5);
  const amp = jersey ? 0.0007 : spec.knit === "chunky-rib" || spec.kind === "fisherman" ? 0.0034 : 0.0020;
  const GEOM_RIB = 0;   // the rib columns are made in the knit shader (knit.ts), not in the mesh
  const column = (az: number, W: number, s: number): number => {
    const x = ((az + Math.PI) / (Math.PI * 2)) * W, fx = x - Math.floor(x);
    const c = 0.5 + 0.5 * Math.cos(Math.PI * 2 * (fx - 0.5));
    const ridge = jersey ? 0.62 + 0.38 * c : smooth(0.12, 0.85, c) ** 0.8;
    const q = s / stitchH + 0.95 * Math.abs(fx - 0.5);
    const v = 0.5 + 0.5 * Math.cos(Math.PI * 2 * q);
    return ridge * (jersey ? 0.45 + 0.55 * v : 0.62 + 0.38 * v);
  };
  const relief = (az: number, el: number, s: number): number => {
    const Wt = Math.max(10, wales0 * Math.cos(Math.min(el, Math.PI / 2 - 0.05)) ** 0.85), W1 = Math.floor(Wt), t = Wt - W1;
    return mix(column(az, W1, s), column(az, W1 + 1, s), t);
  };
  const slub = (az: number, s: number) => 0.9 + 0.2 * hash2(Math.floor(((az + Math.PI) / (Math.PI * 2)) * wales0 * 2), Math.floor(s / stitchH));
  const rowsC = lod === "hero" ? 22 : lod === "near" ? 12 : 5, rowsB = lod === "hero" ? 52 : lod === "near" ? 30 : 10;
  const NC = hasCuff ? rowsC : 0, NB = rowsB;
  const wcMemo = new Map<number, number>();
  const Rm = (az: number) => inner(az, (edgeEl(az) + crownEl) / 2);
  const wCuff = (az: number) => { const k = Math.round(az * 1e6); let v = wcMemo.get(k); if (v === undefined) { v = hasCuff ? clamp(spec.cuff / Math.max(0.03, (crownEl - edgeEl(az)) * Rm(az)), 0.02, 0.6) : 0; wcMemo.set(k, v); } return v; };
  const rows = NC + NB;
  const aoBody: number[] = [], knBody: number[] = [];
  // the column count is constant from the brim to the start of the crown shaping (the top ~6.5 cm), and only decreases above it
  const EL0 = Math.PI / 2 - 0.065 / 0.09;
  const Wt = (el: number) => el <= EL0 ? wales0 : Math.max(10, wales0 * (Math.cos(Math.min(el, Math.PI / 2 - 0.05)) / Math.cos(EL0)) ** 0.85);
  const f = (u: number, v: number): V3 => {
    const az = v * Math.PI * 2 - Math.PI, k = u * rows, wc = wCuff(az), e0 = edgeEl(az);
    let w: number;
    if (hasCuff && k <= NC) w = wc * (k / NC); else { const vv = (k - NC) / NB; w = mix(wc, 1, vv ** 1.15); }
    const el = mix(e0, crownEl, w), s = (el - e0) * Rm(az);
    // doubled at a cuff (a lip at its top edge), single above; a soft ease in the dome so the body is not shrink-wrapped
    const step = hasCuff ? 1 - smooth(spec.cuff - 0.0022, spec.cuff + 0.0022, s) : 0;
    // the fold is a rounded roll (about 2.5 mm radius) standing proud of the doubled cuff, the ribs running over it
    const RR = 0.0032, ds = (s - spec.cuff) / (RR * 1.5), lip = hasCuff ? RR * 0.85 * Math.sqrt(Math.max(0, 1 - ds * ds)) : 0;
    const thick = K + (T0 - K) * step + lip;
    const ease = (spec.slouch > 0 ? 0.0015 : 0.0035) * smooth(0.12, 0.55, w) * (1 - smooth(0.8, 1, w));
    const rel = relief(az, el, s), fade = 1 - 0.55 * smooth(0.82, 1, w);
    // crown gather: a small dimple and six faint decrease lines radiating from the crown point
    const arcC = (crownEl - el) * Rm(az);
    const gather = -0.0022 * Math.exp(-((arcC / 0.014) ** 2)) - 0.0007 * Math.cos(6 * az + 0.4) * Math.exp(-((arcC / 0.04) ** 2)) - (jersey ? 0.0016 * Math.cos(8 * az + 1.1) * Math.exp(-((arcC / 0.05) ** 2)) : 0);
    const seam = jersey ? -0.0006 * Math.exp(-(((az - Math.PI + (az < 0 ? Math.PI * 2 : 0)) * Rm(az) / 0.0016) ** 2)) : 0;
    const r = inner(az, el) + thick + ease + GEOM_RIB * amp * rel * fade + (spec.slouch > 0 ? 0 : gather * (jersey ? 1.6 : 1)) + seam;
    aoBody.push(clamp(0.92 + 0.08 * rel, 0.3, 1)); knBody.push(Math.cos(az), Math.sin(az), s / stitchH, Wt(el));
    const d = dirOf(az, el);
    return [d[0] * r, d[1] * r, d[2] * r];
  };
  const body = surfaceGrid(rows, NA, f, { wrapV: true });
  // the fold: a half-round roll at the brim from the outer face under to the inside, so the edge is a fold and not a cut
  const aoRoll: number[] = [], knRoll: number[] = [];
  const rollN = lod === "hero" ? 10 : 5;
  const roll = surfaceGrid(rollN, NA, (u, v) => {
    const az = v * Math.PI * 2 - Math.PI, e0 = edgeEl(az), R0 = inner(az, e0), th = u * Math.PI;
    const off = T0 / 2 + (T0 / 2) * Math.cos(th), down = (T0 / 2) * Math.sin(th) * 0.9;
    const el = e0 - down / R0, r = R0 + off, d = dirOf(az, el);
    aoRoll.push(0.8 - 0.25 * Math.sin(th) * (u > 0.5 ? 1 : 0)); knRoll.push(Math.cos(az), Math.sin(az), (-Math.sin(th) * T0 * 0.5) / stitchH, Wt(e0));
    return [d[0] * r, d[1] * r, d[2] * r];
  }, { wrapV: true });
  const aoLin: number[] = [], knLin: number[] = [];
  const lining = surfaceGrid(Math.max(4, Math.round(rows / 3)), Math.max(24, Math.round(NA / 3)), (u, v) => {
    const az = v * Math.PI * 2 - Math.PI, e0 = edgeEl(az), el = mix(e0, crownEl, u * 0.4), r = inner(az, el) + 0.0003, d = dirOf(az, el);
    aoLin.push(0.55); knLin.push(Math.cos(az), Math.sin(az), (el - e0) * Rm(az) / stitchH, Wt(el));
    return [d[0] * r, d[1] * r, d[2] * r];
  }, { wrapV: true, side: "in" });
  const colour = BEANIE_COLOURS[spec.colour] ?? BEANIE_COLOURS.black!;
  const outer = (az: number, el: number) => inner(az, el) + (hasCuff ? K * 2 : K) + 0.0035 * smooth(0.12, 0.55, 0) ;
  const meshes: MeshArrays[] = [body, roll, lining];
  const aos: number[][] = [aoBody, aoRoll, aoLin], kns: number[][] = [knBody, knRoll, knLin];
  // ---- the slouch: extra knit continuing the dome's last ring, falling back and down from the crown under its own weight
  let tip: V3 = [0, head.skin(0, Math.PI / 2) + K, 0], tipDir: V3 = [0, 1, 0];
  if (spec.slouch > 0) {
    const sides = NA;
    const ring0: V3[] = [], s0: number[] = [];
    for (let i = 0; i < sides; i++) { const az = (i / sides) * Math.PI * 2 - Math.PI, d = dirOf(az, crownEl), r = inner(az, crownEl) + K + amp * 0.35; ring0.push([d[0] * r, d[1] * r, d[2] * r]); s0.push((crownEl - edgeEl(az)) * Rm(az)); }
    const c0: V3 = [0, ring0.reduce((a2, p) => a2 + p[1], 0) / sides, ring0.reduce((a2, p) => a2 + p[2], 0) / sides];
    const rel = ring0.map((p) => [p[0] - c0[0], p[2] - c0[2]] as const);
    const m = lod === "hero" ? 84 : lod === "near" ? 56 : 28, E = spec.slouch, path: V3[] = [c0], sc: number[] = [1], thinK: number[] = [1], phis: number[] = [0];
    const tipK = (t: number) => (t < 0.7 ? 1 : Math.sqrt(Math.max(0, 1 - ((t - 0.7) / 0.3) ** 2)) * 0.97 + 0.03 * (1 - t));
    const thinOf = (t: number) => 1 - 0.5 * smooth(0, 0.35, t);
    // the bag: the excess bunches wider than the ring (the body is looser than the dome), then the weight pulls it back and down
    const bagK = (t: number) => (1 + 0.24 * smooth(0, 0.4, t) * (1 - 0.35 * smooth(0.5, 1, t))) * tipK(t) * (spec.pom > 0 ? 0.92 : 1) * (1 + 0.05 * Math.sin(Math.PI * 2 * 2.3 * t + 0.8) * smooth(0.1, 0.5, t));
    const base: V3[] = [c0], ph: number[] = [0];
    let bp = c0;
    for (let i = 1; i <= m; i++) { const t = i / m, phi = 3.0 * t ** 1.1; bp = add(bp, scl([0, Math.cos(phi), -Math.sin(phi)] as V3, E / m)); base.push(bp); ph.push(phi); }
    // clearance of each station from the head shell (a lift along the up/back direction), monotone and then smoothed so nothing steps
    const lift: number[] = [0];
    for (let i = 1; i <= m; i++) {
      const t = i / m, phi = ph[i]!, k = bagK(t), th = thinOf(t);
      const ringAt = (p: V3, q: readonly [number, number]): V3 => [p[0] + q[0] * k, p[1] + Math.sin(phi) * q[1] * k * th, p[2] + Math.cos(phi) * q[1] * k * th];
      let need = 0;
      for (let g = 0; g < 160; g++) {
        const p = add(base[i]!, scl(nrm([0, 1, -0.6]), need)); let worst = Infinity;
        for (const q of rel) { const w = ringAt(p, q), r = Math.hypot(w[0], w[1], w[2]), az = Math.atan2(w[0], w[2]), el = Math.asin(clamp(w[1] / (r || 1), -1, 1)); worst = Math.min(worst, r - (outer(az, el) + 0.0008)); }
        if (worst >= 0) break; need += 0.0012;
      }
      lift.push(Math.min(Math.max(lift[i - 1]!, need), lift[i - 1]! + 0.55 * E / m));
    }
    for (let pass = 0; pass < 6; pass++) for (let i = 1; i < lift.length; i++) lift[i] = ((lift[i - 1] ?? 0) + lift[i]! * 2 + (lift[i + 1] ?? lift[i]!)) / 4;
    for (let i = 1; i <= m; i++) { const t = i / m; path.push(add(base[i]!, scl(nrm([0, 1, -0.6]), lift[i]!))); sc.push(bagK(t)); thinK.push(thinOf(t)); phis.push(ph[i]!); }
    const sack: MeshArrays = { pos: [], nor: [], ix: [] }, aoS: number[] = [], knS: number[] = [];
    for (let i = 0; i <= m; i++) for (let sd = 0; sd < sides; sd++) {
      const az = (sd / sides) * Math.PI * 2 - Math.PI, phi = phis[i]!, th = thinK[i]!, t = i / m;
      const wr = 1 + 0.085 * Math.sin(5 * az + 5 * t) * smooth(0.05, 0.4, t) + 0.04 * Math.sin(9 * az - 3 * t) * smooth(0.1, 0.6, t);   // longitudinal folds, twisting as they fall
      const k = sc[i]! * wr;
      const sl = s0[sd]! + t * E, el = Math.min(Math.PI / 2 - 0.05, crownEl + 0.7 * t);
      const ux = rel[sd]![0], uz = rel[sd]![1], l = Math.hypot(ux, uz) || 1;
      const fwd: V3 = [0, Math.sin(phi), Math.cos(phi)];
      const off = add(add(scl([1, 0, 0] as V3, ux * k), scl(fwd, uz * k * th)), [0, (ring0[sd]![1] - c0[1]) * (1 - smooth(0, 0.18, t)), 0] as V3), dirn = nrm(add(scl([1, 0, 0] as V3, ux / l), scl(fwd, (uz / l))));
      sack.pos.push(...add(path[i]!, off)); sack.nor.push(...dirn);
      aoS.push(0.95); knS.push(Math.cos(az), Math.sin(az), sl / stitchH, Wt(el));
    }
    for (let i = 0; i < m; i++) for (let sd = 0; sd < sides; sd++) { const a2 = i * sides + sd, b2 = i * sides + ((sd + 1) % sides), c2 = (i + 1) * sides + sd, d2 = (i + 1) * sides + ((sd + 1) % sides); sack.ix.push(a2, b2, c2, b2, d2, c2); }
    { const b0 = sack.pos.length / 3, last = m * sides, tn = nrm(sub(path[m]!, path[m - 1]!));
      sack.pos.push(...path[m]!); sack.nor.push(...tn); aoS.push(0.6); knS.push(1, 0, (s0[0]! + E) / stitchH, 10);
      for (let sd = 0; sd < sides; sd++) sack.ix.push(b0, last + ((sd + 1) % sides), last + sd); }
    fixWinding(sack);
    recomputeNormals(sack);
    meshes.push(sack); aos.push(aoS); kns.push(knS);
    tip = path[m]!; tipDir = nrm(sub(path[m]!, path[m - 1]!));
  }
  const knitKind = jersey ? "jersey" : spec.kind === "fisherman" ? "brioche" : "rib", ksp = knitParams(knitKind, amp, spec.yarn ?? "wool", 17, wales0);
  const knit: KnitPart = Object.assign(part("fabric", weld(meshes), colour), { ao: aos.flat(), knit: kns.flat(), knitSpec: ksp });
  const parts: Part[] = [knit];
  if (spec.pom > 0) {
    // a fluffy pom as shell fur: the same low-frequency silhouette repeated as shells, the shader (knit.ts, kind fur) discards each shell
    // against a per-strand hash, so the strands taper and the centre stays dense; no spikes, no hollow
    const seg = lod === "hero" ? 28 : lod === "near" ? 20 : 12, N = lod === "hero" ? 14 : lod === "near" ? 9 : 4, c = add(tip, scl(tipDir, spec.pom * 0.9));
    const fur: MeshArrays = { pos: [], nor: [], ix: [] }, aoP: number[] = [], knP: number[] = [];
    for (let sh = 0; sh < N; sh++) {
      const sf = sh / (N - 1), sp = sphere([0, 0, 0], spec.pom * (0.78 + 0.36 * sf), seg, 1), base = fur.pos.length / 3;
      for (let i = 0; i < sp.pos.length; i += 3) {
        const x = sp.pos[i]!, y = sp.pos[i + 1]!, z = sp.pos[i + 2]!, n3 = hash2(Math.round(x * 110), Math.round(y * 110) + Math.round(z * 90)), k = 1 + (n3 - 0.5) * 0.12;
        fur.pos.push(c[0] + x * k, c[1] + y * k, c[2] + z * k); fur.nor.push(sp.nor[i]!, sp.nor[i + 1]!, sp.nor[i + 2]!);
        aoP.push(0.35 + 0.65 * sf); knP.push(0, 0, sf, 0);
      }
      for (const v of sp.ix) fur.ix.push(v + base);
    }
    parts.push(Object.assign(part("fabric", fur, colour), { ao: aoP, knit: knP, knitSpec: knitParams("fur", 0, spec.yarn ?? "wool", 29, 900) }) as KnitPart);
  }
  // ---- diagnose
  const fs: Finding[] = [];
  let minSkin = Infinity, maxAir = 0, earDepth = 0;
  for (let i = 0; i < 90; i++) for (let j = 1; j <= 8; j++) {
    const az = (i / 90) * Math.PI * 2 - Math.PI, el = mix(edgeEl(az), crownEl, j / 9), r = inner(az, el);
    minSkin = Math.min(minSkin, r - head.skin(az, el));
    maxAir = Math.max(maxAir, r - head.skin(az, el) - head.hair(az, el) * (1 - cf) - earBump(head, az, el));
    earDepth = Math.max(earDepth, earBump(head, az, el) - (r - head.skin(az, el)));
  }
  let yLo = Infinity, yHi = -Infinity;
  for (let i = 0; i < 72; i++) { const y = edgeY(spec, head, (i / 72) * Math.PI * 2 - Math.PI); yLo = Math.min(yLo, y); yHi = Math.max(yHi, y); }
  fs.push(finding("beanie.through-skin", spec.kind, minSkin * 1000, 0, "mm", OWNER_AC.beanie, { note: "the knit's inner surface against the skin: never below 0" }));
  fs.push(finding("beanie.air-gap", spec.kind, maxAir * 1000, 4, "mm", OWNER_AC.beanie, { max: true, note: "gap between the knit and the compressed hair above the edge" }));
  fs.push(finding("beanie.ear-through", spec.kind, earDepth * 1000, 0.5, "mm", OWNER_AC.beanie, { max: true, note: "a covered ear pressing past the knit" }));
  fs.push(finding("beanie.size-band", spec.kind, spec.circ / head.bands.head, 0.85, "count", OWNER_AC.beanie, { note: "relaxed circumference over the head's: 0.85 to 0.98" }));
  fs.push(finding("beanie.size-band.max", spec.kind, spec.circ / head.bands.head, 0.98, "count", OWNER_AC.beanie, { max: true }));
  fs.push(finding("beanie.stretch", spec.kind, stretch, 0.25, "count", OWNER_AC.beanie, { max: true, note: "stretch over the head with its hair, at most 25 % (U: rib knits take far more, comfort and fit limit it)" }));
  fs.push(finding("beanie.brim-level", spec.kind, (yHi - yLo) * 1000, 36, "mm", OWNER_AC.beanie, { max: true, note: "front-to-nape rise of the brim: nearly level, at most 36 mm (S: product photos)" }));
  if (hasCuff) fs.push(finding("beanie.cuff-thickness", spec.kind, 2 * K * 1000, 4, "mm", OWNER_AC.beanie, { note: "a doubled cuff is 4 mm or more (S: knit pattern pages; 6-10 mm typical)" }));
  const exit: V3[] = [];
  for (let i = 0; i < 96; i++) { const az = (i / 96) * Math.PI * 2 - Math.PI, el = edgeEl(az), d = dirOf(az, el), r = outer(az, el); exit.push([d[0] * r, d[1] * r, d[2] * r]); }
  return {
    spec, parts, layer: ACCESSORY_LAYER.beanie, key: beanieKey(spec, head, lod), findings: fs, triangles: parts.reduce((s, p) => s + p.ix.length / 3, 0),
    info: { stretch, hairCompress: cf, edgeEl, inner, outer, exit, crownEl },
  };
}

/** Hair against the knit (SYSTEM section 9): strands above the edge must stay inside the knit's inner surface; below it they leave freely.
 *  Points are head-space strand vertices. Reports the count and worst depth of those through the knit (rule beanie.hair-through). */
export function beanieHairThrough(b: BeanieBuild, head: HeadModel, points: readonly V3[], tol = 0.0005): Finding {
  let n = 0, worst = 0;
  for (const p of points) {
    const r = Math.hypot(p[0], p[1], p[2]), az = Math.atan2(p[0], p[2]), el = Math.asin(clamp(p[1] / (r || 1), -1, 1));
    if (el < b.info.edgeEl(az) + 0.003 || el > b.info.crownEl) continue;
    const d = r - b.info.inner(az, el);
    if (d > tol && r < b.info.outer(az, el) + 0.02) { n++; worst = Math.max(worst, d); }
  }
  void head;
  return finding("beanie.hair-through", `${b.spec.kind}`, n, 0, "count", OWNER_AC.beanie, { max: true, note: `worst ${(worst * 1000).toFixed(1)} mm into the knit (hair engineer's strand clearance against the beanie shell)` });
}
export { sub };

/** The head with its hair as it lies under this beanie (SYSTEM section 9, hair.tuck under a hat): above the edge the groom is
 *  compressed flat to the knit's inner surface; below it the hair is free and flares out at the edge and nape. A stand-in for
 *  the hair engineer's shell compression, so a studio stand shows what the knit sits on. */
export function underBeanie(head: HeadModel, b: BeanieBuild): HeadModel {
  const hair = (az: number, el: number): number => {
    const e0 = b.info.edgeEl(az), free = head.hair(az, el);
    if (el >= e0) return Math.max(0, Math.min(free, b.info.inner(az, Math.min(el, b.info.crownEl)) - head.skin(az, el) - 0.0004));
    const k = smooth(0, 0.18, e0 - el);   // 0 right at the edge (compressed), 1 below it (free)
    return mix(Math.max(0, Math.min(free, b.info.inner(az, e0) - head.skin(az, e0) - 0.0004)), free, k);
  };
  return { ...head, hair, earPress: b.spec.ears === "covered" ? 0.62 : 1 };
}
