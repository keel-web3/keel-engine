// Belts (SYSTEM.md section 12, DESIGN.md 3.1): a strap round the waist band on the trunk's outer shell, a buckle, a tail
// through the keeper. Sizes are the retail ones (width 1.25 in dress, 1.5 in jeans, 1.5-1.75 casual; label = waist + 2 in;
// five holes at 1 in; a tail of 100-150 mm past the buckle). The strap's length comes from the loop's own perimeter on the
// shell, so the hole that reaches is chosen, not authored. Layer 1.5: over the waistband, under an outer that covers it.
import { publishedStream } from "../../species.ts";
import { JEWELLERY_METALS, type JewelleryMetal } from "../jewellery/materials.ts";
import { pickW } from "../jewellery/priors.ts";
import {
  ACCESSORY_LAYER, IN, OWNER_AC, add, clamp, crs, fingerprint, finding, lathe, mix, nrm, onFrame, part, ribbon, scl, sectionNormal, sectionPoint, slab, smooth, sub, tube, weld,
  type AccessoryBuild, type Finding, type MeshArrays, type Part, type Section, type TorsoModel, type V3,
} from "./common.ts";
import { pWear, type Cluster, type Sex } from "./priors.ts";

export const BELT_KINDS = ["dress", "casual", "western", "thin", "wide", "web", "sash"] as const;
export type BeltKind = (typeof BELT_KINDS)[number];
export const BUCKLES = ["frame", "box", "plate", "roller", "dring", "none"] as const;
export type Buckle = (typeof BUCKLES)[number];
export type BeltMaterial = "smooth" | "suede" | "canvas" | "patent";
/** Width ranges (m) per kind. dress 1-1.5 in (S: artofmanliness, permanentstyle), casual 1.5-1.75 in (S), thin 12-25 mm (U). */
export const BELT_WIDTH: Readonly<Record<BeltKind, readonly [number, number]>> = {
  dress: [0.028, 0.034], casual: [0.036, 0.040], western: [0.038, 0.045], thin: [0.012, 0.025], wide: [0.05, 0.075], web: [0.03, 0.038], sash: [0.035, 0.07],
};
export const BELT_THICK: Readonly<Record<BeltMaterial, readonly [number, number]>> = { smooth: [0.0035, 0.0045], suede: [0.0035, 0.0045], patent: [0.003, 0.004], canvas: [0.0018, 0.0028] };
export const BELT_COLOURS: Readonly<Record<string, V3>> = {
  black: [0.012, 0.012, 0.014], "dark-brown": [0.05, 0.026, 0.016], tan: [0.34, 0.2, 0.1], cognac: [0.28, 0.1, 0.035], oxblood: [0.13, 0.015, 0.02],
  navy: [0.012, 0.022, 0.07], olive: [0.1, 0.12, 0.05], white: [0.75, 0.74, 0.7], beige: [0.45, 0.38, 0.27], red: [0.5, 0.03, 0.04], pink: [0.7, 0.25, 0.4],
};
export type BeltColour = keyof typeof BELT_COLOURS | string;
export const BELT_PITCH = IN;          // hole pitch 1 in (U: retail convention)
export const BELT_HOLES = 5;
export const BUCKLE_ALLOWANCE = 2 * IN; // label = wrap + 2 in (S: sizing guides "waist plus two inches")
export type Rise = "low" | "mid" | "high";

export interface BeltSpec {
  readonly kind: BeltKind;
  readonly material: BeltMaterial;
  readonly colour: BeltColour;
  readonly width: number; readonly thick: number;
  readonly buckle: Buckle; readonly hardware: JewelleryMetal;
  /** frame buckle outer width (m) */
  readonly buckleW: number;
  readonly rise: Rise;
  /** the tip past the last hole (m), 0.035-0.05 */
  readonly tip: number;
  readonly keepers: 1 | 2;
  readonly edge: "painted" | "raw";
  /** retail size label (inches, even); absent: the one whose centre hole is nearest the body's loop (set by fitBelt) */
  readonly sizeIn?: number;
}

const S = (seed: unknown, f: string) => publishedStream(seed, f);
const WEIGHTS: Readonly<Record<Sex, readonly (readonly [BeltKind, number])[]>> = {
  m: [["casual", 0.42], ["dress", 0.26], ["web", 0.12], ["western", 0.06], ["wide", 0.01], ["thin", 0.02]],
  f: [["casual", 0.3], ["thin", 0.24], ["dress", 0.12], ["wide", 0.14], ["western", 0.08], ["web", 0.05]],
};
const COLOUR_W: readonly (readonly [string, number])[] = [["black", 0.45], ["dark-brown", 0.22], ["tan", 0.1], ["cognac", 0.08], ["navy", 0.04], ["oxblood", 0.03], ["olive", 0.03], ["white", 0.02], ["beige", 0.02], ["red", 0.005], ["pink", 0.005]];

/** A seeded belt or null (no belt). `ctx.loops` false (a pull-on bottom, a dress): none unless a wide belt is drawn for style. */
export function seedBelt(seed: unknown, ctx: { frame: Sex; cluster?: Cluster; loops?: boolean; coat?: boolean }): BeltSpec | null {
  const loops = ctx.loops ?? true, cl = ctx.cluster ?? "none";
  const rw = S(seed, "accessories.belt");
  if (ctx.coat && rw.f() < 0.5) return seedSash(seed);
  if (!loops && !(ctx.frame === "f" && rw.f() < 0.12)) return null;
  if (rw.f() >= pWear("belt", ctx.frame, cl)) return null;
  const kind = pickW(S(seed, "accessories.belt.kind"), WEIGHTS[ctx.frame]);
  return beltOf(seed, ctx.frame, cl, kind);
}
function seedSash(seed: unknown): BeltSpec { return { ...beltOf(seed, "f", "none", "sash"), buckle: "none" }; }
function beltOf(seed: unknown, frame: Sex, cl: Cluster, kind: BeltKind): BeltSpec {
  const r = S(seed, "accessories.belt.build");
  const [wlo, whi] = BELT_WIDTH[kind];
  const material: BeltMaterial = kind === "web" ? "canvas" : kind === "sash" ? "canvas" : r.f() < 0.1 ? "suede" : r.f() < (kind === "dress" ? 0.1 : 0.03) ? "patent" : "smooth";
  const [tlo, thi] = BELT_THICK[material];
  const metals: readonly (readonly [JewelleryMetal, number])[] = cl === "alt-punk" ? [["gunmetal", 0.4], ["steel", 0.4], ["silver", 0.2]] : cl === "maximalist" ? [["gold", 0.5], ["silver", 0.3], ["rose-gold", 0.1], ["gunmetal", 0.1]] : [["silver", 0.4], ["gold", 0.25], ["steel", 0.2], ["gunmetal", 0.1], ["white-gold", 0.05]];
  const buckle: Buckle = kind === "sash" ? "none" : kind === "web" ? (r.f() < 0.6 ? "roller" : "dring") : kind === "western" ? "plate"
    : kind === "wide" ? (r.f() < 0.6 ? "plate" : "box") : kind === "thin" ? (r.f() < 0.7 ? "frame" : "box") : r.f() < (kind === "dress" ? 0.1 : 0.2) ? "box" : "frame";
  const colour = kind === "web" ? pickW(r, [["olive", 0.3], ["black", 0.3], ["navy", 0.15], ["beige", 0.15], ["white", 0.1]] as const) : pickW(r, COLOUR_W);
  const width = +(wlo + (whi - wlo) * r.f()).toFixed(4);
  return {
    kind, material, colour, width, thick: +(tlo + (thi - tlo) * r.f()).toFixed(4), buckle, hardware: pickW(r, metals),
    buckleW: +(width + 0.008 + 0.004 * r.f()).toFixed(4), rise: pickW(r, [["low", frame === "m" ? 0.3 : 0.25], ["mid", 0.5], ["high", frame === "m" ? 0.2 : 0.25]] as const),
    tip: +(0.035 + 0.015 * r.f()).toFixed(4), keepers: r.f() < 0.35 ? 2 : 1, edge: material === "canvas" ? "raw" : r.f() < 0.55 ? "painted" : "raw",
  };
}

/** What the belt reads from the body: the trunk and the clothing wall on it (clothing's thickness map; TODO: loops). */
export interface BeltBody {
  readonly torso: TorsoModel;
  /** the garment stack's wall at the belt line (waistband + trousers, m); default 4 mm */
  readonly cloth?: number;
  /** TODO(clothing): belt-loop width (m) from the bottom's pattern; absent: not checked */
  readonly loopWidth?: number;
  /** belly sag of the belt line at the front (m): 0 level .. 0.025 (U), from the pelvis tilt and soft mass */
  readonly dropFront?: number;
}
export interface BeltInfo {
  readonly perimeter: number; readonly sizeIn: number; readonly holeIdx: number; readonly tail: number; readonly beltY: number;
  readonly path: readonly V3[]; readonly normals: readonly V3[]; readonly arc: readonly number[];
}
export type BeltBuild = AccessoryBuild<BeltSpec & { readonly sizeIn: number; readonly holeIdx: number }> & { readonly info: BeltInfo };

const RISE: Readonly<Record<Rise, number>> = { low: -0.04, mid: -0.022, high: 0 };   // metres per 1.7 m of stature below the natural waist (U)
export const beltKey = (s: BeltSpec, b: BeltBody): string => fingerprint("belt@1", [s.kind, s.width, s.thick, s.buckle, s.buckleW, s.rise, s.tip, s.keepers, s.sizeIn], { ...b.torso.bands, cloth: b.cloth ?? 0.004, drop: b.dropFront ?? 0.012 });
export const beltMaterialKey = (s: BeltSpec): string => fingerprint("belt.material@1", s.material, s.colour, s.hardware, s.edge);

/** The distance from a point (x, z) to the section's polyline (min over 480 samples), signed: negative inside. */
function polySD(sec: Section, x: number, z: number, N = 480): number {
  let best = Infinity, q = sectionPoint(sec, 0);
  for (let i = 1; i <= N; i++) {
    const r = sectionPoint(sec, (i / N) * Math.PI * 2), dx = r[0] - q[0], dz = r[1] - q[1], l2 = dx * dx + dz * dz || 1e-12;
    const t = clamp(((x - q[0]) * dx + (z - q[1]) * dz) / l2), px = q[0] + dx * t, pz = q[1] + dz * t;
    best = Math.min(best, Math.hypot(x - px, z - pz)); q = r;
  }
  const e = 2 / sec.n, f = Math.abs((x - sec.cx) / sec.a) ** sec.n + Math.abs((z - sec.cz) / sec.b) ** sec.n;
  void e;
  return f < 1 ? -best : best;
}

/** Fit a belt to a trunk: loop path on the shell, strap, buckle, keeper, tail, holes. */
export function fitBelt(spec: BeltSpec, body: BeltBody): BeltBuild {
  const T = body.torso, cloth = body.cloth ?? 0.004, drop = body.dropFront ?? 0.012, N = 288;
  const y0 = T.y.waist + RISE[spec.rise] * (T.bands.stature / 1.7);
  const off = cloth + spec.thick / 2 + 0.0004;
  const path: V3[] = [], nors: V3[] = [];
  for (let k = 0; k < N; k++) {
    const th = (k / N) * Math.PI * 2, front = Math.max(0, Math.cos(th)) ** 3;
    const y = y0 - drop * front, sec = T.skin(y), p = sectionPoint(sec, th), n = sectionNormal(sec, th);
    path.push([p[0] + n[0] * off, y, p[1] + n[1] * off]); nors.push([n[0], 0, n[1]]);
  }
  const seg = (a: V3, b: V3) => Math.hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
  const arc: number[] = [0];
  for (let k = 1; k <= N; k++) arc.push(arc[k - 1]! + seg(path[k - 1]!, path[k % N]!));
  const P = arc[N]!;   // the loop's perimeter along the strap's centre line
  // size: the retail label whose centre hole reaches (even inches), the hole that reaches
  const wrapAt = (sizeIn: number, idx: number) => sizeIn * IN - BUCKLE_ALLOWANCE + (idx - 2) * BELT_PITCH;
  const sizeIn = spec.sizeIn ?? Math.max(24, 2 * Math.round((P + BUCKLE_ALLOWANCE) / IN / 2));
  const holeIdx = clamp(Math.round((P - wrapAt(sizeIn, 2)) / BELT_PITCH) + 2, 0, BELT_HOLES - 1);
  const tail = spec.tip + (BELT_HOLES - 1 - holeIdx) * BELT_PITCH + 0.03;   // past the tongue
  // strap: from the buckle's far bar round the back to the buckle's near bar
  const hw = spec.buckle === "none" ? 0.004 : spec.buckleW / 2 + 0.002;
  const a0 = hw, a1 = P - hw;
  const at = (s: number): { p: V3; n: V3 } => {   // point at arc length s (wraps)
    const q = ((s % P) + P) % P; let k = 0; while (k < N - 1 && arc[k + 1]! <= q) k++;
    const t = (q - arc[k]!) / Math.max(1e-9, arc[k + 1]! - arc[k]!), p = path[k]!, p1 = path[(k + 1) % N]!, n = nors[k]!, n1 = nors[(k + 1) % N]!;
    return { p: [mix(p[0], p1[0], t), mix(p[1], p1[1], t), mix(p[2], p1[2], t)], n: nrm([mix(n[0], n1[0], t), 0, mix(n[2], n1[2], t)]) };
  };
  const strip = (s0: number, s1: number, lift: number, step = 0.004) => {
    const pts: V3[] = [], ns: V3[] = [], m = Math.max(3, Math.ceil((s1 - s0) / step));
    for (let i = 0; i <= m; i++) { const q = at(s0 + ((s1 - s0) * i) / m); pts.push(add(q.p, scl(q.n, lift))); ns.push(q.n); }
    return { pts, ns };
  };
  const parts: Part[] = [];
  const colour = BELT_COLOURS[spec.colour] ?? BELT_COLOURS.black!, metal = JEWELLERY_METALS[spec.hardware].rgb as V3;
  const cls = spec.material === "canvas" ? "fabric" : "leather";
  const main = strip(a0, a1, 0);
  parts.push(part(cls, ribbon(main.pts, spec.width, spec.thick, (i) => main.ns[i]!), colour));
  // tail over the strap on the buckle's far side (toward +x: the wearer's left), tapered at the tip
  const tl = strip(a0 + 0.006, a0 + 0.006 + tail, spec.thick * 1.02);
  const tw = (i: number) => { const s = i / (tl.pts.length - 1), toTip = (1 - s) * tail; return spec.width * (spec.kind === "dress" || spec.kind === "thin" ? 0.55 + 0.45 * smooth(0, 0.03, toTip) ** 0.5 : 0.7 + 0.3 * smooth(0, 0.012, toTip)); };
  parts.push(part(cls, ribbon(tl.pts, spec.width, spec.thick, (i) => tl.ns[i]!, { caps: true, widthAt: tw }), colour));
  // holes (dark discs) on the tail beyond the tongue
  const holes: MeshArrays[] = [];
  for (let j = holeIdx + 1; j < BELT_HOLES; j++) {
    const s = a0 + 0.006 + 0.012 + (j - holeIdx) * BELT_PITCH * 0.9; if (s > a0 + 0.006 + tail - 0.008) continue;
    const q = at(s), z = q.n, y: V3 = [0, 1, 0], x = nrm(crs(y, z));
    holes.push(onFrame(lathe([[0.00175, 0], [0.0016, 0], [0, 0]], 10), add(q.p, scl(z, spec.thick * 1.02 + spec.thick / 2 + 0.00008)), x, y, z));
  }
  if (holes.length) parts.push(part("dial", weld(holes), [0.004, 0.004, 0.005]));
  // keepers: a leather band round strap + tail, 4.5 cm past the buckle on the tail side
  for (let k = 0; k < spec.keepers; k++) {
    const s = a0 + 0.004 + 0.03 + k * 0.035 + (k ? 0 : 0.012), q = at(s), z = q.n, y: V3 = [0, 1, 0], x = nrm(crs(y, z));
    const hw2 = spec.width / 2 + 0.0012, d0 = -spec.thick / 2 - 0.0008, d1 = spec.thick * 2.02 + 0.0008, rc: V3[] = [];
    for (let i = 0; i < 40; i++) {
      const u = i / 40 * 4, side = Math.floor(u), f = u - side;
      const c: [number, number][] = [[-hw2, d0], [hw2, d0], [hw2, d1], [-hw2, d1]];
      const A = c[side % 4]!, B = c[(side + 1) % 4]!;
      rc.push(add(q.p, add(scl(x, mix(A[0], B[0], f)), scl(z, mix(A[1], B[1], f)))));
    }
    const ctr = add(q.p, scl(z, (d0 + d1) / 2));
    parts.push(part(cls, ribbon(rc, 0.0065, 0.0012, (i) => nrm(sub(rc[i]!, ctr)), { closed: true }), colour));
  }
  // buckle at the front (arc 0), local frame: z out, y up, x along the strap toward +x
  const f0 = at(0), z0 = f0.n, y0v: V3 = [0, 1, 0], x0 = nrm(crs(y0v, z0)), zTop = spec.thick * 2.02 + 0.0016;
  const bk = buckleParts(spec, zTop);
  for (const bp of bk) parts.push(part(bp.cls, onFrame(bp.mesh, f0.p, x0, y0v, z0), bp.rgb ?? metal));
  if (spec.kind === "sash") {
    // two free ends hang from the knot
    for (const sgn of [-1, 1]) {
      const pts: V3[] = [], L = 0.34 + 0.04 * sgn;
      for (let i = 0; i <= 14; i++) { const s = i / 14; pts.push(add(f0.p, add(scl(y0v, -s * L), add(scl(z0, 0.012 + 0.035 * s * s), scl(x0, sgn * (0.012 + 0.02 * s)))))); }
      parts.push(part("fabric", ribbon(pts, spec.width * 0.9, 0.003, () => z0, { caps: true }), colour));
    }
    parts.push(part("fabric", tube([add(f0.p, scl(z0, 0.008)), add(f0.p, scl(z0, 0.03))], 0.016, 10, { caps: true }), colour));
  }
  // diagnose
  const fs: Finding[] = [];
  let worstIn = 0, worstAir = 0;
  for (let k = 0; k < N; k++) {
    const th = (k / N) * Math.PI * 2, s = arc[k]!;
    if (s < a0 || s > a1) continue;
    const p = path[k]!, n = nors[k]!, y = p[1], sec = T.skin(y);
    const ix = p[0] - n[0] * spec.thick / 2, iz = p[2] - n[2] * spec.thick / 2;
    const d = polySD(sec, ix, iz) - cloth;   // gap between the strap's inner face and the garment shell
    worstIn = Math.min(worstIn, d); worstAir = Math.max(worstAir, d); void th;
  }
  fs.push(finding("belt.through-cloth", spec.kind, -worstIn * 1000, 0.5, "mm", OWNER_AC.belt, { max: true, note: "deepest the strap's inner face goes into the garment shell" }));
  fs.push(finding("belt.air-span", spec.kind, worstAir * 1000, 3, "mm", OWNER_AC.belt, { max: true, note: "largest gap between the strap's inner face and the garment shell outside the buckle" }));
  const wrapHole = wrapAt(sizeIn, holeIdx);
  fs.push(finding("belt.size-band", `${spec.kind} ${sizeIn}in hole ${holeIdx + 1}`, Math.abs(P - wrapHole) * 1000, BELT_PITCH * 500 + 0.5, "mm", OWNER_AC.belt, { max: true, note: "the nearest hole's distance from the loop's perimeter: more than half a pitch means no hole reaches" }));
  if (body.loopWidth !== undefined) fs.push(finding("belt.loop-clear", spec.kind, (body.loopWidth - spec.width) * 1000, 1, "mm", OWNER_AC.belt, { note: "belt width against the belt-loop width (clothing's pattern)" }));
  fs.push(finding("belt.layer", spec.kind, ACCESSORY_LAYER.belt, 1.5, "count", OWNER_AC.belt, { note: "stack position, between the base layer and the outer" }));
  const out = { ...spec, sizeIn, holeIdx };
  return {
    spec: out, parts, layer: ACCESSORY_LAYER.belt, key: beltKey(spec, body), findings: fs,
    triangles: parts.reduce((s, p) => s + p.ix.length / 3, 0), info: { perimeter: P, sizeIn, holeIdx, tail, beltY: y0, path, normals: nors, arc },
  };
}

interface BP { readonly cls: Part["cls"]; readonly mesh: MeshArrays; readonly rgb?: V3 }
function rrPath(w: number, h: number, r: number, z: number, n = 6): V3[] {
  const o: V3[] = [];
  for (const [cx, cy, a0] of [[w / 2 - r, h / 2 - r, 0], [-w / 2 + r, h / 2 - r, Math.PI / 2], [-w / 2 + r, -h / 2 + r, Math.PI], [w / 2 - r, -h / 2 + r, Math.PI * 1.5]] as const)
    for (let i = 0; i <= n; i++) { const a = a0 + (i / n) * (Math.PI / 2); o.push([cx + Math.cos(a) * r, cy + Math.sin(a) * r, z]); }
  return o;
}
/** Buckle parts in the buckle's frame (z out of the strap, y up, x along it); zTop the top of the strap stack. */
function buckleParts(s: BeltSpec, zTop: number): BP[] {
  const out: BP[] = [], w = s.buckleW, hgt = Math.max(0.034, s.width + 0.012), rb = Math.max(0.0016, Math.min(0.0028, s.width * 0.07));
  switch (s.buckle) {
    case "frame": case "roller": case "dring": {
      const z = zTop + rb;
      const frames = s.buckle === "dring" ? [-1, 1].map((q) => ({ w: w * 0.55, cx: q * w * 0.28 })) : [{ w, cx: 0 }];
      for (const f of frames) {
        const ring = rrPath(f.w, hgt, 0.007, z).map((p) => [p[0] + f.cx, p[1], p[2]] as V3);
        out.push({ cls: "metal", mesh: tube(ring, rb, 8, { closed: true }) });
      }
      if (s.buckle === "frame" || s.buckle === "roller") {
        const cb: V3[] = [[-w / 2 + w * 0.16, -hgt / 2 + 0.003, z], [-w / 2 + w * 0.16, hgt / 2 - 0.003, z]];
        out.push({ cls: "metal", mesh: tube(cb, rb * 0.9, 8, { caps: true }) });
        const pin: V3[] = [], L = w / 2 - 0.004 - (-w / 2 + w * 0.16);
        for (let i = 0; i <= 8; i++) { const t = i / 8; pin.push([-w / 2 + w * 0.16 + L * t, 0.0005 + 0.003 * Math.sin(Math.PI * t) * 0, z + 0.0012 * Math.sin(Math.PI * t) + (1 - t) * 0.0004]); }
        out.push({ cls: "metal", mesh: tube(pin, rb * 0.55, 6, { caps: true }) });
        if (s.buckle === "roller") out.push({ cls: "metal", mesh: tube([[-w / 2 + w * 0.34, -hgt / 2 + 0.003, z], [-w / 2 + w * 0.34, hgt / 2 - 0.003, z]], rb * 0.75, 8, { caps: true }) });
      }
      break;
    }
    case "box": {
      const m = slab(w + 0.004, hgt + 0.004, 0.0045, 0.006, 3, 0.4);
      out.push({ cls: "metal", mesh: onFrame(m, [0, 0, zTop + 0.00225], [1, 0, 0], [0, 1, 0], [0, 0, 1]) });
      out.push({ cls: "dial", mesh: onFrame(slab(w - 0.008, hgt - 0.008, 0.001, 0.004, 3, 0.2), [0, 0, zTop + 0.0049], [1, 0, 0], [0, 1, 0], [0, 0, 1]), rgb: [0.01, 0.01, 0.012] });
      break;
    }
    case "plate": {
      const pw = s.kind === "western" ? 0.072 : s.kind === "wide" ? 0.06 : 0.05, ph = s.kind === "western" ? 0.05 : 0.038;
      out.push({ cls: "metal", mesh: onFrame(slab(pw, ph, 0.006, 0.012, 4, 0.5), [0, 0, zTop + 0.003], [1, 0, 0], [0, 1, 0], [0, 0, 1]) });
      out.push({ cls: "metal", mesh: onFrame(lathe([[0.012, 0], [0.011, 0.0018], [0.0065, 0.003], [0.0, 0.0034]], 18), [0, 0, zTop + 0.006], [1, 0, 0], [0, 1, 0], [0, 0, 1]) });
      break;
    }
    case "none": break;
  }
  return out;
}
