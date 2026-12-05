// The first-cut generator packs against the real generators. Runs where the generator modules are present (the
// integration tree: look, hair, footwear, idles, face); skipped here otherwise, with the reason.
import { test } from "node:test";
import assert from "node:assert/strict";
import { decodeCharacter, encodeCharacter, characterId, standardCatalogue, type Catalogue, type CharacterDoc } from "@keel-engine/entity/character-catalogue";

const load = async (m: string) => { try { return await import(m); } catch { return undefined; } };
const L = await load("@keel-engine/entity/character-look"), H = await load("@keel-engine/entity/character-hair"), F = await load("@keel-engine/entity/footwear");
const Fc = await load("@keel-engine/entity/character-face"), I = await load("@keel-engine/entity/idles");
const missing = Object.entries({ "character-look": L, "character-hair": H, footwear: F, "character-face": Fc }).filter(([, m]) => !m).map(([k]) => k);
const skip = missing.length ? `generator modules not in this tree: ${missing.join(", ")}` : false;
const cat: Catalogue | undefined = skip ? undefined : standardCatalogue({ look: L, hair: H, footwear: F, face: Fc, idle: I?.idlePersonality ? I : undefined });

const saved = () => ({
  her: { frame: "f" as const, secs: { look: L.HER_LOOK, hair: H.HER_HAIR, face: Fc.HER_FACE, skin: Fc.HER_SKIN } },
  him: { frame: "m" as const, secs: { look: L.HIM_LOOK, hair: H.HIM_HAIR, face: Fc.HIM_FACE, skin: Fc.HIM_SKIN } },
});

test("Her and Him are recipe picks + overrides that rebuild their saved sections byte for byte", { skip }, () => {
  for (const [who, { frame, secs }] of Object.entries(saved())) {
    const doc = cat!.decompose(secs, frame, { engine: "lock" });
    const bytes = encodeCharacter(doc);
    const back = decodeCharacter(bytes);
    assert.deepEqual(encodeCharacter(back), bytes, `${who}: codec bytes`);
    const r = cat!.resolve(back);
    assert.deepEqual(r.issues.filter((i) => i.level === "error"), [], who);
    const out = cat!.assemble(r) as Record<string, unknown>;
    for (const [k, v] of Object.entries(secs)) assert.equal(JSON.stringify(out[k]), JSON.stringify(v), `${who}.${k} byte for byte`);
    assert.ok(Object.keys(doc.picks).length >= 7, `${who}: picks ${Object.keys(doc.picks).length}`);
    // stable content address
    assert.equal(characterId(back), characterId(cat!.decompose(secs, frame, { engine: "lock" })));
  }
});

test("a seed through the catalogue is exactly the generators' own seed (existing mints keep their look)", { skip }, () => {
  for (let s = 0; s < 24; s++) for (const frame of ["f", "m"] as const) {
    const doc: CharacterDoc = { schema: "keel.character@1", engine: "lock", catalogue: cat!.hash, frame, seed: String(s), picks: {}, overrides: {} };
    const r = cat!.resolve(doc), a = cat!.assemble(r) as Record<string, unknown>;
    const face = Fc.faceOf(s, { frame });
    assert.equal(JSON.stringify(a.look), JSON.stringify(L.lookOf(s, { frame })), `look ${s}${frame}`);
    assert.equal(JSON.stringify(a.hair), JSON.stringify(H.hairOf(s, { frame })), `hair ${s}${frame}`);
    assert.equal(JSON.stringify(a.face), JSON.stringify(face), `face ${s}${frame}`);
    assert.equal(JSON.stringify(a.skin), JSON.stringify(Fc.skinOf(s, { frame, face })), `skin ${s}${frame}`);
    assert.equal(JSON.stringify(a.footwear), JSON.stringify(F.footwearOf(s)), `footwear ${s}${frame}`);
    assert.deepEqual(r.issues.filter((i) => i.level === "error"), [], `${s}${frame}`);
    assert.ok(Object.values(r.pickSource).includes("inferred"), "generator picks are read back for provenance");
  }
});

test("every live recipe resolves cleanly as a pick over a seeded character", { skip }, () => {
  const bad: string[] = [];
  for (const rc of cat!.recipes.filter((x) => x.status === "live")) {
    const frame = rc.rarity.m > rc.rarity.f ? "m" : "f";
    const requires = (rc.requires ?? []).filter((q) => !q.includes(":")).map((q) => cat!.recipe(q)!);
    const picks: Record<string, string> = { [rc.node]: rc.id };
    for (const q of requires) picks[q.node] = q.id;
    const r = cat!.resolve({ schema: "keel.character@1", engine: "lock", catalogue: cat!.hash, frame, seed: "7", picks, overrides: {} });
    const errs = r.issues.filter((i) => i.level === "error" && !/requires node:/.test(i.message));
    if (errs.length) bad.push(`${rc.id}: ${errs.map((e) => e.where + " " + e.message).join("; ")}`);
    for (const [p, v] of cat!.expand(rc.id)) if (r.values.has(p) && JSON.stringify(r.values.get(p)) !== JSON.stringify(v) && !Object.keys(picks).some((n) => n !== rc.node && cat!.expand(picks[n]!).some(([q]) => q === p))) bad.push(`${rc.id}: ${p} not applied`);
  }
  assert.deepEqual(bad, []);
});

test("changing one field re-keys only its stages", { skip }, () => {
  const base: CharacterDoc = { schema: "keel.character@1", engine: "lock", catalogue: cat!.hash, frame: "f", seed: "11", picks: {}, overrides: {} };
  const k0 = cat!.stageKeys(cat!.resolve(base));
  const dye = cat!.stageKeys(cat!.resolve({ ...base, picks: { "hair.dye": "hair.dye/money-pieces", "hair.dye-colour": "hair.dye-colour/teal" } }));
  const cut = cat!.stageKeys(cat!.resolve({ ...base, picks: { "hair.cut": "hair.cut/bob" } }));
  const changed = (a: Record<string, string>, b: Record<string, string>) => Object.keys(a).filter((k) => a[k] !== b[k]).sort();
  assert.deepEqual(changed(k0, dye), ["look.material"]);
  assert.deepEqual(changed(k0, cut), ["hair.groom", "jewellery.fit", "look.headwear"]);   // earrings and necklaces rest against the groom
});
