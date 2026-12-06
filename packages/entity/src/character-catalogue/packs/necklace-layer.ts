// [jewellery / look-variety] SYSTEM.md §10.3: whether a necklace lies inside or over the clothing. `jewellery.necklace.layer`
// is `over:<layer>` or `under:<layer>` in the same grammar as hair.tuck (§9 strands on layered clothing), given by a
// recipe or seeded. Layer order: under = skin -> chain -> <layer> (the chain on the skin, the cloth over it, entering at the
// collar edge); over = skin -> <layer> -> chain (resting on that layer's outer shell, clothing thickness map).
// Gated like hair.tuck: legal states come from the outfit (the outer layer's closure, checked in resolve: an open jacket is
// the open V) and from length against the top's neckline depth (a choker is always on the skin above the neckline: the validity rule, checked
// by the look engineer's necklace physics). Inside the legal states the seed is tilted by the design and the style
// cluster: soft priors, unverified. Everything is draft at rarity 0 until the necklace is integrated and its look gate
// (layer state x garment x length, back and side views) reaches 7.
import type { Pack, Primitive } from "../types.ts";
import { recipe } from "./util.ts";

const O = "jewellery";
const NODE = "accessories.jewellery.necklace.layer";
const PATH = "jewellery.necklace.layer";
/** the states the catalogue registers now; the grammar admits any wardrobe layer as <layer> */
export const NECKLACE_LAYER_STATES = ["under:top", "over:top", "under:outer", "over:outer"] as const;
/** a chain at or below this loop length (m) is a choker or collar: its front sits above any neckline, so it is under:top */
export const CHOKER_MAX_LENGTH = 0.38;
/** P(over | design) where both are legal: pendant and statement mostly over, fine chain and tag often under, locket either */
// design classes are the look engineer's necklaceDesign(spec) (character-look/necklace.ts), first match wins: statement =
// pendant >= 20 mm or gauge >= 2.4 mm; locket = pendant kind locket; tag = bar or initial on gauge >= 1.6 mm; pendant =
// any other pendant; fine-chain = no pendant, gauge <= 1.1 mm; a bare medium or heavy chain takes the pendant prior.
// Agreed with look: no regions, no explicit skin state (a choker is under:<innermost>; anything else is necklace.layer-violation)
export const LAYER_OVER_BY_DESIGN: Readonly<Record<string, number>> = { statement: 0.85, pendant: 0.7, locket: 0.5, "fine-chain": 0.35, tag: 0.3 };
/** the style cluster's multiplier on the odds of over (then renormalised): soft, every state open to every cluster */
export const LAYER_CLUSTER_TILT: Readonly<Record<string, number>> = { none: 1, minimal: 0.8, traditional: 1, "alt-punk": 1.25, maximalist: 1.4 };
type Outfit = { readonly outer?: boolean; readonly closure?: "zipped" | "half" | "open"; readonly collar?: "none" | "stand"; readonly neckline?: "crew" | "v-neck" | "scoop" };
type LayerState = (typeof NECKLACE_LAYER_STATES)[number];
/** The states an outfit allows (the gate the resolve check and the necklace seeding share): with no outer layer only the
 *  top states; an open jacket has no front, so the chain lies on or inside the top (under:outer would be the same rest as
 *  over:top, so it is folded into it), except that a stand collar keeps over:outer (on the collar's outer face at the
 *  back, falling through the open front onto the top; look variety b0b7e8a1) and only for an explicit statement-chain
 *  pick (owner, 2026-12-05): pass design "statement" with explicit true, otherwise it is not offered. A zipped or
 *  half-closed jacket allows all four. Never empty while a top is worn. */
export function legalNecklaceLayers(outfit: Outfit & { readonly design?: string; readonly explicit?: boolean }): readonly LayerState[] {
  if (!outfit.outer) return ["under:top", "over:top"];
  if (outfit.closure !== "open") return [...NECKLACE_LAYER_STATES];
  return outfit.collar === "stand" && outfit.design === "statement" && outfit.explicit ? ["under:top", "over:top", "over:outer"] : ["under:top", "over:top"];
}
/** Owner call (2026-12-05): a stand collar or a closed neck (a zipped or half-closed jacket, or a crew top) hides the
 *  chain: the resolved default there is under:top, not a draw. Elsewhere null: the seed draws inside legalNecklaceLayers
 *  with the design and cluster priors. A given value (a recipe pick or an override) still wins over the default. */
export function defaultNecklaceLayer(outfit: Outfit): LayerState | null {
  const closedNeck = (outfit.outer && outfit.closure !== "open") || outfit.neckline === "crew";
  return outfit.collar === "stand" || closedNeck ? "under:top" : null;
}
const PRIOR = { unverified: "design and cluster priors (LAYER_OVER_BY_DESIGN, LAYER_CLUSTER_TILT) and the choker bound are the recipe architect's planning estimates for SYSTEM.md §10.3, not a measured population" } as const;
const CHECK = "look variety's necklace physics (SYSTEM.md §10.3): diagnose necklace.layer-violation, necklace.through-cloth, necklace.air-span against the clothing shell interface (pending)";
const RULE = `a chain whose front drop sits above the neckline depth (always so at loop length <= ${CHOKER_MAX_LENGTH} m) is on the skin: under:<innermost layer>, never over; below the neckline, under = skin, chain, then the layer (entering at the collar edge, hidden below it, never through the cloth; a small chain bump only at hero tier) and over = resting on that layer's outer shell; over:outer needs a front the outer layer closes (zipped or half) or a stand collar to ride at the back, and then only as an explicit statement-chain pick, never a default or a seed draw; a stand collar or closed neck defaults to under:top (defaultNecklaceLayer)`;

const layer: Primitive = {
  id: PATH, node: NODE, owner: O, stage: "jewellery.fit", status: "draft", prior: PRIOR, vis128: "medium", tier: "core",
  type: { kind: "json", shape: '"over:<layer>" | "under:<layer>" (layer = a wardrobe layer: top, outer; the hair.tuck grammar without regions)' },
  description: "DRAFT: where the necklace lies in the clothing stack: under:top (on the skin inside the top), over:top (on the top's outer shell), under:outer (over the top, inside the jacket), over:outer (on the jacket). Given by a recipe or seeded; the seed draws only states the outfit allows, tilted by the design and the style cluster",
  default: { any: { kind: "weighted", values: [["under:top", 0.5], ["over:top", 0.5]] } },
  allowed: [
    // an open jacket has no front for the chain to rest on: the chain lies on or inside the top (legalNecklaceLayers)
    { path: "wardrobe.outer.closure", in: ["open"], values: legalNecklaceLayers({ outer: true, closure: "open" }), unless: { path: "wardrobe.outer.collar", in: ["stand"] } },
    // with a stand collar the chain may ride the collar's back through the open front (over:outer), but only as an
    // explicit statement-chain pick: resolve cannot see the design, so the look checker enforces that part (valid.rule)
    { path: "wardrobe.outer.closure", in: ["open"], values: legalNecklaceLayers({ outer: true, closure: "open", collar: "stand", design: "statement", explicit: true }) },
  ],
  valid: { rule: RULE, checker: CHECK },
};

const STATES: readonly [string, string, string, readonly string[]][] = [
  ["under-top", "under:top", "the chain on the skin inside the top: enters at the collar edge, a soft bump under the cloth at hero tier", ["a chain disappearing under the collar"]],
  ["over-top", "over:top", "the chain resting on the top's outer shell", ["a chain lying over the shirt"]],
  ["under-outer", "under:outer", "over the top, inside the jacket", ["a chain on the shirt, inside the jacket"]],
  ["over-outer", "over:outer", "on the jacket's outer shell (a closed or half-closed front)", ["a chain lying over the jacket"]],
];

export const NECKLACE_LAYER_PACK: Pack = {
  id: "jewellery/necklace-layer", owner: O, version: "0.1.0", description: "SYSTEM.md §10.3 necklace layering (draft): jewellery.necklace.layer, its gates and soft priors",
  primitives: [layer],
  recipes: STATES.map(([slug, v, d, feat]) => recipe(NODE, slug, O, d, { [PATH]: v }, {
    features: feat, status: "draft", prior: PRIOR, valid: { rule: RULE, checker: CHECK },
    tags: [v.endsWith(":outer") ? "needs-outer" : "top", ...(v.startsWith("over") ? ["over"] : ["under"]), ...(v === "over:outer" ? ["explicit-only", "design:statement"] : [])],
  })),
};
