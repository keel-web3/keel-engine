// The necklace (character-look/necklace.ts, skyway/bay07-look f876a091 on) under the jewellery node: Her's saved
// necklace rebuilds through a pick, seeds keep their look, a pick over a seed that drew none is a whole necklace, and
// its seed weights are an unverified prior (amber). Skipped where the look module has no necklace.
import { test } from "node:test";
import assert from "node:assert/strict";
import { TAXONOMY, createCatalogue, lookPack, type CharacterDoc } from "@keel-engine/entity/character-catalogue";

const L = await (async () => { try { return await import("@keel-engine/entity/character-look"); } catch { return undefined; } })();
const skip = L && "NECKLACE_LENGTHS" in L ? false : "character-look without the necklace in this tree";
const N = "accessories.jewellery.necklace";

test("necklace: jewellery node, Her's saved pick, seeds unchanged, whole necklaces, amber priors", { skip }, () => {
  const c = createCatalogue([TAXONOMY, lookPack(L!)]);
  assert.deepEqual(c.primitives.filter((p) => p.id.startsWith("look.necklace")).map((p) => [p.id, p.node, p.stage]), [
    ["look.necklace", N, "jewellery.fit"], ["look.necklace.length", N, "jewellery.fit"], ["look.necklace.chain", N, "jewellery.fit"],
    ["look.necklace.gauge", N, "jewellery.fit"], ["look.necklace.metal", N, "jewellery.material"], ["look.necklace.pendant", N, "jewellery.fit"],
  ]);
  const her = c.decompose({ look: L!.HER_LOOK }, "f");
  assert.equal(her.picks[N], `${N}/her-saved@1`);
  assert.deepEqual(c.assemble(c.resolve(her)).look, L!.HER_LOOK);
  const doc = (seed: number, picks: Record<string, string> = {}): CharacterDoc => ({ schema: "keel.character@1", engine: "t", catalogue: c.hash, frame: "f", seed, picks, overrides: {} });
  for (const s of [1, 2, 3, 4, 5]) assert.deepEqual(c.assemble(c.resolve(doc(s))).look, L!.lookOf(s, { frame: "f" }));
  for (const s of [1, 2, 3, 4, 5]) {
    const r = c.resolve(doc(s, { [N]: `${N}/rope` }));
    const n = c.assemble(r).look.necklace as { chain: string; length: number; pendant: { kind: string } };
    assert.equal(n.chain, "rope"); assert.ok(n.length > 0.3 && n.pendant.kind === "none");
    assert.deepEqual(r.issues.filter((i) => i.level === "error"), []);
  }
  const amber = c.resolve(doc(1, { [N]: `${N}/princess` })).issues.filter((i) => i.level === "amber");
  assert.equal(amber.length, 1); assert.match(amber[0]!.message, /UNVERIFIED/);
  assert.ok(c.priors().filter((p) => p.node === N).every((p) => p.status === "amber"));
});
