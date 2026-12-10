// The MOUTH pack (packs/mouth.ts): it registers in the catalogue beside the face, every primitive is draft and cites a
// prior, every recipe's values are legal, and every recipe composes a mouth the generator validates.
import { test } from "node:test";
import assert from "node:assert/strict";
import { TAXONOMY, createCatalogue } from "@keel-engine/entity/character-catalogue";
import { MOUTH_PACK } from "../src/character-catalogue/packs/mouth.ts";
import { mouth as M } from "../src/character-face/index.ts";
import { STAGE_GRAPH, validateValue } from "../src/character-catalogue/registry.ts";

// (the recipe architect owns STAGE_GRAPH and adds face.mouth <- face.shape, skin.tone when registering the pack)
const skip = "face.mouth" in STAGE_GRAPH ? false : "stage face.mouth not yet in STAGE_GRAPH (the architect's registration commit)";

test("mouth pack: registers under face, draft, every primitive with a prior or a default", { skip }, () => {
  const c = createCatalogue([TAXONOMY, MOUTH_PACK]);
  const prims = c.primitives.filter((p) => p.id.startsWith("face.mouth."));
  assert.equal(prims.length, MOUTH_PACK.primitives!.length);
  for (const p of prims) { assert.equal(p.status, "draft", p.id); assert.equal(p.stage, "face.mouth"); assert.ok(p.prior, `${p.id} cites a prior`); }
  for (const r of MOUTH_PACK.recipes!) { assert.equal(r.status, "draft"); assert.deepEqual(r.rarity, { f: 0, m: 0 }); }
});

test("mouth pack: recipe values are legal and compose a valid mouth", () => {
  const byId = new Map(MOUTH_PACK.primitives!.map((p) => [p.id, p]));
  for (const r of MOUTH_PACK.recipes!) {
    const pins: { teeth: Record<string, unknown>; occlusion: Record<string, unknown> } = { teeth: {}, occlusion: {} };
    for (const [k, v] of Object.entries(r.sets)) {
      const p = byId.get(k); assert.ok(p, `${r.id}: ${k} registered`);
      assert.equal(validateValue(p!, v), null, `${r.id}: ${k}`);
      const [, , grp, f] = k.split("."); if (grp === "teeth" || grp === "occlusion") pins[grp][f === "class" ? "cls" : f!] = v;
    }
    const m = M.mouthOf(1, { frame: "f" }, pins as M.MouthPins);
    assert.deepEqual(M.validateMouth(m), [], r.id);
  }
});
