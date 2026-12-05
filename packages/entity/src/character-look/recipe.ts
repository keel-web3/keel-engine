// The LOOK fields of a keel.character@1 recipe: hair colour (pigment + dye), eyes (iris + contacts), hands (nail shape
// and polish), the toes' polish (footwear's field, the shared PolishSpec), eyewear, and make-up basics.
// Every field is an explicit value (a commission, a saved character) or seeded: drawn from its own stream,
// choiceStream(seed, "<section>.<field>"), so pinning one field never moves another.
// Stage keys hash only the fields each stage reads: a colour never rebuilds a nail or a frame.
import { fnv1a32 } from "@keel-engine/core";
import type { Stream, Weighted } from "@keel-engine/core";
import { choiceStream } from "../species.ts";
import { DYE_COLOURS, NATURAL_SHADES, NEON_DYES, colourOfMelanin, type DyeColour, type HairDye, type HairPigment, type Melanin, type NaturalShade, type Placement, type RGB } from "./pigment.ts";
import { CONTACT_COLOURS, EYE_COLOURS, type ContactLens, type EyeColour, type IrisPigments, type IrisSpec } from "./iris.ts";
import { BARE, POLISH_COLOURS, polish, type PolishColour, type PolishKind, type PolishSpec } from "./polish.ts";
import { HER_NAILS, HIM_NAILS, NAIL_LENGTHS, SHAPE_MIN_LENGTH, type NailShape, type NailSpec } from "./nails.ts";
import { EYEWEAR_SHAPES, FRAME_FINISHES, HER_AVIATOR, HIM_ROUND, LENSES, eyewear, type EyewearShape, type EyewearSpec, type FrameFinish, type LensName } from "./eyewear.ts";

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
  /** liner 0 .. 1, lid shadow 0 .. 1 */
  readonly liner: number;
  readonly shadow: number;
}

export interface CharacterLook {
  readonly version: "keel.character.look@1";
  readonly hair: HairLook;
  readonly eyes: EyesLook;
  readonly hands: { readonly nails: NailSpec; readonly polish: PolishSpec };
  /** footwear.toePolish: "match" the hands, or its own PolishSpec (the footwear engineer reads it) */
  readonly toePolish: "match" | PolishSpec;
  readonly eyewear: EyewearSpec | null;
  readonly makeup: MakeupLook;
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
};

// ---------------------------------------------------------------- seeded draws

const W = <T,>(e: readonly (readonly [T, number])[]): Weighted<T> => e;
/** A stream per field: choiceStream(seed, "<section>.<field>"). */
const S = (seed: unknown, field: string): Stream => choiceStream(seed, field);
const famK = (fam: Family | undefined, k: Partial<Record<Family, number>>): number => (fam ? k[fam] ?? 1 : 1);
const jitterM = (m: Melanin, r: Stream, k: number): Melanin => ({ eu: m.eu * (1 + (r.f() - 0.5) * 2 * k), pheo: m.pheo * (1 + (r.f() - 0.5) * 2 * k) });

/** Natural shades and how common they are across the collection: every shade family well represented (the owner:
 *  "variances galore"; a neon city's cast, not a census), dark shades still the largest group. */
export const SHADE_WEIGHTS: Weighted<NaturalShade> = W([
  ["blue-black", 4], ["black", 8], ["soft-black", 7], ["darkest-brown", 7], ["dark-brown", 9], ["medium-brown", 8], ["chestnut", 6],
  ["light-brown", 6], ["dark-blonde", 5], ["ash-blonde", 4], ["golden-blonde", 4], ["blonde", 4], ["light-blonde", 3], ["platinum", 2],
  ["strawberry-blonde", 3], ["ginger", 3], ["copper", 3], ["auburn", 4], ["mahogany", 3],
]);

function seedPigment(seed: unknown): { pigment: HairPigment; shade: NaturalShade } {
  const r = S(seed, "hair.shade");
  const shade = r.weighted(SHADE_WEIGHTS);
  const melanin = jitterM(NATURAL_SHADES[shade], r, 0.15);
  const g = S(seed, "hair.grey"), gr = g.f();
  const grey = gr < 0.78 ? 0 : gr < 0.95 ? 0.04 + g.f() * 0.3 : 0.55 + g.f() * 0.45;
  const sun = S(seed, "hair.sun").f() * (melanin.eu < 0.5 ? 0.55 : 0.25);
  const jitter = 0.12 + S(seed, "hair.jitter").f() * 0.18;
  return { pigment: { melanin, grey, sun, jitter }, shade };
}

const PLACEMENT_W: Weighted<Placement> = W([["full", 30], ["balayage", 15], ["highlights", 12], ["ombre", 10], ["streaks", 8], ["money-pieces", 8], ["tips", 5], ["two-tone", 5], ["peekaboo", 7]]);
const UNNATURAL_W: Weighted<DyeColour> = W([["pink", 8], ["pastel-pink", 7], ["magenta", 4], ["red", 5], ["cherry-red", 5], ["orange", 2], ["yellow", 1], ["blue", 6], ["electric-blue", 4], ["pastel-blue", 5], ["teal", 4],
  ["green", 3], ["neon-green", 2], ["mint", 3], ["purple", 5], ["lavender", 5], ["violet", 4], ["silver", 6], ["white-platinum", 4], ["neon-pink", 3], ["neon-orange", 1]]);

function seedDye(seed: unknown, pigment: HairPigment, fam: Family | undefined): HairDye | null {
  const r = S(seed, "hair.dye");
  const p = 0.32 * famK(fam, { SYNTH: 1.6, GLAM: 1.5, STREET: 1.4, TECH: 1.1, NIGHT: 0.8, TAILOR: 0.55, WORK: 0.5 });
  if (r.f() >= p) return null;
  const unnatural = r.f() < 0.55 * famK(fam, { SYNTH: 1.4, STREET: 1.3, GLAM: 1.2, TAILOR: 0.4, WORK: 0.4, NIGHT: 0.7 });
  const placement = r.weighted(PLACEMENT_W);
  let colour: RGB, lift: number, glow = 0, fade: number;
  if (unnatural) {
    const name = r.weighted(UNNATURAL_W);
    colour = DYE_COLOURS[name];
    lift = 0.82 + r.f() * 0.18;
    glow = NEON_DYES.includes(name) ? 0.5 + r.f() * 0.5 : 0;
    fade = r.f() * 0.55;
  } else {
    // a natural shade: lighter (needs lift) or darker / warmer than the person's own
    const target = r.weighted(SHADE_WEIGHTS);
    colour = colourOfMelanin(NATURAL_SHADES[target]);
    const lighter = NATURAL_SHADES[target].eu < pigment.melanin.eu;
    lift = lighter ? Math.min(0.97, 1 - NATURAL_SHADES[target].eu / Math.max(1e-3, pigment.melanin.eu) * 0.9) : 0.15 * r.f();
    fade = r.f() * 0.25;
  }
  const params: [number, number, number, number] = [0.3 + r.f() * 0.5, r.f(), placement === "streaks" ? 6 + Math.floor(r.f() * 8) : placement === "two-tone" ? r.f() : 0.35 + r.f() * 0.35, r.f()];
  const regrowth = r.f() < 0.15 ? 0.008 + r.f() * 0.035 : 0;
  const two = placement === "two-tone" && r.f() < 0.6 ? DYE_COLOURS[r.weighted(UNNATURAL_W)] : undefined;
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

function seedEyewear(seed: unknown, fam: Family | undefined): EyewearSpec | null {
  const r = S(seed, "accessories.eyewear");
  if (r.f() >= 0.35 * famK(fam, { TAILOR: 1.25, NIGHT: 1.2, SYNTH: 1.15, WORK: 0.85 })) return null;
  const sun = r.f() < 0.6;
  const shape = r.weighted(SHAPE_W(fam, sun));
  const metalShape = shape === "aviator" || shape === "rimless";
  const frames = (Object.keys(FRAME_FINISHES) as FrameFinish[]).filter((f) => f !== "rose-pink" && (metalShape ? FRAME_FINISHES[f].kind !== "acetate" : shape === "browline" || shape === "sport-wrap" || shape === "visor" ? true : FRAME_FINISHES[f].kind === "acetate" || r.f() < 0.25));
  const frame = r.pick(frames);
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
  return { lip: r.f() < 0.75 ? r.pick(lips) : null, lipGloss: 0.6 + r.f() * 2.6, liner: r.f() < 0.6 ? 0.4 + r.f() * 0.6 : 0, shadow: r.f() * 0.8 };
}

/** Facial / brow / hairline colours from the natural pigment (brows a touch darker, beards redder, the hairline the root). */
export function hairDerived(p: HairPigment): Pick<HairLook, "brows" | "hairline" | "facial"> {
  const m = p.melanin;
  const brows = colourOfMelanin({ eu: m.eu * 1.35 + 0.05, pheo: m.pheo * 1.1 });
  const hairline = colourOfMelanin(m);
  return { brows, hairline, facial: { mode: "pigment", pigment: { ...p, melanin: { eu: m.eu * 0.95, pheo: m.pheo * 1.5 + 0.04 }, sun: 0 }, dyed: false } };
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
}

/** A seed's look (deterministic), with pins on top. */
export function lookOf(seed: unknown, ctx: LookContext, pins: LookPins = {}): CharacterLook {
  const fam = ctx.family;
  const sp = seedPigment(seed);
  const colour: HairColour = { mode: "pigment", pigment: sp.pigment, shade: sp.shade };
  const dye = seedDye(seed, sp.pigment, fam);
  const hair: HairLook = { colour, dye, ...hairDerived(sp.pigment), ...pins.hair };
  const handsPolish = pins.hands?.polish ?? seedPolish(seed, "hands.polish", ctx.frame, fam);
  const nails = pins.hands?.nails ?? seedNails(seed, ctx.frame, handsPolish.kind !== "none");
  const tr = S(seed, "footwear.toePolish");
  const toePolish = pins.toePolish ?? (tr.f() < 0.75 ? "match" : seedPolish(seed, "footwear.toePolish.own", ctx.frame, fam));
  return {
    version: "keel.character.look@1",
    hair,
    eyes: pins.eyes ?? seedEyes(seed, sp.pigment),
    hands: { nails, polish: handsPolish },
    toePolish,
    eyewear: pins.eyewear !== undefined ? pins.eyewear : seedEyewear(seed, fam),
    makeup: pins.makeup ?? seedMakeup(seed, ctx.frame, fam),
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
export function lookStages(look: CharacterLook): { material: string; nails: string; eyewear: string } {
  const e = look.eyewear;
  return {
    material: h8([look.hair, look.eyes, look.hands.polish, look.toePolish, look.makeup, e ? [e.frame, e.metal ?? null, e.lens] : null]),
    nails: h8(look.hands.nails),
    eyewear: h8(e ? [e.shape, e.outline, e.rim, e.rimW, e.rimD, e.bridge, e.temple, e.wrap, e.dome, e.centre, e.sizeK, e.drop, e.hinge ?? null, e.legacy ?? null] : null),
  };
}


