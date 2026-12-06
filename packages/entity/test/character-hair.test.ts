// character-hair: seeded determinism and field independence, variety across seeds, the saved recipes, stage keys
// (pigment never in them), the validator, curl shrinkage.
import assert from "node:assert/strict";
import test from "node:test";
import { CUTS, DRAPES, HER_HAIR, HIM_HAIR, hairOf, hairStages, isLegacyHair, shrinkage, validateHair, BEARDS } from "../src/character-hair/index.ts";

test("seeded: the same seed gives the same recipe; pinning one field moves no other", () => {
  for (const s of [1, 7, 1003, "0xabc"]) {
    const a = hairOf(s, { frame: "f" }), b = hairOf(s, { frame: "f" });
    assert.deepEqual(a, b);
    const p = hairOf(s, { frame: "f" }, { style: { frizz: 0.5 } });
    assert.equal(p.style.frizz, 0.5);
    assert.deepEqual({ ...p.style, frizz: 0 }, { ...a.style, frizz: 0 });
    assert.deepEqual(p.beard, a.beard);
  }
});

test("variety: 400 seeds cover every cut, every texture and most beards; frames shift the odds", () => {
  const cuts = new Set<string>(), tex = new Set<string>(), beards = new Set<string>(), ties = new Set<string>();
  let mBeard = 0, fBeard = 0;
  for (let i = 0; i < 400; i++) {
    const f = hairOf(i, { frame: "f" }), m = hairOf(i, { frame: "m" });
    for (const r of [f, m]) { cuts.add(r.style.cut); tex.add(r.style.texture); ties.add(r.style.tie); assert.deepEqual(validateHair(r), [], JSON.stringify(r)); }
    beards.add(m.beard.kind);
    if (m.beard.kind !== "none") mBeard++;
    if (f.beard.kind !== "none") fBeard++;
  }
  assert.equal(cuts.size, CUTS.length);
  assert.equal(tex.size, 4);
  assert.ok(ties.size >= 6, [...ties].join());
  assert.ok(beards.size >= BEARDS.length - 2, [...beards].join());
  assert.ok(mBeard > 250 && fBeard < 20, `${mBeard} ${fBeard}`);
});

test("saved: Her and Him are the film's grooms (legacy), with stable stage keys", () => {
  assert.ok(isLegacyHair(HER_HAIR) && isLegacyHair(HIM_HAIR));
  assert.ok(!isLegacyHair(hairOf(3, { frame: "f" })));
  const k = hairStages(HER_HAIR);
  assert.match(k.groom, /^[0-9a-f]{8}$/);
  assert.notEqual(hairStages(hairOf(5, { frame: "f" }, { style: { cut: "bob" } })).groom, hairStages(hairOf(5, { frame: "f" }, { style: { cut: "long" } })).groom);
  // (the beard's key moves only with the beard)
  const a = hairOf(9, { frame: "m" }), b = hairOf(9, { frame: "m" }, { style: { cut: "afro" } });
  assert.equal(hairStages(a).beard, hairStages(b).beard);
});

test("curl: coily hangs far shorter than wavy, straight not at all", () => {
  assert.equal(shrinkage({ texture: "straight", curl: { radius: 0, pitch: 0.2 } }), 1);
  const w = shrinkage({ texture: "wavy", curl: { radius: 0.01, pitch: 0.09 } }), c = shrinkage({ texture: "coily", curl: { radius: 0.0035, pitch: 0.009 } });
  assert.ok(w > 0.75 && c < 0.45, `${w} ${c}`);
});

test("validator: a tie on short hair is flagged", () => {
  const r = hairOf(1, { frame: "f" }, { style: { cut: "bob", tie: "bun", length: { top: 0.1, front: 0.1, sides: 0.1, back: 0.1 } } });
  assert.ok(validateHair(r).some((i) => i.check === "tie"));
});

test("drape: back by default (absent: old groom keys unchanged); a front drape is its own groom; validated", () => {
  assert.deepEqual([...DRAPES], ["back", "front.l", "front.r"]);
  for (const s of [1, 7, 1003]) {
    const a = hairOf(s, { frame: "f" });
    assert.equal(a.style.drape, undefined, "seeded back until the option is gated");
    assert.deepEqual(hairOf(s, { frame: "f" }, { style: { drape: "back" } }), a, "back is the absent field");
    const l = hairOf(s, { frame: "f" }, { style: { drape: "front.l", cut: "long" } }), b = hairOf(s, { frame: "f" }, { style: { cut: "long" } });
    assert.equal(l.style.drape, "front.l");
    assert.deepEqual({ ...l.style, drape: undefined }, { ...b.style, drape: undefined }, "pinning the drape moves no other field");
    assert.notEqual(hairStages(l).groom, hairStages(b).groom);
    assert.equal(hairStages(l).beard, hairStages(b).beard);
  }
  assert.equal(HER_HAIR.style.drape, undefined);
  const short = hairOf(1, { frame: "f" }, { style: { cut: "bob", drape: "front.r", length: { top: 0.1, front: 0.1, sides: 0.12, back: 0.12 } } });
  assert.ok(validateHair(short).some(i => i.check === "drape"));
  assert.ok(validateHair({ ...HER_HAIR, style: { ...HER_HAIR.style, drape: "front.x" as never } }).some(i => i.check === "drape"));
});
