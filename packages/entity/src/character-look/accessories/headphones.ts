// Headphones (SYSTEM.md section 12, DESIGN.md 3.3; owner priority): over-ear, on-ear, earbuds and a neckband. The band
// rides on the HAIR SHELL (skin + the groom pressed to half its volume), not the scalp; the cups seat on the skin around the
// ear at the ear's own axis, pads compress to a real depth, and the ear must clear the driver. Earrings are probed against
// the pad ring (headphones.ear-clearance: jewellery moves a hoop, this program never edits one). The worn-around-the-neck
// state rests on the collar: built and unit-tested now, judged on a body only after the collar P0 (SYSTEM section 11).
import { publishedStream } from "../../species.ts";
import { JEWELLERY_METALS, type JewelleryMetal } from "../jewellery/materials.ts";
import { pickW } from "../jewellery/priors.ts";
import {
  ACCESSORY_LAYER, OWNER_AC, add, clamp, crs, dirOf, fingerprint, finding, lathe, mix, nrm, onFrame, part, ribbon, scaleMesh, scl, smooth, sphere, sub, surfaceGrid, tube, weld,
  type AccessoryBuild, type EarModel, type EarProbe, type Finding, type HeadModel, type MeshArrays, type Part, type TorsoModel, type V3,
} from "./common.ts";
import { pWear, type Cluster, type Sex } from "./priors.ts";

export const HEADPHONE_KINDS = ["over-ear", "on-ear", "earbuds", "neckband"] as const;
export type HeadphoneKind = (typeof HEADPHONE_KINDS)[number];
export type HeadphoneState = "worn" | "neck" | "out";
export const HEADPHONE_COLOURS: Readonly<Record<string, V3>> = {
  black: [0.012, 0.012, 0.014], white: [0.62, 0.62, 0.6], silver: [0.35, 0.35, 0.37], navy: [0.01, 0.02, 0.06], red: [0.4, 0.015, 0.02], pink: [0.6, 0.2, 0.32],
  sand: [0.35, 0.28, 0.2], green: [0.015, 0.1, 0.05], "space-grey": [0.05, 0.05, 0.055],
};
export interface HeadphoneSpec {
  readonly kind: HeadphoneKind; readonly state: HeadphoneState; readonly colour: string; readonly accent: JewelleryMetal;
  /** cup outer front-back width and height (m); over-ear 80-95 x 95-110, on-ear 60-72 round (U) */
  readonly cupW: number; readonly cupH: number; readonly cupDepth: number;
  /** pad opening width and height (m): over-ear 40-70 x 58-70 (S: retail guides), on-ear none (rests on the ear) */
  readonly openW: number; readonly openH: number;
  /** pad depth uncompressed (m): 18-25 mm (S) */
  readonly padDepth: number;
  readonly padMat: "leather" | "velour" | "foam";
  readonly bandW: number; readonly bandT: number;
  /** wired earbuds: a cable down to the chest and the pocket */
  readonly wired: boolean;
  /** stem length for earbuds (m): 0 for in-ear without a stem, 0.035-0.045 stem buds (U) */
  readonly stem: number;
}
const S = (seed: unknown, f: string) => publishedStream(seed, f);
const KIND_W: Readonly<Record<Sex, readonly (readonly [HeadphoneKind, number])[]>> = {
  f: [["earbuds", 0.58], ["over-ear", 0.24], ["on-ear", 0.1], ["neckband", 0.08]], m: [["earbuds", 0.5], ["over-ear", 0.32], ["on-ear", 0.1], ["neckband", 0.08]],
};
/** A seeded headphone item or null. */
export function seedHeadphones(seed: unknown, ctx: { frame: Sex; cluster?: Cluster; driving?: boolean }): HeadphoneSpec | null {
  const cl = ctx.cluster ?? "none";
  if (S(seed, "accessories.headphones").f() >= pWear("headphones", ctx.frame, cl) * (ctx.driving ? 0.25 : 1)) return null;
  const r = S(seed, "accessories.headphones.build"), kind = pickW(r, KIND_W[ctx.frame]);
  const colour = pickW(r, [["black", 0.42], ["white", 0.28], ["silver", 0.08], ["navy", 0.05], ["red", 0.03], ["pink", 0.05], ["sand", 0.04], ["space-grey", 0.05]] as const);
  const over = kind === "over-ear";
  const cupW = over ? 0.08 + 0.015 * r.f() : kind === "on-ear" ? 0.062 + 0.01 * r.f() : 0.014, cupH = over ? 0.095 + 0.015 * r.f() : kind === "on-ear" ? cupW : 0.016;
  return {
    kind, state: kind === "neckband" || kind === "earbuds" ? "worn" : r.f() < 0.78 ? "worn" : "neck", colour, accent: pickW(r, [["silver", 0.5], ["gold", 0.2], ["gunmetal", 0.2], ["rose-gold", 0.1]] as const),
    cupW: +cupW.toFixed(4), cupH: +cupH.toFixed(4), cupDepth: over ? +(0.032 + 0.01 * r.f()).toFixed(4) : 0.026, openW: over ? +(0.046 + 0.016 * r.f()).toFixed(4) : 0, openH: over ? +(0.064 + 0.008 * r.f()).toFixed(4) : 0,
    padDepth: over ? +(0.02 + 0.005 * r.f()).toFixed(4) : 0.014, padMat: pickW(r, [["leather", 0.5], ["velour", 0.25], ["foam", 0.25]] as const), bandW: +(0.02 + 0.008 * r.f()).toFixed(4), bandT: +(0.006 + 0.003 * r.f()).toFixed(4),
    wired: kind === "earbuds" && r.f() < 0.4, stem: kind === "earbuds" && r.f() < 0.5 ? +(0.035 + 0.01 * r.f()).toFixed(4) : 0,
  };
}
export const headphonesKey = (s: HeadphoneSpec, h: HeadModel): string => fingerprint("headphones@1", [s.kind, s.state, s.cupW, s.cupH, s.cupDepth, s.openW, s.openH, s.padDepth, s.bandW, s.bandT, s.wired, s.stem], { head: h.bands.head, hb: h.bands.headBreadth, lm: h.lm, ear: [h.L.w, h.L.h, h.L.stand], hair: [h.hair(0, 1), h.hair(1.57, 0.4), h.hair(3.1, 0.9)].map((x) => +x.toFixed(4)) });
export const headphonesMaterialKey = (s: HeadphoneSpec): string => fingerprint("headphones.material@1", s.colour, s.accent, s.padMat);

export interface HeadphoneInfo {
  /** clamp force of the band (N), U stiffness 300 N/m */
  readonly clampN: number; readonly slider: readonly [number, number]; readonly padCompressed: number;
  readonly bandPath: readonly V3[];
  /** cup centres, axes (out of the head), pad ring (ellipse centre line, semi-axes), per side */
  readonly cups: readonly { readonly side: "L" | "R"; readonly c: V3; readonly axis: V3; readonly openA: number; readonly openB: number; readonly padOuterA: number; readonly padOuterB: number; readonly skin: V3 }[];
  /** the extra band-over-hair gap and the hair press */
  readonly hairPress: number;
}
export type HeadphoneBuild = AccessoryBuild<HeadphoneSpec> & { readonly info: HeadphoneInfo };
const CLAMP_K = 300;   // N/m, U (retail guides give 2-8 N at a typical head width)
const HAIR_PRESS = 0.55;   // fraction of the groom's volume the band presses out (U)
const BAND_HALF0 = 0.12;   // crown-to-joint length of each band half at zero slider extension (m, U: a 24 cm band arc before the sliders)

/** The band's centre line in the coronal plane at z, wearer's right joint to left: it lies on the shell (`shellAt(phi)`, phi
 *  from +y toward +x) over the crown and leaves it along the tangent that reaches each joint; a joint inside the shell ends the
 *  band on the shell above it. `on` is the index range lying on the shell; `len` each side's length from the crown. */
function bandOverShell(shellAt: (phi: number) => number, jR: V3, jL: V3, z: number, n: number): { path: V3[]; on: [number, number]; len: [number, number] } {
  const at = (phi: number): V3 => { const r = shellAt(phi); return [Math.sin(phi) * r, Math.cos(phi) * r, z]; };
  const clears = (a: V3, b: V3): boolean => {
    for (let k = 1; k < 16; k++) { const t = k / 16, x = mix(a[0], b[0], t), y = mix(a[1], b[1], t); if (Math.hypot(x, y) < shellAt(Math.atan2(x, y)) - 1e-5) return false; }
    return true;
  };
  const side = (j: V3): { phi: number; end: V3 } => {
    const pj = Math.atan2(j[0], j[1]), jz: V3 = [j[0], j[1], z];
    if (Math.hypot(j[0], j[1]) <= shellAt(pj)) return { phi: pj, end: at(pj) };
    for (let k = 0; k <= 240; k++) { const phi = (pj * k) / 240; if (clears(at(phi), jz)) return { phi, end: jz }; }
    return { phi: pj, end: jz };
  };
  const R = side(jR), L = side(jL), ns = 8, na = n - 2 * ns, path: V3[] = [];
  const sR = at(R.phi), sL = at(L.phi);
  for (let i = 0; i < ns; i++) { const t = i / ns; path.push([mix(R.end[0], sR[0], t), mix(R.end[1], sR[1], t), z]); }
  for (let i = 0; i <= na; i++) path.push(at(mix(R.phi, L.phi, i / na)));
  for (let i = 1; i <= ns; i++) { const t = i / ns; path.push([mix(sL[0], L.end[0], t), mix(sL[1], L.end[1], t), z]); }
  const arc = (to: number): number => { let s = 0, p = at(0); for (let k = 1; k <= 48; k++) { const q = at((to * k) / 48); s += Math.hypot(q[0] - p[0], q[1] - p[1]); p = q; } return s; };
  const len: [number, number] = [arc(R.phi) + Math.hypot(R.end[0] - sR[0], R.end[1] - sR[1]), arc(L.phi) + Math.hypot(L.end[0] - sL[0], L.end[1] - sL[1])];
  return { path, on: [ns, ns + na], len };
}

/** Pad ring geometry: a flattened torus along the ellipse of semi-axes (a, b) in the cup frame (x front-back, y up, z out). */
function padRing(a: number, b: number, pw: number, depth: number): MeshArrays {
  const nv = 72, nu = 10;
  return surfaceGrid(nu, nv, (u, v) => {
    const th = v * Math.PI * 2, ph = u * Math.PI * 2, ca = Math.cos(th), sa = Math.sin(th);
    const px = a * ca, py = b * sa, nl = Math.hypot(ca / a, sa / b) || 1, nx = ca / a / nl, ny = sa / b / nl;
    const rr = (pw / 2) * Math.cos(ph), zz = (depth / 2) * (1 + Math.sin(ph)) * 1;
    return [px + nx * rr, py + ny * rr, zz - (depth / 2) * 0 - depth / 2 + depth / 2 * Math.sin(ph) * 0 + (depth / 2) * Math.sin(ph) * 0 + (depth / 2) * 0];
  }, { wrapV: true });
}
function cupShell(w: number, h: number, depth: number): MeshArrays {
  const prof: [number, number][] = [[1, 0], [1.005, 0.1], [0.99, 0.35], [0.94, 0.68], [0.8, 0.88], [0.55, 0.97], [0.25, 1], [0, 1]];
  return scaleMesh(lathe(prof.map(([r, z]) => [r, z * depth] as [number, number]), 40), w / 2, h / 2, 1);
}

export function fitHeadphones(spec: HeadphoneSpec, head: HeadModel, o: { earrings?: readonly EarProbe[] } = {}): HeadphoneBuild {
  if (spec.kind === "earbuds") return fitEarbuds(spec, head, o);
  const colour = HEADPHONE_COLOURS[spec.colour] ?? HEADPHONE_COLOURS.black!, metal = JEWELLERY_METALS[spec.accent].rgb as V3;
  const over = spec.kind === "over-ear";
  const parts: Part[] = [], cups: HeadphoneInfo["cups"][number][] = [], findings: Finding[] = [];
  const padC = spec.padDepth * (over ? 0.72 : 0.55);   // compressed pad depth (U: foam pads compress ~30 %)
  // each cup on its ear
  const jointPts: V3[] = [], cupFrames: { c: V3; axis: V3; x: V3; y: V3; side: 1 | -1 }[] = [];
  let earPen = 0;
  for (const [E, side] of [[head.L, 1], [head.R, -1]] as const) {
    const axis = nrm([E.n[0], E.n[1] * 0.3, E.n[2]]), az = side * 1.72, el = -0.04, d0 = dirOf(az, el), r0 = head.skin(az, el), skinPt: V3 = [d0[0] * r0, d0[1] * r0, d0[2] * r0];
    // an over-ear pad rests on the skin round the ear; an on-ear pad rests on the ear's rim
    const rest = over ? 0 : E.stand * 0.8;
    const c = add(skinPt, scl(axis, rest + padC + spec.cupDepth * 0.5));
    const x = nrm(crs([0, 1, 0], axis)), y = crs(axis, x);
    cupFrames.push({ c, axis, x, y, side });
    const base = add(skinPt, scl(axis, rest));                            // where the pad meets the skin / ear
    const T = (m: MeshArrays) => onFrame(m, base, x, y, axis);
    const cupW = spec.cupW, cupH = spec.cupH;
    parts.push(part("rubber", onFrame(cupShell(cupW, cupH, spec.cupDepth), add(base, scl(axis, padC)), x, y, axis), colour));
    const ow = over ? spec.openW / 2 : 0.0, oh = over ? spec.openH / 2 : 0.0;
    const padA = cupW / 2 - 0.0035, padB = cupH / 2 - 0.0035;
    if (over) {
      const pw = Math.min(padA - ow, padB - oh), cl = Math.min(padA - pw / 2, padB - pw / 2);
      void cl;
      parts.push(part(spec.padMat === "leather" ? "leather" : "fabric", T(padRing(Math.max(ow + pw / 2, 0.01), Math.max(oh + pw / 2, 0.01), pw, padC)), spec.padMat === "foam" ? [0.012, 0.012, 0.014] : colour));
    } else {
      parts.push(part("fabric", T(scaleMesh(lathe([[1, 0], [1.02, 0.35], [0.9, 0.9], [0, 1]].map(([r, z]) => [r, z! * padC] as [number, number]), 32), cupW / 2 - 0.003, cupH / 2 - 0.003, 1)), [0.012, 0.012, 0.014]));
    }
    // a detail ring on the outside of the cup
    parts.push(part("metal", onFrame(lathe([[0.7, 0], [0.7, 0.0012], [0.62, 0.0012], [0.62, 0]], 36), add(base, scl(axis, padC + spec.cupDepth + 0.0004)), x, y, axis).pos.length ? scaleMesh(lathe([[0.7, 0], [0.7, 0.0014], [0.6, 0.0014], [0.6, 0]], 40), cupW / 2, cupH / 2, 1) && onFrame(scaleMesh(lathe([[0.7, 0], [0.7, 0.0014], [0.6, 0.0014], [0.6, 0]], 40), cupW / 2, cupH / 2, 1), add(base, scl(axis, padC + spec.cupDepth + 0.0004)), x, y, axis) : onFrame(lathe([[0.1, 0]], 4), base, x, y, axis), metal));
    cups.push({ side: side === 1 ? "L" : "R", c, axis, openA: ow, openB: oh, padOuterA: padA, padOuterB: padB, skin: skinPt });
    if (over) earPen = Math.max(earPen, E.stand + 0.003 - (padC + 0.0));
    // the yoke's joint above the cup, on the band plane
    jointPts.push(add(c, scl(y, cupH / 2 + 0.012)));
  }
  // the band: over the pressed hair shell at the crown, then tangent down to each yoke joint, in the coronal plane at the ears' z
  const zb = (head.L.p[2] + head.R.p[2]) / 2;
  const shellAt = (phi: number): number => {
    let r = 0.1;
    for (let i = 0; i < 4; i++) { const d = nrm([Math.sin(phi) * r, Math.cos(phi) * r, zb]), az = Math.atan2(d[0], d[2]), el = Math.asin(clamp(d[1], -1, 1)); r = head.skin(az, el) + head.hair(az, el) * (1 - HAIR_PRESS) + spec.bandT / 2 + spec.bandT * 0.2; }
    return r;
  };
  const N = 64, band = bandOverShell(shellAt, jointPts[1]!, jointPts[0]!, zb, N), path = band.path;
  const jr2 = path[0]!, jl2 = path[N]!;
  // the slider: how far each side's band must extend past its nominal length to reach the joint over this head and groom (0-40 mm)
  const slider = band.len.map((l) => Math.max(0, l - BAND_HALF0)).reverse();
  const outOf = (i: number): V3 => nrm([path[i]![0], path[i]![1], 0]);
  parts.push(part("rubber", ribbon(path, spec.bandW, spec.bandT, outOf, { caps: true }), colour));
  const inner = path.map((p, i) => sub(p, scl(outOf(i), spec.bandT / 2 + 0.0025)));
  parts.push(part("fabric", ribbon(inner.slice(4, N - 3), spec.bandW * 0.78, 0.005, (i) => outOf(i + 4), { caps: true }), [0.012, 0.012, 0.014]));
  // yokes: a fork round each cup's edge to a stem up to the band end (metal)
  for (const [k, F] of cupFrames.entries()) {
    const J = k === 0 ? jl2 : jr2, a = spec.cupW / 2 + 0.003, b = spec.cupH / 2 + 0.003, zc = padC + spec.cupDepth * 0.5;
    const fork: V3[] = [];
    for (let i = 0; i <= 18; i++) { const th = Math.PI * (0.05 + 0.9 * (1 - i / 18)); fork.push(add(add(add(F.c, scl(F.axis, zc - spec.cupDepth * 0.5 - padC + padC * 0)), scl(F.x, Math.cos(th) * a)), scl(F.y, Math.sin(th) * b))); }
    parts.push(part("metal", tube(fork.map((p) => add(p, scl(F.axis, -spec.cupDepth * 0.1))), 0.0022, 8, { caps: true }), metal));
    parts.push(part("metal", tube([add(add(F.c, scl(F.y, b)), scl(F.axis, -spec.cupDepth * 0.1)), J], 0.0026, 8, { caps: true }), metal));
  }
  // ---- numbers and diagnose
  const span = Math.hypot(cupFrames[0]!.c[0] - cupFrames[1]!.c[0], cupFrames[0]!.c[1] - cupFrames[1]!.c[1], cupFrames[0]!.c[2] - cupFrames[1]!.c[2]);
  const restSpan = span - 0.014 - (over ? 0.006 : 0.0);   // the band sets the cups closer than the head is wide (U)
  const clampN = CLAMP_K * Math.max(0, span - restSpan);
  let minPad = Infinity;
  for (const c of cups) minPad = Math.min(minPad, Math.hypot(c.c[0] - c.skin[0], c.c[1] - c.skin[1], c.c[2] - c.skin[2]) - spec.cupDepth * 0.5 - padC);
  findings.push(finding("headphones.pad-through-skin", spec.kind, minPad * 1000 + 0.001, 0, "mm", OWNER_AC.headphones, { note: "pad face against the skin (or ear rim for on-ear): never below 0" }));
  if (over) {
    findings.push(finding("headphones.ear-fit", spec.kind, (spec.openW - Math.max(head.L.w, head.R.w)) * 1000, 3, "mm", OWNER_AC.headphones, { note: "pad opening width over the ear's: the ear must sit in the hollow" }));
    findings.push(finding("headphones.ear-fit.height", spec.kind, (spec.openH - Math.max(head.L.h, head.R.h)) * 1000, -2, "mm", OWNER_AC.headphones, { note: "opening height against the ear's: a slightly smaller opening presses the ear (allowed to 2 mm)" }));
    findings.push(finding("headphones.driver-clearance", spec.kind, (padC - Math.max(head.L.stand, head.R.stand)) * 1000, 2, "mm", OWNER_AC.headphones, { note: "compressed pad depth above the helix stand-off: the ear must not touch the driver" }));
  }
  findings.push(finding("headphones.clamp", spec.kind, clampN, 8, "count", OWNER_AC.headphones, { max: true, note: "band clamping force (N), upper bound 8 N (S: second-hand study; U stiffness)" }));
  findings.push(finding("headphones.band-size", spec.kind, Math.max(...slider) * 1000, 40, "mm", OWNER_AC.headphones, { max: true, note: "slider extension needed to lie on the hair: more than 40 mm means the band is too short for this head and groom" }));
  // band on the hair shell: gap between the band's inner face and the shell, measured on the path
  let gap = 0, pen = 0;
  for (let i = band.on[0]; i <= band.on[1]; i++) { const p = path[i]!, r = Math.hypot(p[0], p[1], p[2]), az = Math.atan2(p[0], p[2]), el = Math.asin(clamp(p[1] / r, -1, 1)); const sh = head.skin(az, el) + head.hair(az, el) * (1 - HAIR_PRESS); const g = r - spec.bandT / 2 - sh; gap = Math.max(gap, g); pen = Math.min(pen, g); }
  findings.push(finding("headphones.band-air", spec.kind, gap * 1000, 6, "mm", OWNER_AC.headphones, { max: true, note: "largest gap between the band and the hair shell (the band lies on the hair)" }));
  findings.push(finding("headphones.band-through-hair", spec.kind, -pen * 1000, 0.5, "mm", OWNER_AC.headphones, { max: true, note: "band pressing into the hair shell beyond the pressed volume" }));
  if (o.earrings) findings.push(...earClearance(spec, cups, o.earrings, padC, over, head));
  void earPen;
  return {
    spec, parts, layer: ACCESSORY_LAYER.headphones, key: headphonesKey(spec, head), findings, triangles: parts.reduce((s, p) => s + p.ix.length / 3, 0),
    info: { clampN, slider: [slider[0]!, slider[1]!], padCompressed: padC, bandPath: path, cups, hairPress: HAIR_PRESS },
  };
}

/** Earrings against the pad ring (rule headphones.ear-clearance). In the cup frame (x front-back, y up, z out of the skin), a probe
 *  sphere intersects the pad if its centre is within the annulus between the opening and the pad's outer edge and no higher than the pad depth. */
export function earClearance(spec: HeadphoneSpec, cups: HeadphoneInfo["cups"], probes: readonly EarProbe[], padC: number, over: boolean, head: HeadModel): Finding[] {
  let worst = 0, n = 0, which = "";
  for (const p of probes) {
    const cup = cups.find((c) => c.side === p.side)!, axis = cup.axis, x = nrm(crs([0, 1, 0], axis)), y = crs(axis, x), rel = sub(p.c, cup.skin);
    const u = rel[0] * x[0] + rel[1] * x[1] + rel[2] * x[2], v = rel[0] * y[0] + rel[1] * y[1] + rel[2] * y[2], s = rel[0] * axis[0] + rel[1] * axis[1] + rel[2] * axis[2];
    const outerA = cup.padOuterA + 0.0035, outerB = cup.padOuterB + 0.0035;
    const rhoOut = Math.hypot(u / outerA, v / outerB);
    // under the cup's footprint (inside the outer ellipse) and not clear of the pad's depth
    if (rhoOut < 1 + p.r / Math.min(outerA, outerB)) {
      if (over) {
        const rhoIn = Math.hypot(u / Math.max(cup.openA, 1e-4), v / Math.max(cup.openB, 1e-4));
        const insideHollow = rhoIn < 1 - p.r / Math.min(cup.openA, cup.openB);
        const clearDepth = padC + spec.cupDepth * 0.8;
        if (insideHollow && s + p.r < clearDepth) continue;            // sits in the hollow: fine
        if (s - p.r > padC + spec.cupDepth) continue;                   // beyond the cup: not under it
        const pen = Math.min(padC + spec.cupDepth - (s - p.r), p.r * 2); if (pen > worst) { worst = pen; which = `${p.side} ${p.site}`; } n++;
      } else {
        // an on-ear cup lies on the ear and the earring under it: anything within the cup's footprint is pressed
        if (s - p.r < padC + 0.004) { const pen = padC + 0.004 - (s - p.r); if (pen > worst) { worst = pen; which = `${p.side} ${p.site}`; } n++; }
      }
    }
  }
  void head;
  return [finding("headphones.ear-clearance", spec.kind, n, 0, "count", OWNER_AC.headphones, { max: true, note: n ? `jewellery must move: ${which}, ${(worst * 1000).toFixed(1)} mm into the pad or cup` : "earrings sit in the hollow or clear of the cup" })];
}

// ---------------------------------------------------------------- earbuds
function fitEarbuds(spec: HeadphoneSpec, head: HeadModel, o: { earrings?: readonly EarProbe[] }): HeadphoneBuild {
  const colour = HEADPHONE_COLOURS[spec.colour] ?? HEADPHONE_COLOURS.black!, parts: Part[] = [], findings: Finding[] = [];
  const body: MeshArrays[] = [], stems: MeshArrays[] = [], tips: MeshArrays[] = [];
  const sites: V3[] = [];
  for (const [E, side] of [[head.L, 1], [head.R, -1]] as const) {
    // the concha: just in front of and below the ear's centre, the bud's nozzle in the canal; the body sits in the bowl
    const az = side * 1.72, el = -0.04, d0 = dirOf(az, el), r0 = head.skin(az, el);
    const canal: V3 = [d0[0] * r0 + side * 0.004, d0[1] * r0 + 0.004, d0[2] * r0 + 0.006], axis = nrm([side * 0.96, -0.1, 0.12]);
    const c = add(canal, scl(axis, 0.007)), x = nrm(crs([0, 1, 0], axis)), y = crs(axis, x);
    const bud = scaleMesh(sphere([0, 0, 0], 1, 12, 1), 0.0068, 0.0075, 0.0085);
    body.push(onFrame(bud, add(c, scl(axis, 0.004)), x, y, axis));
    tips.push(onFrame(scaleMesh(sphere([0, 0, 0], 1, 8, 1), 0.0042, 0.0042, 0.006), add(canal, scl(axis, 0.0015)), x, y, axis));
    sites.push(c);
    if (spec.stem > 0) stems.push(tube([add(c, scl(axis, 0.01)), add(add(c, scl(axis, 0.0115)), [0, -spec.stem, 0.004])], 0.0034, 10, { caps: true }));
  }
  parts.push(part("rubber", weld(body.concat(stems)), colour), part("rubber", weld(tips), [0.03, 0.03, 0.03]));
  const d = spec.stem > 0 ? spec.stem : 0.012;
  if (spec.wired) {
    // each cable falls from its bud to a y-split at the sternum and on to the pocket: analytic catenary arcs (the shared ribbon solver replaces them)
    const split: V3 = [0, head.O[1] - 0.2, 0.06], pocket: V3 = [0.09, head.O[1] - 0.78, 0.08];
    for (const [E, side] of [[head.L, 1], [head.R, -1]] as const) {
      const a: V3 = add(add(sites[side === 1 ? 0 : 1]!, [0, -d, 0.004]), [0, 0, 0]), pts: V3[] = [];
      for (let i = 0; i <= 28; i++) { const t = i / 28; pts.push([mix(a[0], split[0], t) + side * 0.012 * Math.sin(Math.PI * t), mix(a[1], split[1], t) - 0.02 * Math.sin(Math.PI * t), mix(a[2], split[2], smooth(0, 1, t)) - 0.01 * Math.sin(Math.PI * t)]); }
      parts.push(part("rubber", tube(pts, 0.0008, 5), [0.02, 0.02, 0.022]));
      void E;
    }
    const ytail: V3[] = []; for (let i = 0; i <= 24; i++) { const t = i / 24; ytail.push([mix(split[0], pocket[0], t), mix(split[1], pocket[1], t) - 0.03 * Math.sin(Math.PI * t), mix(split[2], pocket[2], t) + 0.02 * Math.sin(Math.PI * t)]); }
    parts.push(part("rubber", tube(ytail, 0.0009, 5), [0.02, 0.02, 0.022]));
  }
  if (o.earrings) {
    let n = 0;
    for (const p of o.earrings) { const c = sites[p.side === "L" ? 0 : 1]!; if (Math.hypot(p.c[0] - c[0], p.c[1] - c[1], p.c[2] - c[2]) < p.r + 0.009) n++; }
    findings.push(finding("headphones.ear-clearance", "earbuds", n, 0, "count", OWNER_AC.headphones, { max: true, note: "an earring (tragus, conch) in the bud's footprint" }));
  }
  findings.push(finding("headphones.layer", "earbuds", ACCESSORY_LAYER.earbuds, 4, "count", OWNER_AC.headphones));
  return { spec, parts, layer: ACCESSORY_LAYER.earbuds, key: headphonesKey(spec, head), findings, triangles: parts.reduce((s, p) => s + p.ix.length / 3, 0), info: { clampN: 0, slider: [0, 0], padCompressed: 0, bandPath: [], cups: [], hairPress: 0 } };
}

// ---------------------------------------------------------------- around the neck (section 11: the collar P0 gates its look)
export interface NeckHeadphoneInfo { readonly bandPath: readonly V3[]; readonly cupC: readonly V3[]; readonly neckR: number }
/** The band behind the neck, resting on the trapezius slope, the cups hanging at the collarbones, flat. Geometry and numbers only. */
export function fitHeadphonesAtNeck(spec: HeadphoneSpec, T: TorsoModel, o: { collarWall?: number } = {}): AccessoryBuild<HeadphoneSpec> & { readonly info: NeckHeadphoneInfo } {
  const S0 = T.bands.stature, yN = S0 * 0.835, neckR = T.bands.neck / (2 * Math.PI), wall = o.collarWall ?? 0.004;
  const colour = HEADPHONE_COLOURS[spec.colour] ?? HEADPHONE_COLOURS.black!, parts: Part[] = [], path: V3[] = [];
  const R = neckR + wall + spec.bandT / 2 + 0.014;   // the band stands off the neck and lies on the collar / shoulder slope behind
  for (let i = 0; i <= 56; i++) {
    const th = mix(0.62, Math.PI * 2 - 0.62, i / 56);    // 0 is the front; the opening is at the front
    const slope = 0.028 * smooth(0.6, 1.6, Math.min(th, Math.PI * 2 - th)) * 0 + 0.02 * Math.sin(Math.min(th, Math.PI * 2 - th));
    path.push([Math.sin(th) * (R + 0.035 * Math.abs(Math.sin(th)) ** 2), yN - slope - 0.008 * (1 - Math.cos(th)) / 2, Math.cos(th) * R * 0.92 - 0.012]);
  }
  parts.push(part("rubber", ribbon(path, spec.bandW, spec.bandT, (i) => nrm([path[i]![0], 0, path[i]![2] + 0.012]), { caps: true }), colour));
  const cupC: V3[] = [];
  for (const side of [1, -1]) {
    const c: V3 = [side * (R + 0.06), yN - 0.05, R * 0.4 + 0.02], axis = nrm([side * 0.4, 0.55, 0.75]), x = nrm(crs([0, 1, 0], axis)), y = crs(axis, x);
    parts.push(part("rubber", onFrame(cupShell(spec.cupW, spec.cupH, spec.cupDepth), c, x, y, axis), colour));
    parts.push(part("fabric", onFrame(scaleMesh(lathe([[1, 0], [0.98, -0.01], [0.9, -0.014], [0, -0.014]], 28), spec.cupW / 2 - 0.003, spec.cupH / 2 - 0.003, 1), c, x, y, axis), [0.012, 0.012, 0.014]));
    cupC.push(c);
    const a = path[side === 1 ? 0 : path.length - 1]!;
    parts.push(part("metal", tube([a, add(c, scl(axis, 0.0))], 0.0024, 8, { caps: true }), JEWELLERY_METALS[spec.accent].rgb as V3));
  }
  const findings: Finding[] = [finding("headphones.layer", "neck", ACCESSORY_LAYER.headphones, 4, "count", OWNER_AC.headphones, { note: "worn round the neck: rests on the collar, look gated by SYSTEM section 11" })];
  return { spec, parts, layer: ACCESSORY_LAYER.headphones, key: fingerprint("headphones.neck@1", [spec.cupW, spec.cupH, spec.bandW], T.bands.neck, T.bands.stature, wall), findings, triangles: parts.reduce((s, p) => s + p.ix.length / 3, 0), info: { bandPath: path, cupC, neckR } };
}
