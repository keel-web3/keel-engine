// Eyewear as parameters: a lens outline (a superellipse with the warps that make each family), a rim style, a bridge,
// temples (fitted to the real head's ears by the engine), a frame material and a lens. Sizes follow optical frame
// sizing (lens width A, lens height B, bridge DBL, in mm on the frame), and fitEyewear() sizes a frame to a head:
// the bridge from the nose's width at the pads, the front's width from the head's width at the temples.
// Geometry is built by the engine (SKYWAY src/eyewear.ts) from these numbers; everything here is plain data.
// Her aviators and Him's round frames are two values (HER_AVIATOR, HIM_ROUND): their outline numbers are today's.
import type { RGB } from "./pigment.ts";

export const EYEWEAR_SHAPES = ["aviator", "wayfarer", "round", "cat-eye", "rectangular", "oversized", "rimless", "browline", "sport-wrap", "visor"] as const;
export type EyewearShape = (typeof EYEWEAR_SHAPES)[number];
export const RIM_STYLES = ["wire", "acetate", "browline", "rimless", "semi"] as const;
export type RimStyle = (typeof RIM_STYLES)[number];
export const BRIDGE_STYLES = ["double", "keyhole", "saddle", "single", "shield"] as const;
export type BridgeStyle = (typeof BRIDGE_STYLES)[number];
export const TEMPLE_STYLES = ["wire", "acetate", "sport"] as const;
export type TempleStyle = (typeof TEMPLE_STYLES)[number];

/** A lens outline (lens space: x outward from the lens centre, y up; metres). */
export interface Outline {
  readonly n: number;
  /** superellipse exponent (2 an ellipse .. 6 a rounded rectangle) */
  readonly p: number;
  /** half widths: outer (toward the temple), inner (toward the nose); half heights: top, bottom */
  readonly xo: number; readonly xi: number; readonly yt: number; readonly yb: number;
  /** the aviator's teardrop: the inner bottom drawn up along the nose [amp, ex1, ex2] and in [amp] */
  readonly tear?: readonly [number, number, number] | undefined; readonly tearX?: number | undefined;
  /** the top rising toward the temple (outer half): y += rise * cos * max(0, sin)^2 */
  readonly rise?: number | undefined;
  /** the cat-eye's wing: the outer top corner lifted and drawn out [x, y]; the top edge flattened by topFlat */
  readonly wing?: readonly [number, number] | undefined; readonly topFlat?: number | undefined;
  /** the wayfarer's trapezoid: the top wider than the bottom (x scaled by 1 + taper * sin) and the outer top raised */
  readonly taper?: number | undefined; readonly lift?: number | undefined;
  /** a shield (sport wrap, visor): one lens across both eyes, the nose notch's half width and height */
  readonly shield?: { readonly notchW: number; readonly notchH: number } | undefined;
}

export interface FrameMaterial {
  readonly kind: "acetate" | "metal" | "titanium";
  readonly colour: RGB;
  /** the pattern's second colour (tortoise spots, horn streaks, a two-tone's bottom, a browline's wire) */
  readonly colour2: RGB;
  readonly pattern: "solid" | "tortoise" | "horn" | "translucent" | "two-tone" | "crystal" | "fade";
  /** 0 matte .. 1 high gloss */
  readonly finish: number;
}

export interface LensSpec {
  readonly kind: "sun" | "clear" | "tint";
  readonly tint: RGB;
  /** opacity at the top / at the bottom of the gradient (1 opaque .. 0.05 clear) */
  readonly alpha: number; readonly alphaBot: number;
  /** the gradient's span, object y relative to the lens centre [bottom, top] (a legacy recipe draws its saved absolute span) */
  readonly grad: readonly [number, number];
  /** a mirror coating's colour (0: none) and an iridescent second colour toward grazing */
  readonly mirror: RGB; readonly mirror2: RGB;
}

export interface EyewearSpec {
  readonly shape: EyewearShape;
  readonly outline: Outline;
  readonly rim: RimStyle;
  /** the rim's size: wire radius, or the acetate band's face width (m) */
  readonly rimW: number;
  /** the acetate band's depth front to back (m) */
  readonly rimD: number;
  readonly bridge: BridgeStyle;
  readonly temple: TempleStyle;
  /** front curvature: z = 0.109 - wrap x^2 (3.6 the face's own; 5-7 a wrap) */
  readonly wrap: number;
  /** the lens dome (m) */
  readonly dome: number;
  /** lens centre in glasses space [x, y] (x of the +x lens); "fit" sizes the frame to the head */
  readonly centre: readonly [number, number] | "fit";
  /** with centre "fit": the frame's width over the head's (1 = flush with the temples) and the lens centre's drop under the pupil */
  readonly sizeK: number; readonly drop: number;
  /** the hinge (glasses space, +x side); undefined: derived from the outline */
  readonly hinge?: readonly [number, number, number] | undefined;
  readonly frame: FrameMaterial;
  /** a second frame material for the metal parts (bridge, end pieces, browline wire); undefined: the frame's */
  readonly metal?: FrameMaterial | undefined;
  readonly lens: LensSpec;
  /** an exact legacy build (the saved recipes): her aviators, his round frames */
  readonly legacy?: "her-aviator" | "him-round" | undefined;
}

// ---------------------------------------------------------------- outlines

/** The outline's points (lens space). The aviator's numbers reproduce driver.ts AVIATOR exactly (Math.*, as built). */
export function outlinePoints(o: Outline): [number, number][] {
  const pts: [number, number][] = [];
  for (let i = 0; i < o.n; i++) {
    const t = (i / o.n) * Math.PI * 2;
    const c = Math.cos(t), s = Math.sin(t);
    const p = o.p;
    const se = (v: number) => Math.sign(v) * Math.abs(v) ** (2 / p);
    let x = se(c) * (c > 0 ? o.xo : o.xi), y = se(s) * (s > 0 ? o.yt : o.yb);
    if (o.tear) y += o.tear[0] * Math.max(0, -c) ** o.tear[1] * Math.max(0, -s) ** o.tear[2];
    if (o.tearX) x += o.tearX * Math.max(0, -c) * Math.max(0, -s) ** 2;
    if (o.rise) y += o.rise * c * Math.max(0, s) ** 2;
    if (o.wing) {
      const wing = Math.max(0, c) ** 3 * Math.max(0, s + 0.15) ** 1.2;
      x += o.wing[0] * wing; y += o.wing[1] * wing;
    }
    if (o.topFlat && s > 0) y -= o.topFlat * Math.max(0, -c) * s;
    if (o.taper) x *= 1 + o.taper * s;
    if (o.lift) y += o.lift * Math.max(0, c) * Math.max(0, s);
    pts.push([x, y]);
  }
  return pts;
}

/** A shield's outline (one lens over both eyes, glasses space, centred on x 0): a wide superellipse with a nose notch. */
export function shieldPoints(o: Outline, cy: number): [number, number][] {
  const pts: [number, number][] = [];
  const W = o.xo, nW = o.shield?.notchW ?? 0.012, nH = o.shield?.notchH ?? 0.014;
  for (let i = 0; i < o.n; i++) {
    const t = (i / o.n) * Math.PI * 2;
    const c = Math.cos(t), s = Math.sin(t);
    const se = (v: number) => Math.sign(v) * Math.abs(v) ** (2 / o.p);
    const x = se(c) * W;
    let y = se(s) * (s > 0 ? o.yt : o.yb);
    if (o.lift) y += o.lift * Math.abs(c) * Math.max(0, s);
    // the nose notch
    if (s < 0) y += nH * Math.max(0, 1 - (x / nW) ** 2) ** 1.5;
    // the outer ends sweep down a little (wrap)
    y -= 0.004 * Math.abs(c) ** 4;
    pts.push([x, cy + y]);
  }
  return pts;
}

/** Signed distance to a closed polygon (negative inside); the same as driver.ts polyDist. */
export function polyDist(P: readonly (readonly [number, number])[], x: number, y: number): number {
  let d = Infinity, inside = false;
  for (let i = 0, j = P.length - 1; i < P.length; j = i++) {
    const [ax, ay] = P[j]!, [bx, by] = P[i]!;
    const ex = bx - ax, ey = by - ay, wx = x - ax, wy = y - ay;
    const t = Math.min(1, Math.max(0, (wx * ex + wy * ey) / (ex * ex + ey * ey)));
    const dx = wx - ex * t, dy = wy - ey * t;
    d = Math.min(d, dx * dx + dy * dy);
    if ((ay > y) !== (by > y) && x < ax + ((y - ay) * ex) / ey) inside = !inside;
  }
  return inside ? -Math.sqrt(d) : Math.sqrt(d);
}

// ---------------------------------------------------------------- vocabulary

const lin = (h: string): RGB => {
  const c = (i: number) => { const v = parseInt(h.slice(1 + i, 3 + i), 16) / 255; return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); };
  return [c(0), c(2), c(4)];
};

/** Nominal outlines per family (lens width A ~ 2 x half width, at a medium size); fitEyewear scales them. */
export const SHAPE_OUTLINES: Readonly<Record<EyewearShape, Outline>> = {
  aviator: { n: 200, p: 4.6, xo: 0.0285, xi: 0.0275, yt: 0.0213, yb: 0.0217, tear: [0.0085, 1.6, 1.4], tearX: 0.003, rise: 0.0016 },
  wayfarer: { n: 160, p: 3.4, xo: 0.0255, xi: 0.0245, yt: 0.0185, yb: 0.0165, taper: 0.12, lift: 0.0035 },
  round: { n: 96, p: 2, xo: 0.0235, xi: 0.0235, yt: 0.0235, yb: 0.0235 },
  "cat-eye": { n: 160, p: 2.5, xo: 0.0238, xi: 0.0222, yt: 0.0158, yb: 0.0168, wing: [0.0075, 0.0105], topFlat: 0.0018 },
  rectangular: { n: 160, p: 5.5, xo: 0.0268, xi: 0.0262, yt: 0.0142, yb: 0.0148 },
  oversized: { n: 160, p: 3.6, xo: 0.0305, xi: 0.0295, yt: 0.0262, yb: 0.0275, taper: 0.04 },
  rimless: { n: 128, p: 3.2, xo: 0.0255, xi: 0.0245, yt: 0.0158, yb: 0.0168 },
  browline: { n: 160, p: 3.0, xo: 0.0258, xi: 0.0248, yt: 0.0175, yb: 0.0185, taper: 0.06, lift: 0.002 },
  "sport-wrap": { n: 160, p: 3.0, xo: 0.071, xi: 0.071, yt: 0.021, yb: 0.02, lift: 0.004, shield: { notchW: 0.013, notchH: 0.016 } },
  visor: { n: 160, p: 4.5, xo: 0.072, xi: 0.072, yt: 0.026, yb: 0.022, lift: 0.002, shield: { notchW: 0.012, notchH: 0.017 } },
};

interface ShapeDefaults { rim: RimStyle; rimW: number; rimD: number; bridge: BridgeStyle; temple: TempleStyle; wrap: number; dome: number; sizeK: number; drop: number }
export const SHAPE_DEFAULTS: Readonly<Record<EyewearShape, ShapeDefaults>> = {
  aviator: { rim: "wire", rimW: 0.0009, rimD: 0, bridge: "double", temple: "wire", wrap: 3.6, dome: 0.0018, sizeK: 1.02, drop: 0.005 },
  wayfarer: { rim: "acetate", rimW: 0.0052, rimD: 0.0045, bridge: "saddle", temple: "acetate", wrap: 3.6, dome: 0.0018, sizeK: 1.0, drop: 0.001 },
  round: { rim: "acetate", rimW: 0.0036, rimD: 0.0036, bridge: "keyhole", temple: "acetate", wrap: 3.6, dome: 0.0022, sizeK: 0.94, drop: 0.0 },
  "cat-eye": { rim: "acetate", rimW: 0.0048, rimD: 0.0042, bridge: "saddle", temple: "acetate", wrap: 3.6, dome: 0.0018, sizeK: 1.0, drop: 0.0 },
  rectangular: { rim: "acetate", rimW: 0.0034, rimD: 0.0034, bridge: "saddle", temple: "acetate", wrap: 3.6, dome: 0.0012, sizeK: 0.98, drop: -0.001 },
  oversized: { rim: "acetate", rimW: 0.0055, rimD: 0.0048, bridge: "saddle", temple: "acetate", wrap: 3.6, dome: 0.002, sizeK: 1.1, drop: 0.005 },
  rimless: { rim: "rimless", rimW: 0.0007, rimD: 0, bridge: "single", temple: "wire", wrap: 3.6, dome: 0.0012, sizeK: 0.97, drop: 0.0 },
  browline: { rim: "browline", rimW: 0.0058, rimD: 0.0042, bridge: "single", temple: "acetate", wrap: 3.6, dome: 0.0014, sizeK: 0.99, drop: 0.0 },
  "sport-wrap": { rim: "semi", rimW: 0.0034, rimD: 0.004, bridge: "shield", temple: "sport", wrap: 6.2, dome: 0.0008, sizeK: 1.04, drop: 0.002 },
  visor: { rim: "semi", rimW: 0.0026, rimD: 0.0034, bridge: "shield", temple: "sport", wrap: 6.8, dome: 0.0006, sizeK: 1.06, drop: 0.001 },
};

// (crystal acetates are translucent: their albedo is what they add over the skin behind, so dark, with a bright edge)
export const FRAME_FINISHES = {
  "black-acetate": { kind: "acetate", colour: lin("#121113"), colour2: lin("#121113"), pattern: "solid", finish: 0.95 },
  "matte-black": { kind: "acetate", colour: [0.012, 0.012, 0.014], colour2: [0.012, 0.012, 0.014], pattern: "solid", finish: 0.1 },
  tortoise: { kind: "acetate", colour: lin("#3B1F0E"), colour2: lin("#B5762C"), pattern: "tortoise", finish: 0.9 },
  "blonde-tortoise": { kind: "acetate", colour: lin("#8A5A22"), colour2: lin("#E2B15F"), pattern: "tortoise", finish: 0.9 },
  horn: { kind: "acetate", colour: lin("#2A2220"), colour2: lin("#8C7A68"), pattern: "horn", finish: 0.75 },
  "crystal-clear": { kind: "acetate", colour: [0.11, 0.12, 0.13], colour2: [0.3, 0.32, 0.34], pattern: "crystal", finish: 1 },
  "crystal-pink": { kind: "acetate", colour: [0.32, 0.09, 0.14], colour2: [0.55, 0.26, 0.32], pattern: "crystal", finish: 1 },
  "crystal-smoke": { kind: "acetate", colour: [0.025, 0.025, 0.03], colour2: [0.08, 0.08, 0.09], pattern: "crystal", finish: 1 },
  "cherry-red": { kind: "acetate", colour: lin("#8E0F1E"), colour2: lin("#8E0F1E"), pattern: "solid", finish: 0.95 },
  "bone-white": { kind: "acetate", colour: lin("#E8E2D6"), colour2: lin("#E8E2D6"), pattern: "solid", finish: 0.85 },
  navy: { kind: "acetate", colour: lin("#1B2340"), colour2: lin("#1B2340"), pattern: "solid", finish: 0.9 },
  "olive-fade": { kind: "acetate", colour: lin("#3E4A2A"), colour2: lin("#B9B27A"), pattern: "fade", finish: 0.85 },
  "black-gold-two-tone": { kind: "acetate", colour: lin("#121113"), colour2: lin("#C9A04A"), pattern: "two-tone", finish: 0.9 },
  "neon-pink": { kind: "acetate", colour: lin("#FF2D96"), colour2: lin("#FF2D96"), pattern: "solid", finish: 0.95 },
  "electric-blue": { kind: "acetate", colour: lin("#1E5BFF"), colour2: lin("#1E5BFF"), pattern: "solid", finish: 0.8 },
  gold: { kind: "metal", colour: lin("#D4AF5A"), colour2: lin("#D4AF5A"), pattern: "solid", finish: 0.9 },
  silver: { kind: "metal", colour: lin("#C8CBD0"), colour2: lin("#C8CBD0"), pattern: "solid", finish: 0.9 },
  gunmetal: { kind: "metal", colour: lin("#4B4E54"), colour2: lin("#4B4E54"), pattern: "solid", finish: 0.8 },
  "rose-gold": { kind: "metal", colour: lin("#D19C8A"), colour2: lin("#D19C8A"), pattern: "solid", finish: 0.9 },
  "black-metal": { kind: "metal", colour: lin("#1C1C1F"), colour2: lin("#1C1C1F"), pattern: "solid", finish: 0.55 },
  titanium: { kind: "titanium", colour: lin("#8D8A84"), colour2: lin("#8D8A84"), pattern: "solid", finish: 0.35 },
  "titanium-blue": { kind: "titanium", colour: lin("#4A5A78"), colour2: lin("#4A5A78"), pattern: "solid", finish: 0.35 },
  // her rose-pink frames: the legacy glossy acetate shading at albedo [0.62, 0.09, 0.3]
  "rose-pink": { kind: "acetate", colour: [0.62, 0.09, 0.3], colour2: [0.62, 0.09, 0.3], pattern: "solid", finish: 1 },
} as const satisfies Record<string, FrameMaterial>;
export type FrameFinish = keyof typeof FRAME_FINISHES;

const L = (kind: LensSpec["kind"], tint: RGB, alpha: number, alphaBot: number, grad: readonly [number, number], mirror: RGB = [0, 0, 0], mirror2: RGB = [0, 0, 0]): LensSpec => ({ kind, tint, alpha, alphaBot, grad, mirror, mirror2 });
export const LENSES = {
  clear: L("clear", [0.02, 0.025, 0.02], 0.1, 0.1, [-0.02, 0.02]),
  "clear-blue-ar": L("clear", [0.015, 0.02, 0.03], 0.12, 0.12, [-0.02, 0.02], [0.0, 0.03, 0.05]),
  smoke: L("sun", [0.012, 0.012, 0.014], 0.97, 0.97, [-0.02, 0.02]),
  "smoke-gradient": L("sun", [0.012, 0.012, 0.014], 0.97, 0.55, [-0.012, 0.016]),
  brown: L("sun", [0.05, 0.025, 0.01], 0.95, 0.95, [-0.02, 0.02]),
  "brown-gradient": L("sun", [0.05, 0.025, 0.01], 0.95, 0.5, [-0.012, 0.016]),
  "g15-green": L("sun", [0.012, 0.025, 0.012], 0.97, 0.97, [-0.02, 0.02]),
  "rose-gradient": L("sun", [0.22, 0.03, 0.1], 0.96, 0.82, [-0.0247, 0.0223]),
  "yellow-driving": L("tint", [0.35, 0.25, 0.02], 0.55, 0.55, [-0.02, 0.02]),
  "blue-tint": L("tint", [0.03, 0.08, 0.22], 0.6, 0.35, [-0.012, 0.016]),
  "purple-gradient": L("sun", [0.12, 0.03, 0.2], 0.95, 0.5, [-0.012, 0.016]),
  "blue-mirror": L("sun", [0.01, 0.012, 0.02], 0.99, 0.97, [-0.02, 0.02], [0.08, 0.3, 0.95]),
  "silver-mirror": L("sun", [0.012, 0.012, 0.014], 0.99, 0.97, [-0.02, 0.02], [0.6, 0.62, 0.66]),
  "gold-mirror": L("sun", [0.03, 0.02, 0.01], 0.99, 0.97, [-0.02, 0.02], [0.95, 0.62, 0.12]),
  "red-mirror": L("sun", [0.06, 0.006, 0.01], 0.99, 0.96, [-0.0225, 0.0235], [0.95, 0.12, 0.2]),
  "iridescent": L("sun", [0.015, 0.01, 0.02], 0.99, 0.97, [-0.02, 0.02], [0.2, 0.25, 0.95], [0.95, 0.2, 0.6]),
  "green-mirror": L("sun", [0.01, 0.015, 0.012], 0.99, 0.97, [-0.02, 0.02], [0.12, 0.85, 0.3]),
} as const satisfies Record<string, LensSpec>;
export type LensName = keyof typeof LENSES;

/** A spec from a family with its defaults, a frame finish and a lens. */
export function eyewear(shape: EyewearShape, frame: FrameFinish | FrameMaterial, lens: LensName | LensSpec, o: Partial<EyewearSpec> = {}): EyewearSpec {
  const d = SHAPE_DEFAULTS[shape];
  return {
    shape, outline: SHAPE_OUTLINES[shape], rim: d.rim, rimW: d.rimW, rimD: d.rimD, bridge: d.bridge, temple: d.temple, wrap: d.wrap, dome: d.dome,
    centre: "fit", sizeK: d.sizeK, drop: d.drop,
    frame: typeof frame === "string" ? FRAME_FINISHES[frame] : frame,
    lens: typeof lens === "string" ? LENSES[lens] : lens,
    ...o,
  };
}

/** Her aviators: today's values (driver.ts AVI_C, AVIATOR, the 0.9 mm wire, AVIATOR_TEMPLE's hinge, the pink gradient). */
export const HER_AVIATOR: EyewearSpec = {
  ...eyewear("aviator", "rose-pink", "rose-gradient"),
  centre: [0.0355, 0.0137], hinge: [0.0655, 0.0335, 0.0921], dome: 0.0018, legacy: "her-aviator",
};
/** His round frames: today's values (RND_C, RND_R 25 mm, the chunky ring, matte black, red-pink mirrors). */
export const HIM_ROUND: EyewearSpec = {
  ...eyewear("round", "matte-black", "red-mirror"),
  outline: { n: 64, p: 2, xo: 0.025, xi: 0.025, yt: 0.025, yb: 0.025 },
  centre: [0.0335, 0.0185], hinge: [0.0615, 0.0215, 0.094], dome: 0.0025, rimW: 0.0021, legacy: "him-round",
};

// ---------------------------------------------------------------- fit

/** What the engine measures on the head (head space, metres). */
export interface HeadFit {
  /** the head's half width at the temples (eye height) */
  readonly halfW: number;
  /** the nose's half width where the pads sit */
  readonly noseHalf: number;
  /** the eye (pupil) centre, +x side */
  readonly eye: readonly [number, number, number];
}

export interface FittedEyewear {
  /** the outline scaled to this head (lens space) */
  readonly outline: Outline;
  /** lens centre (glasses space, +x lens) */
  readonly centre: readonly [number, number];
  /** bridge (DBL, m) */
  readonly bridge: number;
  /** the hinge (glasses space, +x side) */
  readonly hinge: readonly [number, number, number];
  /** the front's total width (m) */
  readonly width: number;
}

const frontZ = (x: number, wrap: number) => 0.109 - wrap * x * x;

/** Size a frame to a head: the bridge from the nose, the lenses so the front spans the temples (sizeK), centred on the pupils. */
export function fitEyewear(spec: EyewearSpec, head: HeadFit): FittedEyewear {
  const o = spec.outline;
  if (spec.centre !== "fit") {
    const C = spec.centre;
    const hinge = spec.hinge ?? [C[0] + o.xo + 0.004, C[1] + o.yt * 0.6, frontZ(C[0] + o.xo + 0.004, spec.wrap) - 0.0015] as const;
    return { outline: o, centre: C, bridge: 2 * (C[0] - o.xi), hinge, width: 2 * (C[0] + o.xo) };
  }
  if (o.shield) {
    // one lens: its half width to the temples, centred on the eyes
    const k = (head.halfW * spec.sizeK - 0.003) / o.xo;
    const so: Outline = { ...o, xo: o.xo * k, xi: o.xi * k, yt: o.yt * k, yb: o.yb * k };
    const cy = head.eye[1] - spec.drop;
    const hx = so.xo * 0.985;
    return { outline: so, centre: [0, cy], bridge: 0, hinge: [hx, cy + so.yt * 0.45, frontZ(hx, spec.wrap) - 0.004], width: 2 * so.xo };
  }
  const dbl = Math.min(0.024, Math.max(0.013, 2 * (head.noseHalf + 0.0022)));
  const end = spec.rim === "acetate" || spec.rim === "browline" ? spec.rimW * 0.8 + 0.0035 : 0.004;
  // the front's half width: dbl/2 + A + end = halfW * sizeK
  const A = Math.max(0.036, head.halfW * spec.sizeK - dbl / 2 - end);
  const k = A / (o.xo + o.xi);
  const so: Outline = { ...o, xo: o.xo * k, xi: o.xi * k, yt: o.yt * k, yb: o.yb * k, ...(o.wing ? { wing: [o.wing[0] * k, o.wing[1] * k] as const } : {}), ...(o.tear ? { tear: [o.tear[0] * k, o.tear[1], o.tear[2]] as const } : {}), ...(o.tearX ? { tearX: o.tearX * k } : {}), ...(o.rise ? { rise: o.rise * k } : {}), ...(o.lift ? { lift: o.lift * k } : {}), ...(o.topFlat ? { topFlat: o.topFlat * k } : {}) };
  const cx = dbl / 2 + so.xi;
  const cy = head.eye[1] - spec.drop;
  const hx = cx + so.xo + end * 0.6;
  const hinge: readonly [number, number, number] = [hx, cy + so.yt * 0.55, frontZ(hx, spec.wrap) - 0.0015];
  return { outline: so, centre: [cx, cy], bridge: dbl, hinge, width: 2 * (cx + so.xo + end) };
}

/** Outermost point of a lens outline at the hardware's height. */
export function eyewearOuterRimX(points:readonly (readonly [number,number])[],y:number):number {
  let outer=-Infinity;
  for(let i=0;i<points.length;i++){
    const a=points[i]!,b=points[(i+1)%points.length]!;
    if(y===a[1])outer=Math.max(outer,a[0]);
    if((y>a[1]&&y<b[1])||(y<a[1]&&y>b[1])){
      outer=Math.max(outer,a[0]+(b[0]-a[0])*(y-a[1])/(b[1]-a[1]));
    }
  }
  // A custom mount may be slightly outside the outline's vertical extent.
  if(!Number.isFinite(outer)){
    const closest=points.reduce((a,b)=>Math.abs(a[1]-y)<=Math.abs(b[1]-y)?a:b);
    outer=closest[0];
  }
  return outer;
}

// ---------------------------------------------------------------- contact

/**
 * The eyewear's contact declaration for the contact-recipe system (pairing/keel-recipes DESIGN §1: a worn object type):
 * surface class rigid.eyewear, capsule proxies along each fitted temple and across the front, the recipes it takes part
 * in. The seated check: no proxy behind the head may enter the headrest's foam beyond the class law's allowance.
 */
export function eyewearContact(temples: readonly (readonly (readonly [number, number, number])[])[], front: { readonly hinge: readonly [number, number, number]; readonly y: number; readonly z: number }, rw: number) {
  const proxies: { id: string; a: readonly [number, number, number]; b: readonly [number, number, number]; r: number; class: string }[] = [];
  temples.forEach((path, side) => {
    const step = Math.max(1, Math.floor(path.length / 6));
    for (let i = 0; i + step < path.length; i += step) proxies.push({ id: `eyewear.temple.${side ? "r" : "l"}#${i}`, a: path[i]!, b: path[Math.min(path.length - 1, i + step)]!, r: rw, class: "rigid.eyewear" });
  });
  proxies.push({ id: "eyewear.front", a: [-front.hinge[0], front.y, front.z], b: [front.hinge[0], front.y, front.z], r: 0.004, class: "rigid.eyewear" });
  return {
    type: "eyewear", version: 1, class: "rigid.eyewear",
    classDef: { id: "rigid.eyewear", parent: "rigid", kind: "rigid", thickness: rw * 2 },
    recipes: ["worn-on(head.nose, head.ears)", "clear-of(seat.foam.back): temples behind the ear vs the headrest", "under(strand.hair): the hair lies over the temples"],
    proxies,
  };
}
