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

export const BEANIE_KINDS = ["cuffed", "watch", "slouch", "fisherman", "pom"] as const;
export type BeanieKind = (typeof BEANIE_KINDS)[number];
export type BeanieKnit = "rib" | "chunky-rib" | "jersey";
export const BEANIE_COLOURS: Readonly<Record<string, V3>> = {
  black: [0.014, 0.014, 0.016], charcoal: [0.05, 0.052, 0.058], "grey-marl": [0.2, 0.2, 0.21], cream: [0.68, 0.62, 0.5], navy: [0.01, 0.022, 0.07],
  burgundy: [0.13, 0.012, 0.03], forest: [0.012, 0.07, 0.035], mustard: [0.55, 0.32, 0.03], pink: [0.7, 0.22, 0.36], cobalt: [0.02, 0.07, 0.4], rust: [0.3, 0.07, 0.02],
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
    knitT: knit === "chunky-rib" ? +(0.0028 + 0.0008 * r.f()).toFixed(4) : +(0.0014 + 0.0006 * r.f()).toFixed(4),
    slouch: kind === "slouch" ? +(0.07 + 0.06 * r.f()).toFixed(4) : 0, pom: kind === "pom" ? +(0.03 + 0.014 * r.f()).toFixed(4) : 0,
    ears: kind === "fisherman" ? "above" : kind === "watch" || kind === "cuffed" ? (r.f() < 0.45 ? "covered" : "above") : r.f() < 0.5 ? "covered" : "above",
    lift: +((r.f() - 0.5) * 0.02).toFixed(4),
  };
}

export type BeanieLod = "hero" | "near" | "mid";
export const beanieKey = (s: BeanieSpec, h: HeadModel, lod: BeanieLod = "hero"): string =>
  fingerprint("beanie@1", [s.kind, s.knit, s.circ, s.cuff, s.pitch, s.knitT, s.slouch, s.pom, s.ears, s.lift], { head: h.bands.head, hl: h.bands.headLength, hb: h.bands.headBreadth, lm: h.lm, hair: hairSig(h) }, lod);
export const beanieMaterialKey = (s: BeanieSpec): string => fingerprint("beanie.material@1", s.colour, s.knit);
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

/** Edge height above the head origin (m) at azimuth az (front 0). Front at the brow, sides over or above the ears, back above the nape. */
function edgeY(s: BeanieSpec, h: HeadModel, az: number): number {
  const L = h.lm, cuffed = s.cuff > 0.02;
  const front = L.brow + (s.kind === "fisherman" ? 0.03 : cuffed ? 0.004 : 0.008) + s.lift;
  const side = (s.ears === "covered" ? L.earBot + 0.002 : L.earTop + (s.kind === "fisherman" ? 0.012 : 0.006)) + s.lift;
  const back = L.nape + (s.kind === "fisherman" ? 0.06 : s.ears === "covered" ? 0.012 : 0.028) + s.lift;
  const t = Math.abs(((az + Math.PI) % (Math.PI * 2) + Math.PI * 2) % (Math.PI * 2) - Math.PI) / Math.PI;
  return t < 0.5 ? mix(front, side, smooth(0.05, 0.45, t)) : mix(side, back, smooth(0.5, 0.95, t));
}
/** Elevation at which the shell (radius R(az, el)) is at height y above the origin. */
function elAtHeight(h: HeadModel, az: number, y: number): number {
  let el = Math.asin(clamp(y / 0.1, -1, 1));
  for (let i = 0; i < 8; i++) el = Math.asin(clamp(y / h.skin(az, el), -1, 1));
  return el;
}
/** The ear tenting the knit over a covered ear: radius of the ear's outer surface at (az, el), or 0 away from the ear. */
function earBump(h: HeadModel, az: number, el: number): number {
  let best = 0;
  for (const [E, s] of [[h.L, 1], [h.R, -1]] as const) {
    const aze = s * 1.72, ele = -0.04, r0 = h.skin(aze, ele);
    const dx = ((az - aze) * r0 * Math.cos(el)) / (E.w / 2 + 0.004), dy = ((el - ele) * r0) / (E.h / 2 + 0.004);
    const q = dx * dx + dy * dy;
    if (q < 1) best = Math.max(best, (1 - q) ** 0.6 * (E.stand * 0.62 + 0.0015));
  }
  return best;
}

export function fitBeanie(spec: BeanieSpec, head: HeadModel, o: { lod?: BeanieLod } = {}): BeanieBuild {
  const lod = o.lod ?? "hero", hasCuff = spec.cuff > 0.02, K = spec.knitT;
  const NA0 = Math.min(480, Math.max(48, Math.round((head.bands.head / spec.pitch) * (lod === "hero" ? 4 : lod === "near" ? 2 : 0.5))));
  const NA = lod === "mid" ? 72 : NA0;
  const crownEl = spec.slouch > 0 ? 0.9 : Math.PI / 2 - 0.0005;
  // two passes: the stretch sets the hair compression, the compression sets the shell, the shell sets the stretch
  let cf = 0.55, stretch = 0.1;
  const shellInner = (az: number, el: number, c: number) => Math.max(head.skin(az, el) + head.hair(az, el) * (1 - c), head.skin(az, el) + earBump(head, az, el) * (spec.ears === "covered" ? 1 : 0));
  const rowRing = (el0: (az: number) => number, y: number) => {
    // perimeter (m) of the horizontal loop of the inner shell at height y above the origin
    let p = 0, q: V3 | null = null;
    for (let i = 0; i <= 120; i++) { const az = (i / 120) * Math.PI * 2, el = elAtHeight(head, az, y), r = shellInner(az, el, cf), d = dirOf(az, el); const c: V3 = [d[0] * r, d[1] * r, d[2] * r]; if (q) p += Math.hypot(c[0] - q[0], c[2] - q[2]); q = c; void el0; }
    return p;
  };
  for (let it = 0; it < 3; it++) {
    const yRow = mix(head.lm.brow, head.lm.earTop, 0.35) + spec.lift;
    stretch = rowRing(() => 0, yRow) / spec.circ - 1;
    cf = clamp(0.3 + 2.2 * stretch, 0.3, 0.8);
  }
  const edgeMemo = new Map<number, number>();
  const edgeEl = (az: number) => { const k = Math.round(az * 1e6); let v = edgeMemo.get(k); if (v === undefined) { v = elAtHeight(head, az, edgeY(spec, head, az)); edgeMemo.set(k, v); } return v; };
  const inner = (az: number, el: number) => shellInner(az, el, cf);
  const wales = Math.max(8, Math.round((head.bands.head) / spec.pitch));
  const ribAmp = spec.knit === "jersey" ? 0.00012 : spec.knit === "chunky-rib" ? 0.0011 : 0.00045;
  // outer thickness along the cuff (v 0..1 from the edge up) and the body
  const cuffT = (v: number) => {
    const roll = 0.5 + 0.5 * Math.sqrt(clamp(v / 0.08)), fold = 1 + 0.35 * Math.exp(-(((v - 1) / 0.06) ** 2)) + 0.0 * v;
    return K * 2 * roll * fold * (1 - 0.0 * v);
  };
  const outer = (az: number, el: number) => inner(az, el) + (hasCuff ? K * 2 : K);
  // rows: cuff rows then body rows, by elevation fraction between the edge and the crown
  const NC = hasCuff ? (lod === "hero" ? 12 : 6) : 0, NB = lod === "hero" ? 26 : lod === "near" ? 14 : 8;
  const wcMemo = new Map<number, number>();
  const wCuff0 = (az: number) => hasCuff ? clamp(spec.cuff / Math.max(0.03, (crownEl - edgeEl(az)) * head.skin(az, (edgeEl(az) + crownEl) / 2)), 0.02, 0.6) : 0;
  const wCuff = (az: number) => { const k = Math.round(az * 1e6); let v = wcMemo.get(k); if (v === undefined) { v = wCuff0(az); wcMemo.set(k, v); } return v; };
  const rows = NC + NB;
  const f = (u: number, v: number): V3 => {
    // u: 0 (edge) .. 1 (crown); v: azimuth fraction
    const az = v * Math.PI * 2 - Math.PI, k = u * rows;
    const wc = wCuff(az);
    let w: number, thick: number;
    if (hasCuff && k <= NC) { const vv = k / NC; w = wc * vv; thick = cuffT(vv); }
    else { const vv = (k - NC) / NB; w = mix(wc, 1, vv ** 1.15); thick = hasCuff ? mix(K * 2 * 1.0, K, smooth(0, 0.12, vv)) : K; }
    const e0 = edgeEl(az), el = mix(e0, crownEl, w), taper = (1 - w) ** 0.6;
    const rib = spec.knit === "jersey" ? Math.sin(az * wales * 0.5) * ribAmp * 0.5 : Math.cos((az + Math.PI) * wales) * ribAmp * (0.5 + 0.5 * Math.cos((az + Math.PI) * wales * 0.5 * 0)) ;
    const r = inner(az, el) + thick + rib * taper * (lod === "mid" ? 0 : 1);
    const d = dirOf(az, el);
    return [d[0] * r, d[1] * r, d[2] * r];
  };
  const body = surfaceGrid(rows, NA, f, { wrapV: true });
  // inner skin, so the edge reads as a hem and not a hollow: the inside of the same shell
  const lining = surfaceGrid(Math.max(4, Math.round(rows / 3)), Math.max(24, Math.round(NA / 3)), (u, v) => {
    const az = v * Math.PI * 2 - Math.PI, e0 = edgeEl(az), el = mix(e0, crownEl, u * 0.4), r = inner(az, el) + 0.0003, d = dirOf(az, el);
    return [d[0] * r, d[1] * r, d[2] * r];
  }, { wrapV: true, side: "in" });
  const colour = BEANIE_COLOURS[spec.colour] ?? BEANIE_COLOURS.black!;
  const meshes: MeshArrays[] = [body, lining];
  // sack beyond the crown
  let tip: V3 = [0, head.skin(0, Math.PI / 2) + K, 0], tipDir: V3 = [0, 1, 0];
  if (spec.slouch > 0) {
    // the bag: a sleeve continuing the dome's last ring (same ring, same ribs), ease-out bent back and down by its own weight,
    // a little flattened side to side, rounded off at the tip; pushed outward until it clears the head and its hair
    const sides = lod === "mid" ? 20 : lod === "near" ? Math.round(NA / 2) : NA;
    const ring0: V3[] = [];
    for (let i = 0; i < sides; i++) { const az = (i / sides) * Math.PI * 2 - Math.PI, d = dirOf(az, crownEl), r = outer(az, crownEl) + (hasCuff ? 0 : 0); ring0.push([d[0] * r, d[1] * r, d[2] * r]); }
    const c0: V3 = [0, ring0.reduce((a2, p) => a2 + p[1], 0) / sides, ring0.reduce((a2, p) => a2 + p[2], 0) / sides];
    const rel = ring0.map((p) => [p[0] - c0[0], p[2] - c0[2]] as const);
    const m = 20, E = spec.slouch, path: V3[] = [c0], sc: number[] = [1], thinK: number[] = [1], phis: number[] = [0];
    let pos = c0;
    const tipK = (t: number) => (t < 0.72 ? 1 : Math.sqrt(Math.max(0, 1 - ((t - 0.72) / 0.28) ** 2)) * 0.96 + 0.04 * (1 - t));
    // a tube cannot bend tighter than its own radius: the bag flattens (front to back) as it turns, like real knit does
    const thinOf = (t: number) => 1 - 0.74 * smooth(0, 0.35, t);
    for (let i = 1; i <= m; i++) {
      const t = i / m, phi = 2.6 * t ** 0.9;
      pos = add(pos, scl([0, Math.cos(phi), -Math.sin(phi)] as V3, E / m));
      const k = (1 + 0.14 * Math.sin(Math.PI * Math.min(1, t * 1.15))) * tipK(t) * (spec.pom > 0 ? 0.9 : 1), th = thinOf(t);
      const ringAt = (p: V3, q: readonly [number, number]): V3 => [p[0] + q[0] * k * 1.05, p[1] + Math.sin(phi) * q[1] * k * th, p[2] + Math.cos(phi) * q[1] * k * th];
      const clear = (p: V3) => {
        let worst = Infinity;
        for (const q of rel) { const w = ringAt(p, q), r = Math.hypot(w[0], w[1], w[2]), az = Math.atan2(w[0], w[2]), el = Math.asin(clamp(w[1] / (r || 1), -1, 1)); worst = Math.min(worst, r - (outer(az, el) + 0.0006)); }
        return worst;
      };
      for (let g = 0; g < 80 && clear(pos) < 0; g++) pos = add(pos, scl(nrm([pos[0] * 0.1, pos[1], pos[2]]), 0.0015));
      path.push(pos); sc.push(k); thinK.push(th); phis.push(phi);
    }
    const sack: MeshArrays = { pos: [], nor: [], ix: [] };
    for (let i = 0; i <= m; i++) for (let sd = 0; sd < sides; sd++) {
      const az = (sd / sides) * Math.PI * 2 - Math.PI, phi = phis[i]!, th = thinK[i]!, k = sc[i]!;
      const rib = lod === "mid" ? 0 : Math.cos((az + Math.PI) * wales) * ribAmp * (1 - i / m) ** 0.6;
      const ux = rel[sd]![0], uz = rel[sd]![1], l = Math.hypot(ux, uz) || 1;
      const fwd: V3 = [0, Math.sin(phi), Math.cos(phi)];
      const off = add(scl([1, 0, 0] as V3, ux * k * 1.05), scl(fwd, uz * k * th)), dirn = nrm(add(scl([1, 0, 0] as V3, ux / l), scl(fwd, (uz / l))));
      sack.pos.push(...add(path[i]!, add(off, scl(dirn, rib)))); sack.nor.push(...dirn);
    }
    for (let i = 0; i < m; i++) for (let sd = 0; sd < sides; sd++) { const a2 = i * sides + sd, b2 = i * sides + ((sd + 1) % sides), c2 = (i + 1) * sides + sd, d2 = (i + 1) * sides + ((sd + 1) % sides); sack.ix.push(a2, b2, c2, b2, d2, c2); }
    { const b0 = sack.pos.length / 3, last = m * sides, tn = nrm(sub(path[m]!, path[m - 1]!));
      sack.pos.push(...path[m]!); sack.nor.push(...tn);
      for (let sd = 0; sd < sides; sd++) sack.ix.push(b0, last + ((sd + 1) % sides), last + sd); }
    // smooth normals from the grid (the radial normals above are only a seed)
    fixWinding(sack);
    recomputeNormals(sack);
    meshes.push(sack);
    tip = path[m]!; tipDir = nrm(sub(path[m]!, path[m - 1]!));
  }
  const parts: Part[] = [part("fabric", weld(meshes), colour)];
  if (spec.pom > 0) {
    const fuzz = sphere([0, 0, 0], spec.pom, 14, 1);
    for (let i = 0; i < fuzz.pos.length; i += 3) {
      const h = Math.sin(i * 12.9898) * 43758.5453, n = h - Math.floor(h), k = 1 + (n - 0.5) * 0.14;
      fuzz.pos[i] *= k; fuzz.pos[i + 1] *= k; fuzz.pos[i + 2] *= k;
    }
    const c = add(tip, scl(tipDir, spec.pom * 0.7));
    for (let i = 0; i < fuzz.pos.length; i += 3) { fuzz.pos[i]! += c[0]; fuzz.pos[i + 1]! += c[1]; fuzz.pos[i + 2]! += c[2]; }
    parts.push(part("fabric", fuzz, colour));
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
  fs.push(finding("beanie.through-skin", spec.kind, minSkin * 1000, 0, "mm", OWNER_AC.beanie, { note: "the knit's inner surface against the skin: never below 0" }));
  fs.push(finding("beanie.air-gap", spec.kind, maxAir * 1000, 4, "mm", OWNER_AC.beanie, { max: true, note: "gap between the knit and the compressed hair above the edge" }));
  fs.push(finding("beanie.ear-through", spec.kind, earDepth * 1000, 0.5, "mm", OWNER_AC.beanie, { max: true, note: "a covered ear pressing past the knit" }));
  fs.push(finding("beanie.size-band", spec.kind, spec.circ / head.bands.head, 0.85, "count", OWNER_AC.beanie, { note: "relaxed circumference over the head's: 0.85 to 0.98" }));
  fs.push(finding("beanie.size-band.max", spec.kind, spec.circ / head.bands.head, 0.98, "count", OWNER_AC.beanie, { max: true }));
  fs.push(finding("beanie.stretch", spec.kind, stretch, 0.25, "count", OWNER_AC.beanie, { max: true, note: "stretch over the head with its hair, at most 25 % (U: rib knits take far more, comfort and fit limit it)" }));
  const exit: V3[] = [];
  for (let i = 0; i < 96; i++) { const az = (i / 96) * Math.PI * 2 - Math.PI, el = edgeEl(az), d = dirOf(az, el), r = outer(az, el); exit.push([d[0] * r, d[1] * r, d[2] * r]); }
  const build: BeanieBuild = {
    spec, parts, layer: ACCESSORY_LAYER.beanie, key: beanieKey(spec, head, lod), findings: fs, triangles: parts.reduce((s, p) => s + p.ix.length / 3, 0),
    info: { stretch, hairCompress: cf, edgeEl, inner, outer, exit, crownEl },
  };
  return build;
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
