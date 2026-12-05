// character-look: the pigment model's calibration, dye physics, seeded determinism and field independence, rarity,
// stage keys (a colour never rebuilds geometry), the saved recipes, the validator and the commission vocabulary.
import assert from "node:assert/strict";
import test from "node:test";
import {
  CUTICLE, DYE_COLOURS, HER_LOOK, HIM_LOOK, NATURAL_SHADES, colourOfMelanin, commissionPins, fitEyewear, eyewear, irisColour, EYE_COLOURS,
  lookOf, lookStages, lstar, melaninOfColour, outlinePoints, placementMask, strandColour, validateLook, HER_AVIATOR, SHAPE_OUTLINES,
  type CharacterLook, type HairDye, type HairPigment,
} from "../src/character-look/index.ts";

const P = (eu: number, pheo: number, o: Partial<HairPigment> = {}): HairPigment => ({ melanin: { eu, pheo }, grey: 0, sun: 0, jitter: 0, ...o });
const Y = (c: readonly number[]) => 0.2126 * c[0]! + 0.7152 * c[1]! + 0.0722 * c[2]!;

test("pigment: black is the cuticle's neutral floor; shades order by value; reds are red", () => {
  const black = colourOfMelanin(NATURAL_SHADES.black);
  for (const v of black) assert.ok(Math.abs(v - CUTICLE) < 0.0015, `black ${black}`);
  const order = ["blue-black", "black", "dark-brown", "medium-brown", "light-brown", "dark-blonde", "blonde", "light-blonde", "platinum"] as const;
  for (let i = 1; i < order.length; i++) assert.ok(Y(colourOfMelanin(NATURAL_SHADES[order[i]!])) > Y(colourOfMelanin(NATURAL_SHADES[order[i - 1]!])), order[i]);
  for (const r of ["ginger", "copper", "auburn"] as const) { const c = colourOfMelanin(NATURAL_SHADES[r]); assert.ok(c[0] > 2 * c[1] && c[1] > c[2], `${r} ${c}`); }
  // the film's own blacks sit in range: his buzz [0.006..0.012]
  assert.ok(colourOfMelanin(NATURAL_SHADES["soft-black"])[0] < 0.012);
});

test("pigment: a measured colour fits back to melanin (the commission's photo colour)", () => {
  for (const name of ["dark-brown", "chestnut", "golden-blonde", "copper", "light-brown"] as const) {
    const c = colourOfMelanin(NATURAL_SHADES[name]);
    const back = colourOfMelanin(melaninOfColour(c));
    for (let i = 0; i < 3; i++) assert.ok(Math.abs(Math.sqrt(back[i]!) - Math.sqrt(c[i]!)) < 0.03, `${name} ch${i} ${back[i]} vs ${c[i]}`);
  }
});

test("dye: unlifted blue on black barely shows; lifted it is blue; fade washes it toward the lifted base", () => {
  const black = P(5.5, 0.1);
  const dye = (o: Partial<HairDye>): HairDye => ({ colour: DYE_COLOURS.blue, lift: 0, deposit: 1, fade: 0, glow: 0, placement: "full", params: [0.5, 0.5, 0.5, 0], regrowth: 0, ...o });
  const raw = strandColour(black, dye({}), 0.5, 1), lifted = strandColour(black, dye({ lift: 0.97 }), 0.5, 1), faded = strandColour(black, dye({ lift: 0.97, fade: 0.8 }), 0.5, 1);
  assert.ok(Y(raw) < 0.012, `unlifted ${raw}`);
  assert.ok(lifted[2] > 2.5 * lifted[0] && lifted[2] > 0.08, `lifted ${lifted}`);
  assert.ok(Y(faded) > Y(lifted), "faded dye shows more of the bleached base");
  // on a white base a dye gives its own colour
  const w = strandColour(P(0, 0), dye({ colour: DYE_COLOURS.pink, lift: 1 }), 0.5, 1);
  for (let i = 0; i < 3; i++) assert.ok(Math.abs(w[i]! - DYE_COLOURS.pink[i]!) < 0.01, `pink ${w}`);
});

test("sun-lightening: tips lighter and warmer than roots", () => {
  const p = P(0.6, 0.2, { sun: 0.6 });
  const root = strandColour(p, null, 0, 0), tip = strandColour(p, null, 1, 0);
  assert.ok(Y(tip) > 1.5 * Y(root));
  assert.ok(tip[0] / tip[2] > 0.9 * (root[0] / root[2]) || tip[0] > root[0]);
});

test("placements: ombre rises along the lengths, money pieces sit at the front, peekaboo underneath", () => {
  const d = (placement: HairDye["placement"], params: HairDye["params"] = [0.5, 0.3, 0.5, 0.2]): HairDye => ({ colour: DYE_COLOURS.pink, lift: 1, deposit: 1, fade: 0, glow: 0, placement, params, regrowth: 0 });
  assert.ok(placementMask(d("ombre"), [0, 0.06, 0], 0.1, 1, 0.5) < 0.05 && placementMask(d("ombre"), [0, 0.06, 0], 0.95, 1, 0.5) > 0.95);
  assert.ok(placementMask(d("money-pieces"), [0.03, 0.04, 0.08], 0.5, 1, 0.5) > 0.5);
  assert.equal(placementMask(d("money-pieces"), [0.0, 0.06, -0.08], 0.5, 1, 0.5), 0);
  assert.ok(placementMask(d("peekaboo"), [0.05, -0.06, -0.06], 0.5, 0.1, 0.5) > 0.5);
  assert.equal(placementMask(d("peekaboo"), [0.0, 0.09, 0.02], 0.5, 1, 0.5), 0);
  const regrow: HairDye = { ...d("full"), regrowth: 0.03 };
  assert.equal(placementMask(regrow, [0, 0.06, 0], 0.02, 1, 0.5), 0);
  assert.equal(placementMask(regrow, [0, 0.06, 0], 0.5, 1, 0.5), 1);
});

test("iris: browns are brown, blues blue, greens green; the saved irises are explicit", () => {
  const b = irisColour(EYE_COLOURS["dark-brown"].outer), bl = irisColour(EYE_COLOURS.blue.outer), g = irisColour(EYE_COLOURS.green.outer), gr = irisColour(EYE_COLOURS.grey.outer);
  assert.ok(b[0] > b[1] && b[1] > b[2], `brown ${b}`);
  assert.ok(bl[2] > bl[1] && bl[1] > bl[0], `blue ${bl}`);
  assert.ok(g[1] > g[0] && g[1] > g[2], `green ${g}`);
  assert.ok(Math.max(...gr) - Math.min(...gr) < 0.04, `grey ${gr}`);
  assert.equal(HER_LOOK.eyes.mode, "rgb");
});

test("lookOf: deterministic, and pinning one section never moves another", () => {
  for (const seed of ["0x1", "0xbeef", "token-77"]) {
    const a = lookOf(seed, { frame: "f" }), b = lookOf(seed, { frame: "f" });
    assert.deepEqual(a, b);
    const pinned = lookOf(seed, { frame: "f" }, { eyes: HER_LOOK.eyes, eyewear: null });
    assert.deepEqual(pinned.hair, a.hair);
    assert.deepEqual(pinned.hands, a.hands);
    assert.deepEqual(pinned.makeup, a.makeup);
    assert.equal(pinned.eyewear, null);
  }
});

test("rarity: natural looks common, unnatural rare, heterochromia ~1%", () => {
  const N = 3000;
  let dyed = 0, unnatural = 0, het = 0, sector = 0, glasses = 0, polished = 0, contacts = 0, grey = 0;
  const unnaturalSet = new Set(Object.values(DYE_COLOURS).map((c) => c.join()));
  for (let i = 0; i < N; i++) {
    const l = lookOf(`seed-${i}`, { frame: i % 2 ? "f" : "m" });
    if (l.hair.dye) { dyed++; if (unnaturalSet.has(l.hair.dye.colour.join())) unnatural++; }
    if (l.eyes.mode === "iris" && l.eyes.iris.otherEye) het++;
    if (l.eyes.mode === "iris" && l.eyes.iris.sector) sector++;
    if (l.eyes.contacts) contacts++;
    if (l.eyewear) glasses++;
    if (l.hands.polish.kind !== "none") polished++;
    if (l.hair.colour.mode === "pigment" && l.hair.colour.pigment.grey > 0.5) grey++;
  }
  const pct = (n: number) => (100 * n) / N;
  console.log(`rarity over ${N}: dyed ${pct(dyed).toFixed(1)}% (unnatural ${pct(unnatural).toFixed(1)}%), complete heterochromia ${pct(het).toFixed(2)}%, sectoral ${pct(sector).toFixed(2)}%, contacts ${pct(contacts).toFixed(2)}%, eyewear ${pct(glasses).toFixed(1)}%, polish ${pct(polished).toFixed(1)}%, silver/white hair ${pct(grey).toFixed(1)}%`);
  assert.ok(pct(dyed) > 29 && pct(dyed) < 39);   // (a neon city: about a third dyed, ~60 % of those unnatural)
  assert.ok(pct(unnatural) > 16 && pct(unnatural) < 24);
  assert.ok(pct(het) > 0.4 && pct(het) < 1.8);
  assert.ok(pct(glasses) > 28 && pct(glasses) < 42);
});

test("spread: any dozen consecutive token ids show the whole range (blacks, browns, blondes, reds, greys, 2-3 unnatural dyes)", () => {
  const unnaturalSet = new Set(Object.values(DYE_COLOURS).map((c) => c.join()));
  const group = (shade: string) => /black|darkest/.test(shade) ? "black" : /brown|chestnut/.test(shade) ? "brown" : /blonde|platinum/.test(shade) && !/strawberry/.test(shade) ? "blonde" : "red";
  for (const [from, frame] of [[1000, "f"], [2000, "m"], [0, "f"], [4321, "m"], [77777, "f"]] as const) {
    const groups = new Set<string>();
    let unnatural = 0, grey = 0;
    for (let i = from; i < from + 12; i++) {
      const l = lookOf(i, { frame });
      if (l.hair.colour.mode === "pigment") { groups.add(group(l.hair.colour.shade ?? "")); if (l.hair.colour.pigment.grey > 0.03) grey++; }
      if (l.hair.dye && unnaturalSet.has(l.hair.dye.colour.join())) unnatural++;
    }
    assert.equal(groups.size, 4, `${from}: ${[...groups]}`);
    assert.ok(unnatural >= 2 && unnatural <= 3, `${from}: unnatural ${unnatural}`);
    assert.ok(grey >= 1, `${from}: grey ${grey}`);
  }
  // and over the collection the weights hold
  let dyed = 0, unnatural = 0;
  for (let i = 0; i < 3000; i++) { const l = lookOf(i, { frame: i % 2 ? "f" : "m" }); if (l.hair.dye) { dyed++; if (unnaturalSet.has(l.hair.dye.colour.join())) unnatural++; } }
  assert.ok(dyed / 30 > 30 && dyed / 30 < 38 && unnatural / 30 > 17 && unnatural / 30 < 23, `${dyed / 30} ${unnatural / 30}`);
});

test("headwear and beard: seeded for him, a colour never rebuilds; the saved recipes keep her bare head and his cap", () => {
  assert.equal(HER_LOOK.headwear?.kind, "none");
  assert.equal(HIM_LOOK.headwear?.kind, "cap");
  const kinds = new Map<string, number>(), rel = new Map<string, number>();
  for (let i = 0; i < 1200; i++) {
    const l = lookOf(i, { frame: "m" });
    kinds.set(l.headwear!.kind, (kinds.get(l.headwear!.kind) ?? 0) + 1);
    const f = l.hair.facial;
    if (f.mode === "pigment") rel.set(f.dyed ? "dyed" : "other", (rel.get(f.dyed ? "dyed" : "other") ?? 0) + 1);
    assert.equal(lookOf(i, { frame: "f" }).headwear!.kind, "none");
  }
  for (const k of ["none", "cap", "beanie"]) assert.ok((kinds.get(k) ?? 0) > 200, `${k} ${kinds.get(k)}`);
  assert.ok((rel.get("dyed") ?? 0) > 20);
  const a = lookOf(5, { frame: "m" }, { headwear: { kind: "beanie", colour: [0.5, 0, 0] } });
  const b = { ...a, headwear: { kind: "beanie" as const, colour: [0, 0, 0.5] as const } };
  assert.equal(lookStages(a).headwear, lookStages(b).headwear);
  assert.notEqual(lookStages(a).material, lookStages(b).material);
});

test("stages: a colour change leaves the nail and eyewear keys alone; a shape change only its own", () => {
  const a = lookOf("0x42", { frame: "f" }, { eyewear: eyewear("wayfarer", "tortoise", "smoke") });
  const recolour: CharacterLook = { ...a, hair: { ...a.hair, dye: { colour: DYE_COLOURS.teal, lift: 1, deposit: 1, fade: 0, glow: 0, placement: "full", params: [0.5, 0.5, 0.5, 0], regrowth: 0 } }, eyewear: { ...a.eyewear!, lens: HER_AVIATOR.lens, frame: HER_AVIATOR.frame } };
  const ka = lookStages(a), kb = lookStages(recolour);
  assert.notEqual(ka.material, kb.material);
  assert.equal(ka.nails, kb.nails);
  assert.equal(ka.eyewear, kb.eyewear);
  const reshape: CharacterLook = { ...a, hands: { ...a.hands, nails: { shape: "stiletto", length: 0.009, thumb: 0.007 } } };
  const kc = lookStages(reshape);
  assert.equal(kc.material, ka.material);
  assert.equal(kc.eyewear, ka.eyewear);
  assert.notEqual(kc.nails, ka.nails);
});

test("saved recipes carry today's values exactly", () => {
  assert.deepEqual(HER_LOOK.hands.polish.colour, [0.28, 0.004, 0.025]);
  assert.equal(HER_LOOK.hands.polish.gloss * 4, 4);
  assert.equal(HIM_LOOK.hands.polish.gloss * 4, 0.35);
  assert.equal(HER_LOOK.hands.nails.length, 0.0072);
  assert.equal(HER_LOOK.hands.nails.thumb, 0.0055);
  assert.equal(HER_LOOK.eyewear?.legacy, "her-aviator");
  assert.equal(HIM_LOOK.eyewear?.legacy, "him-round");
});

test("eyewear: the aviator outline reproduces driver.ts AVIATOR; fit sizes the bridge from the nose", () => {
  // driver.ts AVIATOR, verbatim
  const ref: [number, number][] = [];
  for (let i = 0; i < 200; i++) {
    const t = (i / 200) * Math.PI * 2, c = Math.cos(t), s = Math.sin(t), p = 4.6;
    const se = (v: number) => Math.sign(v) * Math.abs(v) ** (2 / p);
    let x = se(c) * (c > 0 ? 0.0285 : 0.0275), y = se(s) * (s > 0 ? 0.0213 : 0.0217);
    y += 0.0085 * Math.max(0, -c) ** 1.6 * Math.max(0, -s) ** 1.4;
    x += 0.003 * Math.max(0, -c) * Math.max(0, -s) ** 2;
    y += 0.0016 * c * Math.max(0, s) ** 2;
    ref.push([x, y]);
  }
  assert.deepEqual(outlinePoints(SHAPE_OUTLINES.aviator), ref);
  const head = { halfW: 0.071, noseHalf: 0.0075, eye: [0.031, 0.019, 0.078] as const };
  const f = fitEyewear(eyewear("wayfarer", "black-acetate", "smoke"), head);
  assert.ok(f.bridge > 0.016 && f.bridge < 0.022, `bridge ${f.bridge}`);
  assert.ok(Math.abs(f.width / 2 - head.halfW) < 0.01, `width ${f.width}`);
  assert.ok(f.centre[0] > 0.025 && f.centre[0] < 0.04);
});

test("validator: a seeded look is re-tuned, never the skin; a pinned look is only reported", () => {
  const skin = [0.52, 0.35, 0.25] as const;
  const look = lookOf("x", { frame: "f" }, { hair: { colour: { mode: "pigment", pigment: P(0.035, 0.035) }, dye: null } });
  assert.ok(validateLook(look, skin).issues.some((i) => i.check === "hair-vs-skin"), "a light blonde on fair skin fails unfixed");
  const r = validateLook(look, skin, { fix: true });
  assert.ok(r.numbers["hairSkinL.neutral"]! >= 12 && r.numbers["hairSkinL.film"]! >= 12, JSON.stringify(r.numbers));
  const pinned = validateLook(look, skin, { fix: true, pinned: new Set(["hair"]) });
  assert.deepEqual(pinned.look.hair, look.hair);
  assert.ok(pinned.issues.some((i) => i.check === "hair-vs-skin" && !i.fixed));
  assert.ok(lstar([1, 1, 1]) > 99.9);
});

test("commission: 'dark brown with copper balayage, hazel eyes, almond nude nails, tortoise wayfarers'", () => {
  const pins = commissionPins({
    hair: { shade: "dark-brown", dye: { colour: "copper", placement: "balayage", amount: 0.55, value: 0.45 } },
    eyes: { colour: "hazel" },
    nails: { shape: "almond", length: "medium", polish: { kind: "cream", colour: "nude-beige" } },
    eyewear: { shape: "wayfarer", frame: "tortoise", lens: "clear" },
  });
  const l = lookOf("any", { frame: "f" }, pins);
  assert.equal(l.hair.colour.mode, "pigment");
  assert.equal(l.hair.dye?.placement, "balayage");
  assert.equal(l.hands.nails.shape, "almond");
  assert.equal(l.eyewear?.shape, "wayfarer");
  assert.equal(l.eyes.mode === "iris" && l.eyes.name, "hazel");
});

test("catalogue: every LOOK category registers primitives and recipes, rarity measured from the seeds", async () => {
  const { lookCatalogue } = await import("../src/character-look/catalogue.ts");
  const cat = lookCatalogue(400);
  assert.ok(cat.length >= 8);
  for (const c of cat) { assert.ok(c.primitives.length > 0, c.id); assert.ok(c.recipes.length > 0, c.id); }
  const ids = cat.flatMap((c) => c.recipes.map((r) => r.id));
  assert.equal(new Set(ids).size, ids.length, "recipe ids unique");
  const dyeNone = cat.find((c) => c.id === "look.hair.dye")!.recipes.find((r) => r.id === "look.hair.dye/none")!;
  assert.ok(dyeNone.rarity && dyeNone.rarity.f! > 0.5 && dyeNone.rarity.f! < 0.8);
});
