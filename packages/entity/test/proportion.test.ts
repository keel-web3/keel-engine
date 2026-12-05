// @keel-engine/entity/proportion: a toy population (no pack data), so the solver's behaviour is pinned on its own.
import { test } from "node:test";
import assert from "node:assert/strict";
import { checkPopulation, linkRow, populationHash, ratioRow, recordIntact, segmentRow, sha256Hex, solve, validate, type Population } from "../src/proportion.ts";

const H = 1.70;
const TOY: Population = {
  id: "toy.any.adult", title: "toy biped", species: "toy", sex: "any", age: "adult", size: "stature",
  groups: { leg: 0.6, trunk: 0.3 }, sources: { T: "test fixture" },
  links: [
    linkRow("knee", { kneeHeight: 1, ankleHeight: -1, shank: -1 }, "knee = ankle + shank"),
    linkRow("hip", { hipJointHeight: 1, kneeHeight: -1, thigh: -1 }, "hip = knee + thigh"),
    linkRow("stature", { stature: 1, hipJointHeight: -1, trunk: -1 }, "stature = hip + trunk"),
  ],
  ratios: [ratioRow("thigh-shank", "thigh : shank", { thigh: 1 }, { shank: 1 }), ratioRow("hip-stature", "hip : stature", { hipJointHeight: 1 }, { stature: 1 })],
  segments: [
    segmentRow(H, "stature", "stature", "size", 1, 65, 1, undefined, "T stature", { verified: "test fixture" }),
    segmentRow(H, "ankleHeight", "ankle", "height", .04, 5, .4, "leg", "T ankle", { verified: "test fixture" }),
    segmentRow(H, "shank", "shank", "length", .24, 15, .8, "leg", "T shank", { verified: "test fixture" }),
    segmentRow(H, "kneeHeight", "knee", "height", .28, 17, .85, "leg", "T knee", { verified: "test fixture" }),
    segmentRow(H, "thigh", "thigh", "length", .24, 17, .8, "leg", "T thigh", { verified: "test fixture" }),
    segmentRow(H, "hipJointHeight", "hip", "height", .52, 33, .9, "leg", "T hip", { verified: "test fixture" }),
    segmentRow(H, "trunk", "hip to crown", "length", .48, 30, .8, "trunk", "T trunk", { verified: "test fixture" }),
    segmentRow(H, "arm", "arm", "length", .33, 18, .75, undefined, "T arm", { verified: "test fixture" }),
  ],
};
const linkResidual = (seg: Record<string, number>) => Math.max(...TOY.links!.map((l) => Math.abs(Object.entries(l.terms).reduce((s, [k, c]) => s + c * seg[k]!, 0))));

test("sha256Hex is FIPS 180-4", () => {
  assert.equal(sha256Hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  assert.equal(sha256Hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
});

test("population shape is checked", () => {
  assert.deepEqual(checkPopulation(TOY), []);
  assert.ok(checkPopulation({ ...TOY, id: "Toy" }).length);
  assert.ok(checkPopulation({ ...TOY, size: "nope" }).some((p) => p.includes("size driver")));
  assert.ok(checkPopulation({ ...TOY, links: [linkRow("x", { ghost: 1 }, "x")] }).some((p) => p.includes("ghost")));
  // the row's file:line is diagnostics only: it does not enter the hash
  assert.match(TOY.segments[2]!.at!, /packages\/entity\/test\/proportion\.test\.ts:\d+/);
  assert.equal(populationHash(TOY), populationHash({ ...TOY, segments: TOY.segments.map((s) => ({ ...s, at: "elsewhere:1" })) }));
});

test("byte-identical: the same drivers, population and seed give the same record and hash", () => {
  const runs = [solve({ stature: 1.653 }, TOY, 42), solve({ stature: 1.653 }, TOY, 42), solve({ stature: 1.653 }, TOY, "42")];
  assert.equal(JSON.stringify(runs[0]), JSON.stringify(runs[1]));
  assert.equal(JSON.stringify(runs[0]), JSON.stringify(runs[2]));
  assert.ok(recordIntact(runs[0]!));
  assert.ok(!recordIntact({ ...runs[0]!, seg: { ...runs[0]!.seg, thigh: 0.5 } }));
  assert.notEqual(solve({ stature: 1.653 }, TOY, 43).hash, runs[0]!.hash);
  // pinned: any change to the arithmetic, the stream or the canonical form shows here
  assert.equal(solve({}, TOY, null).hash, "a0f3948a0ee68955");
  assert.equal(runs[0]!.hash, "18e9bafab8512f66");
});

test("unset is derived: the expected body satisfies every link, at z = 0 at the mean size", () => {
  const m = solve({}, TOY, null);
  for (const s of TOY.segments) assert.ok(Math.abs(m.z[s.id]!) < 1e-3, `${s.id} z ${m.z[s.id]}`);
  const r = solve({ stature: 1.80 }, TOY, null);
  assert.ok(linkResidual(r.seg) < 2e-6);
  assert.ok(r.seg.thigh! > 0.24 * 1.70, "a taller body has a longer thigh");
  assert.deepEqual(r.drivers, { stature: 1.8 });
});

test("an override pulls its linked and correlated segments and keeps the links", () => {
  const base = solve({ stature: 1.70 }, TOY, null), long = solve({ stature: 1.70, hipJointHeight: 0.90 }, TOY, null);
  assert.equal(long.seg.hipJointHeight, 0.9);
  assert.deepEqual(long.clamped, []);
  assert.ok(long.seg.thigh! > base.seg.thigh! && long.seg.shank! > base.seg.shank!, "the leg pieces share the hip's gain");
  assert.ok(long.seg.trunk! < base.seg.trunk!, "the stature link takes it back out of the trunk");
  assert.ok(linkResidual(long.seg) < 2e-6);
  const z = solve({ stature: 1.70, hipJointHeight: { z: 1 } }, TOY, null);
  assert.ok(Math.abs(z.z.hipJointHeight! - 1) < 1e-3);
});

test("seeded and unflagged values are clamped; an explicit outlier needs a reason", () => {
  for (let s = 0; s < 40; s++) { const r = solve({}, TOY, s); for (const k of Object.keys(r.z)) assert.ok(Math.abs(r.z[k]!) <= 2 + 1e-3, `seed ${s} ${k} ${r.z[k]}`); assert.ok(linkResidual(r.seg) < 2e-6); }
  const c = solve({ stature: 1.70, thigh: 0.9 }, TOY, null);
  assert.ok(c.seg.thigh! < 0.9 && c.clamped.some((x) => x.id === "thigh" && x.why === "driver"));
  const o = solve({ stature: 1.70, thigh: { value: 0.6, outlier: true, reason: "stilt-walker" } }, TOY, null);
  assert.equal(o.seg.thigh, 0.6);
  assert.deepEqual(o.outliers, [{ id: "thigh", value: 0.6, reason: "stilt-walker" }]);
  assert.throws(() => solve({ thigh: { value: 0.6, outlier: true, reason: "" } as never }, TOY, null), /reason/);
  assert.throws(() => solve({ wing: 1 }, TOY, null), /no segment wing/);
  assert.throws(() => solve({ stature: 1.7, kneeHeight: 0.5, ankleHeight: 0.07, shank: 0.3 }, TOY, null), /over-determined/);
});

test("validate: z-scores given size, ratio bands from the covariance, link residuals, each with its row", () => {
  const ok = validate(solve({ stature: 1.70 }, TOY, null), TOY);
  assert.deepEqual(ok.red, []);
  const measured = { population: TOY.id, seg: { stature: 1.70, kneeHeight: 0.53, thigh: 0.44, hipJointHeight: 0.97, trunk: 0.73, arm: 0.56 } };
  const v = validate(measured, TOY);
  assert.ok(v.red.includes("hipJointHeight") && v.red.includes("trunk") && v.red.includes("hip-stature"));
  const hip = v.findings.find((f) => f.id === "hipJointHeight")!;
  assert.ok(hip.z > 2 && hip.at.includes("proportion.test.ts:") && hip.source.startsWith("[T]"));
  assert.ok(v.findings.some((f) => f.rule === "link:hip" && f.status === "ok"));
  assert.ok(v.findings.some((f) => f.rule === "link:stature"));
  assert.throws(() => validate({ population: "x.y.z", seg: {} }, TOY));
});
