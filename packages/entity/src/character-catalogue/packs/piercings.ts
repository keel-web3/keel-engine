// [jewellery] Piercings (SYSTEM.md §10.1, owner 2026-12-05): everyone, every site, real rates, real variety. A first-cut
// DRAFT registration by the recipe architect for the jewellery engineer (a2e913292b8d2611b), who supplies sourced per-site
// rates; until then every field is draft (never seeded, never fitted) and every recipe rarity 0.
//  - a field per site (ear, face, tongue, navel, nipple, surface);
//  - a style cluster drawn INDEPENDENTLY of presentation (alt-punk, minimal, maximalist, traditional, none), shared with
//    the tattoo families (§10): CLUSTER_TATTOO_AFFINITY says which tattoo families each cluster leans to;
//  - soft presentation priors with a cross-over probability: per-site rates may differ by frame, but no site or style is
//    ever gated to a frame; `crossover` is the chance a person draws a site's style from the other frame's table.
//  - no sexual-orientation variable, by the owner's direction.
import type { Dist, Pack, Primitive, Prior } from "../types.ts";
import { recipe } from "./util.ts";

const O = "jewellery", N = "accessories.jewellery.piercings";
export const PIERCING_SITES = {
  ear: ["lobe", "lobe-second", "lobe-third", "lobe-stretched", "helix", "upper-helix", "tragus", "conch", "industrial", "daith"],
  face: ["nostril", "septum", "eyebrow", "labret", "medusa", "bridge"],
  body: ["tongue", "navel", "nipple", "surface"],
} as const;
/** what sits in a site: none, or a kind of jewellery (the jewellery generator owns size, gauge, metal and side) */
export const PIERCING_KINDS = ["none", "stud", "ring", "barbell", "plug"] as const;
export const STYLE_CLUSTERS = ["none", "minimal", "traditional", "alt-punk", "maximalist"] as const;
/** cluster -> the tattoo families (character-look/tattoo STYLES) it leans to, strongest first (the tattoo engineer's order:
 *  tribal last for alt-punk, a weak 90s-revival fit): one person-level trait read by both programs */
export const CLUSTER_TATTOO_AFFINITY: Readonly<Record<(typeof STYLE_CLUSTERS)[number], readonly string[]>> = {
  none: [], minimal: ["fineline", "minimal", "script"], traditional: ["traditional", "script"],
  "alt-punk": ["blackwork", "geometric", "traditional", "tribal"], maximalist: ["japanese", "floral", "traditional", "geometric", "blackwork"],
};
const PENDING: Prior = { unverified: "awaiting the jewellery engineer's sourced per-site rates (SYSTEM.md §10.1)" };
// The jewellery engineer's model (skyway/bay07-jewellery 23a5a57b, character-look/jewellery/style.ts): presentation tilts
// the CLUSTER weights softly, (1 - CROSSOVER) x P(cluster | frame) + CROSSOVER x ANY, then an age scale; the cluster
// (CLUSTER_PROFILE) sets how many and which sites. Per-site rates below are that model's 20000-seed outputs: anchored
// on aggregates (BMJ 2008 England n=10503: non-lobe piercing women 14.6 %, men 5.1 %; model 15.6 / 5.2) but the per-site
// splits, cluster weights, crossover and age scale are planning numbers, so every prior here stays unverified (amber).
const MODEL: Prior = { unverified: "jewellery engineer's style.ts model (23a5a57b): CLUSTER_PROFILE and cluster weights are planning numbers; per-site rates are its 20000-seed outputs, anchored on BMJ 2008 non-lobe 14.6 % f / 5.1 % m (sciencedaily 2008-06-13 summary of bmj.com/content/336/7658/1426), Laumann & Derick 2006 (PMID 16908345), France 2018 (PMID 30404090)" };
/** The only sourced numbers: pinned by the test, and the model's outputs are checked against them. */
export const SOURCED_AGGREGATES = {
  nonLobe: { f: 0.146, m: 0.051, verified: "BMJ 2008;336:1426 (England household survey, n=10503): non-earlobe piercing 14.6 % of women, 5.1 % of men (via sciencedaily.com/releases/2008/06/080613103406.htm)" },
  lobeEverWomen: { f: 0.815, verified: "PMC6001707: 81.5 % of women ever had a pierced lobe (search snippet; full text not read)" },
} as const;
export const CROSSOVER = 0.15;
export const CLUSTER_WEIGHTS = {
  f: { none: 0.02, minimal: 0.3, traditional: 0.56, "alt-punk": 0.05, maximalist: 0.07 },
  m: { none: 0.86, minimal: 0.05, traditional: 0.05, "alt-punk": 0.025, maximalist: 0.015 },
  any: { none: 0.34, minimal: 0.22, traditional: 0.28, "alt-punk": 0.08, maximalist: 0.08 },
} as const;
/** age scale on minimal / alt-punk / maximalist (unverified): 18-29 x1.35, 30-44 x1, 45-59 x0.6, 60+ x0.3 */
export const CLUSTER_AGE_SCALE = [[18, 1.35], [30, 1], [45, 0.6], [60, 0.3]] as const;
const blended = (fr: "f" | "m"): Dist => ({ kind: "weighted", values: STYLE_CLUSTERS.map((c) => [c, +((1 - CROSSOVER) * CLUSTER_WEIGHTS[fr][c] + CROSSOVER * CLUSTER_WEIGHTS.any[c]).toFixed(5)] as const) });
/** per-person site rates (model output, frame f / m) and the coarse kinds the generator draws there */
export const SITE_RATES: Readonly<Record<string, readonly [number, number]>> = {
  // jewellery's refreshed table (58a3c554 weights, 20000 seeds per frame, includeDraft): any side; their lobe1 = lobe, lobe2 = lobe-second,
  // helix = helix, lobe3 = lobe-third, upper-helix = upper-helix (cartilage: no drop)
  lobe: [0.823, 0.179], "lobe-second": [0.329, 0.083], "lobe-third": [0.079, 0.026], "upper-helix": [0.031, 0.012], helix: [0.102, 0.035], nostril: [0.059, 0.022], conch: [0.037, 0.014], tragus: [0.032, 0.014], labret: [0.017, 0.009],
  septum: [0.016, 0.008], eyebrow: [0.016, 0.008], daith: [0.014, 0.006], industrial: [0.013, 0.006], "lobe-stretched": [0.011, 0.006], medusa: [0.007, 0.003], bridge: [0.005, 0.002],
};
const SITE_KINDS: Readonly<Record<string, readonly string[]>> = {
  lobe: ["stud", "ring"], "lobe-second": ["stud", "ring"], "lobe-third": ["stud", "ring"], "upper-helix": ["stud", "ring"], "lobe-stretched": ["plug"], helix: ["stud", "ring"], tragus: ["stud", "ring"], conch: ["stud", "ring"],
  industrial: ["barbell"], daith: ["ring"], nostril: ["stud", "ring"], septum: ["ring"], eyebrow: ["barbell", "ring"], labret: ["stud", "ring"], medusa: ["stud"],
  bridge: ["barbell"], tongue: ["barbell"], navel: ["barbell"], nipple: ["barbell", "ring"], surface: ["stud", "barbell"],
};
/** sites whose anchor and geometry exist in the jewellery generator (the rest wait on face / body anchors or geometry) */
export const BUILT_SITES = ["lobe", "lobe-second", "lobe-third", "helix", "upper-helix", "tragus", "conch"] as const;
const SEEN: Record<string, string> = { tongue: "visible only with the mouth open; anatomy anchor pending", navel: "shows only when the outfit exposes it; anatomy anchor pending", nipple: "under clothing", surface: "under clothing unless exposed" };
const siteDefault = (s: string) => {
  const r = SITE_RATES[s], k = SITE_KINDS[s] ?? ["stud"];
  if (!r) return {};
  const d = (p: number): Dist => ({ kind: "weighted", values: [["none", +(1 - p).toFixed(4)], ...k.map((x) => [x, +(p / k.length).toFixed(5)] as const)] });
  return { default: { f: d(r[0]), m: d(r[1]) } };
};
// lobe gap closed (jewellery 58a3c554): women lobe 82.4 % vs sourced 81.5 %; SITE_RATES are the refreshed 58a3c554 outputs
const site = (s: string, group: string): Primitive => ({
  id: `jewellery.piercings.${s}`, node: N, owner: O, type: { kind: "enum", values: ["none", ...(SITE_KINDS[s] ?? ["stud"])] }, stage: "jewellery.fit", status: "draft", prior: SITE_RATES[s] ? MODEL : PENDING, ...siteDefault(s),
  description: `DRAFT: ${group} piercing at the ${s.replace(/-/g, " ")}: none or ${(SITE_KINDS[s] ?? ["stud"]).join(" / ")} (the generator picks the specific kind)${SITE_RATES[s] ? `; per person ${(SITE_RATES[s]![0] * 100).toFixed(1)} % women, ${(SITE_RATES[s]![1] * 100).toFixed(1)} % men (model output, soft: any person may draw it)` : "; no rate yet"}${(BUILT_SITES as readonly string[]).includes(s) ? "; geometry built" : "; anchor or geometry pending"}${SEEN[s] ? ` (${SEEN[s]})` : ""}`,
  vis128: group === "body" ? "low" : group === "ear" ? "medium" : "high", tier: "core",
});
const BIAS: Record<string, Record<string, string>> = {   // the sites a cluster typically fills (shape only; rates pending)
  minimal: { lobe: "stud", "lobe-second": "stud", helix: "stud", nostril: "stud" },
  traditional: { lobe: "stud" },
  "alt-punk": { lobe: "ring", "lobe-third": "ring", "lobe-stretched": "plug", septum: "ring", eyebrow: "barbell", labret: "ring", industrial: "barbell", helix: "ring" },
  maximalist: { lobe: "ring", "lobe-second": "stud", "lobe-third": "stud", "upper-helix": "stud", helix: "ring", tragus: "stud", conch: "ring", daith: "ring", nostril: "ring", septum: "ring", navel: "barbell" },
};
// ---------------------------------------------------------------- §10.2 materials, stones, rings, toe rings
export const JEWELLERY_MATERIALS = ["yellow-gold", "white-gold", "rose-gold", "silver", "platinum", "steel", "titanium", "titanium-anodized", "black", "brass", "copper", "acrylic", "enamel", "wood", "horn", "silicone"] as const;
export const STONES = ["none", "clear", "ruby", "sapphire", "emerald", "amethyst", "opal", "turquoise", "onyx", "pearl", "raw-crystal"] as const;
export const SETTINGS = ["prong", "bezel", "flush"] as const;
export const RING_STYLES = ["band", "stack", "signet", "stone", "thumb", "midi"] as const;
const R = "accessories.jewellery.ring", J = "accessories.jewellery";
const P = (id: string, node: string, type: Primitive["type"], stage: string, description: string, vis128: Primitive["vis128"] = "medium", extra: Partial<Primitive> = {}): Primitive =>
  ({ id, node, owner: O, type, stage, status: "draft", prior: PENDING, description: `DRAFT: ${description}`, vis128, tier: "core", ...extra });
const PIECES: Primitive[] = [
  P("jewellery.material", J, { kind: "enum", values: [...JEWELLERY_MATERIALS] }, "jewellery.material", "the pieces' material: yellow / white / rose gold, silver, platinum, steel, titanium (plain or anodized colour), black / gunmetal, brass, copper; non-metals acrylic, enamel, wood, horn, silicone (shading is the look layer's, under the film grade)"),
  P("jewellery.stone", J, { kind: "enum", values: [...STONES] }, "jewellery.material", "the stone where a setting suits one (studs, pendants, rings, navel, nostril, some hoop charms): none, clear (diamond / CZ), ruby, sapphire, emerald, amethyst, opal, turquoise, onyx, pearl, raw crystal"),
  P("jewellery.setting", J, { kind: "enum", values: [...SETTINGS] }, "jewellery.fit", "how a stone is held, solved on the piece: prong, bezel, flush", "low"),
  P("jewellery.rings.count", R, { kind: "int", lo: 0, hi: 10 }, "jewellery.fit", "finger rings worn, both hands"),
  P("jewellery.rings.fingers", R, { kind: "json", shape: "list of {hand: l|r, finger: thumb|index|middle|ring|little, midi?: bool}" }, "jewellery.fit", "which fingers carry rings; each fits the §8 finger circumference between the knuckles and never clips its neighbours"),
  P("jewellery.rings.style", R, { kind: "enum", values: [...RING_STYLES] }, "jewellery.fit", "ring style: band, stack, signet, stone ring, thumb ring, midi ring"),
  P("jewellery.toeRings.count", R, { kind: "int", lo: 0, hi: 4 }, "jewellery.fit", "toe rings; shown only on the bare-foot layer (platform sandals, §9.y), draft until bare feet exist", "low", {
    allowed: [{ path: "footwear.family", in: ["normal-platform", "pink-platform", "pink-tennies"], values: [0] }] }),
];
const W = (xs: readonly string[]): Dist => ({ kind: "weighted", values: xs.map((x) => [x, 1] as const) });
/** §10.2 seeding: the cluster leans the materials, stones and rings (shape only; rates pending) */
const PIECE_BIAS: Record<string, Record<string, Dist>> = {
  minimal: { "jewellery.material": W(["yellow-gold", "white-gold", "rose-gold", "silver", "platinum"]), "jewellery.stone": { kind: "weighted", values: [["none", 6], ["clear", 2], ["pearl", 1]] }, "jewellery.rings.count": { kind: "uniform", lo: 0, hi: 2 }, "jewellery.rings.style": W(["band", "midi"]) },
  maximalist: { "jewellery.material": W(["yellow-gold", "rose-gold", "brass", "titanium-anodized", "enamel"]), "jewellery.stone": W(["ruby", "sapphire", "emerald", "amethyst", "opal", "turquoise", "raw-crystal"]), "jewellery.rings.count": { kind: "uniform", lo: 3, hi: 10 }, "jewellery.rings.style": W(["stack", "stone", "signet", "thumb", "midi"]) },
  "alt-punk": { "jewellery.material": W(["steel", "titanium", "black", "acrylic", "silicone"]), "jewellery.stone": { kind: "weighted", values: [["none", 5], ["onyx", 2], ["raw-crystal", 1]] }, "jewellery.rings.count": { kind: "uniform", lo: 1, hi: 6 }, "jewellery.rings.style": W(["band", "signet", "thumb"]) },
  traditional: { "jewellery.material": W(["yellow-gold", "silver"]), "jewellery.stone": { kind: "weighted", values: [["none", 3], ["clear", 1], ["pearl", 1]] }, "jewellery.rings.count": { kind: "uniform", lo: 0, hi: 2 }, "jewellery.rings.style": W(["band", "signet", "stone"]) },
};
export const PIERCINGS_PACK: Pack = {
  id: "piercings", owner: O, version: "0.2.0", description: "SYSTEM.md §10.1 piercings (per-site fields, style cluster, presentation priors with cross-over) and §10.2 materials, stones, settings, finger and toe rings: all draft until sourced rates and look gates",
  primitives: [
    ...Object.entries(PIERCING_SITES).flatMap(([g, ss]) => ss.map((s) => site(s, g))),
    { id: "jewellery.piercings.cluster", node: N, owner: O, type: { kind: "enum", values: [...STYLE_CLUSTERS] }, stage: "jewellery.fit", status: "draft", prior: MODEL, default: { f: blended("f"), m: blended("m") },
      description: "DRAFT: the person's style cluster: none, minimal, traditional, alt-punk, maximalist. Presentation tilts its weights only softly: (1 - crossover) x P(cluster | frame) + crossover x ANY, then an age scale (CLUSTER_AGE_SCALE); the cluster, not the frame, sets the sites. Every cluster is open to every person. It also leans the tattoo families (CLUSTER_TATTOO_AFFINITY); the jewellery generator records it as look.jewellery.piercings.cluster (jewellery 58a3c554); with these weights its model gives women lobe 82.4 % / non-lobe 15.4 %, men non-lobe 5.5 % / lobe 17.9 %", vis128: "medium", tier: "core" },
    ...PIECES,
    { id: "jewellery.piercings.crossover", node: N, owner: O, type: { kind: "number", lo: 0, hi: 1, unit: "probability" }, stage: "jewellery.fit", status: "draft", prior: MODEL, default: { any: { kind: "const", value: CROSSOVER } },
      description: "DRAFT: the share of cluster draws that ignore presentation (ANY table instead of the frame's); soft priors, never a gate", vis128: "none", tier: "detail" },
  ],
  recipes: STYLE_CLUSTERS.filter((c) => c !== "none").map((c) => recipe(N, c, O, `${c} piercing style (${Object.keys(BIAS[c] ?? {}).join(", ") || "no typical sites"}); leans to tattoo families ${CLUSTER_TATTOO_AFFINITY[c].join(", ")}`,
    { "jewellery.piercings.cluster": c, ...Object.fromEntries(Object.entries(BIAS[c] ?? {}).map(([s, k]) => [`jewellery.piercings.${s}`, k])) },
    { status: "draft", rarity: { f: 0, m: 0 }, prior: PENDING, bias: PIECE_BIAS[c] ?? {}, tags: [`cluster:${c}`, ...CLUSTER_TATTOO_AFFINITY[c].map((t) => `tattoo:${t}`)], features: [`${c} piercings`] })),
};
