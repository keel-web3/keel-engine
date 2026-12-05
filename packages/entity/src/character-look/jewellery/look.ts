// The jewellery section of a character's look: earrings and a watch today (bracelets, rings and face piercings join it),
// seeded from the population priors, with Her's saved gold hoops.
import { choiceStream } from "../../species.ts";
import { fnv1a32 } from "@keel-engine/core";
import { earringKey, earringMaterialKey, seedEarJewellery, type EarJewellery, type EarringSpec } from "./ear.ts";
import { seedWatch, watchKey, watchMaterialKey, type WatchSpec } from "./watch.ts";
import { ageBandOf, seedAge, type Sex } from "./priors.ts";

export interface JewelleryLook {
  readonly version: "keel.character.jewellery@1";
  readonly ears: EarJewellery;
  readonly watch: WatchSpec | null;
}
/** Her saved hoops: the fine gold ones (26 mm inside, 1.4 mm wire) the film shows, in the lobes. */
export const HER_HOOP: EarringSpec = { kind: "hoop", metal: "gold", size: 0.026, gauge: 0.0014, stone: null, ornament: "none", pave: false };
export const HER_JEWELLERY: JewelleryLook = { version: "keel.character.jewellery@1", ears: { L: [{ site: "lobe1", item: HER_HOOP }], R: [{ site: "lobe1", item: HER_HOOP }] }, watch: null };
export const HIM_JEWELLERY: JewelleryLook = { version: "keel.character.jewellery@1", ears: { L: [], R: [] }, watch: null };

export function seedJewellery(seed: unknown, ctx: { frame: Sex; age?: number }): JewelleryLook {
  const age = ctx.age ?? seedAge(choiceStream(seed, "jewellery.age"));
  return { version: "keel.character.jewellery@1", ears: seedEarJewellery(seed, { frame: ctx.frame, age }), watch: seedWatch(seed, { frame: ctx.frame, age }) };
}
export { ageBandOf };
const h8 = (v: unknown): string => fnv1a32(JSON.stringify(v)).toString(16).padStart(8, "0");
/** Stage keys: what the sims and geometry read (earring, watch), and the materials alone. */
export function jewelleryStages(j: JewelleryLook | null | undefined): { ears: string; watch: string; material: string } {
  return { ears: j ? earringKey(j.ears) : "none", watch: j ? watchKey(j.watch) : "none", material: j ? h8([earringMaterialKey(j.ears), watchMaterialKey(j.watch)]) : "none" };
}
