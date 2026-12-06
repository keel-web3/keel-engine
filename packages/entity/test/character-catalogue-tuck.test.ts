// Hair tucks (character-hair style.tuck, skyway/bay07-hair on): all draft (never seeded) with a validity rule and its
// checker; Her and Him decompose to over and rebuild exactly; seeds keep their look. Skipped where hair has no tuck.
import { test } from "node:test";
import assert from "node:assert/strict";
import { TAXONOMY, WARDROBE_PACK, createCatalogue, hairPack } from "@keel-engine/entity/character-catalogue";

const H = await (async () => { try { return await import("@keel-engine/entity/character-hair"); } catch { return undefined; } })();
const skip = H && (H.HER_HAIR as { style?: { tuck?: string } }).style?.tuck !== undefined ? false : "character-hair without style.tuck in this tree";

test("hair.tuck: draft options with validity rules, saved grooms unchanged, seeds unchanged", { skip }, () => {
  const c = createCatalogue([TAXONOMY, WARDROBE_PACK, hairPack(H!)]);
  const t = c.recipesOf("hair.tuck");
  assert.deepEqual(t.map((r) => [r.id, r.sets["hair.style.tuck"]]), [
    ["hair.tuck/over", "none"], ["hair.tuck/collar", "under:outer@collar+upper-back"], ["hair.tuck/inside", "under:outer"],
    ["hair.tuck/side.l", "under:outer@shoulder.l+upper-arm.l"], ["hair.tuck/side.r", "under:outer@shoulder.r+upper-arm.r"],
  ]);
  assert.ok(t.every((r) => r.status === "draft" && r.rarity.f === 0 && r.rarity.m === 0 && r.valid?.rule && r.valid.checker));
  for (const [rec, fr] of [[H!.HER_HAIR, "f"], [H!.HIM_HAIR, "m"]] as const) {
    const d = c.decompose({ hair: rec }, fr);
    assert.equal(d.picks["hair.tuck"], "hair.tuck/over@1");
    assert.deepEqual(c.assemble(c.resolve(d)).hair, rec);
  }
  for (const s of [1, 2, 3]) assert.deepEqual(c.assemble(c.resolve({ schema: "keel.character@1", engine: "t", catalogue: c.hash, frame: "f", seed: s, picks: {}, overrides: {} })).hair, H!.hairOf(s, { frame: "f" }));
});
