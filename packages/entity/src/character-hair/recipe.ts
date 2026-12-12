// The HAIR STYLE fields of a keel.character@1 recipe: the scalp hair's cut, length by region, part, texture (straight /
// wavy / curly / coily with a real curl radius and pitch), volume, layering, bangs, tie-ups (ponytails, bun, top knot,
// braid), short cuts, buzz and fades, shaved sides, recession and thinning; and the facial hair's program (stubble,
// shadow, moustaches, goatees, beards, sideburns) at a length and density.
//
// Pigment is NOT here: colour, dye, placement and grey are the LOOK's (character-look). A style never moves a colour,
// and a colour never rebuilds a groom (hairStages hashes only geometry fields).
//
// Every field is an explicit value (a commission, a saved character) or seeded from its own stream,
// choiceStream(seed, "hair.style.<field>") / "hair.beard.<field>", so pinning one field never moves another.
// Units: metres (head space: x the character's left, y up, z forward; the scalp's centre about (0, 0.03, -0.01)).
import { fnv1a32 } from "@keel-engine/core";
import type { Stream, Weighted } from "@keel-engine/core";
import { publishedStream } from "../species.ts";
import type { WrapFitRecipe } from "../wrap-fit.ts";

export const CUTS = ["long", "mid", "lob", "bob", "shag", "pixie", "crop", "quiff", "slick-back", "undercut", "buzz", "fade", "afro", "bald"] as const;
export const EXTENDED_CUTS = ["mohawk", "fauxhawk", "cornrows", "box-braids"] as const;
export const HAIR_CUTS_V2 = [...CUTS, ...EXTENDED_CUTS] as const;
export type Cut = (typeof HAIR_CUTS_V2)[number];
export const TEXTURES = ["straight", "wavy", "curly", "coily"] as const;
export type Texture = (typeof TEXTURES)[number];
export const TIES = ["none", "ponytail", "high-ponytail", "low-ponytail", "bun", "low-bun", "top-knot", "braid"] as const;
export const EXTENDED_TIES = ["pigtails", "braided-pigtails", "french-braid"] as const;
export const HAIR_TIES_V2 = [...TIES, ...EXTENDED_TIES] as const;
export type Tie = (typeof HAIR_TIES_V2)[number];
export const PARTS = ["centre", "left", "right", "none"] as const;
export type PartKind = (typeof PARTS)[number];
export const BANGS = ["none", "blunt", "curtain", "side-swept", "wispy", "micro"] as const;
export type Bangs = (typeof BANGS)[number];
export const BEARDS = ["none", "stubble", "shadow", "moustache", "chevron", "handlebar", "horseshoe", "goatee", "van-dyke", "anchor", "chin-strap", "short-boxed", "full", "long", "mutton-chops"] as const;
export type BeardKind = (typeof BEARDS)[number];
/** Where the long lengths rest: "back" behind the shoulders (the default), or one side's lengths forward over that
 *  shoulder ("front.l": the character's left, +x). A groom option with its own look gate (seeded "back" until it passes). */
export const DRAPES = ["back", "front.l", "front.r"] as const;
export type Drape = (typeof DRAPES)[number];
/** facial hair's own texture (the growth's curl: beard hair is coarser and curlier than the scalp's) */
export const BEARD_TEXTURES = ["straight", "wavy", "curly", "coily"] as const;
export type BeardTexture = (typeof BEARD_TEXTURES)[number];
export type Frame = "f" | "m";
export type V3 = readonly [number, number, number];

export interface HairStyle {
  readonly cut: Cut;
  /** the hair's length (m, straightened) by region of the scalp: crown/top, front (over the forehead), sides, back */
  readonly length: { readonly top: number; readonly front: number; readonly sides: number; readonly back: number };
  /** the part (x: head x of the line); "none": combed back or all one way */
  readonly part: { readonly kind: PartKind; readonly x: number };
  readonly texture: Texture;
  /** curl (m): helix radius at the lengths and its pitch along the strand; 0 radius: straight. Waves are a wide, long curl */
  readonly curl: { readonly radius: number; readonly pitch: number };
  /** 0 sleek .. 1 big: root lift and the mass's thickness */
  readonly volume: number;
  /** 0 one length .. 1 heavily layered (shorter pieces on top and round the face) */
  readonly layering: number;
  readonly bangs: { readonly kind: Bangs; readonly length: number };
  readonly tie: Tie;
  /** Fit the first band at a fraction of the tied bundle's centre line. */
  readonly tieFit?: WrapFitRecipe & {readonly at?:number;readonly thickness?:number;readonly squeeze?:number};
  /** a fade / undercut: up to `height` above the hairline the sides are `length` (m) and blend up into the top */
  readonly fade: { readonly height: number; readonly length: number };
  /** 0 a full hairline .. 1 bald on top (receding temples first, then the crown) */
  readonly recession: number;
  /** 0 .. 1 density loss over the crown (diffuse thinning) */
  readonly thinning: number;
  /** strands per area (1 typical; 0.7 fine, 1.25 thick) */
  readonly density: number;
  /** 0 .. 1 frizz and the share of flyaways */
  readonly frizz: number;
  /** the comb's direction: -1 forward (fringe), 0 natural fall, 1 swept straight back (slick) */
  readonly sweep: number;
  /** §9 strands on layered clothing: where the hair lies in the garment stack. "none": over the outermost layer;
   *  "under:<layer>[@region+region]" (the contact grammar, entity/contact parseTuck): under that layer and over the next
   *  (inside an open jacket; tucked into the back collar; one side). Explicit or seeded; an option is seeded only after
   *  its look gate and only where the outfit's openings allow it (the world compile rejects the rest). */
  readonly tuck?: string;
  /** the rest state of the long lengths: absent or "back" behind the shoulders; "front.l" / "front.r" that side's lengths
   *  forward over the shoulder, resting on the outer shell (§9). "back" is stored as absent, so every recipe made before
   *  the field keeps its groom key. Seeded "back" (no stream drawn) until the option passes its look gate. */
  readonly drape?: Drape;
  /** the saved film grooms (Her's ponytail, His buzz under the cap): rendered by the film's own groom code, unchanged */
  readonly legacy?: "her" | "him";
}

export interface BeardStyle {
  readonly kind: BeardKind;
  /** hair length (m) at the chin, cheeks/jaw and the moustache */
  readonly length: { readonly chin: number; readonly cheek: number; readonly moustache: number };
  /** 0 .. 1 how full the growth is (patchy .. dense) */
  readonly density: number;
  /** 0 none .. 1 full sideburns down to the jaw */
  readonly sideburns: number;
  /** the cheek line: 0 low (trimmed) .. 1 high (natural, up the cheekbone) */
  readonly cheekLine: number;
  /** the neckline: 0 natural (fades down the throat) .. 1 crisp (trimmed under the jaw) */
  readonly neckline: number;
  /** the curl (absent: "wavy", the common beard: wavy to slightly curly) */
  readonly texture?: BeardTexture;
  /** 0 fine .. 1 coarse (absent: 0.6) */
  readonly coarse?: number;
  readonly legacy?: "him";
}

export interface HairRecipe { readonly style: HairStyle; readonly beard: BeardStyle }

/** Her saved groom (the film's: long, sleek, centre part, tied into a ponytail before the roof opens). */
export const HER_STYLE: HairStyle = {
  cut: "long", length: { top: 0.52, front: 0.47, sides: 0.5, back: 0.56 }, part: { kind: "centre", x: 0.006 }, texture: "wavy",
  curl: { radius: 0.01, pitch: 0.08 }, volume: 0.25, layering: 0.1, bangs: { kind: "none", length: 0 }, tie: "ponytail",
  fade: { height: 0, length: 0 }, recession: 0, thinning: 0, density: 1, frizz: 0.15, sweep: 0.4, tuck: "none", legacy: "her",
};
/** His saved groom (bald under the cap: a few mm of stubble at the back and sides). */
export const HIM_STYLE: HairStyle = {
  cut: "buzz", length: { top: 0.0045, front: 0.0045, sides: 0.0045, back: 0.0045 }, part: { kind: "none", x: 0 }, texture: "straight",
  curl: { radius: 0, pitch: 0 }, volume: 0, layering: 0, bangs: { kind: "none", length: 0 }, tie: "none",
  fade: { height: 0, length: 0 }, recession: 0.85, thinning: 0, density: 1, frizz: 0, sweep: 0, tuck: "none", legacy: "him",
};
export const NO_BEARD: BeardStyle = { kind: "none", length: { chin: 0, cheek: 0, moustache: 0 }, density: 0, sideburns: 0, cheekLine: 0.3, neckline: 0.8 };
/** His saved beard (full, trimmed square, ~2 cm at the chin, grey at the chin). */
export const HIM_BEARD: BeardStyle = { kind: "full", length: { chin: 0.02, cheek: 0.01, moustache: 0.008 }, density: 1, sideburns: 1, cheekLine: 0.3, neckline: 0.9, legacy: "him" };
export const HER_HAIR: HairRecipe = { style: HER_STYLE, beard: NO_BEARD };
export const HIM_HAIR: HairRecipe = { style: HIM_STYLE, beard: HIM_BEARD };

/** Curl by texture (the hair's real shape): radius (m) and pitch (m along the strand). Type 1 straight .. 4c coily. */
export const CURL_RANGES: Record<Texture, { radius: readonly [number, number]; pitch: readonly [number, number] }> = {
  straight: { radius: [0, 0.002], pitch: [0.2, 0.3] },
  wavy: { radius: [0.006, 0.016], pitch: [0.06, 0.12] },
  curly: { radius: [0.006, 0.014], pitch: [0.022, 0.04] },
  coily: { radius: [0.002, 0.005], pitch: [0.006, 0.012] },
};
/** How much a texture shortens the hair's hang (the visible length / the straightened length). */
export function shrinkage(s: Pick<HairStyle, "texture" | "curl">): number {
  const { radius: r, pitch: p } = s.curl;
  if (r <= 0) return 1;
  return p / Math.hypot(p, 2 * Math.PI * r);
}

/** Tie points (head space) by tie: where the elastic sits. */
export const TIE_POINTS: Record<Exclude<(typeof TIES)[number], "none">, V3> = {
  ponytail: [0, 0.012, -0.124],
  "high-ponytail": [0, 0.068, -0.108],
  "low-ponytail": [0, -0.038, -0.112],
  bun: [0, 0.034, -0.12],
  "low-bun": [0, -0.03, -0.114],
  "top-knot": [0, 0.104, -0.062],
  braid: [0, -0.01, -0.122],
};

const W = <T,>(e: readonly (readonly [T, number])[]): Weighted<T> => e;
const CUT_W: Record<Frame, Weighted<Cut>> = {
  f: W([["long", 26], ["mid", 15], ["lob", 9], ["bob", 9], ["shag", 8], ["pixie", 6], ["crop", 3], ["afro", 7], ["undercut", 4], ["buzz", 3], ["fade", 2], ["slick-back", 3], ["quiff", 1], ["bald", 1]]),
  m: W([["buzz", 13], ["fade", 14], ["crop", 14], ["quiff", 9], ["slick-back", 6], ["undercut", 8], ["mid", 6], ["long", 5], ["afro", 6], ["bald", 8], ["shag", 4], ["bob", 1], ["lob", 2], ["pixie", 4]]),
};
const TEXTURE_W: Weighted<Texture> = W([["straight", 44], ["wavy", 30], ["curly", 15], ["coily", 11]]);
const BEARD_TEXTURE_W: Weighted<BeardTexture> = W([["straight", 22], ["wavy", 48], ["curly", 22], ["coily", 8]]);
const TIE_W: Weighted<Tie> = W([["none", 52], ["ponytail", 16], ["high-ponytail", 7], ["low-ponytail", 7], ["bun", 9], ["low-bun", 5], ["top-knot", 4], ["braid", 5]]);
const BEARD_W: Record<Frame, Weighted<BeardKind>> = {
  m: W([["none", 17], ["stubble", 20], ["shadow", 10], ["moustache", 5], ["chevron", 3], ["handlebar", 2], ["horseshoe", 2], ["goatee", 6], ["van-dyke", 4], ["anchor", 2], ["chin-strap", 3], ["short-boxed", 13], ["full", 9], ["long", 3], ["mutton-chops", 2]]),
  f: W([["none", 98], ["shadow", 1], ["stubble", 1]]),
};

/** Regional lengths (m) for a cut, drawn from its own range. */
function cutLengths(cut: Cut, r: Stream, tex: Texture): HairStyle["length"] {
  const b = (a: number, c: number) => r.between(a, c);
  switch (cut) {
    case "long": { const L = b(0.38, 0.62); return { top: L * b(0.85, 1), front: L * b(0.78, 0.95), sides: L * b(0.9, 1), back: L }; }
    case "mid": { const L = b(0.22, 0.34); return { top: L * b(0.85, 1), front: L * b(0.75, 0.95), sides: L * b(0.9, 1), back: L }; }
    case "lob": { const L = b(0.17, 0.24); return { top: L * 0.95, front: L * b(0.95, 1.05), sides: L, back: L * b(0.85, 0.95) }; }
    case "bob": { const L = b(0.11, 0.17); return { top: L * 0.95, front: L * b(1, 1.12), sides: L, back: L * b(0.7, 0.85) }; }
    case "shag": { const L = b(0.16, 0.3); return { top: L * b(0.45, 0.6), front: L * b(0.4, 0.55), sides: L * b(0.75, 0.9), back: L }; }
    case "pixie": return { top: b(0.05, 0.08), front: b(0.06, 0.1), sides: b(0.015, 0.03), back: b(0.015, 0.03) };
    case "crop": { const t = b(0.03, 0.055); return { top: t, front: t * b(1, 1.3), sides: b(0.012, 0.02), back: b(0.012, 0.02) }; }
    case "quiff": return { top: b(0.07, 0.11), front: b(0.09, 0.13), sides: b(0.008, 0.02), back: b(0.012, 0.025) };
    case "slick-back": return { top: b(0.1, 0.16), front: b(0.11, 0.17), sides: b(0.05, 0.09), back: b(0.06, 0.1) };
    case "undercut": { const t = b(0.08, 0.16); return { top: t, front: t * b(1, 1.2), sides: b(0.002, 0.006), back: b(0.003, 0.008) }; }
    case "buzz": { const t = b(0.003, 0.009); return { top: t, front: t, sides: t * b(0.7, 1), back: t * b(0.7, 1) }; }
    case "fade": { const t = b(0.02, 0.05); return { top: t, front: t * b(1, 1.25), sides: b(0.004, 0.012), back: b(0.004, 0.012) }; }
    case "afro": { const t = tex === "coily" ? b(0.12, 0.22) : b(0.1, 0.16); return { top: t, front: t * b(0.8, 0.95), sides: t * b(0.85, 1), back: t }; }
    case "bald": return { top: 0.0008, front: 0.0008, sides: b(0.002, 0.005), back: b(0.002, 0.005) };
    case "mohawk": { const t = b(0.058, 0.094); return { top: t, front: t, sides: b(0.001, 0.0025), back: t * 0.70 }; }
    case "fauxhawk": { const t = b(0.032, 0.049); return { top: t, front: t, sides: b(0.008, 0.014), back: t * 0.52 }; }
    case "cornrows": { const t = b(0.12, 0.17); return { top: t, front: t, sides: t * 0.8, back: t }; }
    case "box-braids": { const t = b(0.21, 0.29); return { top: t, front: t * 0.9, sides: t * 0.95, back: t }; }
  }
}

function seedStyle(seed: unknown, frame: Frame, pins: Partial<HairStyle>): HairStyle {
  const s = (f: string) => publishedStream(seed, "hair.style." + f);
  const cut = pins.cut ?? s("cut").weighted(CUT_W[frame]);
  const braidCut = cut === "cornrows" || cut === "box-braids";
  const hawk = cut === "mohawk" || cut === "fauxhawk";
  const short = ["pixie", "crop", "quiff", "undercut", "buzz", "fade", "bald"].includes(cut);
  const texture = pins.texture ?? (braidCut ? "coily" : cut === "afro" ? (s("texture").chance(0.75) ? "coily" : "curly") : cut === "slick-back" ? "straight" : s("texture").weighted(TEXTURE_W));
  const cr = CURL_RANGES[texture], c = s("curl");
  const curl = pins.curl ?? { radius: c.between(cr.radius[0], cr.radius[1]), pitch: c.between(cr.pitch[0], cr.pitch[1]) };
  const length = pins.length ?? cutLengths(cut, s("length"), texture);
  const tieable = (cut === "long" || cut === "mid") && length.back > 0.22;
  const tie = pins.tie ?? (tieable ? s("tie").weighted(TIE_W) : "none");
  const doubleTie = tie === "pigtails" || tie === "braided-pigtails";
  const pk = s("part");
  const part = pins.part ?? (doubleTie ? {kind: "centre" as const, x: 0} : hawk || braidCut || tie === "french-braid" || cut === "slick-back" || cut === "afro" || cut === "buzz" || cut === "bald" || tie === "top-knot"
    ? { kind: "none" as const, x: 0 }
    : (() => { const kind = pk.weighted<PartKind>(W([["centre", 4], ["left", 3], ["right", 3], ["none", short ? 3 : 1]])); return { kind, x: kind === "centre" ? pk.between(-0.006, 0.006) : kind === "left" ? pk.between(0.022, 0.04) : kind === "right" ? -pk.between(0.022, 0.04) : 0 }; })());
  const bg = s("bangs");
  const bangKind = pins.bangs?.kind ?? (["long", "mid", "lob", "bob", "shag"].includes(cut) && tie === "none" ? bg.weighted<Bangs>(W([["none", 6], ["blunt", 1.4], ["curtain", 2], ["side-swept", 1.4], ["wispy", 1.2], ["micro", 0.6]])) : cut === "pixie" || cut === "crop" ? bg.weighted<Bangs>(W([["none", cut === "crop" ? 6 : 2], ["side-swept", cut === "crop" ? 0 : 2], ["wispy", cut === "crop" ? 0 : 1], ["micro", 1]])) : "none");
  const bangs = pins.bangs ?? { kind: bangKind, length: bangKind === "none" ? 0 : bangKind === "micro" ? bg.between(0.025, 0.04) : bg.between(0.07, 0.11) };
  const fd = s("fade");
  const fade = pins.fade ?? (cut === "fade" ? { height: fd.between(0.025, 0.05), length: fd.between(0.0005, 0.002) } : cut === "undercut" ? { height: fd.between(0.04, 0.065), length: length.sides } : { height: 0, length: 0 });
  const rc = s("recession");
  const recession = pins.recession ?? (cut === "bald" ? rc.between(0.85, 1) : frame === "m" && rc.chance(0.24) ? rc.between(0.15, 0.6) : 0);
  const th = s("thinning");
  const thinning = pins.thinning ?? (frame === "m" && th.chance(0.15) ? th.between(0.1, 0.45) : 0);
  return {
    cut, length, part, texture, curl,
    volume: pins.volume ?? (cut === "afro" ? s("volume").between(0.75, 1) : s("volume").between(0.1, texture === "straight" ? 0.55 : 0.85)),
    layering: pins.layering ?? (cut === "shag" ? s("layering").between(0.6, 0.95) : s("layering").between(0, 0.5)),
    bangs, tie, fade, recession, thinning,
    ...(pins.tieFit?{tieFit:pins.tieFit}:{}),
    density: pins.density ?? s("density").between(0.82, 1.18),
    frizz: pins.frizz ?? s("frizz").between(0.02, texture === "straight" ? 0.3 : 0.6),
    sweep: pins.sweep ?? (cut === "slick-back" ? 1 : cut === "quiff" ? 0.7 : s("sweep").between(-0.2, 0.6)),
    // (seeded variety joins option by option as each passes its look gate: none yet, so no stream is drawn)
    tuck: pins.tuck ?? "none",
    // (as tuck: seeded "back" until the front drapes pass their look gate; "back" is the absent field)
    ...(pins.drape !== undefined && pins.drape !== "back" ? { drape: pins.drape } : {}),
  };
}

const BEARD_LEN: Record<BeardKind, { chin: readonly [number, number]; cheek: readonly [number, number]; mous: readonly [number, number] }> = {
  none: { chin: [0, 0], cheek: [0, 0], mous: [0, 0] },
  stubble: { chin: [0.0012, 0.003], cheek: [0.001, 0.0025], mous: [0.0012, 0.003] },
  shadow: { chin: [0.0003, 0.0008], cheek: [0.0003, 0.0007], mous: [0.0003, 0.0008] },
  moustache: { chin: [0, 0], cheek: [0, 0], mous: [0.008, 0.015] },
  chevron: { chin: [0, 0], cheek: [0, 0], mous: [0.012, 0.02] },
  handlebar: { chin: [0, 0], cheek: [0, 0], mous: [0.018, 0.03] },
  horseshoe: { chin: [0.01, 0.02], cheek: [0, 0], mous: [0.01, 0.016] },
  goatee: { chin: [0.012, 0.03], cheek: [0, 0], mous: [0, 0] },
  "van-dyke": { chin: [0.015, 0.03], cheek: [0, 0], mous: [0.01, 0.016] },
  anchor: { chin: [0.01, 0.02], cheek: [0, 0], mous: [0.008, 0.014] },
  "chin-strap": { chin: [0.005, 0.01], cheek: [0.004, 0.008], mous: [0, 0] },
  "short-boxed": { chin: [0.008, 0.015], cheek: [0.005, 0.009], mous: [0.006, 0.01] },
  full: { chin: [0.018, 0.035], cheek: [0.009, 0.015], mous: [0.008, 0.013] },
  long: { chin: [0.05, 0.1], cheek: [0.015, 0.025], mous: [0.012, 0.02] },
  "mutton-chops": { chin: [0, 0], cheek: [0.01, 0.018], mous: [0.008, 0.014] },
};

function seedBeard(seed: unknown, frame: Frame, pins: Partial<BeardStyle>): BeardStyle {
  const s = (f: string) => publishedStream(seed, "hair.beard." + f);
  const kind = pins.kind ?? s("kind").weighted(BEARD_W[frame]);
  if (kind === "none") return { ...NO_BEARD, ...pins, kind };
  const L = BEARD_LEN[kind], l = s("length"), k = l.f();
  const lerp = (r: readonly [number, number]) => r[0] + (r[1] - r[0]) * k;   // (one length draw: a short beard is short all over)
  return {
    kind,
    length: pins.length ?? { chin: lerp(L.chin), cheek: lerp(L.cheek), moustache: lerp(L.mous) * l.between(0.85, 1.15) },
    density: pins.density ?? s("density").between(kind === "stubble" || kind === "shadow" ? 0.55 : 0.7, 1),
    sideburns: pins.sideburns ?? (["full", "long", "short-boxed", "chin-strap", "mutton-chops", "stubble", "shadow"].includes(kind) ? 1 : s("sideburns").between(0, 0.6)),
    cheekLine: pins.cheekLine ?? s("cheekLine").between(0.1, 0.8),
    neckline: pins.neckline ?? s("neckline").between(0.3, 1),
    texture: pins.texture ?? s("texture").weighted(BEARD_TEXTURE_W),
    coarse: pins.coarse ?? s("coarse").between(0.4, 0.85),
  };
}

export interface HairContext { readonly frame: Frame }
export interface HairPins { readonly style?: Partial<HairStyle>; readonly beard?: Partial<BeardStyle> }

/** A person's hair from a seed (every unpinned field seeded on its own stream). */
export function hairOf(seed: unknown, ctx: HairContext, pins: HairPins = {}): HairRecipe {
  const st = seedStyle(seed, ctx.frame, pins.style ?? {});
  return { style: st, beard: seedBeard(seed, ctx.frame, pins.beard ?? {}) };
}

const canon = (v: unknown): string => JSON.stringify(v, (_k, x) => (typeof x === "number" ? +x.toFixed(7) : x));
const h8 = (v: unknown): string => fnv1a32(canon(v)).toString(16).padStart(8, "0");

/**
 * The hair's stage keys. groom: every field that shapes the scalp hair's guides and strands (re-runs the hair sim and
 * the strand bake only); beard: the facial hair's guides and strands. Pigment is the LOOK's material stage: a colour
 * change touches neither. Headwear compresses the groom at render (a uniform), it doesn't rebuild it.
 */
export function hairStages(r: HairRecipe): { groom: string; beard: string } {
  return { groom: h8(r.style), beard: h8(r.beard) };
}

export interface HairIssue { readonly check: string; readonly detail: string }
/** Bounds the generator relies on (lengths, curl, a tie needs length behind). */
export function validateHair(r: HairRecipe): HairIssue[] {
  const out: HairIssue[] = [];
  const s = r.style, L = s.length;
  for (const [k, v] of Object.entries(L)) if (!(v >= 0 && v <= 1.0)) out.push({ check: "length", detail: `${k} ${v}` });
  if (s.tie !== "none" && L.back < 0.18) out.push({ check: "tie", detail: `a ${s.tie} needs >= 18 cm at the back (${L.back.toFixed(3)})` });
  if (s.tie !== "none" && (EXTENDED_CUTS as readonly string[]).includes(s.cut)) out.push({ check: "tie", detail: `${s.cut} already defines its own groom` });
  if (s.curl.radius < 0 || s.curl.radius > 0.03) out.push({ check: "curl", detail: `radius ${s.curl.radius}` });
  if (s.curl.radius > 0 && s.curl.pitch < 0.004) out.push({ check: "curl", detail: `pitch ${s.curl.pitch}` });
  if (s.drape !== undefined && !(DRAPES as readonly string[]).includes(s.drape)) out.push({ check: "drape", detail: `"${s.drape}" is not one of ${DRAPES.join(", ")}` });
  if (s.drape !== undefined && s.drape !== "back" && Math.max(L.back, L.sides) < 0.2) out.push({ check: "drape", detail: `a ${s.drape} drape needs >= 20 cm to reach over the shoulder (${Math.max(L.back, L.sides).toFixed(3)})` });
  if (r.beard.kind !== "none" && r.beard.length.chin > 0.15) out.push({ check: "beard", detail: `chin ${r.beard.length.chin}` });
  return out;
}

/** Same recipe as the saved one (the film's own groom code renders it). */
export function isLegacyHair(r: HairRecipe): boolean { return !!r.style.legacy && (r.beard.kind === "none" || !!r.beard.legacy); }
