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
  ear: ["lobe", "lobe-second", "lobe-stretched", "helix", "tragus", "conch", "industrial", "daith"],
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
const SEEN: Record<string, string> = { tongue: "visible only with the mouth open; anatomy anchor pending", navel: "shows only when the outfit exposes it; anatomy anchor pending", nipple: "under clothing", surface: "under clothing unless exposed" };
const site = (s: string, group: string): Primitive => ({
  id: `jewellery.piercings.${s}`, node: N, owner: O, type: { kind: "enum", values: [...PIERCING_KINDS] }, stage: "jewellery.fit", status: "draft", prior: PENDING,
  description: `DRAFT: ${group} piercing at the ${s.replace(/-/g, " ")}: none, stud, ring, barbell or plug${SEEN[s] ? ` (${SEEN[s]})` : ""}; anchored on the §8 surface with solved clearance`,
  vis128: group === "body" ? "low" : group === "ear" ? "medium" : "high", tier: "core",
});
const BIAS: Record<string, Record<string, string>> = {   // the sites a cluster typically fills (shape only; rates pending)
  minimal: { lobe: "stud", "lobe-second": "stud", helix: "stud", nostril: "stud" },
  traditional: { lobe: "stud" },
  "alt-punk": { lobe: "ring", "lobe-stretched": "plug", septum: "ring", eyebrow: "barbell", labret: "ring", industrial: "barbell", helix: "ring" },
  maximalist: { lobe: "ring", "lobe-second": "stud", helix: "ring", tragus: "stud", conch: "ring", daith: "ring", nostril: "ring", septum: "ring", navel: "barbell" },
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
    { id: "jewellery.piercings.cluster", node: N, owner: O, type: { kind: "enum", values: [...STYLE_CLUSTERS] }, stage: "jewellery.fit", status: "draft", prior: PENDING,
      description: "DRAFT: the person's style cluster, drawn independently of presentation (any frame, same weights): none, minimal, traditional, alt-punk, maximalist; it biases both the piercing sites and the tattoo families (CLUSTER_TATTOO_AFFINITY)", vis128: "medium", tier: "core" },
    ...PIECES,
    { id: "jewellery.piercings.crossover", node: N, owner: O, type: { kind: "number", lo: 0, hi: 1, unit: "probability" }, stage: "jewellery.fit", status: "draft", prior: PENDING,
      description: "DRAFT: the chance a person draws each site's style from the other presentation's table (soft priors, never a gate)", vis128: "none", tier: "detail" },
  ],
  recipes: STYLE_CLUSTERS.filter((c) => c !== "none").map((c) => recipe(N, c, O, `${c} piercing style (${Object.keys(BIAS[c] ?? {}).join(", ") || "no typical sites"}); leans to tattoo families ${CLUSTER_TATTOO_AFFINITY[c].join(", ")}`,
    { "jewellery.piercings.cluster": c, ...Object.fromEntries(Object.entries(BIAS[c] ?? {}).map(([s, k]) => [`jewellery.piercings.${s}`, k])) },
    { status: "draft", rarity: { f: 0, m: 0 }, prior: PENDING, bias: PIECE_BIAS[c] ?? {}, tags: [`cluster:${c}`, ...CLUSTER_TATTOO_AFFINITY[c].map((t) => `tattoo:${t}`)], features: [`${c} piercings`] })),
};
