// keel.character@1 NECK fields: the neck's shape on top of its length. The length is the proportion record's
// (`@keel-engine/entity/proportion`, segment `neck`, acromion line to chin): the skeleton reads it, and these fields
// sculpt whatever length that gives. Every field is an offset from the saved character's own neck (0 = as built), so the
// saved Her and Him are the all-zero record; the body base (slim, athletic, average, curvy, heavy) sets each field's
// mean and a seed draws around it, choiceStream(seed, "neck.<field>").
//
// Ranges (anatomical grounding):
// - width / depth: neck breadth and depth as a fraction of the saved neck. ANSUR II neck circumference: women 33.0 +-
//   1.7 cm, men 38.7 +- 2.1 cm (CV 5-6 %); body build moves it further (BMI r ~ .7), so SD 5 % within a base and the
//   bases' means -6 % .. +12 %.
// - laryngeal: the thyroid cartilage's prominence (Adam's apple), metres proud of the throat's line. It stands 4-8 mm
//   proud in adult men, 0-2 mm in women (thyroid angle ~90 deg against ~120 deg): male mean 4 mm SD 1.5 mm, female
//   mean 0.6 mm SD 0.6 mm. (The saved necks carry none: their throats are the skirt's smooth line.)
// - scm: how visible the sternocleidomastoid is: a ridge from behind the ear to the sternal notch, 0 .. 3 mm. Shows on
//   lean and muscular necks, hidden under fat.
// - trapSlope: the trapezius' slope from the neck to the shoulder, as an offset of where it starts to flare (fraction of
//   the flare's height: + higher, steeper shoulders). Shoulder slope 20-30 deg from horizontal (ANSUR II), SD ~4 deg.
// - trapMass: the trapezius' bulk, a fraction of the saved flare (+ fuller, as in strength athletes; - a slight neck).
// - platysma: the platysmal bands (vertical cords either side of the throat) as an age cue, 0..1: rare before 40,
//   common after 55 (de Castro 1980 classification).
// - creases: the horizontal neck lines ("necklace lines"), 0..1: age and soft tissue; present in some young adults.
// - submental: fullness under the chin (submental fat), metres of extra depth, 0 .. 12 mm: rises with body fat and age.
import { publishedStream } from "../species.ts";
import type { Frame } from "./recipe.ts";

type Stream = ReturnType<typeof publishedStream>;

export type NeckField = "width" | "depth" | "laryngeal" | "scm" | "trapSlope" | "trapMass" | "platysma" | "creases" | "submental";
export const NECK_FIELDS: readonly NeckField[] = ["width", "depth", "laryngeal", "scm", "trapSlope", "trapMass", "platysma", "creases", "submental"];
export type BodyBase = "slim" | "athletic" | "average" | "curvy" | "heavy";
export const BODY_BASES: readonly BodyBase[] = ["slim", "athletic", "average", "curvy", "heavy"];

export interface NeckRange { readonly lo: number; readonly hi: number; readonly sd: number; readonly unit: string; readonly ends: readonly [string, string]; readonly what: string }
export const NECK_RANGES: Readonly<Record<NeckField, NeckRange>> = {
  width: { lo: -0.16, hi: 0.26, sd: 0.05, unit: "fraction", ends: ["slender neck", "thick neck"], what: "Neck breadth against the saved neck (ANSUR II neck circumference CV 5-6 %, plus build)." },
  depth: { lo: -0.14, hi: 0.26, sd: 0.05, unit: "fraction", ends: ["shallow neck front to back", "deep neck front to back"], what: "Neck depth, nape to throat, against the saved neck." },
  laryngeal: { lo: 0, hi: 0.009, sd: 0.0015, unit: "m", ends: ["smooth throat", "prominent Adam's apple"], what: "The thyroid cartilage's prominence proud of the throat (men 4-8 mm, women 0-2 mm)." },
  scm: { lo: 0, hi: 0.003, sd: 0.0008, unit: "m", ends: ["smooth sides", "defined neck muscles (sternocleidomastoid)"], what: "The sternocleidomastoid's ridge from behind the ear to the sternal notch." },
  trapSlope: { lo: -0.5, hi: 0.5, sd: 0.18, unit: "fraction", ends: ["sloping shoulders", "square shoulder line"], what: "Where the trapezius starts to flare out of the neck (shoulder slope 20-30 deg, SD ~4 deg)." },
  trapMass: { lo: -0.6, hi: 0.9, sd: 0.25, unit: "fraction", ends: ["slight trapezius", "heavy trapezius"], what: "The trapezius' bulk where the neck meets the shoulders." },
  platysma: { lo: 0, hi: 1, sd: 0.2, unit: "0..1", ends: ["no bands", "visible platysmal bands"], what: "Vertical cords either side of the throat: an age cue (rare before 40, common after 55)." },
  creases: { lo: 0, hi: 1, sd: 0.2, unit: "0..1", ends: ["smooth neck", "horizontal neck lines"], what: "Horizontal 'necklace' lines: age and soft tissue." },
  submental: { lo: 0, hi: 0.012, sd: 0.0025, unit: "m", ends: ["clean jaw-to-neck angle", "full under the chin"], what: "Submental fullness: extra depth under the chin (body fat and age)." },
};

/** Per body base, each field's mean (the seed draws round it); frame-specific where anatomy differs. */
export const BASE_MEANS: Readonly<Record<BodyBase, Partial<Record<NeckField, number>>>> = {
  // (spread so a body type reads at a glance: slim to heavy is ~30 % of neck breadth, the ANSUR II 5th to 95th
  // percentile of neck circumference across BMI classes)
  slim: { width: -0.1, depth: -0.08, scm: 0.0016, trapMass: -0.4, trapSlope: -0.2 },
  athletic: { width: 0.11, depth: 0.07, scm: 0.0022, trapMass: 0.6, trapSlope: 0.2 },
  average: {},
  curvy: { width: 0.04, depth: 0.06, submental: 0.004, trapMass: 0.05 },
  heavy: { width: 0.17, depth: 0.18, scm: 0, trapMass: 0.3, submental: 0.009, creases: 0.3 },
};
export const BASE_W: readonly (readonly [BodyBase, number])[] = [["slim", 2], ["athletic", 2], ["average", 3], ["curvy", 1.5], ["heavy", 1.5]];

export interface CharacterNeck { readonly version: "keel.character.neck@1"; readonly base: BodyBase | null; readonly var: Readonly<Record<NeckField, number>> }
export const ZERO_NECK: Readonly<Record<NeckField, number>> = Object.fromEntries(NECK_FIELDS.map((f) => [f, 0])) as unknown as Record<NeckField, number>;
export const HER_NECK: CharacterNeck = { version: "keel.character.neck@1", base: null, var: ZERO_NECK };
export const HIM_NECK: CharacterNeck = { version: "keel.character.neck@1", base: null, var: ZERO_NECK };
export type NeckPins = { readonly base?: BodyBase; readonly var?: Partial<Record<NeckField, number>> };

const zOf = (r: Stream): number => (r.f() + r.f() + r.f() + r.f() - 2) * 1.7320508075688772;
const clampN = (f: NeckField, v: number) => Math.min(NECK_RANGES[f].hi, Math.max(NECK_RANGES[f].lo, v));

/** A seed's neck: its body base (or the pinned one), each field drawn round the base's mean; age raises the platysma,
 *  creases and submental fullness; the laryngeal spread is the frame's. */
export function neckOf(seed: unknown, opts: { frame: Frame; age?: number; base?: BodyBase }, pins: NeckPins = {}): CharacterNeck {
  const base = pins.base ?? opts.base ?? publishedStream(seed, "neck.base").weighted(BASE_W);
  const age = opts.age ?? 30, ageK = Math.min(1, Math.max(0, (age - 38) / 30));
  const M = BASE_MEANS[base], v: Partial<Record<NeckField, number>> = {};
  for (const f of NECK_FIELDS) {
    const R = NECK_RANGES[f], z = zOf(publishedStream(seed, `neck.${f}`));
    let m = M[f] ?? 0, sd = R.sd;
    if (f === "laryngeal") { m += opts.frame === "m" ? 0.004 : 0.0006; sd = opts.frame === "m" ? 0.0015 : 0.0006; }
    if (f === "platysma") m += 0.75 * ageK * ageK;
    if (f === "creases") m += 0.5 * ageK;
    if (f === "submental") m += 0.003 * ageK;
    // (the one-sided fields: a half-normal round the mean, so most necks sit near their base's value)
    const oneSided = f === "scm" || f === "platysma" || f === "creases" || f === "submental";
    v[f] = clampN(f, oneSided ? Math.max(0, m + sd * (Math.abs(z) - 0.8)) : m + sd * z);
  }
  for (const [f, x] of Object.entries(pins.var ?? {}) as [NeckField, number][]) v[f] = clampN(f, x);
  return { version: "keel.character.neck@1", base, var: v as Record<NeckField, number> };
}

/** The neck's stage key: a change re-runs the head stage's neck (the driver's neck warp and skirt) only. */
export function neckStage(n: CharacterNeck): string {
  return "neck:" + NECK_FIELDS.map((f) => +n.var[f].toPrecision(4)).join(",");
}
