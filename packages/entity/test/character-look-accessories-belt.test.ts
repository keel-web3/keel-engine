// Belts: seeded, fitted to the trunk's shell, the hole that reaches, the diagnose rules, cache keys.
import { test } from "bun:test";
import assert from "node:assert/strict";
import { STAND_IN_BANDS, torsoFromBands, fitBelt, seedBelt, beltKey, beltMaterialKey, BELT_KINDS, BELT_WIDTH, type BeltSpec } from "../src/character-look/accessories/index.ts";

const spec = (o: Partial<BeltSpec> = {}): BeltSpec => ({ kind: "casual", material: "smooth", colour: "dark-brown", width: 0.038, thick: 0.004, buckle: "frame", hardware: "silver", buckleW: 0.048, rise: "mid", tip: 0.04, keepers: 1, edge: "painted", ...o });
const body = (f: "f" | "m", extra = {}) => ({ torso: torsoFromBands(STAND_IN_BANDS[f]), ...extra });

test("a belt fits the trunk: no strap through the garment shell, no air span, a hole reaches", () => {
  for (const f of ["f", "m"] as const) for (const kind of BELT_KINDS) {
    const [lo, hi] = BELT_WIDTH[kind], b = fitBelt(spec({ kind, width: (lo + hi) / 2, buckle: kind === "sash" ? "none" : kind === "western" ? "plate" : "frame" }), body(f));
    for (const x of b.findings) assert.ok(x.ok, `${f} ${kind}: ${x.rule} ${x.value} vs ${x.limit}`);
    assert.ok(b.triangles > 500 && b.triangles < 40000, `${kind} ${b.triangles}`);
    assert.ok(b.info.holeIdx >= 0 && b.info.holeIdx <= 4);
  }
});
test("the loop's perimeter sets the size: wider waist, longer belt, the label is waist + 2 in rounded to even", () => {
  const f = fitBelt(spec(), body("f")), m = fitBelt(spec(), body("m"));
  assert.ok(m.info.perimeter > f.info.perimeter + 0.08);
  assert.equal(m.spec.sizeIn % 2, 0);
  assert.ok(Math.abs(m.info.sizeIn * 0.0254 - 0.0508 - m.info.perimeter) < 0.0254 * 1.5);
});
test("a belt label too small for the waist reports no reachable hole (red)", () => {
  const b = fitBelt(spec({ sizeIn: 30 }), body("m"));
  assert.ok(b.findings.find((x) => x.rule === "belt.size-band" && !x.ok));
});
test("belly sag lowers the front, the strap still sits on the shell", () => {
  const a = fitBelt(spec(), body("m", { dropFront: 0 })), c = fitBelt(spec(), body("m", { dropFront: 0.025 }));
  assert.ok(c.info.path[0]![1] < a.info.path[0]![1] - 0.02);
  for (const x of c.findings) assert.ok(x.ok, `${x.rule} ${x.value}`);
});
test("seeded: deterministic, none without loops (mostly), cache keys split geometry from material", () => {
  const draws = Array.from({ length: 400 }, (_, i) => seedBelt(i, { frame: "m" }));
  assert.deepEqual(draws, Array.from({ length: 400 }, (_, i) => seedBelt(i, { frame: "m" })));
  const rate = draws.filter(Boolean).length / 400;
  assert.ok(rate > 0.45 && rate < 0.85, `rate ${rate}`);
  const kinds = new Set(draws.filter(Boolean).map((d) => d!.kind));
  assert.ok(kinds.size >= 4);
  const f = Array.from({ length: 400 }, (_, i) => seedBelt(i, { frame: "f" })).filter(Boolean);
  assert.ok(f.filter((d) => d!.kind === "thin" || d!.kind === "wide").length / f.length > 0.25, "women lean to thin and wide");
  assert.ok(f.some((d) => d!.kind === "dress") && f.some((d) => d!.kind === "casual"), "cross-over: any kind");
  assert.equal(Array.from({ length: 200 }, (_, i) => seedBelt(i, { frame: "m", loops: false })).filter(Boolean).length, 0);
  const s = spec(), t = { ...s, colour: "black" };
  assert.equal(beltKey(s, body("m")), beltKey(t, body("m")), "a colour change leaves the geometry key alone");
  assert.notEqual(beltMaterialKey(s), beltMaterialKey(t));
  assert.notEqual(beltKey(s, body("m")), beltKey(s, body("f")));
});
