// Headphones: cups on the ear axis, pads against the skin, the band on the hair shell, the ear in the hollow, earrings probed, seeds.
import { test } from "bun:test";
import assert from "node:assert/strict";
import { STAND_IN_BANDS, studioHead, HAIR_PRESETS, fitHeadphones, fitHeadphonesAtNeck, seedHeadphones, headphonesKey, headphonesMaterialKey, torsoFromBands, HEADPHONE_KINDS, type HeadphoneSpec, type EarProbe } from "../src/character-look/accessories/index.ts";

const spec = (o: Partial<HeadphoneSpec> = {}): HeadphoneSpec => ({ kind: "over-ear", state: "worn", colour: "black", accent: "silver", cupW: 0.088, cupH: 0.104, cupDepth: 0.036, openW: 0.054, openH: 0.068, padDepth: 0.024, padMat: "leather", bandW: 0.024, bandT: 0.007, wired: false, stem: 0, ...o });
const head = (f: "f" | "m", hair = "short") => studioHead(STAND_IN_BANDS[f], HAIR_PRESETS[hair]);

test("over-ear and on-ear fit every head and hair: pad on the skin, ear in the hollow, band on the hair, clamp in range", () => {
  for (const f of ["f", "m"] as const) for (const hair of ["buzz", "short", "long", "voluminous"]) for (const kind of ["over-ear", "on-ear"] as const) {
    const h = head(f, hair), b = fitHeadphones(spec(kind === "on-ear" ? { kind, cupW: 0.066, cupH: 0.066, cupDepth: 0.026, openW: 0, openH: 0, padDepth: 0.014 } : { kind }), h);
    for (const x of b.findings) assert.ok(x.ok, `${f} ${hair} ${kind}: ${x.rule} ${x.value} vs ${x.limit}`);
    assert.ok(b.triangles > 1500);
  }
});
test("a bigger groom lifts the band on the hair shell (slider extends), the scalp is never the support", () => {
  const a = fitHeadphones(spec(), head("f", "buzz")), v = fitHeadphones(spec(), head("f", "voluminous"));
  assert.ok(Math.max(...v.info.slider) > Math.max(...a.info.slider) + 0.004, `${v.info.slider} vs ${a.info.slider}`);
});
test("an ear taller than the pad opening is pressed (allowed to 2 mm), a much smaller opening is red", () => {
  const h = head("m");
  assert.ok(fitHeadphones(spec({ openW: 0.05, openH: 0.065 }), h).findings.every((x) => x.ok));
  const bad = fitHeadphones(spec({ openW: 0.034, openH: 0.05 }), h);
  assert.ok(bad.findings.find((x) => x.rule === "headphones.ear-fit" && !x.ok));
});
test("earrings: in the hollow is fine, under the pad ring is a finding for jewellery, a long drop below the cup is clear", () => {
  const h = head("f"), b0 = fitHeadphones(spec(), h), cup = b0.info.cups[0]!;
  const at = (side: "L" | "R", u: number, v: number, s: number, r: number, site = "lobe1"): EarProbe => {
    const c = b0.info.cups.find((x) => x.side === side)!, ax = c.axis, x: [number, number, number] = [ax[2], 0, -ax[0]], l = Math.hypot(x[0], x[2]);
    const X: [number, number, number] = [x[0] / l, 0, x[2] / l], Y = [ax[1] * X[2] - ax[2] * 0, ax[2] * X[0] - ax[0] * X[2], ax[0] * 0 - ax[1] * X[0]];
    void Y;
    return { side, site, r, c: [c.skin[0] + ax[0] * s + X[0] * u, c.skin[1] + ax[1] * s + v, c.skin[2] + ax[2] * s + X[2] * u] };
  };
  void cup;
  const ok = fitHeadphones(spec(), h, { earrings: [at("L", 0, 0, 0.006, 0.003)] });
  assert.ok(ok.findings.find((x) => x.rule === "headphones.ear-clearance")!.ok, "a stud in the hollow");
  const under = fitHeadphones(spec(), h, { earrings: [at("L", 0, 0.05, 0.004, 0.006)] });
  assert.ok(!under.findings.find((x) => x.rule === "headphones.ear-clearance")!.ok, "a hoop under the pad ring");
  const below = fitHeadphones(spec(), h, { earrings: [at("L", 0, -0.09, 0.004, 0.006)] });
  assert.ok(below.findings.find((x) => x.rule === "headphones.ear-clearance")!.ok, "a drop hanging below the cup");
});
test("earbuds sit in the concha, wired ones run a cable; neckband and the neck state build", () => {
  const h = head("f"), e = fitHeadphones(spec({ kind: "earbuds", cupW: 0.014, cupH: 0.016, wired: true, stem: 0.04 }), h);
  assert.ok(e.parts.length >= 5 && e.findings.every((x) => x.ok));
  const T = torsoFromBands(STAND_IN_BANDS.f), n = fitHeadphonesAtNeck(spec(), T);
  assert.ok(n.triangles > 1000 && n.findings.every((x) => x.ok));
});
test("seeds: deterministic, driving nearly removes them, kinds cross over, keys split geometry from colour", () => {
  const a = Array.from({ length: 800 }, (_, i) => seedHeadphones(i, { frame: "f" })), c = Array.from({ length: 800 }, (_, i) => seedHeadphones(i, { frame: "f" }));
  assert.deepEqual(a, c);
  const some = a.filter(Boolean) as HeadphoneSpec[];
  assert.ok(some.length > 50 && some.length < 220, `${some.length}`);
  assert.ok(HEADPHONE_KINDS.every((k) => some.some((s) => s.kind === k) || k === "neckband"));
  const drive = Array.from({ length: 800 }, (_, i) => seedHeadphones(i, { frame: "f", driving: true })).filter(Boolean).length;
  assert.ok(drive < some.length * 0.5);
  const h = head("f"), s0 = spec();
  assert.equal(headphonesKey(s0, h), headphonesKey({ ...s0, colour: "white" }, h));
  assert.notEqual(headphonesMaterialKey(s0), headphonesMaterialKey({ ...s0, colour: "white" }));
});
