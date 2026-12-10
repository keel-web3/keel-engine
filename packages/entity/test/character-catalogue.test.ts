// The character catalogue on its own (no generator modules): registry validation, determinism, compatibility,
// the keel.character@1 codec round trip, decompose -> resolve -> assemble, stage keys, distances, the portrait run on
// a fixture transport, approval gating. The generator packs are tested in character-catalogue-packs.test.ts.
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  CatalogueError, TAXONOMY, approve, characterId, createCatalogue, decodeCharacter, encodeCharacter, fixtureKey, fixtureTransport, manifest, mintable,
  WARDROBE_PACK, fitTargets, regionDistances, retentionDue, runPortrait, type CharacterDoc, type Fixture, type Pack,
} from "@keel-engine/entity/character-catalogue";

const toy = (gen = false): Pack => ({
  id: "toy", owner: "hair", version: "1.0.0", description: "toy hair",
  primitives: [
    { id: "hair.style.cut", node: "hair.cut", owner: "hair", type: { kind: "enum", values: ["long", "bob", "buzz"] }, stage: "hair.groom", description: "cut", vis128: "high", tier: "core" },
    { id: "hair.style.length.back", node: "hair.length", owner: "hair", type: { kind: "number", lo: 0, hi: 1, unit: "m" }, scale: { kind: "log", jnd: 0.02 }, default: { f: { kind: "uniform", lo: 0.2, hi: 0.6 }, m: { kind: "uniform", lo: 0.003, hi: 0.05 } }, stage: "hair.groom", description: "length at the back", vis128: "high", tier: "core" },
    { id: "hair.style.tie", node: "hair.tie", owner: "hair", type: { kind: "enum", values: ["none", "ponytail"] }, stage: "hair.groom", description: "tie", vis128: "high", tier: "core" },
    { id: "hair.style.dye", node: "hair.cut", owner: "hair", type: { kind: "present" }, stage: "look.material", description: "dyed", vis128: "high", tier: "core" },
    { id: "hair.style.dye.colour", node: "hair.cut", owner: "hair", type: { kind: "rgb" }, stage: "look.material", description: "dye colour", vis128: "high", tier: "core" },
  ],
  recipes: [
    { id: "hair.cut/long", version: 1, node: "hair.cut", owner: "hair", description: "long", tags: ["long"], features: ["past the shoulders"], sets: { "hair.style.cut": "long" }, bias: { "hair.style.length.back": { kind: "uniform", lo: 0.38, hi: 0.62 } }, rarity: { f: 3, m: 1 }, status: "live" },
    { id: "hair.cut/bob", version: 1, node: "hair.cut", owner: "hair", description: "bob", tags: [], features: [], sets: { "hair.style.cut": "bob", "hair.style.length.back": 0.14 }, rarity: { f: 2, m: 1 }, status: "live" },
    { id: "hair.cut/buzz", version: 1, node: "hair.cut", owner: "hair", description: "buzz", tags: ["short"], features: [], sets: { "hair.style.cut": "buzz", "hair.style.length.back": 0.005 }, rarity: { f: 1, m: 4 }, status: "live" },
    { id: "hair.tie/ponytail", version: 1, node: "hair.tie", owner: "hair", description: "ponytail", tags: [], features: [], sets: { "hair.style.tie": "ponytail" }, requires: ["tag:long"], excludes: ["hair.cut/buzz"], rarity: { f: 1, m: 1 }, status: "live" },
    { id: "hair.tie/none", version: 1, node: "hair.tie", owner: "hair", description: "loose", tags: [], features: [], sets: { "hair.style.tie": "none" }, rarity: { f: 1, m: 1 }, status: "live" },
    { id: "hair.style/long-ponytail", version: 1, node: "hair.style", owner: "hair", description: "long ponytail", tags: [], features: [], sets: { "hair.style.length.back": 0.5 }, uses: ["hair.cut/long", "hair.tie/ponytail"], rarity: { f: 0, m: 0 }, status: "live" },
  ],
  ...(gen ? { generators: [{ section: "hair", seed: (seed: string | number) => ({ style: { cut: "bob", length: { back: 0.1 + (Number(seed) % 7) / 100 }, tie: "none", dye: null } }) }] } : {}),
});
const cat = createCatalogue([TAXONOMY, toy()]);
const doc = (o: Partial<CharacterDoc>): CharacterDoc => ({ schema: "keel.character@1", engine: "lock", catalogue: cat.hash, frame: "f", seed: null, picks: {}, overrides: {}, ...o });

test("registry rejects what it cannot trust, all problems at once", () => {
  const bad: Pack = { ...toy(), recipes: [...toy().recipes!, { ...toy().recipes![0]!, id: "hair.cut/x", sets: { "hair.style.cut": "mullet", "nope.path": 1 }, uses: ["hair.cut/y"] }, { ...toy().recipes![0]!, id: "hair.cut/y", uses: ["hair.cut/x"] }] };
  const e = (() => { try { createCatalogue([TAXONOMY, bad, { id: "dup", owner: "look-variety", version: "1.0.0", description: "d", primitives: [{ ...toy().primitives![0]!, owner: "look-variety" }] }]); } catch (x) { return x as CatalogueError; } })()!;
  assert.ok(e instanceof CatalogueError);
  const all = e.problems.join("\n");
  for (const want of ["not one of", "nope.path", "uses cycle", "registered twice"]) assert.match(all, new RegExp(want), want);
});

test("explicit picks + overrides resolve deterministically, with provenance", () => {
  const d = doc({ picks: { "hair.style": "hair.style/long-ponytail" }, overrides: { "hair.style.length.back": 0.44 } });
  const a = cat.resolve(d), b = cat.resolve(d);
  assert.deepEqual([...a.values], [...b.values]);
  assert.equal(a.values.get("hair.style.cut"), "long");
  assert.equal(a.values.get("hair.style.tie"), "ponytail");
  assert.equal(a.values.get("hair.style.length.back"), 0.44);
  assert.deepEqual(a.sources.get("hair.style.cut"), { kind: "recipe", recipe: "hair.cut/long@1" });
  assert.deepEqual(a.sources.get("hair.style.length.back"), { kind: "override" });
  assert.deepEqual(a.issues.filter((i) => i.level === "error"), []);
});

test("seeded picks follow rarity and compatibility, and are stable per seed", () => {
  const counts: Record<string, number> = {};
  for (let s = 0; s < 400; s++) {
    const r = cat.resolve(doc({ seed: `x${s}`, frame: "m" }));
    const cut = r.picks["hair.cut"]!; counts[cut] = (counts[cut] ?? 0) + 1;
    if (cut.startsWith("hair.cut/buzz")) assert.notEqual(r.picks["hair.tie"], "hair.tie/ponytail@1", "ponytail excludes buzz");
    if (r.picks["hair.tie"] === "hair.tie/ponytail@1") assert.ok(cut.startsWith("hair.cut/long"), "ponytail requires a long tag");
    const v = r.values.get("hair.style.length.back") as number;
    assert.ok(v >= 0 && v <= 1);
    assert.deepEqual([...cat.resolve(doc({ seed: `x${s}`, frame: "m" })).values], [...r.values]);
  }
  assert.ok(counts["hair.cut/buzz@1"]! > counts["hair.cut/long@1"]!, JSON.stringify(counts));   // m: buzz 4, long 1
});

test("an explicit pick that breaks a rule is an error, not silently fixed", () => {
  const r = cat.resolve(doc({ picks: { "hair.cut": "hair.cut/buzz", "hair.tie": "hair.tie/ponytail" } }));
  const msgs = r.issues.filter((i) => i.level === "error").map((i) => i.message).join("\n");
  assert.match(msgs, /requires tag:long/); assert.match(msgs, /excludes hair.cut\/buzz/);
});

test("keel.character@1 round-trips through the codec byte for byte; the id is the content address", () => {
  const d = doc({ seed: "42", picks: { "hair.cut": "hair.cut/bob@1", "hair.tie": null }, overrides: { "hair.style.length.back": 0.1234567890123, "hair.style.dye.colour": [0.1, 0.2, 0.30000000000000004] } });
  const bytes = encodeCharacter(d);
  const back = decodeCharacter(bytes);
  assert.deepEqual(back, d);
  assert.deepEqual(encodeCharacter(back), bytes);
  assert.equal(characterId(back), characterId(d));
  assert.notEqual(characterId({ ...d, seed: "43" }), characterId(d));
  assert.ok(manifest.contents?.schemas?.some((s) => s.id === "keel/character@1"));
});

test("decompose -> resolve -> assemble rebuilds a record exactly, with present/null sub-records", () => {
  for (const rec of [{ style: { cut: "long", length: { back: 0.5 }, tie: "ponytail", dye: null } }, { style: { cut: "buzz", length: { back: 0.005 }, tie: "none", dye: { colour: [0.7, 0.1, 0.3] } } }]) {
    const d = cat.decompose({ hair: rec }, "f");
    const out = cat.assemble(cat.resolve(decodeCharacter(encodeCharacter(d))));
    assert.equal(JSON.stringify(out.hair), JSON.stringify(rec));
  }
  const d = cat.decompose({ hair: { style: { cut: "long", length: { back: 0.5 }, tie: "ponytail", dye: null } } }, "f");
  assert.equal(d.picks["hair.style"], "hair.style/long-ponytail@1", "the named style covers cut, tie and length");
});

test("a generator-backed section keeps the generator's own record; picks and overrides overlay it", () => {
  const g = createCatalogue([TAXONOMY, toy(true)]);
  const base = { schema: "keel.character@1" as const, engine: "lock", catalogue: g.hash, frame: "f" as const, picks: {}, overrides: {} };
  const r = g.resolve({ ...base, seed: "3" });
  assert.equal(JSON.stringify(g.assemble(r).hair), JSON.stringify({ style: { cut: "bob", length: { back: 0.13 }, tie: "none", dye: null } }));
  assert.equal(r.picks["hair.cut"], "hair.cut/bob@1"); assert.equal(r.pickSource["hair.cut"], "inferred");
  const p = g.resolve({ ...base, seed: "3", overrides: { "hair.style.dye.colour": [0, 0, 1] } });
  assert.deepEqual((g.assemble(p).hair as any).style.dye, { colour: [0, 0, 1] });   // an override under a null record makes it present
});

test("stage keys move only for the stage a field feeds (and its children)", () => {
  const a = cat.resolve(doc({ picks: { "hair.cut": "hair.cut/bob" }, overrides: { "hair.style.dye.colour": [0.5, 0, 0] } }));
  const b = cat.resolve(doc({ picks: { "hair.cut": "hair.cut/bob" }, overrides: { "hair.style.dye.colour": [0, 0.5, 0] } }));
  const c = cat.resolve(doc({ picks: { "hair.cut": "hair.cut/buzz" }, overrides: { "hair.style.dye.colour": [0.5, 0, 0] } }));
  const ka = cat.stageKeys(a), kb = cat.stageKeys(b), kc = cat.stageKeys(c);
  assert.notEqual(ka["look.material"], kb["look.material"]);
  for (const s of ["hair.groom", "face.shape", "body.shape", "footwear.last"]) assert.equal(ka[s], kb[s], s);
  assert.notEqual(ka["hair.groom"], kc["hair.groom"]); assert.notEqual(ka["look.headwear"], kc["look.headwear"]);   // headwear reads the groom
  assert.equal(ka["look.material"], kc["look.material"]);
});

test("region distance: zero for the same character, JND-scaled otherwise", () => {
  const a = cat.resolve(doc({ picks: { "hair.cut": "hair.cut/bob" } })), b = cat.resolve(doc({ picks: { "hair.cut": "hair.cut/bob" }, overrides: { "hair.style.length.back": 0.18 } }));
  assert.ok(regionDistances(cat, a, a).every((r) => r.mean === 0));
  const len = regionDistances(cat, a, b).find((r) => r.node === "hair.length")!;
  assert.ok(Math.abs(len.max - 2) < 1e-9, String(len.max));   // 4 cm / 2 cm JND
});

test("portrait run on recorded replies: picks, fit, critic round, provenance, never mintable before approval", async () => {
  const imgs = { images: ["/tmp/p.png"], imageIds: ["photo-1"] }, shot = { images: ["/tmp/r.png"], imageIds: ["render-1"] };
  const rec = (step: string, ids: string[], text: string): Fixture => ({ key: fixtureKey({ step, imageIds: ids }), step, prompt: "", text, route: "test", recordedBy: "test" });
  const fx = [
    rec("classify", ["photo-1"], 'Sure. {"picks": {"hair.cut": {"recipe": "hair.cut/long", "confidence": 0.9, "evidence": "ends at mid-back"}, "hair.tie": {"recipe": "hair.tie/ponytail", "confidence": 0.8, "evidence": "tail behind"}, "hair.style": {"recipe": null, "confidence": 0, "evidence": ""}}}'),
    rec("fit", ["photo-1"], '{"values": {"hair.style.length.back": {"value": 0.47, "confidence": 0.6}, "hair.style.dye.colour": {"value": [2, 0, 0], "confidence": 0.5}}}'),
    rec("critic:0", ["photo-1", "render-1"], '{"regions": {"hair.length": {"score": 5, "issues": ["a little long"], "adjust": {"hair.style.length.back": 0.42}}, "hair.cut": {"score": 8}}}'),
    rec("critic:1", ["photo-1", "render-1"], '{"regions": {"hair.length": {"score": 8}, "hair.cut": {"score": 8}}}'),
  ];
  const res = await runPortrait({ ...imgs, frame: "f", seed: null, notes: "" }, { cat, transport: fixtureTransport(fx), render: async () => shot, engine: "lock", retention: { mode: "until-approval" } });
  assert.equal(res.doc.picks["hair.cut"], "hair.cut/long@1");
  assert.equal(res.doc.overrides["hair.style.length.back"], 0.42);
  assert.deepEqual(res.doc.overrides["hair.style.dye.colour"], [1, 0, 0], "clamped into range");
  assert.equal(res.provenance.rounds, 2);
  assert.equal(res.provenance.nodes.find((n) => n.node === "hair.tie")!.origin, "default");
  assert.equal(res.provenance.nodes.find((n) => n.node === "hair.cut")!.origin, "tuned");   // the dye colour sits under hair.cut in this toy
  assert.equal(res.provenance.nodes.find((n) => n.node === "hair.length")!.origin, "fitted");
  assert.ok(!JSON.stringify(res).includes("/tmp/p.png") && !JSON.stringify(res.doc).includes("photo-1"), "no photo reference in the result");
  assert.equal(mintable(res), false);
  assert.equal(mintable(approve(res, "owner")), true);
  assert.equal(retentionDue({ mode: "until-approval" }, 0, 1, false), false);
  assert.equal(retentionDue({ mode: "days", days: 2 }, 0, 3 * 86400000, false), true);
});

test("seed priors (SYSTEM.md §10): a source per prior, amber when unverified or missing, in priors() and resolve", () => {
  const tat = (prior?: object, slug = "fine-line"): Pack => ({
    id: "toy-tattoo", owner: "tattoo", version: "1.0.0", description: "toy tattoos",
    primitives: [{ id: "tattoo.family", node: "skin.tattoo", owner: "tattoo", type: { kind: "enum", values: ["none", "fine-line", "traditional"] }, default: { any: { kind: "weighted", values: [["none", 2], ["fine-line", 1]] } }, stage: "tattoo.layout", description: "style family", vis128: "medium", tier: "core", prior: { verified: "Pew 2023 table 1: 32 % of US adults have a tattoo" } }],
    recipes: [{ id: `skin.tattoo/${slug}`, version: 1, node: "skin.tattoo", owner: "tattoo", description: "fine line", tags: [], features: ["thin single-needle lines"], sets: { "tattoo.family": "fine-line" }, rarity: { f: 1, m: 1 }, status: "live", ...(prior ? { prior } : {}) } as Pack["recipes"] extends readonly (infer R)[] | undefined ? R : never],
  });
  const ok = createCatalogue([TAXONOMY, tat({ derived: "share of fine line among tattooed adults, from the families table" })]);
  assert.deepEqual(ok.priors().map((r) => r.status), ["ok", "ok"]);
  const un = createCatalogue([TAXONOMY, tat({ unverified: "studio estimate" })]);
  assert.equal(un.priors().find((r) => r.kind === "recipe")!.status, "amber");
  const r = un.resolve({ schema: "keel.character@1", engine: "lock", catalogue: un.hash, frame: "f", seed: null, picks: { "skin.tattoo": "skin.tattoo/fine-line" }, overrides: {} });
  assert.deepEqual(r.issues.filter((i) => i.level === "amber").map((i) => i.where), ["picks.skin.tattoo"]);
  assert.match(r.issues.find((i) => i.level === "amber")!.message, /UNVERIFIED: studio estimate/);
  const missing = createCatalogue([TAXONOMY, tat()]);
  assert.match(missing.priors().find((x) => x.kind === "recipe")!.provenance, /MISSING/);
  const e = (() => { try { createCatalogue([TAXONOMY, tat({ verified: "a", unverified: "b" })]); } catch (x) { return x as CatalogueError; } })()!;
  assert.match(e.problems.join("\n"), /prior must name exactly one/);
});

test("standing flags are listed and carried into the issue; draft fields are never seeded or fitted", () => {
  const flagged: Pack = { id: "toy-flag", owner: "hair", version: "1.0.0", description: "toy flag", primitives: [
    { id: "hair.style.gloss", node: "hair.cut", owner: "hair", type: { kind: "number", lo: 0, hi: 9, unit: "" }, default: { any: { kind: "const", value: 9.26 } }, stage: "hair.groom", description: "gloss", vis128: "high", tier: "core", flag: { level: "red", owner: "hair", issue: "seeds above hi" } }] };
  const c = createCatalogue([TAXONOMY, WARDROBE_PACK, toy(), flagged]);
  assert.deepEqual(c.flags(), [{ id: "hair.style.gloss", node: "hair.cut", level: "red", issue: "seeds above hi", owner: "hair" }]);
  const r = c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: 1, picks: {}, overrides: { "hair.style.gloss": 9.26 } });
  const e = r.issues.find((i) => i.where === "hair.style.gloss")!;
  assert.equal(e.level, "error"); assert.match(e.message, /red flag, hair: seeds above hi/);
  assert.equal(c.primitive("wardrobe.outer.closure")!.status, "draft"); assert.equal(c.primitive("wardrobe.outer.sleeve")!.status, "draft"); assert.equal(c.primitive("wardrobe.outer.sleeveLen")!.status, "draft");
  assert.ok(!fitTargets(c, r.values).some((p) => p.id === "wardrobe.outer.closure"));
  assert.ok(!r.values.has("wardrobe.outer.closure"));
});

test("hem legality (SYSTEM.md 9.x): straight/relaxed/baggy only over-break or stack; draft fields", () => {
  const c = createCatalogue([TAXONOMY, WARDROBE_PACK]);
  const r = (fit: string, hem: string) => c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: null, picks: {}, overrides: { "wardrobe.bottom.fit": fit, "wardrobe.bottom.hem": hem } }).issues.filter((i) => i.where === "wardrobe.bottom.hem");
  assert.equal(r("baggy", "tucked").length, 1);
  assert.match(r("straight", "cropped")[0]!.message, /not legal when wardrobe.bottom.fit is "straight"/);
  assert.deepEqual(r("baggy", "stack"), []);
  assert.deepEqual(r("skinny", "tucked"), []);
  assert.ok(c.primitive("wardrobe.bottom.hem")!.valid!.checker.includes("Driver.pants()"));
  assert.equal(c.primitive("wardrobe.bottom.fit")!.status, "draft");
  assert.equal(c.primitive("wardrobe.bottom.break")!.status, "draft");
  assert.equal(c.priors().find((p) => p.id === "wardrobe.bottom.break")!.status, "amber");
  assert.deepEqual((c.primitive("wardrobe.bottom.fit")!.type as { values: string[] }).values, ["skinny", "slim", "straight", "baggy"]);
});

test("Her's shoe pool (SYSTEM.md 9.y): families + variance primitives, draft (never seeded), sandal cannot take a tucked hem", async () => {
  const { FOOTWEAR_POOL_PACK, HER_SHOE_POOL } = await import("@keel-engine/entity/character-catalogue");
  const c = createCatalogue([TAXONOMY, WARDROBE_PACK, FOOTWEAR_POOL_PACK]);
  const fam = c.recipesOf("footwear.family");
  assert.deepEqual(fam.map((r) => [r.id, r.rarity.f, r.rarity.m, r.status]), Object.keys(HER_SHOE_POOL).map((k) => [`footwear.family/${k}`, 0, 0, "draft"]));   // scoped to Her (SKYWAY), not frame f
  assert.deepEqual(c.primitivesOf("footwear.family").map((p) => [p.id, p.status]), [["footwear.family", "draft"], ["footwear.pool.soleFront", "draft"], ["footwear.pool.soleStyle", "draft"], ["footwear.pool.closure", "draft"], ["footwear.pool.tint", "draft"], ["footwear.pool.material", "draft"]]);
  assert.deepEqual(c.recipe("footwear.family/platform-sandal")!.bias!["footwear.pool.closure"], { kind: "weighted", values: [["strap", 1], ["buckle", 1]] });
  assert.equal(Object.values(HER_SHOE_POOL).reduce((a, b) => a + b, 0).toFixed(6), "1.000000");
  for (let s = 0; s < 20; s++) assert.ok(!c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: s, picks: {}, overrides: {} }).values.has("footwear.family"));
  const r = c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: null, picks: { "footwear.family": "footwear.family/platform-sandal" }, overrides: { "wardrobe.bottom.fit": "skinny", "wardrobe.bottom.hem": "tucked" } });
  assert.equal(r.issues.filter((i) => i.where === "footwear.family" && i.level === "error").length, 1);
});

test("piercings and jewellery pieces (SYSTEM.md §10.1-10.2): draft, rarity 0, no frame gates, cluster links, toe rings need a sandal", async () => {
  const m = await import("@keel-engine/entity/character-catalogue");
  const c = createCatalogue([TAXONOMY, WARDROBE_PACK, m.FOOTWEAR_POOL_PACK, m.PIERCINGS_PACK]);
  const prims = c.primitives.filter((p) => p.id.startsWith("jewellery."));
  assert.equal(prims.length, Object.values(m.PIERCING_SITES).flat().length + 2 + 7);
  assert.ok(prims.every((p) => p.status === "draft"));   // never seeded while draft, defaults or not
  const seeded = c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: 4, picks: {}, overrides: {} });
  assert.ok(![...seeded.values.keys()].some((k) => k.startsWith("jewellery.")));
  // the jewellery engineer's model: presentation tilts the cluster softly, crossover 0.15, every cluster open to every frame
  const cl = c.primitive("jewellery.piercings.cluster")!;
  for (const fr of ["f", "m"] as const) {
    const w = (cl.default![fr] as { values: [string, number][] }).values;
    assert.ok(w.every(([, x]) => x > 0)); assert.ok(Math.abs(w.reduce((a, [, x]) => a + x, 0) - 1) < 1e-4);
  }
  assert.equal((c.primitive("jewellery.piercings.crossover")!.default!.any as { value: number }).value, 0.15);
  // only the sourced aggregates are verified; the per-site rates are unverified model outputs
  assert.deepEqual([m.SOURCED_AGGREGATES.nonLobe.f, m.SOURCED_AGGREGATES.nonLobe.m, m.SOURCED_AGGREGATES.lobeEverWomen.f], [0.146, 0.051, 0.815]);
  assert.ok(c.primitivesOf("accessories.jewellery.piercings").every((p) => !p.prior || "unverified" in p.prior));
  assert.ok(!c.flags().some((f) => f.id === "jewellery.piercings.lobe"));   // lobe gap closed by jewellery 58a3c554 (82.4 % vs 81.5 %)
  const fNone = (cl.default!.f as { values: [string, number][] }).values.find(([k]) => k === "none")![1];
  assert.ok(Math.abs(fNone - (0.85 * 0.02 + 0.15 * 0.34)) < 1e-4);
  const helix = c.primitive("jewellery.piercings.helix")!;
  assert.ok((helix.default!.m as { values: [string, number][] }).values.some(([k, x]) => k !== "none" && x > 0));   // men can draw it: soft, never gated
  assert.ok(!prims.some((p) => /orientation|gay|sexual/i.test(p.id + p.description)));
  const rs = c.recipesOf("accessories.jewellery.piercings");
  assert.deepEqual(rs.map((r) => r.id.split("/")[1]), ["minimal", "traditional", "alt-punk", "maximalist"]);
  assert.ok(rs.every((r) => r.status === "draft" && r.rarity.f === 0 && r.rarity.m === 0 && !(r.requires ?? []).length));
  assert.ok(rs.find((r) => r.id.endsWith("/alt-punk"))!.tags.includes("tattoo:blackwork"));
  assert.deepEqual((rs.find((r) => r.id.endsWith("/alt-punk"))!.bias!["jewellery.material"] as { values: [string, number][] }).values.map((v) => v[0]), ["steel", "titanium", "black", "acrylic", "silicone"]);
  const toe = (fam: string) => c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "m", seed: null, picks: { "footwear.family": `footwear.family/${fam}` }, overrides: { "jewellery.toeRings.count": 2 } }).issues.filter((i) => i.where === "jewellery.toeRings.count");
  assert.equal(toe("pink-platform").length, 1);
  assert.deepEqual(toe("platform-sandal"), []);
  assert.ok(c.priors().filter((p) => p.id.startsWith("jewellery.") || p.node === "accessories.jewellery.piercings").every((p) => p.status === "amber"));
});

test("necklace layer (SYSTEM.md §10.3): over/under a layer, draft, gated by neckline and closure, choker rule, soft unverified priors", async () => {
  const m = await import("@keel-engine/entity/character-catalogue");
  const c = createCatalogue([TAXONOMY, WARDROBE_PACK, m.NECKLACE_LAYER_PACK]);
  const p = c.primitive("jewellery.necklace.layer")!;
  assert.equal(p.status, "draft"); assert.ok(p.prior && "unverified" in p.prior); assert.match(p.valid!.rule, /choker|on the skin/);
  for (const n of ["wardrobe.top.neckline", "wardrobe.top.necklineDepth"]) assert.equal(c.primitive(n)!.status, "draft");
  const rs = c.recipesOf("accessories.jewellery.necklace.layer");
  assert.deepEqual(rs.map((r) => r.sets["jewellery.necklace.layer"]), [...m.NECKLACE_LAYER_STATES]);
  assert.ok(rs.every((r) => r.status === "draft" && r.rarity.f === 0 && r.rarity.m === 0 && r.valid));
  const seeded = c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: 9, picks: {}, overrides: {} });
  assert.ok(!seeded.values.has("jewellery.necklace.layer"));   // never seeded while draft
  const iss = (o: Record<string, string>) => c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: null, picks: {}, overrides: o }).issues.filter((i) => i.where === "jewellery.necklace.layer" && i.level === "error");
  assert.deepEqual(c.primitive("wardrobe.top.neckline")!.type, { kind: "enum", values: ["crew", "v-neck", "scoop"] });   // the clothing engineer's NecklineRecipe.kind
  assert.equal(iss({ "jewellery.necklace.layer": "over:outer", "wardrobe.outer.closure": "open" }).length, 1);      // an open jacket has no front to rest on
  // the seeding signal for an open jacket: still a draw, on or inside the top
  assert.deepEqual(m.legalNecklaceLayers({ outer: true, closure: "open" }), ["under:top", "over:top"]);
  for (const v of ["under:top", "over:top"]) assert.equal(iss({ "jewellery.necklace.layer": v, "wardrobe.outer.closure": "open" }).length, 0);
  assert.deepEqual(m.legalNecklaceLayers({}), ["under:top", "over:top"]);
  // a stand collar (Her's open jacket) keeps over:outer: riding the collar's back, through the open front
  assert.deepEqual(m.legalNecklaceLayers({ outer: true, closure: "open", collar: "stand" }), ["under:top", "over:top"]);   // owner: not offered by default
  assert.deepEqual(m.legalNecklaceLayers({ outer: true, closure: "open", collar: "stand", design: "statement" }), ["under:top", "over:top"]);   // nor to a seed
  assert.deepEqual(m.legalNecklaceLayers({ outer: true, closure: "open", collar: "stand", design: "statement", explicit: true }), ["under:top", "over:top", "over:outer"]);
  // owner call: a stand collar or a closed neck hides the chain by default
  assert.equal(m.defaultNecklaceLayer({ outer: true, closure: "open", collar: "stand" }), "under:top");
  assert.equal(m.defaultNecklaceLayer({ outer: true, closure: "zipped" }), "under:top");
  assert.equal(m.defaultNecklaceLayer({ neckline: "crew" }), "under:top");
  assert.equal(m.defaultNecklaceLayer({ outer: true, closure: "open", neckline: "v-neck" }), null);
  assert.ok(c.recipe("accessories.jewellery.necklace.layer/over-outer")!.tags.includes("explicit-only"));
  assert.equal(c.primitive("wardrobe.outer.collar")!.status, undefined);   // confirmed by clothing: live, not draft
  assert.equal(iss({ "jewellery.necklace.layer": "over:outer", "wardrobe.outer.closure": "open", "wardrobe.outer.collar": "stand" }).length, 0);
  assert.equal(iss({ "jewellery.necklace.layer": "under:outer", "wardrobe.outer.closure": "open", "wardrobe.outer.collar": "stand" }).length, 1);
  assert.equal(iss({ "jewellery.necklace.layer": "over:outer", "wardrobe.outer.closure": "open", "wardrobe.outer.collar": "none" }).length, 1);
  assert.equal(m.legalNecklaceLayers({ outer: true, closure: "zipped" }).length, 4);
  assert.equal(iss({ "jewellery.necklace.layer": "over:top", "wardrobe.top.neckline": "v-neck" }).length, 0);   // a V alone is the physics' depth rule, not a resolve gate
  assert.ok(Object.values(m.LAYER_CLUSTER_TILT).every((x) => x > 0));   // soft: every state open to every cluster
  assert.ok(m.LAYER_OVER_BY_DESIGN.pendant > 0.5 && m.LAYER_OVER_BY_DESIGN["fine-chain"] < 0.5 && m.LAYER_OVER_BY_DESIGN.locket === 0.5);
});

test("mouth (speech engineer's MOUTH_PACK): registered in standardPacks, stage face.mouth <- face.shape, skin.tone, all draft, never seeded", async () => {
  const m = await import("@keel-engine/entity/character-catalogue");
  assert.deepEqual([...m.STAGE_GRAPH["face.mouth"]], ["face.shape", "skin.tone"]);
  // performance-slots carries the custom 1/1 prop recipes, whose primitives arrive with the look module (not passed here)
  const c = createCatalogue(m.standardPacks({}).filter((p) => p.id !== "performance-slots"));
  const prims = c.primitives.filter((p) => p.id.startsWith("face.mouth."));
  assert.equal(prims.length, m.MOUTH_PACK.primitives!.length);
  assert.ok(prims.every((p) => p.status === "draft" && p.stage === "face.mouth" && p.prior));
  assert.ok(m.MOUTH_PACK.recipes!.every((r) => r.status === "draft" && r.rarity.f === 0 && r.rarity.m === 0));
  const seeded = c.resolve({ schema: "keel.character@1", engine: "lock", catalogue: c.hash, frame: "f", seed: 3, picks: {}, overrides: {} });
  assert.ok(![...seeded.values.keys()].some((k) => k.startsWith("face.mouth.")));
});
