// Beanies (SYSTEM.md section 12, DESIGN.md 3.2; owner priority). A knit shell over the head and its hair: the hair
// compresses under the knit (more the tighter the stretch), strands leave at the edge and the nape, the knit tents over
// the ears when it covers them, and nothing pokes through (hair stays inside the knit's inner surface above the edge).
// The shell is read from the head model (skin + hair volume, SYSTEM section 8 bands), so a head of any circumference gets
// its own beanie. Rib pitch and knit thickness are real (mm), the cuff is a folded double layer with a rolled edge.
// Kinds: cuffed (the classic), watch (no cuff), slouch (a sack falling back), fisherman (short, above the ears), pom.
import { publishedStream } from "../../species.ts";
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
/** The kinds the seed pool may draw: only a kind that has passed the critic round (7 of 10 on shape and material, both heads) ships.
 *  The others still build in the studio, they are just never seeded. Add a kind here when it passes. */
export const BEANIE_SHIPPED: readonly BeanieKind[] = [];
const S = (seed: unknown, f: string) => publishedStream(seed, f);
const KIND_W: Readonly<Record<Sex, readonly (readonly [BeanieKind, number])[]>> = {
  f: [["cuffed", 0.4], ["watch", 0.12], ["slouch", 0.14], ["fisherman", 0.12], ["pom", 0.22]],
  m: [["cuffed", 0.5], ["watch", 0.22], ["slouch", 0.08], ["fisherman", 0.15], ["pom", 0.05]],
};
const COLOUR_W: readonly (readonly [string, number])[] = [["black", 0.34], ["charcoal", 0.14], ["grey-marl", 0.1], ["cream", 0.07], ["navy", 0.09], ["burgundy", 0.05], ["forest", 0.04], ["mustard", 0.04], ["pink", 0.04], ["cobalt", 0.04], ["rust", 0.05]];
/** A seeded beanie or null. `headCirc` (m) sizes it (the person's head band); `cold` raises the odds (weather prior, default 1). */
export function seedBeanie(seed: unknown, ctx: { frame: Sex; headCirc: number; cluster?: Cluster; cold?: number; hasHair?: boolean; pool?: readonly BeanieKind[] }): BeanieSpec | null {
  const pool = ctx.pool ?? BEANIE_SHIPPED;
  if (pool.length === 0) return null;   // nothing has passed yet: no beanie is rolled (every draw is from its own labelled stream, so no other draw moves)
  const cl = ctx.cluster ?? "none";
  if (S(seed, "accessories.beanie").f() >= Math.min(0.95, pWear("beanie", ctx.frame, cl) * (ctx.cold ?? 1))) return null;
  const r = S(seed, "accessories.beanie.build"), kind = pickW(r, KIND_W[ctx.frame].filter(([k]) => pool.includes(k)));
  const knit: BeanieKnit = kind === "fisherman" ? "chunky-rib" : r.f() < 0.08 ? "jersey" : r.f() < 0.15 ? "chunky-rib" : "rib";
  const stretch = 0.08 + 0.07 * r.f();
  return {
    kind, knit, colour: pickW(r, COLOUR_W), circ: +(ctx.headCirc * (1 - stretch)).toFixed(4),
    cuff: kind === "cuffed" || kind === "pom" ? +(0.06 + 0.02 * r.f()).toFixed(4) : kind === "fisherman" ? +(0.04 + 0.015 * r.f()).toFixed(4) : kind === "slouch" && r.f() < 0.4 ? 0.04 : 0,
    pitch: knit === "chunky-rib" ? +(0.008 + 0.003 * r.f()).toFixed(4) : knit === "jersey" ? 0.0022 : +(0.0062 + 0.0025 * r.f()).toFixed(4),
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
  const front = L.brow + (fish ? 0.015 : 0.009) + s.lift;   // seated: the lower edge just above the eyebrows (the owner: pull them down)
  const side = fish ? L.earTop - 0.004 + s.lift : cov ? Math.min(front, L.earTop - 0.022) + s.lift : Math.min(front, L.earTop - 0.004) + s.lift;   // over the top of the ears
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
  const T0 = hasCuff ? 2.8 * K : jersey ? K * 2.4 : K * 1.15;   // thickness at the brim: a doubled knit at a cuff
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
    const RR = 0.0046, ds = (s - spec.cuff) / (RR * 2.8), lip = hasCuff && Math.abs(ds) < 1 ? RR * 1.1 * Math.cos(ds * Math.PI / 2) ** 2 : 0;   // smooth: a sqrt profile has an infinite slope at its edges, a bright hairline
    const tuck = hasCuff ? 0.55 + 0.45 * smooth(0, 0.016, s) : 1;   // the hem tucks toward the head (the lowest 14 mm of the cuff thins), so the cuff does not flare into a pillbox
    const thick = K + (T0 - K) * step * tuck + lip;
    const ease = (spec.slouch > 0 ? 0.0015 : 0.0018) * smooth(0.12, 0.55, w) * (1 - smooth(0.8, 1, w));
    const rel = relief(az, el, s), fade = 1 - 0.55 * smooth(0.82, 1, w);
    // crown gather: a small dimple and six faint decrease lines radiating from the crown point
    const arcC = (crownEl - el) * Rm(az);
    const gather = -0.0003 * Math.exp(-((arcC / 0.014) ** 2)) - 0.0007 * Math.cos(6 * az + 0.4) * Math.exp(-((arcC / 0.04) ** 2)) ;
    const seam = jersey ? -0.0006 * Math.exp(-(((az - Math.PI + (az < 0 ? Math.PI * 2 : 0)) * Rm(az) / 0.0016) ** 2)) : 0;
    const r = inner(az, el) + thick + ease + GEOM_RIB * amp * rel * fade + (spec.slouch > 0 ? 0 : gather * (jersey ? 1.6 : 1)) + seam;
    aoBody.push(clamp((0.92 + 0.08 * rel) * (0.7 + 0.3 * smooth(0, 0.014, s)), 0.3, 1)); knBody.push(Math.cos(az), Math.sin(az), s / stitchH, Wt(el));
    const d = dirOf(az, el);
    return [d[0] * r, d[1] * r, d[2] * r];
  };
  const body = surfaceGrid(rows, NA, f, { wrapV: true });
  {   // near the crown the rings shrink to nothing and finite-difference normals go unstable (a shading pinch): blend toward the dome's radial normal
    for (let i = 0; i < body.pos.length / 3; i++) {
      const x = body.pos[i * 3]!, y = body.pos[i * 3 + 1]!, z = body.pos[i * 3 + 2]!, r = Math.hypot(x, y, z) || 1, el = Math.asin(clamp(y / r, -1, 1)), w = smooth(1.22, 1.5, el) * (spec.slouch > 0 ? 0 : 1);
      if (w <= 0) continue;
      const nx = body.nor[i * 3]! * (1 - w) + (x / r) * w, ny = body.nor[i * 3 + 1]! * (1 - w) + (y / r) * w, nz = body.nor[i * 3 + 2]! * (1 - w) + (z / r) * w, l = Math.hypot(nx, ny, nz) || 1;
      body.nor[i * 3] = nx / l; body.nor[i * 3 + 1] = ny / l; body.nor[i * 3 + 2] = nz / l;
    }
  }
  // the fold: a half-round roll at the brim from the outer face under to the inside, so the edge is a fold and not a cut
  const aoRoll: number[] = [], knRoll: number[] = [];
  const rollN = lod === "hero" ? 10 : 5;
  const roll = surfaceGrid(rollN, NA, (u, v) => {
    const az = v * Math.PI * 2 - Math.PI, e0 = edgeEl(az), R0 = inner(az, e0), th = u * Math.PI;
    const T0e = hasCuff ? K + (T0 - K) * 0.55 : T0, off = T0e / 2 + (T0e / 2) * Math.cos(th), down = (T0e / 2) * Math.sin(th) * 0.9;
    const el = e0 - down / R0, r = R0 + off, d = dirOf(az, el);
    if (u === 0) { const j = Math.round(v * NA) % NA; aoRoll.push(aoBody[j]!); knRoll.push(knBody[j * 4]!, knBody[j * 4 + 1]!, knBody[j * 4 + 2]!, knBody[j * 4 + 3]!); return [body.pos[j * 3]!, body.pos[j * 3 + 1]!, body.pos[j * 3 + 2]!]; }   // the roll starts on the body's own first ring: one surface
    aoRoll.push(0.8 - 0.25 * Math.sin(th) * (u > 0.5 ? 1 : 0)); knRoll.push(Math.cos(az), Math.sin(az), (-th * T0 * 0.5) / stitchH, Wt(e0));
    return [d[0] * r, d[1] * r, d[2] * r];
  }, { wrapV: true });
  const aoLin: number[] = [], knLin: number[] = [];
  const capM: MeshArrays = { pos: [], nor: [], ix: [] }, aoCap: number[] = [], knCap: number[] = [];
  if (spec.slouch <= 0) {   // the crown ring closes into a pole: a fan, so the surface has no boundary there
    const lr = rows * NA; let cx = 0, cy = 0, cz = 0;
    for (let j = 0; j < NA; j++) { const v = (lr + j) * 3; cx += body.pos[v]! / NA; cy += body.pos[v + 1]! / NA; cz += body.pos[v + 2]! / NA; capM.pos.push(body.pos[v]!, body.pos[v + 1]!, body.pos[v + 2]!); capM.nor.push(body.nor[v]!, body.nor[v + 1]!, body.nor[v + 2]!); aoCap.push(aoBody[lr + j]!); knCap.push(knBody[(lr + j) * 4]!, knBody[(lr + j) * 4 + 1]!, knBody[(lr + j) * 4 + 2]!, knBody[(lr + j) * 4 + 3]!); }
    capM.pos.push(cx, cy, cz); capM.nor.push(0, 1, 0); aoCap.push(aoBody[lr]!); knCap.push(1, 0, knBody[lr * 4 + 2]!, 10);
    for (let j = 0; j < NA; j++) capM.ix.push(NA, (j + 1) % NA, j);
    fixWinding(capM);
  }
  const lining = surfaceGrid(Math.max(4, Math.round(rows / 3)), NA, (u, v) => {
    const az = v * Math.PI * 2 - Math.PI, e0 = edgeEl(az), el = mix(e0, crownEl, u * 0.4), r = inner(az, el) + (u > 0 ? 0.0003 : 0), d = dirOf(az, el);   // (its first ring is the roll's last)
    aoLin.push(0.55); knLin.push(Math.cos(az), Math.sin(az), -(Math.PI * T0 * 0.5 + (el - e0) * Rm(az)) / stitchH, Wt(el));
    return [d[0] * r, d[1] * r, d[2] * r];
  }, { wrapV: true, side: "in" });
  const colour = BEANIE_COLOURS[spec.colour] ?? BEANIE_COLOURS.black!;
  const outer = (az: number, el: number) => inner(az, el) + (hasCuff ? K * 2 : K) + 0.0035 * smooth(0.12, 0.55, 0) ;
  const meshes: MeshArrays[] = [body, roll, lining];
  const aos: number[][] = [aoBody, aoRoll, aoLin], kns: number[][] = [knBody, knRoll, knLin];
  if (capM.ix.length) { meshes.push(capM); aos.push(aoCap); kns.push(knCap); }
  // ---- the slouch: extra knit continuing the dome's last ring, falling back and down from the crown under its own weight
  let tip: V3 = [0, head.skin(0, Math.PI / 2) + K, 0], tipDir: V3 = [0, 1, 0];
  let settleMs = 0;
  if (spec.slouch > 0) {
    // the slouch is one surface with the dome: a short position-based cloth settle (build time, from the recipe and the seed, nothing baked).
    // A tube leaves the dome's last ring, rises, and falls under gravity against the head and the knit body; stretch is stiff, bending
    // stiffness follows the knit gauge (chunky knit holds its shape), the tip ring is tapered shut.
    const t0 = typeof performance !== "undefined" ? performance.now() : 0;
    const sides = NA, E = spec.slouch;
    const ring0: V3[] = [], s0: number[] = [];
    // the sack's first ring IS the dome's last ring (the same positions, read back from the dome's mesh), so there is one surface and no slit
    const lastRow = rows * NA;
    for (let i = 0; i < sides; i++) { const v = (lastRow + i) * 3; ring0.push([body.pos[v]!, body.pos[v + 1]!, body.pos[v + 2]!]); s0.push(knBody[(lastRow + i) * 4 + 2]! * stitchH); }
    const c0: V3 = [ring0.reduce((a2, p) => a2 + p[0], 0) / sides, ring0.reduce((a2, p) => a2 + p[1], 0) / sides, ring0.reduce((a2, p) => a2 + p[2], 0) / sides];
    const S = lod === "hero" ? 56 : lod === "near" ? 40 : 24, M = lod === "hero" ? 36 : lod === "near" ? 26 : 14, steps = lod === "hero" ? 100 : lod === "near" ? 80 : 50;
    const tipK = (t: number) => (t < 0.72 ? 1 : Math.sqrt(Math.max(0, 1 - ((t - 0.72) / 0.28) ** 2)) * 0.97 + 0.03 * (1 - t));
    const bulge = (t: number) => (1 + 0.2 * smooth(0, 0.35, t)) * tipK(t) * (spec.pom > 0 ? 0.94 : 1);
    const N = (M + 1) * S, X = new Float64Array(N * 3), P = new Float64Array(N * 3), seg = E / M;
    const id = (r: number, c: number) => r * S + ((c % S) + S) % S;
    for (let r = 0; r <= M; r++) for (let c = 0; c < S; c++) {
      const t = r / M, rp = ring0[Math.round((c / S) * sides) % sides]!, k = bulge(t), j = id(r, c) * 3;
      // a small deterministic lean backward breaks the symmetry so the tube folds over the back, not over its own front
      X[j] = c0[0] + (rp[0] - c0[0]) * k; X[j + 1] = rp[1] + t * E; X[j + 2] = c0[2] + (rp[2] - c0[2]) * k - 0.1 * t * t * E;
      P[j] = X[j]!; P[j + 1] = X[j + 1]!; P[j + 2] = X[j + 2]!;
    }
    type Con = [number, number, number, number];   // a, b, rest, stiffness
    const cons: Con[] = [], rest = (a2: number, b2: number) => Math.hypot(X[a2 * 3]! - X[b2 * 3]!, X[a2 * 3 + 1]! - X[b2 * 3 + 1]!, X[a2 * 3 + 2]! - X[b2 * 3 + 2]!);
    const kb = clamp(0.08 + 40 * K, 0.1, 0.5);   // bending stiffness from the knit thickness (U: chunky knit stands, fine knit flops)
    for (let r = 0; r <= M; r++) for (let c = 0; c < S; c++) {
      const a2 = id(r, c);
      cons.push([a2, id(r, c + 1), rest(a2, id(r, c + 1)), 1], [a2, id(r, c + 2), rest(a2, id(r, c + 2)), 0.8]);
      if (r < M) cons.push([a2, id(r + 1, c), seg, 1], [a2, id(r + 1, c + 1), rest(a2, id(r + 1, c + 1)), 0.6], [a2, id(r + 1, c - 1), rest(a2, id(r + 1, c - 1)), 0.6]);
      if (r < M - 1) cons.push([a2, id(r + 2, c), 2 * seg, clamp(kb * (1.6 - 1.5 * r / M) + (r < 4 ? 0.5 : 0), 0.04, 0.95)]);
    }
    const nc = cons.length, CA = new Int32Array(nc), CB = new Int32Array(nc), CR = new Float64Array(nc), CK = new Float64Array(nc);
    cons.forEach((c, i) => { CA[i] = c[0]; CB[i] = c[1]; CR[i] = c[2]; CK[i] = c[3]; });
    const pin = (a2: number) => a2 < S;
    const clr = 0.0012 + K * 0.5, g = 9.8, dt = 1 / 60;
    // the collider as a table (the head model is costly per call): outer(az, el) on a 144 x 48 grid, bilinear
    const GA = 144, GE = 48, EL0c = -0.5, EL1c = Math.PI / 2, tab = new Float64Array((GA + 1) * (GE + 1));
    for (let i = 0; i <= GA; i++) for (let j = 0; j <= GE; j++) tab[i * (GE + 1) + j] = outer((i / GA) * Math.PI * 2 - Math.PI, EL0c + (j / GE) * (EL1c - EL0c));
    const lookup = (az: number, el: number) => {
      const u = ((az + Math.PI) / (Math.PI * 2)) * GA, v = clamp((el - EL0c) / (EL1c - EL0c), 0, 1) * GE, i = Math.min(GA - 1, Math.max(0, Math.floor(u))), j = Math.min(GE - 1, Math.floor(v)), fu = u - i, fv = v - j;
      const a0 = tab[i * (GE + 1) + j]!, a1 = tab[(i + 1) * (GE + 1) + j]!, b0 = tab[i * (GE + 1) + j + 1]!, b1 = tab[(i + 1) * (GE + 1) + j + 1]!;
      return (a0 * (1 - fu) + a1 * fu) * (1 - fv) + (b0 * (1 - fu) + b1 * fu) * fv;
    };
    const project = (a2: number) => { const j = a2 * 3, x = X[j]!, y = X[j + 1]!, z = X[j + 2]!, r = Math.hypot(x, y, z) || 1e-9, lim = lookup(Math.atan2(x, z), Math.asin(clamp(y / r, -1, 1))) + clr; if (r < lim) { const f = lim / r; X[j] = x * f; X[j + 1] = y * f; X[j + 2] = z * f; } };
    for (let a2 = S; a2 < N; a2++) { project(a2); P[a2 * 3] = X[a2 * 3]!; P[a2 * 3 + 1] = X[a2 * 3 + 1]!; P[a2 * 3 + 2] = X[a2 * 3 + 2]!; }
    for (let st = 0; st < steps; st++) {
      const ramp = Math.min(1, (st + 1) / (steps * 0.25));   // gravity eases in, so the fold forms smoothly
      for (let a2 = 0; a2 < N; a2++) {
        if (pin(a2)) continue; const j = a2 * 3;
        const cv = (v: number) => clamp(v * 0.97, -0.004, 0.004), vx = cv(X[j]! - P[j]!), vy = cv(X[j + 1]! - P[j + 1]!), vz = cv(X[j + 2]! - P[j + 2]!);
        P[j] = X[j]!; P[j + 1] = X[j + 1]!; P[j + 2] = X[j + 2]!;
        X[j] = X[j]! + vx; X[j + 1] = X[j + 1]! + vy - g * ramp * dt * dt; X[j + 2] = X[j + 2]! + vz - 0.45 * g * ramp * dt * dt;   // the slouch is pulled back (the head tilt, the wearer's habit)
      }
      for (let it = 0; it < 4; it++) {
        for (let ci = 0; ci < nc; ci++) {
          const a2 = CA[ci]!, b2 = CB[ci]!, rl = CR[ci]!, kk = CK[ci]!;
          const ja = a2 * 3, jb = b2 * 3, dx = X[jb]! - X[ja]!, dy = X[jb + 1]! - X[ja + 1]!, dz = X[jb + 2]! - X[ja + 2]!, d = Math.sqrt(dx * dx + dy * dy + dz * dz) || 1e-9;
          const w = (d - rl) / d * kk * 0.5, wa = a2 < S ? 0 : b2 < S ? 2 : 1, wb = b2 < S ? 0 : a2 < S ? 2 : 1;
          X[ja] = X[ja]! + dx * w * wa; X[ja + 1] = X[ja + 1]! + dy * w * wa; X[ja + 2] = X[ja + 2]! + dz * w * wa;
          X[jb] = X[jb]! - dx * w * wb; X[jb + 1] = X[jb + 1]! - dy * w * wb; X[jb + 2] = X[jb + 2]! - dz * w * wb;
        }
        if (it === 0 || it === 3) for (let a2 = S; a2 < N; a2++) {   // the head and the knit body are the collider (radial push-out)
          const j = a2 * 3, x = X[j]!, y = X[j + 1]!, z = X[j + 2]!, r = Math.hypot(x, y, z) || 1e-9;
          const az = Math.atan2(x, z), el = Math.asin(clamp(y / r, -1, 1)), lim = lookup(az, el) + clr;
          if (r < lim) { const f = lim / r; X[j] = x * f; X[j + 1] = y * f; X[j + 2] = z * f; }
        }
      }
      // follow-the-leader: the fabric does not stretch along its length (a long hanging chain would otherwise drift under Gauss-Seidel)
      for (let r = 1; r <= M; r++) for (let c = 0; c < S; c++) {
        const a2 = id(r - 1, c) * 3, b2 = id(r, c) * 3, dx = X[b2]! - X[a2]!, dy = X[b2 + 1]! - X[a2 + 1]!, dz = X[b2 + 2]! - X[a2 + 2]!, d = Math.sqrt(dx * dx + dy * dy + dz * dz) || 1e-9;
        if (d > seg * 1.02) { const f = seg * 1.02 / d; X[b2] = X[a2]! + dx * f; X[b2 + 1] = X[a2 + 1]! + dy * f; X[b2 + 2] = X[a2 + 2]! + dz * f; }
      }
    }
    // upsample the settled grid to the visual grid (Catmull-Rom round and along)
    const at = (r: number, c: number, k: number) => X[id(clamp(r, 0, M), c) * 3 + k]!;
    const rowsV = lod === "hero" ? 84 : lod === "near" ? 56 : 28, sack: MeshArrays = { pos: [], nor: [], ix: [] }, aoS: number[] = [], knS: number[] = [];
    const wC = Wt(crownEl);
    for (let i = 0; i <= rowsV; i++) for (let sd = 0; sd < sides; sd++) {
      const rr = (i / rowsV) * M, r1 = Math.min(Math.floor(rr), M - 1), tr = rr - r1, cc = (sd / sides) * S, c1 = Math.floor(cc), tc = cc - c1, t = i / rowsV;
      const q: number[] = [];
      for (let k = 0; k < 3; k++) {   // bilinear: a cubic overshoots across a folded grid and shreds it
        const row = (r: number) => at(r, c1, k) * (1 - tc) + at(r, c1 + 1, k) * tc;
        q.push(row(r1) * (1 - tr) + row(r1 + 1) * tr);
      }
      if (i === 0) { const rp = ring0[sd]!; q[0] = rp[0]; q[1] = rp[1]; q[2] = rp[2]; }   // the shared ring, exactly
      sack.pos.push(q[0]!, q[1]!, q[2]!); sack.nor.push(0, 1, 0);
      aoS.push(0.95); knS.push(Math.cos((sd / sides) * Math.PI * 2 - Math.PI), Math.sin((sd / sides) * Math.PI * 2 - Math.PI), (s0[sd]! + t * E) / stitchH, wC);
    }
    for (let i = 0; i < rowsV; i++) for (let sd = 0; sd < sides; sd++) { const a2 = i * sides + sd, b2 = i * sides + ((sd + 1) % sides), c2 = (i + 1) * sides + sd, d2 = (i + 1) * sides + ((sd + 1) % sides); sack.ix.push(a2, b2, c2, b2, d2, c2); }
    let tipP: [number, number, number] = [0, 0, 0];
    { const b0 = sack.pos.length / 3, last = rowsV * sides;
      for (let sd = 0; sd < sides; sd++) for (let k = 0; k < 3; k++) tipP[k] = tipP[k]! + sack.pos[(last + sd) * 3 + k]! / sides;
      sack.pos.push(...tipP); sack.nor.push(0, 1, 0); aoS.push(0.6); knS.push(1, 0, (s0[0]! + E) / stitchH, 10);
      for (let sd = 0; sd < sides; sd++) sack.ix.push(b0, last + ((sd + 1) % sides), last + sd); }
    {   // one handedness for the whole sheet, decided on its first rows (outward from the tube's axis): a per-triangle fix would shred a folded sheet
      let sgn = 0;
      for (let t = 0; t < rowsV * sides * 6 && t < 4 * sides * 6; t += 3) {
        const a2 = sack.ix[t]! * 3, b2 = sack.ix[t + 1]! * 3, c2 = sack.ix[t + 2]! * 3, P = sack.pos;
        const e1: V3 = [P[b2]! - P[a2]!, P[b2 + 1]! - P[a2 + 1]!, P[b2 + 2]! - P[a2 + 2]!], e2: V3 = [P[c2]! - P[a2]!, P[c2 + 1]! - P[a2 + 1]!, P[c2 + 2]! - P[a2 + 2]!];
        const g: V3 = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]];
        sgn += g[0] * (P[a2]! - c0[0]) + g[2] * (P[a2 + 2]! - c0[2]);
      }
      if (sgn < 0) for (let t = 0; t < sack.ix.length; t += 3) { const x = sack.ix[t + 1]!; sack.ix[t + 1] = sack.ix[t + 2]!; sack.ix[t + 2] = x; }
    }
    recomputeNormals(sack);
    meshes.push(sack); aos.push(aoS); kns.push(knS);
    const tipPrev: [number, number, number] = [0, 0, 0]; for (let sd = 0; sd < sides; sd++) for (let k = 0; k < 3; k++) tipPrev[k] = tipPrev[k]! + sack.pos[((rowsV - 3) * sides + sd) * 3 + k]! / sides;
    tip = tipP; tipDir = nrm(sub(tipP, tipPrev));
    settleMs = (typeof performance !== "undefined" ? performance.now() : 0) - t0;
  }
  const knitKind = jersey ? "jersey" : spec.kind === "fisherman" ? "brioche" : "rib", ksp = knitParams(knitKind, amp, spec.yarn ?? "wool", 17, wales0);
  const welded = weld(meshes);
  {   // one surface: where the dome meets the sack the vertices coincide, so their normals are averaged (no shading seam)
    const acc = new Map<string, number[]>(), key = (i: number) => `${Math.round(welded.pos[i * 3]! * 2e4)},${Math.round(welded.pos[i * 3 + 1]! * 2e4)},${Math.round(welded.pos[i * 3 + 2]! * 2e4)}`;
    const nv = welded.pos.length / 3;
    for (let i = 0; i < nv; i++) { const k = key(i), a2 = acc.get(k) ?? [0, 0, 0, 0]; a2[0]! += welded.nor[i * 3]!; a2[1]! += welded.nor[i * 3 + 1]!; a2[2]! += welded.nor[i * 3 + 2]!; a2[3]!++; acc.set(k, a2); }
    for (let i = 0; i < nv; i++) { const a2 = acc.get(key(i))!; if (a2[3]! < 2) continue; const l = Math.hypot(a2[0]!, a2[1]!, a2[2]!) || 1; welded.nor[i * 3] = a2[0]! / l; welded.nor[i * 3 + 1] = a2[1]! / l; welded.nor[i * 3 + 2] = a2[2]! / l; }
  }
  const knit: KnitPart = Object.assign(part("fabric", welded, colour), { ao: aos.flat(), knit: kns.flat(), knitSpec: ksp });
  const parts: Part[] = [knit];
  if (lod !== "mid") {
    // the fibre halo: loose fibres standing off the knit, each one a thin tapered triangle (base 0.3 mm, 2-3.5 mm long, leaning along the
    // surface, curved), scattered over the dome from the body's own mesh by a hash of the spec. Two triangles each (both faces). Cost:
    // 3600 fibres near / 6000 hero = 7.2k / 12k triangles. It is the silhouette fuzz: the edge stops reading as vinyl.
    const nF = lod === "hero" ? 6000 : 3600, fib: MeshArrays = { pos: [], nor: [], ix: [] }, aoF: number[] = [], seedF = Math.round(spec.circ * 1e4 + spec.pitch * 1e6 + spec.knitT * 1e6);
    const rnd = (i: number, k: number) => hash2(i * 7 + k, seedF + k * 131);
    const colsB = NA, rowsB2 = rows;
    for (let i = 0; i < nF; i++) {
      const rr = Math.min(rowsB2 - 1, Math.floor(rnd(i, 1) * rowsB2)), cc = Math.floor(rnd(i, 2) * colsB), fu = rnd(i, 3), fv = rnd(i, 4);
      const at = (r: number, c: number, o: number) => body.pos[(r * NA + (c % NA)) * 3 + o]!, nt = (r: number, c: number, o: number) => body.nor[(r * NA + (c % NA)) * 3 + o]!;
      const P: [number, number, number] = [0, 0, 0], Nn: [number, number, number] = [0, 0, 0];
      for (let o = 0; o < 3; o++) {
        P[o] = (at(rr, cc, o) * (1 - fu) + at(rr, cc + 1, o) * fu) * (1 - fv) + (at(rr + 1, cc, o) * (1 - fu) + at(rr + 1, cc + 1, o) * fu) * fv;
        Nn[o] = (nt(rr, cc, o) * (1 - fu) + nt(rr, cc + 1, o) * fu) * (1 - fv) + (nt(rr + 1, cc, o) * (1 - fu) + nt(rr + 1, cc + 1, o) * fu) * fv;
      }
      const n = nrm(Nn), up: V3 = Math.abs(n[1]) > 0.9 ? [1, 0, 0] : [0, 1, 0];
      const t1 = nrm([n[1] * up[2] - n[2] * up[1], n[2] * up[0] - n[0] * up[2], n[0] * up[1] - n[1] * up[0]]), t2: V3 = [n[1] * t1[2] - n[2] * t1[1], n[2] * t1[0] - n[0] * t1[2], n[0] * t1[1] - n[1] * t1[0]];
      const ang = rnd(i, 5) * Math.PI * 2, lean = 0.5 + 0.9 * rnd(i, 6), L = (0.0022 + 0.0014 * rnd(i, 7)) * (0.55 + 0.95 * rnd(1000 + Math.floor(cc / 14), 9 + Math.floor(rr / 6) * 17)), w = 0.0003 * (0.7 + 0.6 * rnd(i, 8));
      const dir: V3 = [t1[0] * Math.cos(ang) + t2[0] * Math.sin(ang), t1[1] * Math.cos(ang) + t2[1] * Math.sin(ang), t1[2] * Math.cos(ang) + t2[2] * Math.sin(ang)];
      const tip: V3 = [P[0] + n[0] * L + dir[0] * L * lean * 0.6, P[1] + n[1] * L + dir[1] * L * lean * 0.6, P[2] + n[2] * L + dir[2] * L * lean * 0.6];
      const side: V3 = [dir[1] * n[2] - dir[2] * n[1], dir[2] * n[0] - dir[0] * n[2], dir[0] * n[1] - dir[1] * n[0]];
      const b0: V3 = [P[0] - n[0] * 0.0004 + side[0] * w, P[1] - n[1] * 0.0004 + side[1] * w, P[2] - n[2] * 0.0004 + side[2] * w], b1: V3 = [P[0] - n[0] * 0.0004 - side[0] * w, P[1] - n[1] * 0.0004 - side[1] * w, P[2] - n[2] * 0.0004 - side[2] * w];
      const base = fib.pos.length / 3;
      for (const q of [b0, b1, tip]) { fib.pos.push(q[0], q[1], q[2]); fib.nor.push(n[0], n[1], n[2]); }
      aoF.push(0.7, 0.7, 1);
      fib.ix.push(base, base + 1, base + 2, base + 1, base, base + 2);
    }
    parts.push(Object.assign(part("fabric", fib, [Math.min(1, colour[0] * 1.03 + 0.004), Math.min(1, colour[1] * 1.03 + 0.004), Math.min(1, colour[2] * 1.03 + 0.004)] as V3), { ao: aoF }) as KnitPart);
  }
  if (spec.pom > 0) {
    // a fluffy pom as shell fur: the same low-frequency silhouette repeated as shells, the shader (knit.ts, kind fur) discards each shell
    // against a per-strand hash, so the strands taper and the centre stays dense; no spikes, no hollow
    const seg = lod === "hero" ? 28 : lod === "near" ? 20 : 12, N = lod === "hero" ? 14 : lod === "near" ? 9 : 4, c = add(tip, scl(tipDir, spec.pom * 0.62));   // sunk into the crown: seated, no float
    const fur: MeshArrays = { pos: [], nor: [], ix: [] }, aoP: number[] = [], knP: number[] = [];
    for (let sh = 0; sh < N; sh++) {
      const sf = sh / (N - 1), sp = sphere([0, 0, 0], spec.pom * (0.86 + 0.22 * sf), seg, 1), base = fur.pos.length / 3;
      for (let i = 0; i < sp.pos.length; i += 3) {
        const x = sp.pos[i]!, y = sp.pos[i + 1]!, z = sp.pos[i + 2]!, n3 = hash2(Math.round(x * 110), Math.round(y * 110) + Math.round(z * 90)), k = 1 + (n3 - 0.5) * 0.12;
        fur.pos.push(c[0] + x * k, c[1] + y * k, c[2] + z * k); fur.nor.push(sp.nor[i]!, sp.nor[i + 1]!, sp.nor[i + 2]!);
        aoP.push(0.35 + 0.65 * sf); knP.push(0, 0, sf, 0);
      }
      for (const v of sp.ix) fur.ix.push(v + base);
    }
    parts.push(Object.assign(part("fabric", fur, colour), { ao: aoP, knit: knP, knitSpec: knitParams("fur", 0, spec.yarn ?? "wool", 29, 700) }) as KnitPart);
  }
  // ---- topology checks on the knit surface: open edges (positions merged) and flipped stitch frames
  const topo = (() => {
    const m = welded, nv = m.pos.length / 3, ids = new Map<string, number>(), vid: number[] = [], owner: number[] = [];
    meshes.forEach((mm, mi) => { for (let i = 0; i < mm.pos.length / 3; i++) owner.push(mi); });
    for (let i = 0; i < nv; i++) { const k = `${Math.round(m.pos[i * 3]! * 2e4)},${Math.round(m.pos[i * 3 + 1]! * 2e4)},${Math.round(m.pos[i * 3 + 2]! * 2e4)}`; let id = ids.get(k); if (id === undefined) { id = ids.size; ids.set(k, id); } vid.push(id); }
    const lastLin = new Set<number>(); { const base = (body.pos.length + roll.pos.length) / 3, per = NA, rowsL = lining.pos.length / 3 / per; for (let j = 0; j < per; j++) lastLin.add(vid[base + (rowsL - 1) * per + j]!); }
    const edges = new Map<string, number>(), tri0: number[] = [0];
    for (const mm of meshes) tri0.push(tri0[tri0.length - 1]! + mm.ix.length);
    const sgn: number[] = [], mesh: number[] = [];
    const kn = kns.flat();
    for (let t = 0; t < m.ix.length; t += 3) {
      const a2 = m.ix[t]!, b2 = m.ix[t + 1]!, c2 = m.ix[t + 2]!, vs = [vid[a2]!, vid[b2]!, vid[c2]!];
      let mi = 0; while (t >= tri0[mi + 1]!) mi++;
      const pole = kn[a2 * 4 + 3]! === 10 || kn[b2 * 4 + 3]! === 10 || kn[c2 * 4 + 3]! === 10;   // a pole fan has no stitch frame
      if (vs[0] === vs[1] || vs[1] === vs[2] || vs[0] === vs[2]) { sgn.push(0); mesh.push(mi); continue; }   // a pole fan's collapsed triangle
      for (let e = 0; e < 3; e++) { const p = vs[e]!, q = vs[(e + 1) % 3]!, k = p < q ? `${p}-${q}` : `${q}-${p}`; edges.set(k, (edges.get(k) ?? 0) + 1); }
      const az = [a2, b2, c2].map((v) => Math.atan2(kn[v * 4 + 1]!, kn[v * 4]!)), ss = [a2, b2, c2].map((v) => kn[v * 4 + 2]!);
      const wr = (d: number) => (d > Math.PI ? d - Math.PI * 2 : d < -Math.PI ? d + Math.PI * 2 : d);
      const ar = wr(az[1]! - az[0]!) * (ss[2]! - ss[0]!) - wr(az[2]! - az[0]!) * (ss[1]! - ss[0]!);
      sgn.push(pole || Math.abs(ar) < 1e-9 ? 0 : Math.sign(ar)); mesh.push(mi);
    }
    let flips = 0;   // per source sheet: a sheet's stitch frame has one handedness; a triangle against it is flipped
    for (let mi = 0; mi < meshes.length; mi++) { let p = 0, n = 0; for (let i = 0; i < sgn.length; i++) if (mesh[i] === mi) { if (sgn[i]! > 0) p++; else if (sgn[i]! < 0) n++; } flips += Math.min(p, n); }
    let open = 0;
    for (const [k, c] of edges) if (c === 1) { const [p, q] = k.split("-").map(Number) as [number, number]; if (!(lastLin.has(p) && lastLin.has(q))) open++; }
    return { open, flips };
  })();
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
  fs.push(finding("beanie.open-edges", spec.kind, topo.open, 0, "count", OWNER_AC.beanie, { max: true, note: "boundary edges of the knit surface after merging coincident vertices: 0 (a closed shell)" }));
  fs.push(finding("beanie.stitch-flips", spec.kind, topo.flips, 0, "count", OWNER_AC.beanie, { max: true, note: "triangles whose stitch frame (az, course) runs against the surface's majority orientation: 0" }));
  if (spec.slouch > 0) fs.push(finding("beanie.settle-ms", spec.kind, settleMs, 2000, "ms", OWNER_AC.beanie, { max: true, note: "build-time cloth settle for the slouch (budget 2 s at hero)" }));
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
