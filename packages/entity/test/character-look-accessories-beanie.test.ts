// Beanies: sized from the head band, hair compresses under the knit, the knit tents over covered ears, no hair through, seeds.
import { test } from "bun:test";
import assert from "node:assert/strict";
import { STAND_IN_BANDS, studioHead, HAIR_PRESETS, fitBeanie, seedBeanie, beanieKey, beanieMaterialKey, beanieHairThrough, BEANIE_KINDS, BEANIE_SHIPPED, dirOf, type BeanieSpec } from "../src/character-look/accessories/index.ts";

const spec = (o: Partial<BeanieSpec> = {}): BeanieSpec => ({ kind: "cuffed", knit: "rib", colour: "charcoal", circ: 0.5, cuff: 0.07, pitch: 0.005, knitT: 0.003, slouch: 0, pom: 0, ears: "covered", lift: 0, ...o });
const head = (f: "f" | "m", hair = "short") => studioHead(STAND_IN_BANDS[f], HAIR_PRESETS[hair]);

test("every kind fits a head: 0 through skin, no air gap, ears do not pierce the knit", () => {
  for (const f of ["f", "m"] as const) for (const hair of ["buzz", "short", "long", "voluminous"]) for (const kind of BEANIE_KINDS) {
    const h = head(f, hair), b = fitBeanie(spec({ kind, circ: h.bands.head * 0.9, cuff: kind === "watch" ? 0 : 0.06, slouch: kind === "slouch" ? 0.1 : 0, pom: kind === "pom" ? 0.035 : 0, ears: kind === "fisherman" ? "above" : "covered" }), h, { lod: "near" });
    for (const x of b.findings) assert.ok(x.ok || x.rule === "beanie.settle-ms", `${f} ${hair} ${kind}: ${x.rule} ${x.value} vs ${x.limit}`);   // the settle time budget is judged in the findings, not under test load
  }
}, 120000);
test("hair compresses more under a tighter beanie, and a buzz cut compresses nothing", () => {
  const h = head("f", "short");
  const loose = fitBeanie(spec({ circ: h.bands.head * 0.97 }), h), tight = fitBeanie(spec({ circ: h.bands.head * 0.86 }), h);
  assert.ok(tight.info.hairCompress > loose.info.hairCompress + 0.05);
  assert.ok(tight.info.stretch > loose.info.stretch);
  const az = 0.5, el = 1.0;
  assert.ok(tight.info.inner(az, el) < loose.info.inner(az, el) - 0.0005);
});
test("hair stays under the knit: a strand set inside the shell passes, one through the knit is counted", () => {
  const h = head("f", "long"), b = fitBeanie(spec({ circ: h.bands.head * 0.9 }), h);
  const inside = Array.from({ length: 200 }, (_, i) => { const az = i * 0.37, el = 0.5 + (i % 17) * 0.05, r = b.info.inner(az, el) - 0.001, d = dirOf(az, el); return [d[0] * r, d[1] * r, d[2] * r] as const; });
  assert.ok(beanieHairThrough(b, h, inside).ok);
  const through = inside.map((p) => [p[0] * 1.03, p[1] * 1.03, p[2] * 1.03] as const);
  assert.ok(!beanieHairThrough(b, h, through).ok);
  // below the edge strands are free: a point under the edge line outside the shell is not a violation
  const low = [[0.13, -0.09, -0.05] as const];
  assert.ok(beanieHairThrough(b, h, low).ok);
});
test("a covered ear tents the knit; above the ear the edge clears it", () => {
  const h = head("m"), cov = fitBeanie(spec({ ears: "covered", circ: h.bands.head * 0.9 }), h), abv = fitBeanie(spec({ ears: "above", circ: h.bands.head * 0.9 }), h);
  const az = 1.72, el = -0.04;
  assert.ok(cov.info.inner(az, el) > h.skin(az, el) + 0.004, "knit stands off the skull over the ear");
  assert.ok(abv.info.edgeEl(az) > el + 0.05, "edge above the ear top");
});
test("a slouch's sack clears the head and the pom sits at its tip", () => {
  const h = head("f", "medium"), b = fitBeanie(spec({ kind: "slouch", cuff: 0, slouch: 0.12, circ: h.bands.head * 0.9 }), h), p = fitBeanie(spec({ kind: "pom", pom: 0.04, circ: h.bands.head * 0.9 }), h);
  assert.equal(b.parts.length, 2, "knit + the fibre halo"); assert.equal(p.parts.length, 3, "knit + the fibre halo + the pom");
  let min = Infinity;
  const m = b.parts[0]!;
  for (let i = 0; i < m.pos.length; i += 3) { const x = m.pos[i]!, y = m.pos[i + 1]!, z = m.pos[i + 2]!, r = Math.hypot(x, y, z), az = Math.atan2(x, z), el = Math.asin(y / r); if (el > b.info.crownEl + 0.02) min = Math.min(min, r - (h.skin(az, el) + h.hair(az, el) * (1 - b.info.hairCompress))); }
  assert.ok(min > -0.008, `sack inside the head by ${min}`);   // (the junction rows may dip a few mm: the dome covers them)
}, 60000);
test("seeds: deterministic, sized to the head, kinds vary with presentation but cross over, keys split geometry from colour", () => {
  const a = Array.from({ length: 600 }, (_, i) => seedBeanie(i, { frame: "f", headCirc: 0.55 })), c = Array.from({ length: 600 }, (_, i) => seedBeanie(i, { frame: "f", headCirc: 0.55 }));
  assert.deepEqual(a, c);
  const some = a.filter(Boolean) as BeanieSpec[];
  assert.ok(BEANIE_SHIPPED.length === 0 ? some.length === 0 : some.length > 15 && some.length < 140, `${some.length}`);
  for (const s of some) { const r = s.circ / 0.55; assert.ok(r >= 0.84 && r <= 0.93, `${r}`); }
  const m = Array.from({ length: 900 }, (_, i) => seedBeanie(i, { frame: "m", headCirc: 0.575 })).filter(Boolean) as BeanieSpec[];
  assert.ok([...some, ...m].every((s) => BEANIE_SHIPPED.includes(s.kind)), "the pool ships only kinds that passed the critic round");
  const h = head("f"), s0 = spec();
  assert.equal(beanieKey(s0, h), beanieKey({ ...s0, colour: "navy" }, h));
  assert.notEqual(beanieMaterialKey(s0), beanieMaterialKey({ ...s0, colour: "navy" }));
  assert.notEqual(beanieKey(s0, h), beanieKey(s0, head("f", "long")), "the hair volume is an input of the fit");
});

test("an empty pool rolls no beanie, and does not move any other labelled draw", async () => {
  const { choiceStream } = await import("../src/seed-scheme.ts");
  for (let i = 0; i < 400; i++) {
    const other = choiceStream(i, "accessories.glasses", { scheme: "v1" }).f();
    assert.equal(seedBeanie(i, { frame: "f", headCirc: 0.55, pool: [] }), null);
    assert.equal(seedBeanie(i, { frame: "m", headCirc: 0.575, pool: [] }), null);
    assert.equal(choiceStream(i, "accessories.glasses", { scheme: "v1" }).f(), other);
  }
  assert.equal(BEANIE_SHIPPED.length, 0, "no kind has passed the critic round yet");
  // a pool that names a kind rolls only that kind (with the wear odds raised so some seeds draw one)
  const fish = Array.from({ length: 900 }, (_, i) => seedBeanie(i, { frame: "m", headCirc: 0.575, cold: 6, pool: ["fisherman"] })).filter(Boolean) as BeanieSpec[];
  assert.ok(fish.length > 0 && fish.every((s) => s.kind === "fisherman"));
});
