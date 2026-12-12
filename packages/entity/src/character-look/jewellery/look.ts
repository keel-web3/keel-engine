// The jewellery section of a character's look: earrings and a watch today (bracelets, rings and face piercings join it),
// seeded from the population priors, with Her's saved gold hoops.
import { publishedStream } from "../../species.ts";
import { fnv1a32 } from "@keel-engine/core";
import { earFromPicks, earringKey, earringMaterialKey, type EarJewellery, type EarringSpec } from "./ear.ts";
import { ringKey, ringMaterialKey, seedRings, type RingSpec } from "./ring.ts";
import { seedWatch, watchKey, watchMaterialKey, type WatchSpec } from "./watch.ts";
import { ageBandOf, seedAge, type Sex } from "./priors.ts";
import { faceFromPicks, seedStyle, type Cluster, type FacePiercing } from "./style.ts";

export interface JewelleryLook {
  readonly version: "keel.character.jewellery@1";
  readonly ears: EarJewellery;
  readonly watch: WatchSpec | null;
  /** finger rings (ring.ts); drawn only when seedJewellery is asked (includeRings), so existing looks keep their bytes */
  readonly rings?: readonly RingSpec[];
  /** the piercings' style (catalogue paths jewellery.piercings.*: one source of truth for the field names): the cluster they
   *  were drawn from (a tattoo style reads the same field, jewellery.piercings.cluster) and the face specs (the geometry
   *  waits on the face anchors, so none are drawn unless asked). Ear piercings stay in `ears`. */
  readonly piercings?: { readonly cluster: Cluster; readonly face: readonly FacePiercing[] };
}
/** Her saved hoops: the fine gold ones (26 mm inside, 1.4 mm wire) the film shows, in the lobes. */
export const HER_HOOP: EarringSpec = { kind: "hoop", metal: "gold", size: 0.026, gauge: 0.0014, stone: null, ornament: "none", pave: false };
export const HER_JEWELLERY: JewelleryLook = { version: "keel.character.jewellery@1", ears: { L: [{ site: "lobe1", item: HER_HOOP }], R: [{ site: "lobe1", item: HER_HOOP }] }, watch: null };
export const HIM_JEWELLERY: JewelleryLook = { version: "keel.character.jewellery@1", ears: { L: [], R: [] }, watch: null };

export function seedJewellery(seed: unknown, ctx: { frame: Sex; age?: number; includeDraft?: boolean; includeRings?: boolean }): JewelleryLook {
  const age = ctx.age ?? seedAge(publishedStream(seed, "jewellery.age"));
  const style = seedStyle(seed, { frame: ctx.frame, age, includeDraft: ctx.includeDraft });
  return {
    version: "keel.character.jewellery@1",
    ears: earFromPicks(seed, style.picks, style.cluster, { frame: ctx.frame, age }),
    watch: seedWatch(seed, { frame: ctx.frame, age }),
    piercings: { cluster: style.cluster, face: faceFromPicks(seed, style.picks, style.cluster) },
    ...(ctx.includeRings ? { rings: seedRings(seed, { frame: ctx.frame, age, cluster: style.cluster }) } : {}),
  };
}
export { ageBandOf };
const h8 = (v: unknown): string => fnv1a32(JSON.stringify(v)).toString(16).padStart(8, "0");
/** Stage keys: what the sims and geometry read (earring, watch), and the materials alone. */
export function jewelleryStages(j: JewelleryLook | null | undefined): { ears: string; watch: string; rings: string; material: string } {
  return { ears: j ? earringKey(j.ears) : "none", watch: j ? watchKey(j.watch) : "none", rings: j?.rings ? ringKey(j.rings) : "none", material: j ? h8(j.rings ? [earringMaterialKey(j.ears), watchMaterialKey(j.watch), ringMaterialKey(j.rings)] : [earringMaterialKey(j.ears), watchMaterialKey(j.watch)]) : "none" };
}
