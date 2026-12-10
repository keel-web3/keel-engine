// [tattoo] Population priors: who has tattoos, how many, where and in which styles. Every row carries its provenance,
// exactly one of verified / derived / unverified (the catalogue's prior schema). Defaults are the US adult population
// (the owner, 2026-12-05: real-world rates, Pew 2023 as-is); the recipe's `ink` multiplier (default 1) scales them.
import type { TattooStyle } from "./design.ts";
import type { RegionId } from "./regions.ts";

export type Prov = { readonly verified: string } | { readonly derived: string } | { readonly unverified: string };
export const PEW_2023 = "Pew Research Center, \"32% of Americans have a tattoo, including 22% who have more than one\" (short read, 2023-08-15; American Trends Panel, n = 8,480, fielded 2023-07-10..16), web page read 2026-12-05";

export type AgeBand = "18-29" | "30-49" | "50-64" | "65+";
export const ageBandOf = (years: number): AgeBand => (years < 30 ? "18-29" : years < 50 ? "30-49" : years < 65 ? "50-64" : "65+");

export interface PrevalenceRow { readonly sex: "f" | "m"; readonly age: AgeBand; readonly p: number; readonly prov: Prov }
/**
 * P(at least one tattoo | sex, age band), US adults. Verified: women 18-29 56 %, women 30-49 53 % (Pew). Derived: the
 * rest, from Pew's marginals (all 32 %, women 38 %, men 27 %; under 30 41 %, 30-49 46 %, 50-64 25 %, 65+ 13 %) with
 * US adult age shares 20 / 33 / 24 / 23 % (unverified census shares): women 50+ = (38 - .2 x 56 - .33 x 53) / .47 split
 * 25 : 13 between 50-64 and 65+; men = 2 x band - women (sexes ~ equal in each band). Check: men overall 26.8 %.
 */
export const PREVALENCE: readonly PrevalenceRow[] = [
  { sex: "f", age: "18-29", p: 0.56, prov: { verified: `${PEW_2023}: women ages 18 to 29, 56 %` } },
  { sex: "f", age: "30-49", p: 0.53, prov: { verified: `${PEW_2023}: women ages 30 to 49, 53 %` } },
  { sex: "f", age: "50-64", p: 0.259, prov: { derived: "women 38 % minus the verified younger bands, over US age shares 20/33/24/23 % (unverified), split 25:13 by Pew's 50-64 / 65+ marginals" } },
  { sex: "f", age: "65+", p: 0.135, prov: { derived: "as women 50-64" } },
  { sex: "m", age: "18-29", p: 0.26, prov: { derived: "2 x Pew under-30 41 % - women 56 % (equal sexes per band)" } },
  { sex: "m", age: "30-49", p: 0.39, prov: { derived: "2 x Pew 30-49 46 % - women 53 %" } },
  { sex: "m", age: "50-64", p: 0.241, prov: { derived: "2 x Pew 50-64 25 % - women 25.9 % (derived)" } },
  { sex: "m", age: "65+", p: 0.125, prov: { derived: "2 x Pew 65+ 13 % - women 13.5 % (derived)" } },
];
export const prevalence = (sex: "f" | "m", years: number): number => PREVALENCE.find((r) => r.sex === sex && r.age === ageBandOf(years))!.p;

/** P(more than one | at least one) = 22 / 32 (Pew); the tail past two is geometric (unverified). */
export const MULTI = { p: 22 / 32, prov: { derived: `${PEW_2023}: 22 % have more than one, of 32 % with any` } as Prov };
export const TAIL = { p: 0.42, max: 9, prov: { unverified: "geometric tail of counts past two (studio estimate; no count distribution in the Pew short read)" } as Prov };

/**
 * Where pieces go, per frame (relative weights). Unverified: the arm-first ordering rests on an Inkbox report quoted
 * by NewBeauty (arm 63 %, wrist 37 % of tattoos; no sample size), the rest are studio estimates of common placements.
 */
export const REGION_WEIGHTS: Readonly<Record<"f" | "m", Readonly<Partial<Record<RegionId, number>>>>> = {
  f: { "forearm-inner": 10, "forearm-outer": 7, wrist: 10, "forearm-sleeve": 2, "upper-arm-outer": 6, "upper-arm-inner": 2, shoulder: 7, "upper-sleeve": 1, "arm-band": 1, hand: 3, "neck-side": 2, nape: 3, "behind-ear": 4, collarbone: 5, chest: 2, sternum: 2, ribs: 7, "upper-back": 5, "shoulder-blade": 5, "lower-back": 3, thigh: 7, calf: 4, ankle: 9 },
  m: { "forearm-inner": 8, "forearm-outer": 14, wrist: 4, "forearm-sleeve": 6, "upper-arm-outer": 12, "upper-arm-inner": 2, shoulder: 9, "upper-sleeve": 4, "arm-band": 4, hand: 4, "neck-side": 4, nape: 2, "behind-ear": 1, collarbone: 1, chest: 9, sternum: 0, ribs: 4, "upper-back": 7, "shoulder-blade": 5, "lower-back": 1, thigh: 3, calf: 9, ankle: 3 },
};
export const REGION_PROV: Prov = { unverified: "Inkbox report quoted by NewBeauty (arm 63 %, wrist 37 % of tattoos; no sample size) for the arm-first order; other placements studio estimates" };

/** Style weights by age band (the decade a style peaked shows in who wears it), then the frame's lean. Unverified. */
export const STYLE_BY_AGE: Readonly<Record<AgeBand, Readonly<Record<TattooStyle, number>>>> = {
  "18-29": { fineline: 22, minimal: 16, floral: 14, script: 12, geometric: 9, blackwork: 9, traditional: 10, japanese: 4, tribal: 2 },
  "30-49": { traditional: 16, script: 13, floral: 12, fineline: 12, blackwork: 10, geometric: 8, minimal: 9, japanese: 8, tribal: 7 },
  "50-64": { traditional: 24, script: 16, tribal: 10, floral: 12, japanese: 8, minimal: 8, blackwork: 6, fineline: 8, geometric: 4 },
  "65+": { traditional: 30, script: 18, tribal: 6, floral: 12, japanese: 8, minimal: 8, blackwork: 4, fineline: 6, geometric: 2 },
};
export const STYLE_FRAME: Readonly<Record<"f" | "m", Readonly<Record<TattooStyle, number>>>> = {
  f: { fineline: 1.5, floral: 1.5, script: 1.3, minimal: 1.4, geometric: 0.9, traditional: 0.8, blackwork: 0.8, tribal: 0.4, japanese: 0.6 },
  m: { fineline: 0.6, floral: 0.6, script: 0.8, minimal: 0.6, geometric: 1.2, traditional: 1.3, blackwork: 1.2, tribal: 1.5, japanese: 1.4 },
};
export const STYLE_PROV: Prov = { unverified: "studio estimates of style by age and frame (no web-page source found; no PDF or dataset reads)" };

/**
 * How well a style suits a region (0 never .. 1 natural). A sleeve region takes only styles that build a sleeve; a tiny
 * region (wrist, behind the ear, ankle) takes small styles. The fit multiplies the age / frame weight.
 */
export const STYLE_REGION: Readonly<Record<TattooStyle, Readonly<Partial<Record<RegionId, number>>>>> = {
  traditional: { "forearm-outer": 1, "forearm-inner": 0.8, "upper-arm-outer": 1, shoulder: 0.8, chest: 1, calf: 1, thigh: 0.8, "upper-back": 0.5, "shoulder-blade": 0.7, hand: 0.4, ribs: 0.4, "neck-side": 0.5 },
  fineline: { "forearm-inner": 1, "forearm-outer": 0.7, wrist: 0.8, collarbone: 1, ribs: 1, "behind-ear": 0.6, ankle: 1, "upper-arm-inner": 0.8, "upper-arm-outer": 0.6, "shoulder-blade": 0.9, sternum: 0.8, thigh: 0.8, nape: 0.8, shoulder: 0.6, hand: 0.4, calf: 0.4 },
  script: { "forearm-inner": 1, collarbone: 1, ribs: 1, wrist: 0.6, "upper-back": 0.6, chest: 0.6, "forearm-outer": 0.5, "lower-back": 0.4, "upper-arm-inner": 0.5, "neck-side": 0.3, "behind-ear": 0.3, sternum: 0.3 },
  blackwork: { "forearm-outer": 1, "forearm-sleeve": 0.6, "upper-arm-outer": 0.8, "arm-band": 1, sternum: 1, "upper-back": 0.8, shoulder: 0.8, calf: 0.8, thigh: 0.8, hand: 0.6, "shoulder-blade": 0.7, chest: 0.6, "lower-back": 0.6 },
  tribal: { "arm-band": 1, "upper-sleeve": 0.8, shoulder: 1, "upper-back": 0.7, "lower-back": 0.8, calf: 0.8, "forearm-sleeve": 0.5, "forearm-outer": 0.4, chest: 0.6 },
  geometric: { "forearm-outer": 1, "forearm-inner": 0.8, "upper-arm-outer": 0.9, shoulder: 0.6, sternum: 0.8, "upper-back": 0.7, calf: 0.8, thigh: 0.7, hand: 0.4, "shoulder-blade": 0.7, wrist: 0.3 },
  floral: { "forearm-inner": 0.9, "forearm-outer": 0.9, shoulder: 1, "upper-arm-outer": 0.8, ribs: 0.9, thigh: 1, "shoulder-blade": 0.9, calf: 0.7, collarbone: 0.5, "forearm-sleeve": 0.5, "upper-sleeve": 0.4, "lower-back": 0.4, chest: 0.6 },
  japanese: { "forearm-sleeve": 1, "upper-sleeve": 1, "upper-back": 0.6, thigh: 0.5, chest: 0.4 },
  minimal: { wrist: 1, "behind-ear": 1, ankle: 1, hand: 0.6, collarbone: 0.6, nape: 0.9, "forearm-inner": 0.6, "upper-arm-inner": 0.5, "neck-side": 0.3, ribs: 0.4, sternum: 0.3 },
};

/** Ink age: from the age of the person, uniform over the adult years so far (the first piece no earlier than 16). */
export const AGE_PROV: Prov = { unverified: "uniform over the years since 16 (no age-at-first-tattoo distribution read)" };
