// Finger rings: one generative program (keel.character@1 jewellery.rings). Bands, stacks, signets, stone rings, wedding
// bands, thumb and midi rings are values of a few primitives (band width and thickness, profile, a face or a stone), fitted to
// the wearer's finger: the ring's inner circle is the finger's own radius (the chain's capsule, the one the grips wrap) plus
// an ease, so its fit cannot fail, and it sits between the knuckles on a bone's segment. Each ring rides its phalanx's frame.
// Segment space: origin at the phalanx's proximal joint, +x along the bone toward the fingertip, +y the back of the finger
// (dorsal), +z across. A ring's axis is +x.
import { publishedStream } from "../../species.ts";
import { fnv1a32 } from "@keel-engine/core";
import { add, append, empty, extrude, frameOf, lathe, len, nrm, part, placeMesh, placePart, scl, slab, sub, toWorld, tube, type Frame, type MeshArrays, type Part, type V3 } from "./geom.ts";
import { JEWELLERY_METALS, STONES, type JewelleryMetal, type StoneName } from "./materials.ts";
import { OWNER, finding, type JewelleryFinding } from "./diagnose.ts";
import { METAL_W, P_MARRIED, P_OTHER_RING, P_WEDDING_RING_GIVEN_MARRIED, ageBandOf, pickW, seedAge, type Sex } from "./priors.ts";
import { setStone, type StoneSpec } from "./ear.ts";
import type { Cluster } from "./style.ts";

export const FINGER_NAMES = ["index", "middle", "ring", "little", "thumb"] as const;
export type FingerName = (typeof FINGER_NAMES)[number];
export const RING_KINDS = ["band", "wedding", "signet", "stone", "eternity"] as const;
export type RingKind = (typeof RING_KINDS)[number];
export const RING_PROFILES = ["flat", "comfort", "dome", "knife"] as const;
export type RingProfile = (typeof RING_PROFILES)[number];
export type RingStation = "base" | "midi";

/** What the fit needs of one finger: its three bone lengths (m) and its capsule radius (m), as the hand's chains give them. */
export interface FingerData { readonly lens: readonly [number, number, number]; readonly r: number }
export interface HandData { readonly side: "L" | "R"; readonly fingers: Readonly<Record<FingerName, FingerData>> }
/** The posed bone frames (segment space frames, in the hand's world): per finger the three phalanges (a thumb: metacarpal, proximal, distal). */
export interface HandPose { readonly side: "L" | "R"; readonly frames: Readonly<Record<FingerName, readonly [Frame, Frame, Frame]>> }
/** A rigid thing the hand may not enter: signed distance (m, negative inside), e.g. the steering rim's tube. */
export interface GripShell { readonly name: string; readonly sd: (p: V3) => number }

export interface RingSpec {
  readonly kind: RingKind;
  readonly side: "L" | "R";
  readonly finger: FingerName;
  readonly station: RingStation;
  readonly metal: JewelleryMetal;
  /** one band's width along the finger (m) */
  readonly width: number;
  /** bands side by side (a stack) */
  readonly bands: number;
  /** the band's radial thickness (m) */
  readonly thick: number;
  readonly profile: RingProfile;
  /** 0 snug .. 1 loose: the inner radius is the finger's times 1.012 + 0.06 ease */
  readonly ease: number;
  /** signet: the face (along the finger, across, raised) */
  readonly face: { readonly along: number; readonly across: number; readonly raised: number; readonly oval: boolean } | null;
  /** stone ring: the stone on the back of the finger; eternity: the small stones round the front half */
  readonly stone: StoneSpec | null;
}

const canon = (v: unknown): string => JSON.stringify(v, (_k, x) => (typeof x === "number" ? +x.toFixed(6) : x));
export const ringKey = (r: readonly RingSpec[]): string => fnv1a32(canon(r)).toString(16).padStart(8, "0");
export const ringMaterialKey = (r: readonly RingSpec[]): string => fnv1a32(canon(r.map((x) => [x.metal, x.stone?.colour ?? null]))).toString(16).padStart(8, "0");

// ---------------------------------------------------------------- seeding

/** Segment a station sits on (a thumb's proximal phalanx is its second bone) and where along it (fraction of the bone). */
export const stationOf = (finger: FingerName, station: RingStation): { seg: 0 | 1; frac: number } =>
  finger === "thumb" ? { seg: 1, frac: 0.5 } : station === "midi" ? { seg: 1, frac: 0.5 } : { seg: 0, frac: 0.6 };
/** The finger's radius at a segment, against its capsule radius (the middle phalanx is the slimmer). */
const TAPER = { base: 1.0, midi: 0.92, thumb: 0.96 } as const;
export const radiusAt = (f: FingerData, finger: FingerName, station: RingStation): number => f.r * (finger === "thumb" ? TAPER.thumb : station === "midi" ? TAPER.midi : TAPER.base);

const S = (seed: unknown, f: string) => publishedStream(seed, f);

const FINGER_W: Record<Sex, readonly (readonly [FingerName, number])[]> = {
  f: [["index", 0.24], ["middle", 0.2], ["ring", 0.3], ["little", 0.12], ["thumb", 0.06]],
  m: [["ring", 0.22], ["little", 0.3], ["index", 0.2], ["middle", 0.14], ["thumb", 0.1]],
};
const COUNT_W: Record<Cluster, readonly (readonly [number, number])[]> = {
  none: [[1, 1]], minimal: [[1, 0.7], [2, 0.3]], traditional: [[1, 0.5], [2, 0.35], [3, 0.15]],
  "alt-punk": [[2, 0.25], [3, 0.3], [4, 0.25], [5, 0.2]], maximalist: [[3, 0.2], [4, 0.25], [5, 0.25], [7, 0.3]],
};

/**
 * The rings worn: a wedding band (married, by age) and the other rings (P_OTHER_RING, how many by style cluster). Each primitive
 * draws its own stream. Rings stack along a finger without overlapping (fitRings lays them out); at most three to a finger.
 */
export function seedRings(seed: unknown, ctx: { frame: Sex; age?: number; cluster?: Cluster }): RingSpec[] {
  const frame = ctx.frame, age = ctx.age ?? seedAge(S(seed, "jewellery.age")), band = ageBandOf(age), cluster = ctx.cluster ?? "traditional";
  const out: RingSpec[] = [];
  const mr = S(seed, "jewellery.rings.metal");
  const metalOf = (): JewelleryMetal => pickW(mr, METAL_W[frame].value as readonly (readonly [JewelleryMetal, number])[]);
  const count = (side: "L" | "R", finger: FingerName, station: RingStation) => out.filter((r) => r.side === side && r.finger === finger && r.station === station).length;
  // wedding band
  const wr = S(seed, "jewellery.rings.wedding");
  if (wr.f() < P_MARRIED[band].value && wr.f() < P_WEDDING_RING_GIVEN_MARRIED[frame].value) {
    const side: "L" | "R" = wr.f() < 0.88 ? "L" : "R", metal = metalOf();
    out.push(mk({ kind: "wedding", side, finger: "ring", station: "base", metal, width: frame === "m" ? 0.005 + 0.002 * wr.f() : 0.002 + 0.0025 * wr.f(), bands: 1, thick: 0.0016 + 0.0006 * wr.f(), profile: wr.f() < 0.7 ? "comfort" : "flat", ease: wr.f(), face: null, stone: null }));
    // (an engagement ring over it, for some married women: a solitaire on the same finger)
    if (frame === "f" && wr.f() < 0.45) out.push(mk({ kind: "stone", side, finger: "ring", station: "base", metal: out[0]!.metal, width: 0.0018, bands: 1, thick: 0.0015, profile: "flat", ease: out[0]!.ease, face: null, stone: { kind: wr.f() < 0.8 ? "round" : "princess", colour: "diamond", size: 0.004 + 0.0025 * wr.f(), setting: wr.f() < 0.7 ? "prong" : "bezel" } }));
  }
  // the other rings
  const orr = S(seed, "jewellery.rings.other");
  const clusterK: Record<Cluster, number> = { none: 0.25, minimal: 0.9, traditional: 1.1, "alt-punk": 2.2, maximalist: 2.2 };
  if (orr.f() < Math.min(0.95, P_OTHER_RING[frame][band] * clusterK[cluster])) {
    const n = pickW(S(seed, "jewellery.rings.count"), COUNT_W[cluster]);
    const fr = S(seed, "jewellery.rings.fingers"), st = S(seed, "jewellery.rings.style");
    for (let i = 0; i < n; i++) {
      let finger = pickW(fr, FINGER_W[frame]);
      const side: "L" | "R" = fr.f() < 0.5 ? "L" : "R";
      const midiOK = finger !== "thumb" && (cluster === "maximalist" || cluster === "alt-punk" || (cluster === "traditional" && frame === "f" && st.f() < 0.12));
      let station: RingStation = midiOK && st.f() < 0.3 ? "midi" : "base";
      if (count(side, finger, station) >= (station === "midi" ? 1 : 2)) { finger = "index"; station = "base"; if (count(side, finger, station) >= 2) continue; }
      if (out.some((r) => r.side === side && r.finger === finger && r.station === station && (r.kind === "signet" || (r.stone && r.kind === "stone")) )) continue;
      const kind: RingKind = pickW(st, frame === "m"
        ? [["signet", cluster === "traditional" ? 0.38 : 0.2], ["band", 0.45], ["stone", 0.06], ["eternity", 0.02]] as const
        : [["band", cluster === "minimal" ? 0.75 : 0.45], ["stone", 0.28], ["signet", 0.08], ["eternity", 0.12]] as const);
      const heavy = frame === "m" || cluster === "alt-punk" || cluster === "maximalist";
      const width = kind === "signet" ? (frame === "m" ? 0.005 + 0.004 * st.f() : 0.004 + 0.002 * st.f()) : heavy ? (frame === "m" ? 0.003 + 0.005 * st.f() : 0.003 + 0.0025 * st.f()) : 0.0015 + 0.0028 * st.f();
      const thick = (heavy ? 0.0017 : 0.0012) + 0.0007 * st.f();
      const profile: RingProfile = pickW(st, [["flat", 0.35], ["comfort", 0.3], ["dome", 0.25], ["knife", 0.1]] as const);
      const stone: StoneSpec | null = kind === "stone" || kind === "eternity"
        ? { kind: kind === "eternity" ? "round" : pickW(st, [["round", 0.5], ["cabochon", 0.2], ["emerald", 0.12], ["pear", 0.08], ["princess", 0.1]] as const), colour: pickW(st, [["diamond", 0.36], ["sapphire", 0.1], ["ruby", 0.1], ["emerald", 0.08], ["amethyst", 0.08], ["onyx", 0.1], ["turquoise", 0.08], ["opal", 0.05], ["topaz", 0.05]] as const) as StoneName, size: kind === "eternity" ? 0.0016 : 0.004 + 0.004 * st.f(), setting: pickW(st, [["prong", 0.5], ["bezel", 0.4], ["flat", 0.1]] as const) }
        : null;
      const bands = kind === "band" && cluster !== "none" && st.f() < (cluster === "minimal" ? 0.25 : 0.4) ? 1 + Math.floor(st.f() * 3) : 1;
      out.push(mk({
        kind, side, finger, station, metal: heavy && st.f() < 0.5 ? out[0]?.metal ?? metalOf() : metalOf(), width, bands, thick, profile, ease: st.f(),
        face: kind === "signet" ? { along: 0.011 + 0.005 * st.f(), across: 0.009 + 0.004 * st.f(), raised: 0.0012 + 0.0014 * st.f(), oval: st.f() < 0.55 } : null, stone,
      }));
    }
  }
  return out;
}
const mk = (r: RingSpec): RingSpec => ({ ...r, width: +r.width.toFixed(5), thick: +r.thick.toFixed(5), ease: +r.ease.toFixed(3) });

// ---------------------------------------------------------------- fit

export interface RingFit {
  readonly spec: RingSpec;
  /** the segment the ring rides (0 the first bone of the chain) and its centre along it (m from the segment's origin) */
  readonly seg: 0 | 1;
  readonly s: number;
  /** inner and outer radius of the band (m), the finger's radius there */
  readonly rIn: number;
  readonly rOut: number;
  readonly fingerR: number;
  /** the finger's axis offset from the bone line in segment space (m), measured from the skin where known */
  readonly cy: number;
  readonly cz: number;
  /** the total width along the finger (the stack) */
  readonly total: number;
  /** the segment length and whether the ring fits between the knuckles (clear of both joints by 1.5 mm) */
  readonly segLen: number;
  readonly fits: boolean;
}
const GAP = 0.0003, KNUCKLE = 0.0015;
/** a band (or a stack's row) is never wider than this share of its bone */
export const MAX_BAND_OF_BONE = 0.6;

/** The width a ring takes along its finger. */
export const ringWidth = (s: RingSpec): number => s.bands * s.width + (s.bands - 1) * GAP;
const ringLen = (s: RingSpec): number => Math.max(ringWidth(s), s.face ? Math.min(s.face.along, 0.014) * 0 + ringWidth(s) : 0);

/**
 * Lay the rings out on the hands: per (hand, finger, station) side by side along the bone, centred in the room between its
 * knuckles, the inner circle the finger's radius at the station times 1.012 + 0.06 ease. A signet's face is on the back of the finger.
 */
/** The skin's cross-section where a ring will sit, if the body can measure it: radius and axis offset (segment space). */
export type SkinSection = (side: "L" | "R", finger: FingerName, seg: 0 | 1, s: number, width: number, capsuleR: number) => { r: number; cy: number; cz: number } | null;
/** The widest a band is worn (m), absolute: women's plain and stack bands 2-4 mm, a heavy single band to 6, a signet's shank to 5; men about 1.3 times. */
export const maxBandWidth = (s: Pick<RingSpec, "kind" | "bands">, frame: "f" | "m"): number => {
  const w = s.kind === "signet" ? 0.005 : s.kind === "band" ? (s.bands > 1 ? 0.004 : 0.006) : 0.004;
  return frame === "m" ? w * 1.3 : w;
};
export function fitRings(specs: readonly RingSpec[], hands: Readonly<Record<"L" | "R", HandData>>, skin?: SkinSection, frame: "f" | "m" = "f"): RingFit[] {
  const out: RingFit[] = [], groups = new Map<string, RingSpec[]>();
  for (const sp of specs) { const k = `${sp.side}.${sp.finger}.${sp.station}`; (groups.get(k) ?? groups.set(k, []).get(k)!).push(sp); }
  const clamped = new Map<RingSpec, RingSpec>();
  for (const g of groups.values()) {
    const sp0 = g[0]!, hand = hands[sp0.side], fd = hand.fingers[sp0.finger], { seg, frac } = stationOf(sp0.finger, sp0.station), segLen = fd.lens[seg];
    const capW = MAX_BAND_OF_BONE * segLen, capFace = (r: number) => ({ across: 1.8 * r, along: capW });
    // bands never wider than 60% of the bone (a stack's whole row too), a signet's face no wider than the finger
    const gs = g.map((sp) => {
      const w = Math.min(sp.width, maxBandWidth(sp, frame), capW / sp.bands - (sp.bands - 1) * GAP / sp.bands);
      const f = sp.face ? { ...sp.face, across: Math.min(sp.face.across, capFace(radiusAt(fd, sp0.finger, sp0.station)).across), along: Math.min(sp.face.along, capFace(0).along) } : null;
      const c = { ...sp, width: +w.toFixed(5), face: f };
      clamped.set(sp, c);
      return c;
    });
    const widths = gs.map(ringWidth), total = widths.reduce((a, b) => a + b, 0) + (g.length - 1) * GAP;
    const room = segLen - 2 * KNUCKLE;
    // centred at `frac` of the bone from the proximal joint (clear of the knuckle's bulge), kept between the knuckles
    let x = Math.min(Math.max(KNUCKLE, segLen * frac - total / 2), Math.max(KNUCKLE, segLen - KNUCKLE - total));
    gs.forEach((sp, i) => {
      const w = widths[i]!, cap = radiusAt(fd, sp0.finger, sp0.station), m = skin?.(sp.side, sp.finger, seg, x + w / 2, w, fd.r) ?? null, fr = m ? Math.min(Math.max(m.r, cap * 0.7), cap * 1.5) : cap, rIn = fr * (1.012 + 0.06 * sp.ease);
      out.push({ spec: sp, seg, s: x + w / 2, rIn, rOut: rIn + sp.thick, fingerR: fr, cy: m?.cy ?? 0, cz: m?.cz ?? 0, total: w, segLen, fits: total <= room + 1e-9 });
      x += w + GAP;
    });
  }
  return specs.map((sp) => out.find((f) => f.spec === clamped.get(sp))!);
}

// ---------------------------------------------------------------- geometry (segment space)

const bandProfile = (rIn: number, thick: number, w: number, profile: RingProfile): [number, number][] => {
  const rOut = rIn + thick, c = Math.min(0.00045, thick * 0.3, w * 0.3), ci = profile === "comfort" ? Math.min(0.0008, thick * 0.55, w * 0.3) : c * 0.7;
  const bulge = profile === "dome" ? thick * 0.5 : 0;
  const outerAt = (z: number): number => profile === "knife" ? rOut - thick * 0.85 * Math.min(1, Math.abs(z) / (w / 2)) : rOut + bulge * (1 - (2 * z / w) ** 2) - (profile === "dome" ? bulge * 0 : 0);
  const pts: [number, number][] = [];
  pts.push([rIn, -w / 2 + ci], [rIn + ci, -w / 2]);
  const m = 7;
  pts.push([outerAt(-w / 2) - c, -w / 2]);
  for (let i = 0; i <= m; i++) { const z = -w / 2 + (w * i) / m; pts.push([outerAt(z), z]); }
  pts.push([outerAt(w / 2) - c, w / 2], [rIn + ci, w / 2], [rIn, w / 2 - ci], [rIn, -w / 2 + ci]);
  return pts;
};
const along = (m: MeshArrays, s: number, dy = 0, dz = 0): MeshArrays => placeMesh(m, { o: [s, dy, dz], x: [0, 0, -1], y: [0, 1, 0], z: [1, 0, 0] });

/** The ring's parts in segment space (the band round the +x axis through (s, 0, 0); a face or stone on +y). */
export function ringParts(fit: RingFit): Part[] {
  const ps = ringPartsAt(fit);
  if (!fit.cy && !fit.cz) return ps;
  const f: Frame = { o: [0, fit.cy, fit.cz], x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] };
  return ps.map((p) => placePart(p, f));
}
function ringPartsAt(fit: RingFit): Part[] {
  const sp = fit.spec, parts: Part[] = [];
  const bandMesh = empty();
  const total = ringWidth(sp);
  for (let b = 0; b < sp.bands; b++) {
    const x0 = fit.s - total / 2 + sp.width / 2 + b * (sp.width + GAP);
    append(bandMesh, along(lathe(bandProfile(fit.rIn, sp.thick, sp.width, sp.profile), 36), x0));
  }
  parts.push(part("metal", bandMesh));
  const top = fit.rOut + (sp.profile === "dome" ? sp.thick * 0.5 : 0);
  if (sp.kind === "signet" && sp.face) {
    const f = sp.face, along_ = Math.min(f.along, Math.max(sp.width * 1.2, 0.009)), m = sp.face.oval ? ellipseSlab(f.across, along_, f.raised) : slab(f.across, along_, f.raised, Math.min(f.across, along_) * 0.28, 3);
    // (the shoulders: the band swells under the face, so it does not float)
    const sh = empty(), hw = Math.min(along_ * 0.45, sp.width / 2 + 0.0015); append(sh, along(lathe([[fit.rIn, -hw], [fit.rOut + 0.0004, -hw + 0.0008], [fit.rOut + 0.0006, hw - 0.0008], [fit.rIn, hw]], 24), fit.s));
    parts.push(part("metal", sh));
    parts.push(part("metal", placeMesh(m, { o: [fit.s, top + f.raised / 2 - 0.0003, 0], x: [0, 0, 1], y: [1, 0, 0], z: [0, 1, 0] })));
  } else if (sp.kind === "stone" && sp.stone) {
    const st = sp.stone, gal = Math.max(0.0012, st.size * 0.28);
    const g = lathe([[st.size * 0.42, 0], [st.size * 0.34, gal * 0.5], [st.size * 0.3, gal]], 16);
    parts.push(part("metal", placeMesh(g, { o: [fit.s, top - 0.0004, 0], x: [0, 0, 1], y: [1, 0, 0], z: [0, 1, 0] })));
    parts.push(...setStone(st, [fit.s, top + gal - 0.0002, 0], [0, 1, 0]));
  } else if (sp.kind === "eternity" && sp.stone) {
    const st = sp.stone, n = Math.max(8, Math.floor((Math.PI * 1.0 * fit.rOut) / (st.size * 1.15)));
    for (let k = 0; k < n; k++) {
      const a = Math.PI / 2 - Math.PI * 0.5 + (Math.PI * (k + 0.5)) / n;   // the back half round the top
      const dy = Math.sin(a) * (fit.rOut + st.size * 0.12), dz = Math.cos(a) * (fit.rOut + st.size * 0.12);
      parts.push(...setStone({ ...st, setting: "flat" }, [fit.s, dy, dz], [0, Math.sin(a), Math.cos(a)]));
    }
  }
  return parts;
}
function ellipseSlab(w: number, h: number, t: number): MeshArrays {
  const poly: [number, number][] = [];
  for (let i = 0; i < 28; i++) { const a = (i / 28) * Math.PI * 2; poly.push([Math.cos(a) * w / 2, Math.sin(a) * h / 2]); }
  return extrude(poly, t);
}

// ---------------------------------------------------------------- diagnose

const dot3 = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
/** Distance between two segments (closest points), p0-p1 and q0-q1. */
export function segDist(p0: V3, p1: V3, q0: V3, q1: V3): number {
  const d1 = sub(p1, p0), d2 = sub(q1, q0), r = sub(p0, q0), a = dot3(d1, d1), e = dot3(d2, d2), f = dot3(d2, r);
  let s: number, t: number;
  const c = dot3(d1, r), b = dot3(d1, d2), den = a * e - b * b;
  s = den > 1e-18 ? Math.min(1, Math.max(0, (b * f - c * e) / den)) : 0;
  t = (b * s + f) / (e || 1);
  if (t < 0) { t = 0; s = Math.min(1, Math.max(0, -c / (a || 1))); } else if (t > 1) { t = 1; s = Math.min(1, Math.max(0, (b - c) / (a || 1))); }
  const c1 = add(p0, scl(d1, s)), c2 = add(q0, scl(d2, t));
  return len(sub(c1, c2));
}
const NEIGHBOURS: Record<FingerName, readonly FingerName[]> = { index: ["middle", "thumb"], middle: ["index", "ring"], ring: ["middle", "little"], little: ["ring"], thumb: ["index"] };
const segEnds = (fr: Frame, L: number): [V3, V3] => [fr.o, add(fr.o, scl(fr.x, L))];

/**
 * The rings' findings. Per ring: it fits the finger (inner/finger radius 1.012..1.072), sits between the knuckles, the row
 * fits its bone. Per hand pose: a ring's clearance from the neighbouring fingers' capsules (the lateral extent of the band;
 * skin gives about 1 mm) and from the grip shells (the ring's rim sampled round and across against the shell's distance).
 */
export function diagnoseRings(fits: readonly RingFit[], hands: Readonly<Record<"L" | "R", HandData>>, o: { poses?: readonly HandPose[]; shells?: readonly GripShell[] } = {}): JewelleryFinding[] {
  const out: JewelleryFinding[] = [];
  for (const f of fits) {
    const sp = f.spec, it = `${sp.side}.ring.${sp.finger}.${sp.kind}`;
    out.push(finding("ring.fit-ratio-min", it, f.rIn / f.fingerR, 1.0, "count", OWNER.ring, { note: "inner radius / finger radius" }));
    out.push(finding("ring.fit-ratio-max", it, f.rIn / f.fingerR, 1.08, "count", OWNER.ring, { max: true }));
    out.push(finding("ring.between-knuckles", it, f.fits ? 1 : 0, 1, "bool", OWNER.ring, { note: `row ${(f.total * 1000).toFixed(1)} mm in ${(f.segLen * 1000).toFixed(1)} mm` }));
    out.push(finding("ring.station-clear-of-joints", it, Math.min(f.s - ringWidth(sp) / 2, f.segLen - (f.s + ringWidth(sp) / 2)) * 1000, KNUCKLE * 1000 - 0.05, "mm", OWNER.ring, { note: "band edge to the nearer joint" }));
    out.push(finding("ring.thick-in-band", it, sp.thick >= 0.0009 && sp.thick <= 0.0028 ? 1 : 0, 1, "bool", OWNER.ringSeed));
    out.push(finding("ring.width-in-band", it, sp.width >= 0.0012 && sp.width <= 0.0095 ? 1 : 0, 1, "bool", OWNER.ringSeed));
  }
  // over the poses
  for (const f of fits) {
    const sp = f.spec, it = `${sp.side}.ring.${sp.finger}.${sp.kind}`;
    let worstN = Infinity, worstG = Infinity, whatN = "", whatG = "";
    for (const pose of o.poses ?? []) {
      if (pose.side !== sp.side) continue;
      const hand = hands[pose.side], seg = pose.frames[sp.finger][f.seg], w = ringWidth(sp);
      const off = add(scl(seg.y, f.cy), scl(seg.z, f.cz)), a = add(add(seg.o, off), scl(seg.x, f.s - w / 2)), b = add(add(seg.o, off), scl(seg.x, f.s + w / 2));
      for (const nb of NEIGHBOURS[sp.finger]) {
        const nf = hand.fingers[nb], frs = pose.frames[nb];
        for (let k = 0; k < 3; k++) {
          const [p, q] = segEnds(frs[k]!, nf.lens[k]!);
          const c = segDist(a, b, p, q) - (f.rOut + nf.r * (k === 0 ? 1 : k === 1 ? TAPER.midi : 0.85));
          if (c < worstN) { worstN = c; whatN = `${nb}.${k}`; }
        }
      }
      for (const sh of o.shells ?? []) {
        // the band's outer rim sampled round and across (24 round, both edges and the middle); a signet's face and a stone stand off the back
        for (let i = 0; i < 24; i++) {
          const th = (i / 24) * Math.PI * 2, dy = Math.cos(th), dz = Math.sin(th);
          for (const du of [-w / 2, 0, w / 2]) {
            const local: V3 = [f.s + du, f.cy + dy * f.rOut, f.cz + dz * f.rOut], p = toWorld(seg, local);
            const d = sh.sd(p);
            if (d < worstG) { worstG = d; whatG = sh.name; }
          }
        }
        if (sp.kind === "signet" && sp.face) { const top = toWorld(seg, [f.s, f.cy + f.rOut + sp.face.raised, f.cz]), d = sh.sd(top); if (d < worstG) { worstG = d; whatG = `${sh.name} (face)`; } }
        if (sp.kind === "stone" && sp.stone) { const top = toWorld(seg, [f.s, f.cy + f.rOut + sp.stone.size * 0.6, f.cz]), d = sh.sd(top); if (d < worstG) { worstG = d; whatG = `${sh.name} (stone)`; } }
      }
    }
    if (Number.isFinite(worstN)) out.push(finding("ring.clear-of-neighbour-finger", it, worstN * 1000, -1.0, "mm", OWNER.ring, { note: `over ${(o.poses ?? []).length} poses, worst ${whatN} (skin gives about 1 mm)` }));
    if (Number.isFinite(worstG)) out.push(finding("ring.clear-of-grip", it, worstG * 1000, -1.0, "mm", OWNER.ring, { note: `worst ${whatG}: a gripping finger's skin rests on the shell, the band's thickness is the rest` }));
  }
  return out;
}
export { nrm, frameOf, tube, JEWELLERY_METALS, STONES };
