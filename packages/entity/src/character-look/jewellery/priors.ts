// Population priors for jewellery: who wears what and how much, by sex and age band, so a seed is believable rather than
// uniform (SYSTEM.md section 10). Every number carries its basis: "verified" (read on a page or abstract this session),
// "derived" (arithmetic on verified numbers, stated) or "unverified" (a planning estimate, tunable; nothing sourced for it).
// Sources were read as web pages and abstracts only (no PDF or dataset downloads). Some pages were snippet-only (the page
// itself would not open); those are marked.
import type { Stream } from "@keel-engine/core";

export type Sex = "f" | "m";
export const AGE_BANDS = ["18-29", "30-44", "45-59", "60+"] as const;
export type AgeBand = (typeof AGE_BANDS)[number];
export const ageBandOf = (age: number): AgeBand => (age < 30 ? "18-29" : age < 45 ? "30-44" : age < 60 ? "45-59" : "60+");
/** Adults' age structure for a seeded age when the recipe carries none (unverified: broad US adult shares). */
export const AGE_BAND_WEIGHTS: Readonly<Record<AgeBand, number>> = { "18-29": 0.21, "30-44": 0.27, "45-59": 0.26, "60+": 0.26 };
export function seedAge(r: Stream): number {
  const u = r.f();
  let acc = 0;
  for (const b of AGE_BANDS) { acc += AGE_BAND_WEIGHTS[b]; if (u < acc) { const [lo, hi] = b === "60+" ? [60, 82] : (b.split("-").map(Number) as [number, number]); return Math.round(lo + (hi - lo) * r.f()); } }
  return 40;
}

export type Basis = { readonly verified: string } | { readonly derived: string } | { readonly unverified: string };
export interface Prior<T> { readonly value: T; readonly basis: Basis }
const U = <T,>(value: T, why: string): Prior<T> => ({ value, basis: { unverified: why } });
const D = <T,>(value: T, how: string): Prior<T> => ({ value, basis: { derived: how } });
const V = <T,>(value: T, where: string): Prior<T> => ({ value, basis: { verified: where } });

type ByAgeSex = Readonly<Record<Sex, Readonly<Record<AgeBand, number>>>>;
const table = (f: readonly [number, number, number, number], m: readonly [number, number, number, number]): ByAgeSex => ({
  f: { "18-29": f[0], "30-44": f[1], "45-59": f[2], "60+": f[3] }, m: { "18-29": m[0], "30-44": m[1], "45-59": m[2], "60+": m[3] },
});

/** Sources (read this session, pages and abstracts only). */
export const SOURCES = {
  eu: "PMC6001707: ever-pierced 81.5% of women vs 14.9% of men, adults 18-74, five European countries (snippet-only; definition unclear, probably any piercing incl. lobes)",
  bmj: "BMJ 2008 England piercing survey, n=10503, via sciencedaily.com/releases/2008/06/080613103406.htm: non-lobe piercing 14.6% women vs 5.1% men; 46.2% of women 16-24; sites: navel 33, nose 19, ear (non-lobe) 13, tongue 9, nipple 9, eyebrow 8, lip 4 percent",
  france: "Dermatology 2018 French survey, pubmed.ncbi.nlm.nih.gov/30404090: external ear 42% of piercings, prevalence peak 25.8% at 25-34 (snippet-only)",
  laumann: "Laumann & Derick 2006 JAAD via dermatologytimes.com: non-lobe piercing by birth cohort 2% (1953-63), 13% (1964-74), 32% (1975-86)",
  germany: "Leipzig 2016 survey idw-online.de/en/news681547: about one third of women 14-34 pierced; men 14-34 at 14.4%",
  pew26: "Pew Feb 2026 pewresearch.org smartwatch ownership: 37% of US adults; 18-29 44%, 30-49 44%, 50-64 35%, 65+ 24%",
  pew19: "Pew June 2019: 21% regularly wear a smartwatch or fitness tracker; women 25%, men 18%",
  npd: "NPD/CivicScience 2017 via jckonline.com (trade): 32% of US consumers wear a watch every day",
  yougovRing: "YouGov UK April 2011: wedding ring worn by 91% of married women, 63% of married men",
  yougovMen: "YouGov UK May 2025 men: 17% bought jewellery for themselves in 12 months; of those necklaces/chains 33%, watches 32%, bracelets 24%, fashion rings 22%, earrings 21%",
  metal: "MVI Marketing via rapaport.com (trade, snippet-only): women 25-40 self-purchase metal: white gold 35, silver 17, platinum 15, rose and yellow gold about 10 each",
} as const;

// ---------------------------------------------------------------- ears

/** P(at least one pierced earlobe). Women: a clear majority and falling with age cohort slightly; men: the EU 14.9% ever-pierced, higher when young. */
export const P_LOBE_PIERCED: Readonly<Record<Sex, Readonly<Record<AgeBand, Prior<number>>>>> = {
  f: { "18-29": U(0.86, `anchored on ${SOURCES.eu}`), "30-44": U(0.84, `anchored on ${SOURCES.eu}`), "45-59": U(0.78, `anchored on ${SOURCES.eu}`), "60+": U(0.68, `anchored on ${SOURCES.eu}`) },
  m: { "18-29": U(0.2, `anchored on ${SOURCES.eu} (14.9% men) and ${SOURCES.germany}`), "30-44": U(0.16, `anchored on ${SOURCES.eu}`), "45-59": U(0.12, `anchored on ${SOURCES.eu}`), "60+": U(0.07, `anchored on ${SOURCES.eu}`) },
};
/** Lobe holes per ear given pierced: [1, 2, 3, 4]. No source for the split. */
export const LOBE_HOLES: Readonly<Record<Sex, Readonly<Record<AgeBand, Prior<readonly [number, number, number]>>>>> = {
  f: { "18-29": U([0.42, 0.38, 0.2], "no source: planning split of 1/2/3 holes"), "30-44": U([0.5, 0.35, 0.15], "no source"), "45-59": U([0.64, 0.28, 0.08], "no source"), "60+": U([0.78, 0.18, 0.04], "no source") },
  m: { "18-29": U([0.8, 0.17, 0.03], "no source"), "30-44": U([0.85, 0.13, 0.02], "no source"), "45-59": U([0.9, 0.09, 0.01], "no source"), "60+": U([0.94, 0.06, 0], "no source") },
};
/** P(cartilage piercing(s): helix, tragus, conch ...) given a pierced lobe. Anchored on the ear's 42% share of French piercings and the 25-34 peak. */
export const P_CARTILAGE: ByAgeSex = table([0.34, 0.22, 0.08, 0.03], [0.14, 0.08, 0.03, 0.01]);
export const P_CARTILAGE_BASIS: Basis = { unverified: `anchored on ${SOURCES.france} and ${SOURCES.bmj}` };
/** Share of earring kinds worn on the lobe (by wearer's frame): studs dominate for men, women split. Unverified (no source found). */
export const EAR_KIND_W = {
  f: U([["stud", 0.4], ["hoop", 0.22], ["huggie", 0.12], ["drop", 0.18], ["climber", 0.08]] as const, "no source found for studs vs hoops; planning split"),
  m: U([["stud", 0.7], ["hoop", 0.14], ["huggie", 0.1], ["drop", 0.05], ["climber", 0.01]] as const, "no source found; planning split"),
} as const;
/** Matched pair on both ears (same item), else two different pieces: unverified. */
export const P_MATCHED_PAIR = U(0.86, "no source; most people wear a pair");

// ---------------------------------------------------------------- face piercings

/** P(nose / eyebrow / lip stud or ring). Derived: non-lobe prevalence x site share / ~1.4 piercings per pierced person. */
export const P_NOSE = table([0.07, 0.04, 0.015, 0.005], [0.012, 0.008, 0.003, 0.001]);
export const P_BROW = table([0.03, 0.015, 0.005, 0.001], [0.012, 0.006, 0.002, 0.0005]);
export const P_FACE_BASIS: Basis = { derived: `BMJ England non-lobe prevalence (14.6% women, 5.1% men; 46.2% of women 16-24) x site shares (nose 19%, eyebrow 8%) / about 1.4 piercings per pierced person (1.4 is unverified); age shape from ${SOURCES.laumann}` };

// ---------------------------------------------------------------- watches

export const P_WATCH: ByAgeSex = table([0.34, 0.42, 0.5, 0.52], [0.36, 0.46, 0.54, 0.58]);
export const P_WATCH_BASIS: Basis = { unverified: `bounded by ${SOURCES.npd} (32% every day) and ${SOURCES.pew26}; age and sex shape is a planning estimate` };
/** Smart (not analogue) among wearers. Derived from Pew 2026 ownership by age (44/44/35/24%), as the share of wearers who wear it; unverified scaling. */
export const P_SMART: Readonly<Record<AgeBand, Prior<number>>> = {
  "18-29": D(0.62, `Pew 2026 ownership 44% against ${SOURCES.npd} analogue 32%: 44/(44+32*0.6)`), "30-44": D(0.58, "as above, 44% ownership"),
  "45-59": D(0.44, "as above, 35% ownership"), "60+": D(0.3, "as above, 24% ownership"),
};
/** Worn on the left wrist (about nine in ten wearers are right-handed and wear it on the non-dominant wrist). Unverified. */
export const P_WATCH_LEFT = U(0.86, "no source read; handedness share of about 90% right-handed is general knowledge");
/** Watch size: wearers' sex shifts the case diameter (mm). Unverified retail norms. */
export const WATCH_CASE_MM: Readonly<Record<Sex, readonly [number, number]>> = { f: [26, 38], m: [36, 46] };

// ---------------------------------------------------------------- rings and bracelets

export const P_MARRIED: Readonly<Record<AgeBand, Prior<number>>> = {
  "18-29": U(0.18, "no source read; US adult marital shares"), "30-44": U(0.58, "no source read"), "45-59": U(0.64, "no source read"), "60+": U(0.6, "no source read"),
};
export const P_WEDDING_RING_GIVEN_MARRIED: Readonly<Record<Sex, Prior<number>>> = { f: V(0.91, SOURCES.yougovRing), m: V(0.63, SOURCES.yougovRing) };
export const P_OTHER_RING: ByAgeSex = table([0.4, 0.38, 0.34, 0.3], [0.14, 0.16, 0.14, 0.1]);
export const P_BRACELET: ByAgeSex = table([0.32, 0.28, 0.24, 0.2], [0.12, 0.12, 0.1, 0.07]);
export const P_RING_BRACELET_BASIS: Basis = { unverified: `anchored on ${SOURCES.yougovMen} (bracelets 24% and fashion rings 22% of men's self-purchases) and trade pages; no population wearing rate found` };

/** Metal mix by frame: women's white metals lead in self-purchase, men's gold then silver. Trade sources: unverified. */
export const METAL_W = {
  f: U([["gold", 0.3], ["white-gold", 0.22], ["silver", 0.24], ["rose-gold", 0.12], ["platinum", 0.08], ["titanium", 0.02], ["steel", 0.02]] as const, SOURCES.metal),
  m: U([["gold", 0.3], ["silver", 0.3], ["steel", 0.14], ["white-gold", 0.1], ["platinum", 0.05], ["titanium", 0.06], ["gunmetal", 0.05]] as const, "trade: gold the most preferred men's metal, silver second (JCK 2024), no percentages"),
} as const;

export const pickW = <T,>(r: Stream, w: readonly (readonly [T, number])[]): T => {
  const tot = w.reduce((s, e) => s + e[1], 0);
  let u = r.f() * tot;
  for (const [v, x] of w) { u -= x; if (u < 0) return v; }
  return w[w.length - 1]![0];
};
