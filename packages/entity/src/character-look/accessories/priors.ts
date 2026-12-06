// Priors for the accessory programs: who wears what, by presentation and style cluster (SYSTEM.md sections 10.1 and 12).
// Every rate here is UNVERIFIED (planning estimates, tunable) unless its basis says verified: no public survey was found
// for belts, beanies, headphones in public, bags or gloves by presentation (searched 2026-12-05). Cross-over is real: a
// style is never hard-gated to a presentation. Amber everywhere until a source replaces the estimate.
import type { Basis, Prior, Sex } from "../jewellery/priors.ts";
import type { Cluster } from "../jewellery/style.ts";
export type { Cluster, Sex, Prior, Basis };
export const U = <T,>(value: T, why: string): Prior<T> => ({ value, basis: { unverified: why } });
const NO = "no public survey found for this item by presentation or style cluster; planning estimate, tunable";

/** P(the item is worn at all), city night out, by presentation. Multiplied by the cluster factor below, then cross-over. */
export const P_WEAR = {
  belt: { f: U(0.4, NO + "; only drawn when the bottom has belt loops"), m: U(0.68, NO + "; only drawn when the bottom has belt loops") },
  beanie: { f: U(0.07, NO + "; cold-season street style, the film's weather is mild"), m: U(0.1, NO) },
  headphones: { f: U(0.13, NO + "; earbuds and headphones in public, young skew"), m: U(0.15, NO) },
  bag: { f: U(0.62, NO), m: U(0.3, NO) },
  glove: { f: U(0.05, NO + "; driving or cold; the film is a night drive"), m: U(0.04, NO) },
  hat: { f: U(0.04, NO), m: U(0.045, NO) },
} as const;
/** Multiplier per style cluster (cross-over: every cluster keeps a floor of 0.5 of the base rate before the 0.15 crossover mix). */
export const CLUSTER_FACTOR: Readonly<Record<string, Readonly<Record<Cluster, number>>>> = {
  belt: { none: 0.8, minimal: 1.0, traditional: 1.25, "alt-punk": 1.2, maximalist: 1.1 },
  beanie: { none: 0.8, minimal: 1.3, traditional: 0.6, "alt-punk": 1.8, maximalist: 0.9 },
  headphones: { none: 0.8, minimal: 1.3, traditional: 0.5, "alt-punk": 1.4, maximalist: 1.2 },
  bag: { none: 0.9, minimal: 1.1, traditional: 1.1, "alt-punk": 0.9, maximalist: 1.3 },
  glove: { none: 0.8, minimal: 1.2, traditional: 1.4, "alt-punk": 1.2, maximalist: 0.9 },
  hat: { none: 0.6, minimal: 1.0, traditional: 1.8, "alt-punk": 1.2, maximalist: 1.5 },
};
export const CLUSTER_FACTOR_BASIS: Basis = { unverified: "design device in the same spirit as jewellery's CLUSTER_PROFILE: not a surveyed taxonomy" };
export const CROSSOVER_AC = 0.15;
/** P(worn) for a presentation and cluster, with the cross-over mix toward the other presentation's rate. */
export function pWear(item: keyof typeof P_WEAR, frame: Sex, cluster: Cluster): number {
  const own = P_WEAR[item][frame].value, other = P_WEAR[item][frame === "f" ? "m" : "f"].value;
  return Math.min(0.95, (own * (1 - CROSSOVER_AC) + other * CROSSOVER_AC) * (CLUSTER_FACTOR[item]?.[cluster] ?? 1));
}
