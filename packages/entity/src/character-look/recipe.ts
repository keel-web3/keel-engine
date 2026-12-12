// The LOOK fields of a keel.character@1 recipe: hair colour (pigment + dye), eyes (iris + contacts), hands (nail shape
// and polish), the toes' polish (footwear's field, the shared PolishSpec), eyewear, and make-up basics.
// Every field is an explicit value (a commission, a saved character) or seeded: drawn from its own stream,
// choiceStream(seed, "<section>.<field>"), so pinning one field never moves another.
// Stage keys hash only the fields each stage reads: a colour never rebuilds a nail or a frame.
import { fnv1a32 } from "@keel-engine/core";
import type { Stream, Weighted } from "@keel-engine/core";
import { publishedStream } from "../species.ts";
import { DYE_COLOURS, NATURAL_SHADES, NEON_DYES, colourOfMelanin, type DyeColour, type HairDye, type HairPigment, type Melanin, type NaturalShade, type Placement, type RGB } from "./pigment.ts";
import { CONTACT_COLOURS, EYE_COLOURS, type ContactLens, type EyeColour, type IrisPigments, type IrisSpec } from "./iris.ts";
import { BARE, POLISH_COLOURS, polish, type PolishColour, type PolishKind, type PolishSpec } from "./polish.ts";
import { HER_NAILS, HIM_NAILS, NAIL_LENGTHS, SHAPE_MIN_LENGTH, type NailShape, type NailSpec } from "./nails.ts";
import { EYEWEAR_SHAPES, FRAME_FINISHES, HER_AVIATOR, HIM_ROUND, LENSES, eyewear, type EyewearShape, type EyewearSpec, type FrameFinish, type LensName } from "./eyewear.ts";
import { HER_JEWELLERY, HIM_JEWELLERY, jewelleryStages, seedJewellery, type JewelleryLook } from "./jewellery/look.ts";
import { HER_NECKLACE, necklaceKey, seedNecklace, type NecklaceSpec } from "./necklace.ts";

export type Family = "STREET" | "SYNTH" | "NIGHT" | "TECH" | "WORK" | "GLAM" | "TAILOR";
/** The body frame (BIBLE §2.1: a fit choice, never a gender label); it only shifts a few seeded odds. */
export type Frame = "f" | "m";

export type HairColour =
  | { readonly mode: "rgb"; readonly root: RGB; readonly mid: RGB; readonly tip: RGB; readonly ombre: readonly [number, number, number] }
  | { readonly mode: "pigment"; readonly pigment: HairPigment; readonly shade?: string | undefined };

export interface HairLook {
  readonly colour: HairColour;
  readonly dye: HairDye | null;
  /** brow hair colour (linear) */
  readonly brows: RGB;
  /** the painted hairline's root colour on the skin (linear) */
  readonly hairline: RGB;
  /** facial / body hair: the pigment (beards run redder than the scalp) and grey share; rgb for the saved recipes */
  readonly facial: { readonly mode: "rgb"; readonly root: RGB; readonly mid: RGB; readonly tip: RGB; readonly body: RGB } | { readonly mode: "pigment"; readonly pigment: HairPigment; readonly dyed: boolean };
}

export type EyesLook =
  | { readonly mode: "rgb"; readonly iris: RGB; readonly iris2: RGB; readonly contacts: ContactLens | null }
  | { readonly mode: "iris"; readonly iris: IrisSpec; readonly name?: string | undefined; readonly contacts: ContactLens | null };

export interface MakeupLook {
  /** lip colour (linear); null: the lips' own (natural) colour */
  readonly lip: RGB | null;
  /** lip gloss on the skin shader's scale (0.5 matte .. 4 wet) */
  readonly lipGloss: number;
  /** liner 0 .. 1, lid shadow 0 .. 1 (on the face's own lid and lash-line masks) */
  readonly liner: number;
  readonly shadow: number;
  /** the lid shadow's colour (linear; absent: the face's own taupe shading) and the liner's (absent: near black) */
  readonly shadowColour?: RGB | undefined;
  readonly linerColour?: RGB | undefined;
}

/** Headwear (an accessory over the existing groom: the hair under it is the character's own, never rebuilt). */
export const HEADWEAR_KINDS = ["none", "cap", "beanie", "fez"] as const;
export type HeadwearKind = (typeof HEADWEAR_KINDS)[number];
export interface HeadwearLook {
  readonly kind: HeadwearKind;
  /** the crown / knit colour (linear) */
  readonly colour: RGB;
  /** a fitted hat's proportions (the fez; absent: the kind's own) */
  readonly fit?: HeadwearFit | undefined;
}
/** A fitted hat on the character's own skull: crown height (m), the top's radius over the rim's, the rim's depth below
 *  the skull top along the hat's axis (m; 0 = the crown's default), the rim diameter's scale (fraction), tipped back
 *  and tilted to the side (deg). */
export interface HeadwearFit { readonly crown: number; readonly top: number; readonly perch: number; readonly diameter: number; readonly back: number; readonly tilt: number }
/** How the beard relates to the scalp hair (seeded; a commission pins facial directly). */
export const BEARD_RELATIONS = ["match", "darker", "grey-salted", "dyed"] as const;
export type BeardRelation = (typeof BEARD_RELATIONS)[number];

export interface CharacterLook {
  readonly version: "keel.character.look@1";
  readonly hair: HairLook;
  readonly eyes: EyesLook;
  readonly hands: { readonly nails: NailSpec; readonly polish: PolishSpec };
  /** footwear.toePolish: "match" the hands, or its own PolishSpec (the footwear engineer reads it) */
  readonly toePolish: "match" | PolishSpec;
  readonly eyewear: EyewearSpec | null;
  readonly makeup: MakeupLook;
  /** headwear (optional for older recipes: absent = the character's own default) */
  readonly headwear?: HeadwearLook | undefined;
  /** earrings and a watch (optional for older recipes: absent = the character's own default); null: none worn */
  readonly jewellery?: JewelleryLook | null | undefined;
  /** necklace (optional for older recipes: absent = the character's own default); null: none worn */
  readonly necklace?: NecklaceSpec | null | undefined;
}

// ---------------------------------------------------------------- saved recipes (today's values, exactly)

export const HER_LOOK: CharacterLook = {
  version: "keel.character.look@1",
  hair: {
    colour: { mode: "rgb", root: [0.25, 0.168, 0.086], mid: [0.36, 0.25, 0.13], tip: [0.74, 0.6, 0.38], ombre: [0.1, 0.17, 0.62] },
    dye: null, brows: [0.055, 0.04, 0.03], hairline: [0.2, 0.13, 0.06],
    facial: { mode: "rgb", root: [0.2, 0.13, 0.06], mid: [0.2, 0.13, 0.06], tip: [0.2, 0.13, 0.06], body: [0.022, 0.016, 0.012] },
  },
  eyes: { mode: "rgb", iris: [0.095, 0.125, 0.155], iris2: [0.15, 0.15, 0.135], contacts: null },
  hands: { nails: HER_NAILS, polish: polish("cream", POLISH_COLOURS.cherry, { gloss: 1 }) },
  toePolish: "match",
  eyewear: HER_AVIATOR,
  makeup: { lip: [0.42, 0.03, 0.065], lipGloss: 2.6, liner: 1, shadow: 1 },
  headwear: { kind: "none", colour: [0, 0, 0] },
  jewellery: HER_JEWELLERY,
  necklace: HER_NECKLACE,
};

export const HIM_LOOK: CharacterLook = {
  version: "keel.character.look@1",
  hair: {
    colour: { mode: "rgb", root: [0.006, 0.006, 0.007], mid: [0.009, 0.009, 0.01], tip: [0.012, 0.012, 0.013], ombre: [0.12, 0.3, 1] },
    dye: null, brows: [0.012, 0.009, 0.007], hairline: [0.02, 0.014, 0.011],
    facial: { mode: "rgb", root: [0.009, 0.0075, 0.0065], mid: [0.012, 0.0095, 0.008], tip: [0.016, 0.013, 0.011], body: [0.023, 0.012, 0.008] },
  },
  eyes: { mode: "rgb", iris: [0.04, 0.032, 0.02], iris2: [0.09, 0.05, 0.018], contacts: null },
  hands: { nails: HIM_NAILS, polish: { ...BARE, colour: [0.38, 0.24, 0.21], gloss: 0.0875 } },
  toePolish: "match",
  eyewear: HIM_ROUND,
  makeup: { lip: [0.33, 0.19, 0.16], lipGloss: 0.5, liner: 0, shadow: 0 },
  headwear: { kind: "cap", colour: [0.028, 0.028, 0.031] },
  jewellery: HIM_JEWELLERY,
  necklace: null,
};

// ---------------------------------------------------------------- seeded draws

const W = <T,>(e: readonly (readonly [T, number])[]): Weighted<T> => e;
/** A stream per field: choiceStream(seed, "<section>.<field>"). */
const S = (seed: unknown, field: string): Stream => publishedStream(seed, field);
const famK = (fam: Family | undefined, k: Partial<Record<Family, number>>): number => (fam ? k[fam] ?? 1 : 1);
/**
 * The collection's spread. For an integer seed (a token id) the headline fields (shade, grey, dye, placement, dye colour,
 * headwear, beard) draw a low-discrepancy value, frac(id x alpha + offset(field)) with a different irrational alpha per
 * field: consecutive ids sweep each distribution evenly (any dozen mints show the whole range: blacks to blondes,
 * reds, greys, two or three unnatural dyes), and over the collection every value keeps its weight. Any other seed: the
 * field's own stream. Deterministic either way, and pinning one field still never moves another.
 */
const ALPHA: Readonly<Record<string, number>> = {
  "hair.shade": 0.6180339887498949, "hair.grey": 0.41421356237309515, "hair.dye": 0.7320508075688772, "hair.dye.placement": 0.2360679774997898,
  "hair.dye.colour": 0.6457513110645907, "accessories.headwear": 0.31662479035539984, "hair.facial": 0.6055512754639891,
};
export function spread(seed: unknown, field: string, r: Stream): number {
  const a = ALPHA[field];
  if (a === undefined || typeof seed !== "number" || !Number.isSafeInteger(seed)) return r.f();
  const v = seed * a + fnv1a32(field) / 4294967296;
  return v - Math.floor(v);
}
/** A weighted pick by a 0..1 quantile (the weights in order: neighbours in the table are neighbours in the sweep). */
export function pickAt<T>(w: Weighted<T>, u: number): T {
  const tot = w.reduce((s, e) => s + e[1], 0);
  let acc = 0;
  for (const [v, x] of w) { acc += x / tot; if (u < acc) return v; }
  return w[w.length - 1]![0];
}
const jitterM = (m: Melanin, r: Stream, k: number): Melanin => ({ eu: m.eu * (1 + (r.f() - 0.5) * 2 * k), pheo: m.pheo * (1 + (r.f() - 0.5) * 2 * k) });

/** Natural shades and how common they are across the collection: every shade family well represented (the owner:
 *  "variances galore"; a neon city's cast, not a census), dark shades still the largest group. */
export const SHADE_WEIGHTS: Weighted<NaturalShade> = W([
  ["blue-black", 3], ["black", 6], ["soft-black", 5], ["darkest-brown", 5], ["dark-brown", 7], ["medium-brown", 8], ["chestnut", 6],
  ["light-brown", 6], ["dark-blonde", 5], ["ash-blonde", 4], ["golden-blonde", 4], ["blonde", 4], ["light-blonde", 3], ["platinum", 2],
  ["strawberry-blonde", 3], ["ginger", 3], ["copper", 3], ["auburn", 4], ["mahogany", 3],
]);

function seedPigment(seed: unknown): { pigment: HairPigment; shade: NaturalShade } {
  const r = S(seed, "hair.shade");
  const shade = pickAt(SHADE_WEIGHTS, spread(seed, "hair.shade", r));
  const melanin = jitterM(NATURAL_SHADES[shade], r, 0.15);
  const g = S(seed, "hair.grey"), gr = spread(seed, "hair.grey", g);
  const grey = gr < 0.78 ? 0 : gr < 0.95 ? 0.04 + g.f() * 0.3 : 0.55 + g.f() * 0.45;
  const sun = S(seed, "hair.sun").f() * (melanin.eu < 0.5 ? 0.55 : 0.25);
  const jitter = 0.12 + S(seed, "hair.jitter").f() * 0.18;
  return { pigment: { melanin, grey, sun, jitter }, shade };
}

// (the natural-colour placements, and the unnatural ones: weighted to what reads on a whole head at 128 px; the subtle
// ones, peekaboo and tips, stay for the commission and a few seeds)
const PLACEMENT_W: Weighted<Placement> = W([["full", 26], ["balayage", 20], ["highlights", 16], ["ombre", 12], ["money-pieces", 10], ["streaks", 6], ["two-tone", 3], ["peekaboo", 4], ["tips", 3]]);
// (an unnatural colour is worn to be seen: the bold placements; fine highlights and tips in teal vanished at 128 px)
const PLACEMENT_UNNATURAL_W: Weighted<Placement> = W([["full", 30], ["two-tone", 16], ["streaks", 18], ["money-pieces", 14], ["ombre", 10], ["balayage", 4], ["highlights", 2]]);   // (no peekaboo: hidden under the top layer by design)
const PLACEMENT_BUZZ_W: Weighted<Placement> = W([["full", 60], ["two-tone", 20], ["streaks", 20]]);
// (an unnatural colour on a 5 mm buzz: all over, or it read as a natural tint at 128 px)
const PLACEMENT_BUZZ_UNNATURAL_W: Weighted<Placement> = W([["full", 85], ["two-tone", 15]]);
const UNNATURAL_W: Weighted<DyeColour> = W([["pink", 8], ["pastel-pink", 6], ["magenta", 5], ["red", 5], ["cherry-red", 5], ["orange", 2], ["yellow", 1], ["blue", 6], ["electric-blue", 5], ["pastel-blue", 4], ["teal", 5],
  ["green", 3], ["neon-green", 3], ["mint", 3], ["purple", 6], ["lavender", 4], ["violet", 5], ["silver", 5], ["white-platinum", 4], ["neon-pink", 3], ["neon-orange", 1]]);
// (on a 5 mm buzz the dark reds, silver, platinum and pastels read as a natural shade at 128 px: the saturated ones)
const UNNATURAL_BUZZ_W: Weighted<DyeColour> = W([["pink", 8], ["magenta", 6], ["orange", 3], ["yellow", 2], ["blue", 6], ["electric-blue", 6], ["teal", 5],
  ["green", 4], ["neon-green", 4], ["purple", 6], ["violet", 5], ["neon-pink", 4], ["neon-orange", 2]]);

/** Placement parameters a seed draws: [amount, softness, value, seed], bold enough to read (see placementMask). */
function placementParams(placement: Placement, r: Stream): [number, number, number, number] {
  const f = () => r.f();
  switch (placement) {
    case "streaks": return [0.35 + f() * 0.3, f() * 0.5, 3 + Math.floor(f() * 4), f()];
    case "two-tone": return [0.3 + f() * 0.5, f() * 0.5, f() < 0.65 ? 0.75 : 0.25, f()];
    case "money-pieces": return [0.55 + f() * 0.45, f() * 0.5, 0.5, f()];
    case "ombre": return [0.5, 0.3 + f() * 0.4, 0.12 + f() * 0.2, f()];   // (from high on the length: lower, it was only tips at 128 px)
    case "tips": return [0.35 + f() * 0.25, f() * 0.5, 0.5, f()];
    case "peekaboo": return [0.5 + f() * 0.5, f() * 0.5, 0.5, f()];
    case "balayage": return [0.6 + f() * 0.3, f(), 0.2 + f() * 0.25, f()];
    case "highlights": return [0.5 + f() * 0.3, f(), 0.5, f()];
    default: return [0.5, 0.5, 0.5, f()];
  }
}

function seedDye(seed: unknown, pigment: HairPigment, fam: Family | undefined, frame: Frame = "f"): HairDye | null {
  const r = S(seed, "hair.dye");
  // one quantile decides: unnatural (~20 %), a natural-shade dye (~14 %), none; the families shift both
  const pU = 0.2 * famK(fam, { SYNTH: 1.7, STREET: 1.5, GLAM: 1.4, TECH: 1.1, NIGHT: 0.7, TAILOR: 0.3, WORK: 0.3 });
  const pN = 0.14 * famK(fam, { GLAM: 1.4, SYNTH: 1.1, STREET: 1.1, NIGHT: 0.9, TAILOR: 0.8, WORK: 0.7 });
  const u = spread(seed, "hair.dye", r);
  if (u >= pU + pN) return null;
  const unnatural = u < pU;
  const pr = S(seed, "hair.dye.placement");
  // (his buzz is ~5 mm: placements along the length can't show on it; all over, split or streaked)
  const placement = pickAt(frame === "m" ? (unnatural ? PLACEMENT_BUZZ_UNNATURAL_W : PLACEMENT_BUZZ_W) : unnatural ? PLACEMENT_UNNATURAL_W : PLACEMENT_W, spread(seed, "hair.dye.placement", pr));
  let colour: RGB, lift: number, glow = 0, fade: number;
  if (unnatural) {
    const name = pickAt(frame === "m" ? UNNATURAL_BUZZ_W : UNNATURAL_W, spread(seed, "hair.dye.colour", S(seed, "hair.dye.colour")));
    colour = DYE_COLOURS[name];
    lift = 0.85 + r.f() * 0.15;
    glow = NEON_DYES.includes(name) ? 0.5 + r.f() * 0.5 : 0;
    fade = r.f() * 0.45;
  } else {
    // a natural shade: lighter (needs lift) or darker / warmer than the person's own
    const target = r.weighted(SHADE_WEIGHTS);
    colour = colourOfMelanin(NATURAL_SHADES[target]);
    const lighter = NATURAL_SHADES[target].eu < pigment.melanin.eu;
    lift = lighter ? Math.min(0.97, 1 - NATURAL_SHADES[target].eu / Math.max(1e-3, pigment.melanin.eu) * 0.9) : 0.15 * r.f();
    fade = r.f() * 0.25;
  }
  const params = placementParams(placement, pr);
  // (regrowth is metres of natural root: on his 5 mm buzz any regrowth is the whole length, so none)
  const regrowth = r.f() < 0.15 && frame !== "m" ? 0.008 + r.f() * 0.035 : 0;
  // (a split dye / two-tone / peekaboo: often a second unnatural colour on the other side)
  const two = (placement === "two-tone" || placement === "peekaboo") && unnatural && r.f() < 0.5 ? DYE_COLOURS[r.weighted(UNNATURAL_W)] : undefined;
  return { colour, lift, deposit: 0.85 + r.f() * 0.15, fade, glow, placement, params, regrowth, ...(two ? { colour2: two } : {}) };
}

const EYE_W: Weighted<EyeColour> = W([["dark-brown", 32], ["brown", 18], ["light-brown", 7], ["amber", 4], ["hazel", 9], ["green", 5], ["grey-green", 3], ["blue", 9], ["dark-blue", 4], ["blue-grey", 6], ["grey", 3]]);
const lerpP = (a: IrisPigments, b: IrisPigments, t: number): IrisPigments => ({ melanin: a.melanin + (b.melanin - a.melanin) * t, lipochrome: a.lipochrome + (b.lipochrome - a.lipochrome) * t, scatter: a.scatter + (b.scatter - a.scatter) * t });
const clampP = (p: IrisPigments): IrisPigments => ({ melanin: Math.min(1, Math.max(0, p.melanin)), lipochrome: Math.min(1, Math.max(0, p.lipochrome)), scatter: Math.min(1, Math.max(0, p.scatter)) });

function seedEyes(seed: unknown, hair: HairPigment): EyesLook {
  const r = S(seed, "eyes.colour");
  // lighter hair, a little more often lighter eyes (a weak correlation, never a rule)
  const light = hair.melanin.eu < 0.4;
  const name = r.weighted(light ? W(EYE_W.map(([n, w]) => [n, ["dark-brown", "brown"].includes(n) ? w * 0.45 : w] as const)) : EYE_W);
  const base = EYE_COLOURS[name];
  const j = (p: IrisPigments) => clampP({ melanin: p.melanin + (r.f() - 0.5) * 0.12, lipochrome: p.lipochrome + (r.f() - 0.5) * 0.15, scatter: p.scatter + (r.f() - 0.5) * 0.2 });
  const outer = j(base.outer);
  // central heterochromia: how far the collarette's own colour reaches (some eyes have almost none)
  const central = r.f();
  const inner = lerpP(outer, j(base.inner), 0.4 + 0.6 * central);
  const d = S(seed, "eyes.detail");
  let iris: IrisSpec = { outer, inner, collarette: 0.3 + 0.2 * d.f() + 0.1 * central, limbal: 0.4 + d.f() * 0.5, crypts: 0.2 + d.f() * 0.4, fibres: 0.5 + d.f() * 0.3, pupil: 0.92 + d.f() * 0.16 };
  const rare = S(seed, "eyes.rare"), rv = rare.f();
  if (rv < 0.01) {
    const other = EYE_COLOURS[rare.weighted(W([["blue", 3], ["green", 2], ["brown", 3], ["hazel", 1], ["grey", 1]] as const))];
    iris = { ...iris, otherEye: { outer: j(other.outer), inner: j(other.inner) } };
  } else if (rv < 0.03) {
    const other = EYE_COLOURS[rare.pick(["brown", "amber", "blue", "green"] as const)];
    iris = { ...iris, sector: { angle: rare.f() * 6.283, width: 0.35 + rare.f() * 0.6, pigments: other.outer, eye: rare.pick(["left", "right"] as const) } };
  }
  const c = S(seed, "accessories.contacts");
  const contacts: ContactLens | null = c.f() < 0.02 ? { colour: CONTACT_COLOURS[c.pick(Object.keys(CONTACT_COLOURS) as (keyof typeof CONTACT_COLOURS)[])], opacity: 0.6 + c.f() * 0.4, pattern: c.pick(["solid", "starburst", "dots", "limbal-ring"] as const), ring: c.f() } : null;
  return { mode: "iris", iris, name, contacts };
}

const NAIL_SHAPE_W = (frame: Frame): Weighted<NailShape> => frame === "f"
  ? W([["round", 16], ["oval", 18], ["almond", 22], ["squoval", 16], ["square", 10], ["coffin", 10], ["stiletto", 8]])
  : W([["round", 30], ["squoval", 50], ["square", 15], ["oval", 5]]);
const POLISH_KIND_W: Weighted<PolishKind> = W([["cream", 50], ["clear", 12], ["french", 10], ["metallic", 9], ["chrome", 6], ["glitter", 8]]);
const POLISH_COLOUR_W = (fam: Family | undefined): Weighted<PolishColour> => W((Object.keys(POLISH_COLOURS) as PolishColour[]).filter((k) => k !== "bare-bed").map((k) => {
  const neon = k.startsWith("neon") || k === "electric-blue", nude = k.startsWith("nude"), dark = ["black", "navy", "plum", "forest", "charcoal", "oxblood"].includes(k), red = ["classic-red", "cherry", "coral", "hot-pink"].includes(k), metal = ["gold", "silver", "rose-gold", "gunmetal"].includes(k);
  let w = nude ? 5 : red ? 4 : dark ? 3 : neon ? 1 : metal ? 1.5 : 2;
  if (neon) w *= famK(fam, { SYNTH: 3, STREET: 2, GLAM: 1.5, TAILOR: 0.2, WORK: 0.2 });
  if (dark) w *= famK(fam, { NIGHT: 2, TECH: 1.6, STREET: 1.3 });
  if (nude) w *= famK(fam, { TAILOR: 2, WORK: 1.8, NIGHT: 1.3 });
  if (red) w *= famK(fam, { GLAM: 2, SYNTH: 1.4, TAILOR: 1.3 });
  return [k, w] as const;
}));

function seedPolish(seed: unknown, field: string, frame: Frame, fam: Family | undefined): PolishSpec {
  const r = S(seed, field);
  const p = (frame === "f" ? 0.6 : 0.14) * famK(fam, { GLAM: 1.45, SYNTH: 1.25, STREET: 1.1, WORK: 0.6, TECH: 0.85 });
  if (r.f() >= p) return { ...BARE, colour: [0.38 + (r.f() - 0.5) * 0.04, 0.24, 0.21] };
  const kind = r.weighted(POLISH_KIND_W);
  const cname = kind === "chrome" ? r.pick(["silver", "gold", "rose-gold", "gunmetal"] as const) : kind === "clear" ? "bare-bed" : r.weighted(POLISH_COLOUR_W(fam));
  const colour = POLISH_COLOURS[cname];
  const matte = r.f() < 0.15;
  return polish(kind, colour, {
    ...(matte ? { gloss: 0.12 } : {}),
    ...(kind === "glitter" ? { glitterColour: r.pick([[1, 0.95, 0.85], [0.85, 0.9, 1], [1, 0.6, 0.85], [0.9, 0.75, 0.4]] as RGB[]) } : {}),
    ...(kind === "french" ? { colour: POLISH_COLOURS["nude-pink"], tip: r.f() < 0.7 ? POLISH_COLOURS.white : POLISH_COLOURS[r.weighted(POLISH_COLOUR_W(fam))], tipWidth: 0.25 + r.f() * 0.2 } : {}),
    chip: r.f() < 0.25 ? r.f() * 0.6 : 0,
  });
}

function seedNails(seed: unknown, frame: Frame, polished: boolean): NailSpec {
  const r = S(seed, "hands.nails");
  let shape = r.weighted(NAIL_SHAPE_W(frame));
  const lw: Weighted<keyof typeof NAIL_LENGTHS> = frame === "f"
    ? (polished ? W([["short", 20], ["medium", 40], ["long", 30], ["extra-long", 10]]) : W([["trimmed", 25], ["short", 45], ["medium", 30]]))
    : W([["trimmed", 55], ["short", 40], ["medium", 5]]);
  let length = NAIL_LENGTHS[r.weighted(lw)] * (0.85 + r.f() * 0.3);
  if (length < SHAPE_MIN_LENGTH[shape]) { if (r.f() < 0.5) length = SHAPE_MIN_LENGTH[shape]; else shape = length < 0.0015 ? "round" : "oval"; }
  return { shape, length, thumb: length * (0.72 + r.f() * 0.12) };
}

const SHAPE_W = (fam: Family | undefined, sun: boolean): Weighted<EyewearShape> => W(EYEWEAR_SHAPES.map((s) => {
  const base: Record<EyewearShape, number> = { aviator: 12, wayfarer: 14, round: 12, "cat-eye": 8, rectangular: 14, oversized: 8, rimless: 6, browline: 7, "sport-wrap": 5, visor: 3 };
  let w = base[s];
  if (!sun && ["sport-wrap", "visor", "oversized"].includes(s)) w *= 0.15;
  if (sun && ["rimless", "browline"].includes(s)) w *= 0.4;
  const k: Partial<Record<Family, Partial<Record<EyewearShape, number>>>> = {
    NIGHT: { aviator: 2.2, wayfarer: 1.6, rectangular: 1.3, visor: 0.3, "sport-wrap": 0.3 },
    SYNTH: { aviator: 1.6, "cat-eye": 1.8, oversized: 1.8, visor: 2.5, wayfarer: 1.3 },
    STREET: { "sport-wrap": 2.5, round: 1.4, oversized: 1.5, rectangular: 1.3 },
    TECH: { "sport-wrap": 2.8, visor: 2.5, rimless: 1.8, rectangular: 1.5, "cat-eye": 0.3 },
    WORK: { wayfarer: 1.8, round: 1.6, browline: 2.2, visor: 0.2, "cat-eye": 0.5 },
    GLAM: { "cat-eye": 2.6, oversized: 2.2, aviator: 1.4, "sport-wrap": 0.3 },
    TAILOR: { round: 1.8, rimless: 2.0, rectangular: 1.4, aviator: 1.3, "sport-wrap": 0.2, visor: 0.2 },
  };
  if (fam) w *= k[fam]?.[s] ?? 1;
  return [s, w] as const;
}));

function seedEyewear(seed: unknown, fam: Family | undefined, underBrim = false): EyewearSpec | null {
  const r = S(seed, "accessories.eyewear");
  if (r.f() >= 0.35 * famK(fam, { TAILOR: 1.25, NIGHT: 1.2, SYNTH: 1.15, WORK: 0.85 })) return null;
  const sun = r.f() < 0.6;
  // (under a cap's brim the frame is held 2 mm below it: the tall shapes were squeezed to a strip there)
  const shapeW = SHAPE_W(fam, sun);
  const shape = r.weighted(underBrim ? shapeW.filter(([s]) => s !== "browline" && s !== "oversized" && s !== "visor") as Weighted<EyewearShape> : shapeW);
  const metalShape = shape === "aviator" || shape === "rimless";
  const frames = (Object.keys(FRAME_FINISHES) as FrameFinish[]).filter((f) => f !== "rose-pink" && (metalShape ? FRAME_FINISHES[f].kind !== "acetate" : shape === "browline" || shape === "sport-wrap" || shape === "visor" ? true : FRAME_FINISHES[f].kind === "acetate" || r.f() < 0.25));
  // (a browline's top bar is 6 mm of acetate across the brow: the classic finishes only; in neon it read as a slab)
  const BROWLINE_OK = new Set<FrameFinish>(["black-acetate", "matte-black", "tortoise", "blonde-tortoise", "horn", "navy", "cherry-red", "black-gold-two-tone"]);
  const frame = r.pick(shape === "browline" ? frames.filter((f) => BROWLINE_OK.has(f)) : frames);
  const lensW: Weighted<LensName> = sun
    ? W([["smoke", 18], ["smoke-gradient", 10], ["brown", 8], ["brown-gradient", 8], ["g15-green", 10], ["rose-gradient", 3], ["yellow-driving", 3], ["blue-tint", 3], ["purple-gradient", 3], ["blue-mirror", 6], ["silver-mirror", 6], ["gold-mirror", 4], ["red-mirror", 2], ["iridescent", 5], ["green-mirror", 3]])
    : W([["clear", 75], ["clear-blue-ar", 25]]);
  const lens = r.weighted(lensW);
  const spec = eyewear(shape, frame, lens, { sizeK: eyewear(shape, frame, lens).sizeK * (0.97 + r.f() * 0.06) });
  return shape === "browline" ? { ...spec, metal: FRAME_FINISHES[r.pick(["gold", "silver", "gunmetal"] as const)] } : spec;
}

function seedMakeup(seed: unknown, frame: Frame, fam: Family | undefined): MakeupLook {
  const r = S(seed, "face.makeup");
  const p = (frame === "f" ? 0.55 : 0.08) * famK(fam, { GLAM: 1.5, SYNTH: 1.3, WORK: 0.5, TECH: 0.7 });
  if (r.f() >= p) return { lip: null, lipGloss: 0.5 + r.f() * 0.6, liner: 0, shadow: 0 };
  const lips: RGB[] = [[0.42, 0.03, 0.065], [0.3, 0.06, 0.07], [0.2, 0.025, 0.04], [0.38, 0.16, 0.14], [0.45, 0.12, 0.2], [0.12, 0.02, 0.05], [0.33, 0.15, 0.13]];
  const lip = r.f() < 0.75 ? r.pick(lips) : null, lipGloss = 0.6 + r.f() * 2.6;
  const liner = r.f() < 0.6 ? 0.4 + r.f() * 0.6 : 0, shadow = 0.35 + r.f() * 0.65;
  // lid colours: taupes and smokes most, then the night's colours (the film's neon: plum, teal, gold, pink)
  const SHADOWS: readonly RGB[] = [[0.16, 0.12, 0.11], [0.06, 0.05, 0.055], [0.2, 0.09, 0.14], [0.03, 0.12, 0.14], [0.36, 0.24, 0.07], [0.45, 0.12, 0.26], [0.12, 0.06, 0.2], [0.05, 0.08, 0.22]];
  const LINERS: readonly RGB[] = [[0.01, 0.007, 0.007], [0.01, 0.007, 0.007], [0.035, 0.02, 0.012], [0.01, 0.02, 0.07], [0.03, 0.1, 0.12]];
  const sc = r.f() < 0.55 ? r.pick(SHADOWS.slice(0, 3)) : r.pick(SHADOWS);
  return { lip, lipGloss, liner, shadow, shadowColour: sc, linerColour: r.pick(LINERS) };
}

/** Facial / brow / hairline colours from the natural pigment (brows a touch darker, beards redder, the hairline the root). */
export function hairDerived(p: HairPigment): Pick<HairLook, "brows" | "hairline" | "facial"> {
  const m = p.melanin;
  const brows = colourOfMelanin({ eu: m.eu * 1.35 + 0.05, pheo: m.pheo * 1.1 });
  const hairline = colourOfMelanin(m);
  return { brows, hairline, facial: { mode: "pigment", pigment: { ...p, melanin: { eu: m.eu * 0.95, pheo: m.pheo * 1.5 + 0.04 }, sun: 0 }, dyed: false } };
}

/** The beard against the scalp hair: the same pigment (beards run a little redder), darker, salted with grey, or dyed
 *  with the hair (a full dye only: the beard takes the colour, not the placement). */
function seedFacial(seed: unknown, p: HairPigment, dye: HairDye | null): { relation: BeardRelation; facial: HairLook["facial"] } {
  const r = S(seed, "hair.facial");
  const u = spread(seed, "hair.facial", r);
  const base = hairDerived(p).facial as { mode: "pigment"; pigment: HairPigment; dyed: boolean };
  const canDye = dye !== null && (dye.placement === "full" || dye.placement === "two-tone" || dye.placement === "ombre");
  const relation: BeardRelation = canDye && r.f() < 0.45 ? "dyed" : u < 0.5 ? "match" : u < 0.78 ? "darker" : "grey-salted";
  const m = base.pigment.melanin;
  const pigment: HairPigment = relation === "darker" ? { ...base.pigment, melanin: { eu: m.eu * 1.5 + 0.08, pheo: m.pheo * 1.1 } }   // (a shade darker: at x1.6 + 0.35 a chestnut beard went black)
    : relation === "grey-salted" ? { ...base.pigment, grey: Math.min(0.85, p.grey + 0.3 + r.f() * 0.3) } : base.pigment;
  return { relation, facial: { mode: "pigment", pigment, dyed: relation === "dyed" } };
}

const CAP_COLOURS: readonly RGB[] = [[0.028, 0.028, 0.031], [0.012, 0.012, 0.014], [0.02, 0.03, 0.08], [0.15, 0.15, 0.16], [0.18, 0.02, 0.025], [0.35, 0.32, 0.26]];
const BEANIE_COLOURS: readonly RGB[] = [[0.015, 0.015, 0.017], [0.05, 0.05, 0.055], [0.02, 0.035, 0.09], [0.2, 0.025, 0.03], [0.42, 0.26, 0.03], [0.03, 0.09, 0.05], [0.5, 0.47, 0.4], [0.2, 0.2, 0.21], [0.75, 0.05, 0.32], [0.8, 0.22, 0.02]];
function seedHeadwear(seed: unknown, frame: Frame, fam: Family | undefined, dye: HairDye | null = null): HeadwearLook {
  // (her: none: her simulated ponytail groom can't go under a hat yet)
  if (frame === "f") return { kind: "none", colour: [0, 0, 0] };
  const r = S(seed, "accessories.headwear");
  const u = spread(seed, "accessories.headwear", r);
  // (dyed hair is worn to be seen: a hat over it is rarer, over an unnatural colour rarer still)
  const dk = !dye ? 1 : dye.glow > 0 || dye.lift > 0.8 ? 0.2 : 0.5;
  const capP = dk * 0.4 * famK(fam, { STREET: 1.3, WORK: 1.3, TECH: 1.1, TAILOR: 0.3, GLAM: 0.6 }), beanieP = dk * 0.25 * famK(fam, { STREET: 1.2, NIGHT: 1.3, WORK: 1.2, TAILOR: 0.4 });
  if (u < capP) return { kind: "cap", colour: r.f() < 0.5 ? CAP_COLOURS[0]! : r.pick(CAP_COLOURS) };
  if (u < capP + beanieP) return { kind: "beanie", colour: r.pick(BEANIE_COLOURS) };
  return { kind: "none", colour: [0, 0, 0] };
}

export interface LookContext {
  readonly frame: Frame;
  readonly family?: Family | undefined;
}

/** Explicit values over the seeded ones (a commission, a saved character): any section, any field. */
export interface LookPins {
  readonly hair?: Partial<HairLook> | undefined;
  readonly eyes?: EyesLook | undefined;
  readonly hands?: Partial<CharacterLook["hands"]> | undefined;
  readonly toePolish?: CharacterLook["toePolish"] | undefined;
  readonly eyewear?: EyewearSpec | null | undefined;
  readonly makeup?: MakeupLook | undefined;
  readonly headwear?: HeadwearLook | undefined;
  readonly jewellery?: JewelleryLook | null | undefined;
  readonly necklace?: NecklaceSpec | null | undefined;
}

/** A seed's look (deterministic), with pins on top. */
export function lookOf(seed: unknown, ctx: LookContext, pins: LookPins = {}): CharacterLook {
  const fam = ctx.family;
  const sp = seedPigment(seed);
  const colour: HairColour = { mode: "pigment", pigment: sp.pigment, shade: sp.shade };
  const dye = seedDye(seed, sp.pigment, fam, ctx.frame);
  const hair: HairLook = { colour, dye, ...hairDerived(sp.pigment), facial: seedFacial(seed, sp.pigment, dye).facial, ...pins.hair };
  const handsPolish = pins.hands?.polish ?? seedPolish(seed, "hands.polish", ctx.frame, fam);
  const nails = pins.hands?.nails ?? seedNails(seed, ctx.frame, handsPolish.kind !== "none");
  const tr = S(seed, "footwear.toePolish");
  const headwear = pins.headwear ?? seedHeadwear(seed, ctx.frame, fam, dye);
  const toePolish = pins.toePolish ?? (tr.f() < 0.75 ? "match" : seedPolish(seed, "footwear.toePolish.own", ctx.frame, fam));
  return {
    version: "keel.character.look@1",
    hair,
    eyes: pins.eyes ?? seedEyes(seed, sp.pigment),
    hands: { nails, polish: handsPolish },
    toePolish,
    eyewear: pins.eyewear !== undefined ? pins.eyewear : seedEyewear(seed, fam, headwear.kind === "cap"),
    makeup: pins.makeup ?? seedMakeup(seed, ctx.frame, fam),
    headwear,
    jewellery: pins.jewellery !== undefined ? pins.jewellery : seedJewellery(seed, { frame: ctx.frame }),
    necklace: pins.necklace !== undefined ? pins.necklace : seedNecklace(seed, ctx.frame),
  };
}

// ---------------------------------------------------------------- stages

const canon = (v: unknown): string => JSON.stringify(v, (_k, x) => (typeof x === "number" ? +x.toFixed(7) : x));
const h8 = (v: unknown): string => fnv1a32(canon(v)).toString(16).padStart(8, "0");

/**
 * The look's stage keys: each hashes only what its stage reads. material: every colour (uniforms only, no rebuild);
 * nails: the plate shape and length (rebuilds the nail plates); eyewear: the frame's geometry (rebuilds frame, lens,
 * temples); none of them touches the face, hands, hair groom or body stages.
 */
export function lookStages(look: CharacterLook): { material: string; nails: string; eyewear: string; headwear: string; jewellery: { ears: string; watch: string; material: string }; necklace: string } {
  const e = look.eyewear;
  return {
    material: h8([look.hair, look.eyes, look.hands.polish, look.toePolish, look.makeup, e ? [e.frame, e.metal ?? null, e.lens] : null, look.headwear?.colour ?? null]),
    // (a fitted hat's proportions re-key the stage; without one the key is the kind's alone, as it always was)
    headwear: h8(look.headwear?.fit ? [look.headwear.kind, look.headwear.fit] : look.headwear?.kind ?? null),
    jewellery: jewelleryStages(look.jewellery),
    // (the chain sim and its mesh; its metal colour rides here too: one small mesh, rebuilt with it)
    necklace: necklaceKey(look.necklace ?? null) + h8(look.necklace?.metal ?? null),
    nails: h8(look.hands.nails),
    eyewear: h8(e ? [e.shape, e.outline, e.rim, e.rimW, e.rimD, e.bridge, e.temple, e.wrap, e.dome, e.centre, e.sizeK, e.drop, e.hinge ?? null, e.legacy ?? null] : null),
  };
}


