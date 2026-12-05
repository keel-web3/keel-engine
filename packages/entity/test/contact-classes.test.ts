// Surface classes and the class-pair law table (DESIGN §1-2, P1): resolution by specificity field by field, ambiguity
// and caps as freeze errors with file:line, flipped yield, derived laws, pack extensions, codec round trip and hash,
// and PARITY: every contact number the solver and the gate read today is what the table resolves.
import assert from "node:assert/strict";
import test from "node:test";
import { CLASS_TABLE, decode, encode } from "@keel-engine/codec";
import { ContactFreezeError, classTableHash, defineClassTable, extendClassTable, matches, specificity, type ClassTableInput } from "../src/contact/classes.ts";
import { LEGACY_GATE_OBJECT_CLASSES, LEGACY_LAYER_CLASSES, LEGACY_PROXY_CLASSES, SURFACE_CLASSES, legacyClass } from "../src/contact/table.ts";
import { DEFAULT_LAYER_RULES } from "../src/layer-solver.ts";
import { BODY_CONTACT_TOLERANCES, contactPresetLines } from "../src/body-contact.ts";
import { parseContactRule } from "../src/contact-layers.ts";

const T: ClassTableInput = {
  id: "fixture/classes", version: "1.0.0",
  classes: [
    { id: "skin", kind: "skin", compress: .003, priority: 50 },
    { id: "fabric", kind: "cloth", thickness: .001, compress: .001, priority: 30, settle: { mode: "drape", stickBelow: .05, rest: 0 } },
    { id: "fabric.denim", thickness: .0012 },
    { id: "seat", kind: "compliant", compress: .010, stiffness: .3, priority: 80, friction: { static: .7, kinetic: .5 } },
    { id: "seat.foam" },
    { id: "seat.foam.bolster", compress: .008 },
    { id: "pad", kind: "compliant", compress: .006, stiffness: .5, priority: 75 },
    { id: "rigid", kind: "rigid", priority: 100 },
  ],
  pairs: [
    { a: "*", b: "seat", law: { allowance: .009, skin: .001 } },
    { a: "skin", b: "seat.foam", law: { allowance: .010 } },
    { a: "seat.foam.bolster", b: "skin", law: { yieldA: .2 } },
  ],
};

test("matching and specificity: a pattern matches its class and its descendants", () => {
  assert.ok(matches("seat", "seat.foam.bolster") && matches("seat.*", "seat.foam") && matches("*", "skin"));
  assert.ok(!matches("seat.foam", "seat") && !matches("sea", "seat"));
  assert.deepEqual(["*", "seat", "seat.*", "seat.foam", "seat.foam.*"].map(specificity), [0, 1, 1, 2, 2]);
});

test("resolution: the most specific row per field, the rest falls through; provenance names the row", () => {
  const t = defineClassTable(T);
  const l = t.law("skin", "seat.foam.bolster");
  assert.equal(l.allowance, .010, "skin×seat.foam (3) beats *×seat (1)");
  assert.equal(l.skin, .001, "skin only set by *×seat: falls through to it");
  assert.equal(l.tolerance, .011, "derived: allowance + skin, on the 0.1 mm grid");
  assert.equal(l.name, "skin×seat.foam");
  assert.match(l.from.allowance!.at, /contact-classes\.test\.ts:\d+#pairs\[1\]$/);
  assert.equal(l.from.skin!.id, "fixture/classes@1.0.0 *×seat");
  assert.equal(l.from.friction!.layer, "derived");
});

test("yield: a row written (B, A) is flipped when read (A, B); derived by priority, else by compliance", () => {
  const t = defineClassTable(T);
  assert.equal(t.law("skin", "seat.foam.bolster").yieldA, .8, "row bolster×skin yieldA .2 read from skin's side");
  assert.equal(t.law("seat.foam.bolster", "skin").yieldA, .2);
  assert.equal(t.law("skin", "rigid").yieldA, 1, "50 < 100 - 10: skin yields");
  assert.equal(t.law("rigid", "skin").yieldA, 0);
  const c = t.law("seat.foam", "pad");   // 80 vs 75: compliance .010*.7 vs .006*.5
  assert.equal(c.yieldA, (.010 * .7) / (.010 * .7 + .006 * .5));
});

test("derived laws: allowance = compress sum, friction = geometric mean, cloth skin and settle, red defaults", () => {
  const t = defineClassTable(T);
  const l = t.law("fabric.denim", "rigid");
  assert.equal(l.allowance, .001);
  assert.equal(l.skin, .0005, "cloth: half-millimetre skin");
  assert.deepEqual(l.settle, { mode: "drape", stickBelow: .05, rest: 0 });
  assert.deepEqual(l.friction, { static: Math.sqrt(.5 * .5), kinetic: Math.sqrt(.4 * .4) });
  assert.deepEqual(l.red, { depth: .02, sustainFrames: 30 });
  assert.equal(t.law("skin", "pad").allowance, .009, "(.003 + .006) on the 0.1 mm grid, not 0.009000000000000001");
  assert.equal(t.law("skin", "skin").allowance, .005, "derived .006 is past the skin×skin cap: held to it (a row there would throw)");
  assert.equal(t.cls("seat.foam.bolster").stiffness, .3, "inherited from seat");
  assert.equal(t.cls("fabric.denim").kind, "cloth");
});

test("ambiguity: equally specific rows that disagree on a field are a freeze error naming both", () => {
  const bad = { ...T, pairs: [...T.pairs, { a: "fabric", b: "seat.foam", law: { allowance: .006 } }, { a: "fabric.denim", b: "seat", law: { allowance: .007 } }] };
  assert.throws(() => defineClassTable(bad), (e: Error) => e instanceof ContactFreezeError && /ambiguous allowance for fabric\.denim×seat\.foam/.test(e.message)
    && /fabric×seat\.foam \(at .*#pairs\[3\]\)/.test(e.message) && /fabric\.denim×seat \(at .*#pairs\[4\]\)/.test(e.message));
  // agreeing equally specific rows are fine
  assert.doesNotThrow(() => defineClassTable({ ...T, pairs: [...T.pairs, { a: "fabric", b: "seat.foam", law: { allowance: .006 } }, { a: "fabric.denim", b: "seat", law: { allowance: .006 } }] }));
});

test("caps: an allowance past its class-kind cap, or a looser red threshold, throws with the row's file:line", () => {
  assert.throws(() => defineClassTable({ ...T, pairs: [{ a: "skin", b: "rigid", law: { allowance: .03 } }] }),
    /skin×rigid: allowance 30\.0 mm is past the skin×rigid cap 6\.0 mm.*\(at .*contact-classes\.test\.ts:\d+#pairs\[0\]\)/);
  assert.throws(() => defineClassTable({ ...T, pairs: [{ a: "skin", b: "seat", law: { allowance: .02 } }] }), /past the skin×compliant cap 17\.0 mm/);
  assert.throws(() => defineClassTable({ ...T, pairs: [{ a: "skin", b: "seat", law: { red: { depth: .05, sustainFrames: 30 } } }] }), /looser than 2 cm \/ 30 frames/);
  assert.doesNotThrow(() => defineClassTable({ ...T, pairs: [{ a: "skin", b: "seat", law: { red: { depth: .015, sustainFrames: 20 } } }] }), "stricter is fine");
});

test("validation: ids, parents, kinds, versions, unknown classes in rows", () => {
  assert.throws(() => defineClassTable({ ...T, classes: [...T.classes, { id: "Bad.Id" }] }), /dotted lower-case/);
  assert.throws(() => defineClassTable({ ...T, classes: [...T.classes, { id: "ghost.child" }] }), /parent ghost is not defined/);
  assert.throws(() => defineClassTable({ ...T, classes: [...T.classes, { id: "loose" }] }), /root class loose needs a kind/);
  assert.throws(() => defineClassTable({ ...T, version: "1.0" }), /exact semver/);
  assert.throws(() => defineClassTable({ ...T, pairs: [{ a: "skin", b: "seat.cushion", law: {} }] }), /no class "seat\.cushion"/);
  assert.throws(() => defineClassTable({ ...T, pairs: [{ a: "skin", b: "seat", law: { allowance: .00123 } }] }), /not on the codec grid/);
});

test("pack extensions: add leaf classes and rows about them; never a row about others' classes", () => {
  const t = defineClassTable(T);
  const x = extendClassTable(t, { pack: "packs/cars", classes: [{ id: "seat.foam.alcantara", compress: .009 }], pairs: [{ a: "skin", b: "seat.foam.alcantara", law: { tolerance: .013 } }] });
  assert.equal(x.law("skin", "seat.foam.alcantara").tolerance, .013);
  assert.equal(x.law("skin", "seat.foam.alcantara").allowance, .010, "skin×seat.foam still applies");
  assert.deepEqual(x.packs, ["packs/cars"]);
  assert.notEqual(x.hash, t.hash);
  assert.throws(() => extendClassTable(t, { pack: "packs/cars", pairs: [{ a: "skin", b: "seat", law: { allowance: .001 } }] }), /names none of the pack's own classes/);
  assert.throws(() => extendClassTable(t, { pack: "packs/cars", classes: [{ id: "skin" }] }), /already exists/);
});

test("codec: the table round-trips; the hash is stable, ignores notes and file:line, follows every number", () => {
  const rec = { id: T.id, version: T.version, classes: T.classes, pairs: T.pairs, byMaterial: {}, byRole: {} };
  const back = decode(CLASS_TABLE, encode(CLASS_TABLE, rec as never));
  assert.deepEqual(JSON.parse(JSON.stringify(back)), JSON.parse(JSON.stringify(rec)));
  const h = classTableHash(T);
  assert.equal(defineClassTable(T).hash, h);
  assert.equal(classTableHash({ ...T, pairs: T.pairs.map(p => ({ ...p, note: "words", at: "elsewhere:1" })) }), h);
  assert.notEqual(classTableHash({ ...T, pairs: [{ ...T.pairs[0]!, law: { allowance: .0091, skin: .001 } }, ...T.pairs.slice(1)] }), h);
  assert.match(h, /^[0-9a-f]{16}$/);
});

/* ------------------------------------------------------------------ the engine table, and parity with today's numbers */

test("keel/surface-classes@1.0.0: hash pinned (any change to a class or row is a reviewed table version)", () => {
  assert.equal(SURFACE_CLASSES.id, "keel/surface-classes");
  assert.equal(SURFACE_CLASSES.version, "1.0.0");
  assert.equal(SURFACE_CLASSES.hash, "82064bc257fe0e0d");
  assert.equal(SURFACE_CLASSES.at, "packages/entity/src/contact/table.ts:16");
  assert.equal(SURFACE_CLASSES.classOf({ material: "glass" }), "glass");
  assert.equal(SURFACE_CLASSES.classOf({ role: "cloth" }), "fabric");
  assert.equal(SURFACE_CLASSES.classOf({ material: "unobtainium", role: "skin" }), "skin");
});

test("parity: the solver's DEFAULT_LAYER_RULES allowances, pair by pair (first rule wins, as the solver reads them)", () => {
  const glob = (p: string) => new RegExp("^" + p.replace(/[.+^${}()|[\]\\]/g, "\\$&").replace(/\*/g, ".*") + "$");
  const proxies = ["pelvis", "torso", "chest", "neck", "head", "upperarm.left", "forearm.right", "thigh.left", "thigh.right", "calf.right", "foot.left", "hand.right", "hair.0", "hair.7"];
  const layers = ["seat.back", "seat.headrest", "seat.cushion", "seat.bolster.left", "seat.bolster.right", "floor", "car.door", "car.door.leaf", "car.sill", "car.wheel", "self:torso", "self:chest", "self:thigh.left", "self:thigh.right"];
  let checked = 0;
  for (const p of proxies) for (const l of layers) {
    const rule = DEFAULT_LAYER_RULES.find(r => r.proxies.some(x => glob(x).test(p)) && glob(r.layer.startsWith("self:") ? r.layer : r.layer).test(l));
    if (!rule) continue;
    const law = SURFACE_CLASSES.law(legacyClass(LEGACY_PROXY_CLASSES, p)!, legacyClass(LEGACY_LAYER_CLASSES, l)!);
    assert.equal(law.allowance, rule.allowance, `${p} × ${l}: table ${law.allowance} (${law.name}) != solver ${rule.allowance}`);
    checked++;
  }
  assert.ok(checked >= 80, `${checked} pairs checked`);
});

test("parity: boundary-set layer allowances (SKYWAY cockpitSeatSet v4, loungeChairSet v1, BAY_FLOOR v1)", () => {
  // Values as written in SKYWAY 7650f125 src/cars/boundary-sets.ts.
  const layers: [string, number][] = [["seat.back", .010], ["seat.cushion", .010], ["seat.bolster.left", .010], ["seat.bolster.right", .010], ["roof.headliner", 0], ["floor", .002]];
  for (const [id, a] of layers) assert.equal(SURFACE_CLASSES.law("skin", legacyClass(LEGACY_LAYER_CLASSES, id)!).allowance, a, id);
  assert.equal(SURFACE_CLASSES.law("skin", "seat.foam.lounge").allowance, .004, "lounge-chair seat.cushion");
});

test("parity: every body-contact preset's gate tolerance (and plant contact, slide) resolves from the table", () => {
  const lines = contactPresetLines("all", { props: ["prop.armrest"] });
  // Every part of a rule is checked by its own class (head-into-seat reads skin AND hair against the seat back).
  const partClass = (part: string) => part.includes(".hair") ? "strand.hair" : "skin";
  for (const { id, text } of lines) {
    const r = parseContactRule(text, id), obj = legacyClass(LEGACY_GATE_OBJECT_CLASSES, r.object)!;
    assert.ok(obj, `${r.object} has a class`);
    for (const part of r.parts) {
      const law = SURFACE_CLASSES.law(partClass(part), obj);
      if (r.relation === "no-slide") {
        assert.equal(law.slide, r.tolerance, `${id} ${part}: slide`);
        assert.equal(law.touch, r.contact, `${id} ${part}: plant contact`);
      } else assert.equal(law.tolerance, r.tolerance, `${id} ${part}: tolerance ${law.tolerance} (${law.name}) != ${r.tolerance}`);
    }
  }
  assert.ok(lines.length >= 19, `${lines.length} preset lines`);
  // the named constants themselves
  const T2 = BODY_CONTACT_TOLERANCES, L = SURFACE_CLASSES.law;
  assert.equal(L("skin", "seat.foam.back").tolerance, T2.foam);
  assert.equal(L("skin", "skin").tolerance, T2.skin);
  assert.equal(L("skin", "skin").tolerance, T2.hand);
  assert.equal(L("strand.hair", "skin").tolerance, T2.hair);
  assert.equal(L("strand.hair", "seat.foam.back").allowance, .005, "the solver's hair × seat.back*");
  assert.equal(L("skin", "rigid.prop").tolerance, T2.prop);
  assert.equal(L("skin", "floor").slide, T2.slide);
  assert.equal(L("skin", "floor").touch, T2.floorContact);
  assert.equal(L("skin", "floor.footwell").touch, T2.footwellContact);
});

test("parity: SKYWAY CONTACT_TOLERANCES (src/cars/contact-layers.ts @ 7650f125) resolve from the table", () => {
  const C = { seat: .012, seatTouch: .012, floor: .004, footwell: .006, door: .005, shell: .01, slide: .012, panelThickness: .03 } as const;
  const L = SURFACE_CLASSES.law;
  assert.equal(L("skin", "seat.foam").tolerance, C.seat);
  assert.equal(L("skin", "seat.foam").touch, C.seatTouch);
  assert.equal(L("skin", "floor").tolerance, C.floor);
  assert.equal(L("skin", "floor.footwell").tolerance, C.footwell);
  assert.equal(L("skin", "rigid.panel.door").tolerance, C.door);
  assert.equal(L("skin", "rigid.panel").tolerance, C.shell);
  assert.equal(L("skin", "floor").slide, C.slide);
  assert.equal(SURFACE_CLASSES.cls("rigid.panel").thickness, C.panelThickness);
  // the lounge rules read the same constants
  assert.equal(L("skin", "seat.foam.lounge").tolerance, C.seat);
  assert.equal(L("skin", "seat.foam.lounge").touch, C.seatTouch);
  assert.equal(L("skin", "rigid.frame").tolerance, C.shell);
});
