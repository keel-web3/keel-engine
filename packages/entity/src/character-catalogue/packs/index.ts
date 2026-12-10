// The first-cut registrations, one per generator owner. Each takes its owner's module (passed in, so the catalogue
// compiles alone); `standardCatalogue` composes whichever are present.
import { createCatalogue, type Catalogue } from "../registry.ts";
import { TAXONOMY } from "../taxonomy.ts";
import type { Pack } from "../types.ts";
import { lookPack } from "./look.ts";
import { hairPack } from "./hair.ts";
import { footwearPack } from "./footwear.ts";
import { facePack } from "./face.ts";
import { idlePack } from "./idle.ts";
import { BODY_PACK } from "./body.ts";
import { WARDROBE_PACK } from "./wardrobe.ts";
import { PIERCINGS_PACK, PIERCING_SITES, PIERCING_KINDS, STYLE_CLUSTERS, CLUSTER_TATTOO_AFFINITY, JEWELLERY_MATERIALS, STONES, SETTINGS, RING_STYLES, CROSSOVER, CLUSTER_WEIGHTS, CLUSTER_AGE_SCALE, SITE_RATES, BUILT_SITES, SOURCED_AGGREGATES } from "./piercings.ts";
import { MOUTH_PACK } from "./mouth.ts";
import { NECKLACE_LAYER_PACK, legalNecklaceLayers, defaultNecklaceLayer, NECKLACE_LAYER_STATES, CHOKER_MAX_LENGTH, LAYER_OVER_BY_DESIGN, LAYER_CLUSTER_TILT } from "./necklace-layer.ts";
import { FOOTWEAR_POOL_PACK, FOOTWEAR_FAMILIES, HER_SHOE_POOL, SOLE_STYLES, CLOSURES, POOL_MATERIALS, POOL_VARIANCE } from "./footwear-pool.ts";
import type { Mod } from "./util.ts";
import { PERFORMANCE_SLOTS_PACK, BODY_SLOTS, FACE_SLOTS, LOOK_SLOTS, WARDROBE_SLOTS } from "./slots.ts";
export { PERFORMANCE_SLOTS_PACK, BODY_SLOTS, FACE_SLOTS, LOOK_SLOTS, WARDROBE_SLOTS };

export { MOUTH_PACK };
export { NECKLACE_LAYER_PACK, legalNecklaceLayers, defaultNecklaceLayer, NECKLACE_LAYER_STATES, CHOKER_MAX_LENGTH, LAYER_OVER_BY_DESIGN, LAYER_CLUSTER_TILT };
export { lookPack, hairPack, footwearPack, facePack, idlePack, BODY_PACK, WARDROBE_PACK, FOOTWEAR_POOL_PACK, FOOTWEAR_FAMILIES, HER_SHOE_POOL, SOLE_STYLES, CLOSURES, POOL_MATERIALS, POOL_VARIANCE, PIERCINGS_PACK, PIERCING_SITES, PIERCING_KINDS, STYLE_CLUSTERS, CLUSTER_TATTOO_AFFINITY, JEWELLERY_MATERIALS, STONES, SETTINGS, RING_STYLES, CROSSOVER, CLUSTER_WEIGHTS, CLUSTER_AGE_SCALE, SITE_RATES, BUILT_SITES, SOURCED_AGGREGATES };
export interface GeneratorModules { readonly look?: Mod; readonly hair?: Mod; readonly footwear?: Mod; readonly face?: Mod; readonly idle?: Mod }
export function standardPacks(m: GeneratorModules): Pack[] {
  return [TAXONOMY, BODY_PACK, WARDROBE_PACK, FOOTWEAR_POOL_PACK, PERFORMANCE_SLOTS_PACK, PIERCINGS_PACK, NECKLACE_LAYER_PACK, MOUTH_PACK, ...(m.look ? [lookPack(m.look)] : []), ...(typeof m.look?.tattooPack === "function" ? [m.look.tattooPack() as Pack] : []), ...(m.hair ? [hairPack(m.hair)] : []), ...(m.footwear ? [footwearPack(m.footwear)] : []), ...(m.face ? [facePack(m.face)] : []), ...(m.idle ? [idlePack(m.idle)] : [])];
}
export const standardCatalogue = (m: GeneratorModules): Catalogue => createCatalogue(standardPacks(m));
