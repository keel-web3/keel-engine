// [tattoo] The tattoo program: priors against Pew 2023, determinism and field independence, the recipe round trip,
// stage keys, placement (bands, creases, overlap), the raster's bytes, and the distortion maths on known surfaces.
// Each test fails loudly with the numbers when the maths is wrong.
import assert from "node:assert/strict";
import test from "node:test";
import {
  ATLAS_PHONE, MOTIFS, PALETTES, STYLES, STYLE_BANDS, designOf, decodeTattoos, diagnoseTattoos, encodeTattoos, footprint, inkAtlas, inkTile,
  meshStretch, prevalence, proportionCharts, seedTattoos, tattooPack, tattooStages, tattoosOf, triangleStretch, type Chart, type TattooSet,
} from "../src/character-look/index.ts";

const SEG_F = { stature: 1.6285, upperArm: 0.311, forearm: 0.24, hand: 0.18, neck: 0.0848, thigh: 0.407, shank: 0.374, biacromial: 0.365, hipToAcromion: 0.488 };
const SEG_M = { stature: 1.7564, upperArm: 0.337, forearm: 0.262, hand: 0.193, neck: 0.09, thigh: 0.43, shank: 0.4, biacromial: 0.41, hipToAcromion: 0.52 };
const CF = proportionCharts({ sex: "f", seg: SEG_F }), CM = proportionCharts({ sex: "m", seg: SEG_M });

test("priors: seeded prevalence over token ids matches Pew 2023 by sex and age band (within 2 points)", () => {
  for (const [frame, charts] of [["f", CF], ["m", CM]] as const) for (const age of [24, 40, 57, 70]) {
    let n = 0; const N = 1500;
    for (let id = 0; id < N; id++) if (seedTattoos(id, { frame, age, charts })) n++;
    const got = n / N, want = prevalence(frame, age);
    assert.ok(Math.abs(got - want) < 0.02, `${frame} ${age}: ${got.toFixed(3)} seeded vs ${want} prior`);
  }
});

test("priors: the ink knob scales prevalence (1.0 = Pew as-is) and never exceeds 95 %", () => {
  let a = 0, b = 0;
  for (let id = 0; id < 1000; id++) { if (seedTattoos(id, { frame: "f", age: 40, charts: CF, ink: 1 })) a++; if (seedTattoos(id, { frame: "f", age: 40, charts: CF, ink: 3 })) b++; }
  assert.ok(Math.abs(a / 1000 - 0.53) < 0.02, `ink 1: ${a / 1000}`);
  assert.ok(b / 1000 <= 0.951 && b / 1000 > 0.9, `ink 3: ${b / 1000}`);
});

test("priors: more than one given any, about 22/32 (Pew)", () => {
  let any = 0, multi = 0;
  for (let id = 0; id < 3000; id++) { const s = seedTattoos(id, { frame: "f", age: 30, charts: CF }); if (!s) continue; any++; if (s.pieces.length + s.dropped.length > 1) multi++; }
  assert.ok(Math.abs(multi / any - 22 / 32) < 0.04, `multi ${multi}/${any} = ${(multi / any).toFixed(3)}`);
});

test("determinism: the same seed gives the same bytes; designs and atlases are byte-identical", () => {
  for (const id of [3, 17, 123, "0xabc"]) {
    const a = encodeTattoos(seedTattoos(id, { frame: "m", age: 35, charts: CM, ink: 2 }));
    const b = encodeTattoos(seedTattoos(id, { frame: "m", age: 35, charts: CM, ink: 2 }));
    assert.equal(a, b);
  }
  const set = seedTattoos(17, { frame: "m", age: 35, charts: CM, ink: 3 })!;
  const x = inkAtlas(set, ATLAS_PHONE), y = inkAtlas(set, ATLAS_PHONE);
  assert.equal(Buffer.from(x.hero).toString("base64"), Buffer.from(y.hero).toString("base64"));
});

test("recipe: encode / decode round-trips byte for byte; pins override single fields only", () => {
  for (let id = 0; id < 60; id++) {
    const s = seedTattoos(id, { frame: id % 2 ? "m" : "f", age: 22 + (id % 40), charts: id % 2 ? CM : CF, ink: 2 });
    const e = encodeTattoos(s);
    assert.equal(encodeTattoos(decodeTattoos(e)), e, `id ${id}`);
  }
  const ctx = { frame: "m" as const, age: 40, charts: CM, ink: 3 };
  let sid = 0; while ((seedTattoos(sid, ctx)?.pieces.length ?? 0) < 2) sid++;
  const base = seedTattoos(sid, ctx)!;
  const pinned = tattoosOf(sid, ctx, { pieces: [{ age: 1 }] })!;
  assert.equal(pinned.pieces[0]!.age, 1);
  assert.deepEqual({ ...pinned.pieces[0]!, age: base.pieces[0]!.age }, base.pieces[0]);
  for (let i = 1; i < base.pieces.length; i++) assert.deepEqual(pinned.pieces[i], base.pieces[i]);
  assert.equal(tattoosOf(sid, ctx, null), null);
  assert.throws(() => decodeTattoos('{"version":"keel.tattoo@2","pieces":[],"dropped":[]}'));
});

test("stage keys: an age change keeps the design key; a move keeps the ink key", () => {
  let sid = 0; while (!seedTattoos(sid, { frame: "f", age: 40, charts: CF, ink: 3 })?.pieces.length) sid++;
  const s = seedTattoos(sid, { frame: "f", age: 40, charts: CF, ink: 3 })!;
  const k0 = tattooStages(s);
  const aged: TattooSet = { ...s, pieces: s.pieces.map((p) => ({ ...p, age: p.age + 5 })) };
  const moved: TattooSet = { ...s, pieces: s.pieces.map((p) => ({ ...p, centre: [p.centre[0] + 2, p.centre[1]] as const })) };
  assert.equal(tattooStages(aged).design, k0.design); assert.notEqual(tattooStages(aged).ink, k0.ink);
  assert.equal(tattooStages(moved).ink, k0.ink); assert.notEqual(tattooStages(moved).place, k0.place);
});

test("placement: 400 seeded people have no red findings (bands, creases, overlap, chart edges)", () => {
  let pieces = 0;
  for (let id = 0; id < 400; id++) {
    const frame = id % 2 ? "m" : "f", charts = id % 2 ? CM : CF;
    const s = seedTattoos(id, { frame, age: 20 + (id % 50), charts, ink: 3 });
    if (!s) continue;
    pieces += s.pieces.length;
    const red = diagnoseTattoos(s, charts).filter((f) => f.status === "red");
    assert.deepEqual(red.map((f) => `${f.rule}: ${f.message}`), [], `id ${id}`);
  }
  assert.ok(pieces > 300, `pieces ${pieces}`);
});

test("placement: size comes from the body (a bigger forearm gets a bigger piece, in mm)", () => {
  const small = proportionCharts({ sex: "f", seg: { ...SEG_F, stature: 1.5, forearm: 0.215 } }), big = proportionCharts({ sex: "m", seg: { ...SEG_M, stature: 1.9, forearm: 0.29 } });
  let a = 0, b = 0, n = 0;
  for (let id = 0; id < 600; id++) {
    const sa = seedTattoos(id, { frame: "f", age: 30, charts: small, ink: 3 }), sb = seedTattoos(id, { frame: "f", age: 30, charts: big, ink: 3 });
    const pa = sa?.pieces.find((p) => p.region === "forearm-outer"), pb = sb?.pieces.find((p) => p.region === "forearm-outer" && p.style === pa?.style && p.motif === pa?.motif);
    if (!pa || !pb) continue;
    a += Math.max(...pa.size); b += Math.max(...pb.size); n++;
  }
  assert.ok(n > 10 && b / n > (a / n) * 1.08, `mean ${(a / n).toFixed(1)} vs ${(b / n).toFixed(1)} mm over ${n}`);
});

test("diagnose: a crease, an overlap, a scale and a chart-end each go red, with file:line", () => {
  const charts = CF;
  const fore = charts.find((c) => c.id === "forearm" && c.side === "L")!;
  const P = { style: "traditional" as const, motif: "rose", designSeed: 1, palette: "traditional" as const, line: 1.4, region: "forearm-outer" as const, chart: "forearm" as const, side: "L" as const, rotation: 0, age: 1, composition: null, wrap: false };
  const set: TattooSet = { version: "keel.tattoo@1", dropped: [], pieces: [
    { ...P, centre: [20, 0], size: [60, 60] },                    // into the elbow crease
    { ...P, centre: [120, 0], size: [60, 60] }, { ...P, centre: [150, 10], size: [60, 60] },   // overlapping
    { ...P, centre: [120, 120], size: [300, 300] },               // out of band, past the chart's end
  ] };
  const f = diagnoseTattoos(set, charts);
  const red = (rule: string, piece: number) => f.some((x) => x.rule === rule && x.piece === piece && x.status === "red" && /diagnose\.ts:\d+/.test(x.at));
  assert.ok(red("crease", 0), JSON.stringify(f.filter((x) => x.piece === 0)));
  assert.ok(red("overlap", 1), "overlap");
  assert.ok(red("scale.band", 3) && red("seam", 3), "scale / chart end");
  assert.ok(fore.length > 200, "forearm chart length");
  const m = diagnoseTattoos(set, charts, [{ stretch: 1.6, layer: "jacket", showThrough: 0.2 }]);
  for (const r of ["stretch", "layer", "clothing"]) assert.ok(m.some((x) => x.rule === r && x.status === "red"), r);
});

test("distortion: a cylinder's arc-length chart is isometric; a cone mapped with a constant circumference stretches by the radius ratio", () => {
  const R0 = 0.04, R1 = 0.025, L = 0.24, nA = 48, nV = 24;
  const cyl: number[] = [], cone: number[] = [], uvC: number[] = [], uvK: number[] = [], idx: number[] = [];
  for (let j = 0; j <= nV; j++) for (let i = 0; i <= nA; i++) {
    const v = (j / nV) * L, th = (i / nA - 0.5) * Math.PI * 1.6, r = R0 + (R1 - R0) * (j / nV);
    cyl.push(R0 * Math.cos(th), v, R0 * Math.sin(th)); uvC.push(th * R0, v);
    cone.push(r * Math.cos(th), v, r * Math.sin(th)); uvK.push(th * R0, v);   // (wrong on purpose: the top's circumference everywhere)
  }
  for (let j = 0; j < nV; j++) for (let i = 0; i < nA; i++) { const a = j * (nA + 1) + i, b = a + 1, c = a + nA + 1, d = c + 1; idx.push(a, c, b, b, c, d); }
  const all = () => true;
  const c = meshStretch(cyl, idx, uvC, all);
  assert.ok(Math.abs(c.stretch - 1) < 0.01 && Math.abs(c.area[0] - 1) < 0.01 && Math.abs(c.area[1] - 1) < 0.01, `cylinder ${JSON.stringify(c)}`);
  const k = meshStretch(cone, idx, uvK, all);
  assert.ok(Math.abs(k.stretch - R0 / R1) < 0.08, `cone stretch ${k.stretch} vs ${R0 / R1}`);
  const t = triangleStretch([0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0], [2, 0], [0, 1]);
  assert.ok(Math.abs(t.s1 - 2) < 1e-9 && Math.abs(t.s2 - 1) < 1e-9, `triangle ${JSON.stringify(t)}`);
});

test("designs: every style and motif draws ink inside its box, with physical line widths", () => {
  for (const style of STYLES) for (const motif of MOTIFS[style]) {
    const band = STYLE_BANDS[style];
    const d = designOf({ style, motif, seed: 7, palette: band.palettes[0]!, line: band.line[0] }, 80, style === "japanese" ? 100 : 80);
    assert.ok(d.prims.length > 0, `${style}/${motif} empty`);
    const t = inkTile(d, { ppm: 3, age: 2, key: 7 });
    let a = 0; for (let i = 3; i < t.px.length; i += 4) a += t.px[i]!;
    const cover = a / (t.w * t.h);
    assert.ok(cover > 0.004 && cover < 0.97, `${style}/${motif} coverage ${cover}`);
    for (const p of d.prims) if (p.k === "stroke") { const w = typeof p.w === "number" ? p.w : Math.max(...p.w); assert.ok(w < 6, `${style}/${motif} stroke ${w} mm`); }
    for (const p of PALETTES[d.spec.palette]) assert.ok(typeof p === "string");
  }
});

test("charts: a footprint is a rotated rectangle's bound", () => {
  const f = footprint({ centre: [100, 0], size: [20, 60], rotation: Math.PI / 2 });
  assert.ok(Math.abs(f.v1 - f.v0 - 20) < 1e-9 && Math.abs(f.u1 - f.u0 - 60) < 1e-9, JSON.stringify(f));
  const c: Chart | undefined = CF.find((x) => x.id === "neck");
  assert.ok(c && c.across[0]! > 300 && c.across[0]! < 360, `neck ${c?.across}`);
});

test("recipe pins: a piece named only by style and region is placed (in band, no red), and moving a seeded piece re-places it", () => {
  for (const [frame, charts] of [["f", CF], ["m", CM]] as const) for (const style of STYLES) {
    const set = tattoosOf(`pin/${style}`, { frame, charts }, { version: "keel.tattoo@1", pieces: [{ style, region: style === "japanese" ? "forearm-sleeve" : "forearm-outer" }], dropped: [] } as unknown as TattooSet)!;
    assert.equal(set.pieces.length + set.dropped.length, 1, `${frame} ${style}: the pinned piece is neither placed nor dropped`);
    const red = diagnoseTattoos(set, charts).filter((f) => f.status === "red");
    assert.deepEqual(red.map((f) => f.message), [], `${frame} ${style}: a pinned piece placed with red findings`);
    if (set.pieces[0]) assert.equal(set.pieces[0].style, style);
  }
  let seed = 0, base: TattooSet | null = null;
  while (!(base = seedTattoos(seed, { frame: "f", age: 25, charts: CF }))) seed++;
  const moved = tattoosOf(seed, { frame: "f", age: 25, charts: CF }, { pieces: [{ region: "hand" }] })!;
  if (moved.pieces[0]) assert.equal(moved.pieces[0].chart, "hand", "a region pin left the piece on its old chart");
});

test("catalogue pack: every defaulted primitive and recipe cites a prior, family recipes are draft at rarity 0, no-ink seeds an empty list", () => {
  const pk = tattooPack();
  const one = (p: unknown) => p && Object.keys(p as object).length === 1 && ["verified", "derived", "unverified"].includes(Object.keys(p as object)[0]!);
  for (const p of pk.primitives) { assert.ok(p.id.startsWith("tattoo."), p.id); if ("default" in p && p.default) assert.ok(one((p as { prior?: unknown }).prior), `${p.id}: no prior`); }
  for (const r of pk.recipes) {
    assert.ok(r.id.startsWith("skin.tattoo/"), r.id);
    if (r.id !== "skin.tattoo/none") { assert.equal(r.status, "draft", r.id); assert.deepEqual(r.rarity, { f: 0, m: 0 }, r.id); assert.ok(one(r.prior), `${r.id}: no prior`); }
  }
  const g = pk.generators[0]!;
  let empty = 0;
  for (let s = 0; s < 40; s++) { const sec = g.seed(s, "m") as TattooSet; assert.ok(sec && sec.version === "keel.tattoo@1"); if (!sec.pieces.length) empty++; assert.deepEqual(g.validate(sec).filter((m) => m.startsWith("red")), []); }
  assert.ok(empty > 0 && empty < 40, `no-ink share ${empty}/40`);
});
