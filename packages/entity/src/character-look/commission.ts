// The portrait commission's vocabulary: named, explicit look fields a commission agent maps a photo onto
// (BIBLE §3-6, PIPELINE stage 4). Every name resolves to the same parameters the seeded looks use; a measured colour
// (linear RGB from the photo) is accepted wherever a name is, and fitted to the model (melaninOfColour).
import { DYE_COLOURS, NATURAL_SHADES, PLACEMENT_ID, colourOfMelanin, melaninOfColour, type DyeColour, type HairDye, type HairPigment, type NaturalShade, type Placement, type RGB } from "./pigment.ts";
import { CONTACT_COLOURS, EYE_COLOURS, type ContactLens, type EyeColour, type IrisSpec } from "./iris.ts";
import { POLISH_COLOURS, polish, type PolishColour, type PolishKind, type PolishSpec } from "./polish.ts";
import { NAIL_LENGTHS, type NailLength, type NailShape } from "./nails.ts";
import { eyewear, type EyewearShape, type FrameFinish, type LensName } from "./eyewear.ts";
import { hairDerived, type BeardRelation, type HeadwearKind, type LookPins, type MakeupLook } from "./recipe.ts";

export interface CommissionLook {
  hair?: {
    /** a named natural shade, or the measured linear colour of the lengths */
    shade?: NaturalShade | RGB;
    grey?: number; sun?: number;
    dye?: { colour: DyeColour | NaturalShade | RGB; placement: Placement; amount?: number; softness?: number; value?: number; lift?: number; fade?: number; regrowth?: number; colour2?: DyeColour | RGB };
    brows?: RGB;
    /** the beard against the hair: "match" (default), "darker", "grey-salted", or "dyed" (takes the hair's dye colour) */
    beard?: BeardRelation;
  };
  eyes?: { colour: EyeColour | { outer: EyeColour; inner: EyeColour }; limbal?: number; otherEye?: EyeColour; contacts?: { colour: keyof typeof CONTACT_COLOURS | RGB; pattern?: ContactLens["pattern"]; opacity?: number } };
  nails?: { shape: NailShape; length: NailLength | number; polish?: { kind: PolishKind; colour?: PolishColour | RGB; matte?: boolean; chip?: number; tip?: PolishColour | RGB }; toes?: "match" | { kind: PolishKind; colour?: PolishColour | RGB } };
  eyewear?: null | { shape: EyewearShape; frame: FrameFinish; lens: LensName; size?: number };
  makeup?: Partial<MakeupLook>;
  /** headwear over the character's own hair: "none" shows the hair (and any dye) */
  headwear?: HeadwearKind | { kind: HeadwearKind; colour: RGB };
}

const rgbOf = <K extends string>(v: K | RGB, table: Record<string, RGB>): RGB => (typeof v === "string" ? table[v]! : v);

/** A commission's named fields -> LookPins over lookOf (every field the commission sets is explicit; the rest seeded). */
export function commissionPins(c: CommissionLook): LookPins {
  const pins: { -readonly [K in keyof LookPins]: LookPins[K] } = {};
  if (c.hair) {
    const m = c.hair.shade === undefined ? undefined : typeof c.hair.shade === "string" ? NATURAL_SHADES[c.hair.shade] : melaninOfColour(c.hair.shade);
    const pigment = m ? { melanin: m, grey: c.hair.grey ?? 0, sun: c.hair.sun ?? 0.15, jitter: 0.2 } : undefined;
    let dye: HairDye | null | undefined;
    if (c.hair.dye) {
      const d = c.hair.dye;
      const colour = typeof d.colour === "string" ? (d.colour in DYE_COLOURS ? DYE_COLOURS[d.colour as DyeColour] : colourOfMelanin(NATURAL_SHADES[d.colour as NaturalShade])) : d.colour;
      const two = d.colour2 === undefined ? undefined : typeof d.colour2 === "string" ? DYE_COLOURS[d.colour2] : d.colour2;
      dye = { colour, lift: d.lift ?? 0.92, deposit: 1, fade: d.fade ?? 0.1, glow: 0, placement: d.placement, params: [d.amount ?? 0.5, d.softness ?? 0.5, d.value ?? (d.placement === "streaks" ? 8 : 0.5), 0.37], regrowth: d.regrowth ?? 0, ...(two ? { colour2: two } : {}) };
      void PLACEMENT_ID;
    }
    pins.hair = {
      ...(pigment ? { colour: { mode: "pigment" as const, pigment } } : {}),
      ...(dye !== undefined ? { dye } : {}),
      // brows, the painted hairline and the beard / body hair follow the natural shade (a dye never reaches them)
      ...(pigment ? hairDerived(pigment) : {}),
      ...(c.hair.brows ? { brows: c.hair.brows } : {}),
    };
    const rel = c.hair.beard;
    if (rel && rel !== "match") {
      const f = pigment ? (hairDerived(pigment).facial as { mode: "pigment"; pigment: HairPigment; dyed: boolean }) : null;
      if (f) {
        const m = f.pigment.melanin;
        const fp: HairPigment = rel === "darker" ? { ...f.pigment, melanin: { eu: m.eu * 1.6 + 0.35, pheo: m.pheo * 1.15 } } : rel === "grey-salted" ? { ...f.pigment, grey: Math.min(0.85, f.pigment.grey + 0.45) } : f.pigment;
        pins.hair = { ...pins.hair, facial: { mode: "pigment", pigment: fp, dyed: rel === "dyed" } };
      }
    }
  }
  if (c.eyes) {
    const e = c.eyes.colour;
    const o = typeof e === "string" ? EYE_COLOURS[e] : { outer: EYE_COLOURS[e.outer].outer, inner: EYE_COLOURS[e.inner].inner };
    const other = c.eyes.otherEye ? EYE_COLOURS[c.eyes.otherEye] : undefined;
    const iris: IrisSpec = { outer: o.outer, inner: o.inner, collarette: 0.42, limbal: c.eyes.limbal ?? 0.65, crypts: 0.35, fibres: 0.65, pupil: 1, ...(other ? { otherEye: { outer: other.outer, inner: other.inner } } : {}) };
    const ct = c.eyes.contacts;
    pins.eyes = { mode: "iris", iris, name: typeof e === "string" ? e : `${e.outer}/${e.inner}`, contacts: ct ? { colour: rgbOf(ct.colour, CONTACT_COLOURS), pattern: ct.pattern ?? "starburst", opacity: ct.opacity ?? 0.85, ring: 0.5 } : null };
  }
  if (c.nails) {
    const n = c.nails;
    const length = typeof n.length === "number" ? n.length : NAIL_LENGTHS[n.length];
    const pol = (p: { kind: PolishKind; colour?: PolishColour | RGB; matte?: boolean; chip?: number; tip?: PolishColour | RGB }): PolishSpec => polish(p.kind, p.colour ? rgbOf(p.colour, POLISH_COLOURS) : POLISH_COLOURS["bare-bed"], { ...(p.matte ? { gloss: 0.12 } : {}), ...(p.chip ? { chip: p.chip } : {}), ...(p.tip ? { tip: rgbOf(p.tip, POLISH_COLOURS) } : {}) });
    pins.hands = { nails: { shape: n.shape, length, thumb: length * 0.78 }, ...(n.polish ? { polish: pol(n.polish) } : {}) };
    if (n.toes) pins.toePolish = n.toes === "match" ? "match" : pol(n.toes);
  }
  if (c.eyewear !== undefined) pins.eyewear = c.eyewear === null ? null : eyewear(c.eyewear.shape, c.eyewear.frame, c.eyewear.lens, c.eyewear.size ? { sizeK: c.eyewear.size } : {});
  if (c.headwear !== undefined) pins.headwear = typeof c.headwear === "string" ? { kind: c.headwear, colour: [0.028, 0.028, 0.031] } : c.headwear;
  if (c.makeup) pins.makeup = { lip: null, lipGloss: 0.6, liner: 0, shadow: 0, ...c.makeup };
  return pins;
}
