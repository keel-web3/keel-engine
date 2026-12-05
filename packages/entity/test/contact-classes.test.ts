// Surface classes and the class-pair law table (DESIGN §1-2, P1): resolution by specificity field by field, ambiguity
// and caps as freeze errors with file:line, flipped yield, derived laws, pack extensions, codec round trip and hash,
// and PARITY: every contact number the solver and the gate read today is what the table resolves.
import assert from "node:assert/strict";
import test from "node:test";
import { CLASS_TABLE, decode, encode } from "@keel-engine/codec";
import { ContactFreezeError, LAW_FIELDS, allowanceCap, classTableHash, classTableLayout, defineClassTable, extendClassTable, heldVerdict, matches, specificity, transientCap, type ClassTableInput } from "../src/contact/classes.ts";
import { LEGACY_GATE_OBJECT_CLASSES, LEGACY_LAYER_CLASSES, LEGACY_PROXY_CLASSES, SURFACE_CLASSES, legacyClass } from "../src/contact/table.ts";
import { DEFAULT_LAYER_RULES, createLayerSolver, type Body, type LayerRule, type PlacedLayer } from "../src/layer-solver.ts";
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

test("keel/surface-classes@1.5.0: hash pinned (any change to a class or row is a reviewed table version)", () => {
  assert.equal(SURFACE_CLASSES.id, "keel/surface-classes");
  assert.equal(SURFACE_CLASSES.version, "1.5.0");
  assert.equal(SURFACE_CLASSES.hash, "97c620c1496d1609");
  // 1.5.0 strands on layered clothing (SYSTEM.md §9): strand x fabric is solid, rests on the cloth, friction per fabric
  // flagged unverified (row-level); every other law reads as before.
  const hc = SURFACE_CLASSES.law("strand.hair", "fabric.cotton");
  assert.equal(hc.behaviour, "solid");
  assert.deepEqual([hc.allowance, hc.skin, hc.tolerance], [0, .001, .002]);
  assert.deepEqual(hc.friction, { static: .406, kinetic: .283 });
  assert.deepEqual(hc.unverified, ["friction"]);
  assert.deepEqual(SURFACE_CLASSES.law("strand.hair", "fabric.knit").friction, { static: .442, kinetic: .316 });
  assert.equal(SURFACE_CLASSES.law("fabric.nylon", "strand.hair").behaviour, "solid", "either side order");
  assert.deepEqual(SURFACE_CLASSES.law("strand.hair", "skin").unverified, [], "rows without the flag read as cited");
  assert.equal(SURFACE_CLASSES.law("strand.hair", "skin").behaviour, "soft", "bare skin unchanged");
  // The friction rows equal today's derived geometric mean of the class estimates (no number moved, only its owner).
  for (const f of ["fabric", "fabric.knit", "fabric.denim", "fabric.leather", "fabric.nylon"]) {
    const A = SURFACE_CLASSES.cls("strand.hair").friction, B = SURFACE_CLASSES.cls(f).friction, r = SURFACE_CLASSES.law("strand.hair", f).friction;
    assert.ok(Math.abs(r.static - Math.sqrt(A.static * B.static)) < 5e-4 && Math.abs(r.kinetic - Math.sqrt(A.kinetic * B.kinetic)) < 5e-4, f);
  }
  // 1.4.0 seated tissue rows: cited in their notes; the values not yet verified are flagged (amber in the sit report).
  assert.deepEqual(SURFACE_CLASSES.cls("skin.glute").unverified, ["halfPressure"]);
  assert.deepEqual(SURFACE_CLASSES.cls("skin.thigh").unverified, ["compress", "halfPressure"]);
  assert.deepEqual(SURFACE_CLASSES.cls("skin").unverified, [], "not inherited");
  assert.equal(SURFACE_CLASSES.at, "packages/entity/src/contact/table.ts:41");
  assert.equal(SURFACE_CLASSES.classOf({ material: "glass" }), "glass");
  assert.equal(SURFACE_CLASSES.classOf({ role: "cloth" }), "fabric");
  assert.equal(SURFACE_CLASSES.classOf({ material: "unobtainium", role: "skin" }), "skin");
});

/** DEFAULT_LAYER_RULES as they were before P3 (keel-contact f0db1f9c): numbers, not laws. */
const BEFORE_P3_RULES: readonly LayerRule[] = [
  { proxies: ["pelvis", "torso", "chest", "neck", "head", "upperarm.*", "forearm.*", "thigh.*", "calf.*", "foot.*", "hand.*"], layer: "seat.*", allowance: .010 },
  { proxies: ["foot.*", "calf.*"], layer: "floor*", allowance: .002 },
  { proxies: ["*"], layer: "car.door*", allowance: .002 },
  { proxies: ["*"], layer: "car.sill*", allowance: .002 },
  { proxies: ["thigh.*", "calf.*", "hand.*", "forearm.*"], layer: "car.wheel*", allowance: .002 },
  { proxies: ["upperarm.*", "forearm.*"], layer: "self:torso", allowance: .003 },
  { proxies: ["upperarm.*", "forearm.*"], layer: "self:chest", allowance: .003 },
  { proxies: ["hand.*"], layer: "self:thigh.*", allowance: .003 },
  { proxies: ["thigh.left", "calf.left"], layer: "self:thigh.right", allowance: .003 },
  { proxies: ["hair.*"], layer: "self:torso", allowance: .003 },
  { proxies: ["hair.*"], layer: "self:chest", allowance: .003 },
  { proxies: ["hair.*"], layer: "seat.back*", allowance: .005 },
];
test("P3 parity: the solver's law-read allowances are the pre-P3 numbers, pair by pair; every default rule reads a law", () => {
  const ids = ["pelvis", "torso", "chest", "neck", "head", "upperarm.left", "upperarm.right", "forearm.left", "forearm.right", "hand.left", "hand.right",
    "thigh.left", "thigh.right", "calf.left", "calf.right", "foot.left", "foot.right"];
  const body: Body = { joints: {}, spine: [], chains: {}, proxies: ids.map(id => ({ id, from: id, to: id, radius: .05 })), strands: { "hair.0": { points: [], radius: .01 }, "hair.7": { points: [], radius: .01 } } };
  const box = { kind: "sphere", center: [0, 0, 0], radius: .1 } as const;
  const layers: PlacedLayer[] = ["seat.back", "seat.headrest", "seat.cushion", "seat.bolster.left", "seat.bolster.right", "roof.headliner", "floor", "car.door", "car.door.leaf", "car.sill", "car.wheel"]
    .map(id => ({ id, prim: box, allowance: id === "roof.headliner" ? 0 : .004, set: "fixture", hash: "0" }));
  const before = createLayerSolver({ rules: BEFORE_P3_RULES }).pairs(body, layers), after = createLayerSolver().pairs(body, layers);
  // Intentional (keel/surface-classes 1.1.0, the bolster compression law): body x seat.bolster.* 10 -> 15 mm; hair stays 5.
  const bolster = (p: { proxy: string; layer: string }) => p.layer.startsWith("seat.bolster") && !p.proxy.startsWith("hair.");
  assert.deepEqual(after.map(p => [p.proxy, p.layer, p.allowance]), before.map(p => [p.proxy, p.layer, bolster(p) ? .015 : p.allowance]));
  assert.ok(before.filter(bolster).length >= 30 && before.filter(bolster).every(p => p.allowance === .010));
  assert.ok(after.length >= 150, `${after.length} pairs`);
  assert.ok(after.every(p => p.law), "every default pair names its law");
  assert.ok(DEFAULT_LAYER_RULES.every(r => r.allowance === "law"));
  // A classed layer reads its own class: the lounge cushion as seat.foam.lounge is one of the five P3 decisions (4 mm).
  const lounge = createLayerSolver().pairs(body, [{ id: "seat.cushion", prim: box, allowance: .004, set: "lounge-chair", hash: "0", class: "seat.foam.lounge" }]);
  assert.equal(lounge.find(p => p.proxy === "pelvis")!.allowance, .004);
  assert.throws(() => createLayerSolver().pairs(body, [{ id: "seat.mystery", prim: box, allowance: 0, set: "x", hash: "0", class: "seat.nope" }]), /seat\.nope/);
});
test("parity: boundary-set layer allowances (SKYWAY cockpitSeatSet v4, loungeChairSet v1, BAY_FLOOR v1)", () => {
  // Values as written in SKYWAY 7650f125 src/cars/boundary-sets.ts.
  // 1.1.0, intentional: the bolster layers read the bolster compression law, 15 mm (the set's field says 10 mm).
  const layers: [string, number][] = [["seat.back", .010], ["seat.cushion", .010], ["seat.bolster.left", .015], ["seat.bolster.right", .015], ["roof.headliner", 0], ["floor", .002]];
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
  // P3: the constants are read from the table; they are the pre-P3 literals.
  assert.deepEqual({ ...T2 }, { foam: .012, skin: .003, hand: .003, hair: .005, prop: .006, slide: .012, floorContact: .004, footwellContact: .006 });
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

/* ------------------------------------------------------------------ 1.1.0: the bolster compression law, phase rows, held laws */

/** keel/surface-classes@1.0.0's content, rebuilt from 1.1.0 (the bolster at .008, without the four bolster rows). */
const BEFORE_1_1 = defineClassTable({
  id: SURFACE_CLASSES.id, version: "1.0.0", byMaterial: SURFACE_CLASSES.byMaterial, byRole: SURFACE_CLASSES.byRole,
  classes: SURFACE_CLASSES.classes.map(c => c.id === "seat.foam.bolster" ? { ...c, compress: .008 } : c),
  pairs: SURFACE_CLASSES.pairs.filter(r => !(r.b === "seat.foam.bolster" && (r.a === "skin" || r.a === "fabric"))).map(({ at: _at, ...r }) => r),
});

test("1.1.0 parity: every class pair, static and in every phase, reads as 1.0.0 unless one side is seat.foam.bolster", () => {
  const ids = SURFACE_CLASSES.classes.map(c => c.id);
  let same = 0, changed = 0;
  for (const a of ids) for (const b of ids) for (const ph of [undefined, ...SURFACE_CLASSES.phases]) {
    const x = BEFORE_1_1.law(a, b, ph), y = SURFACE_CLASSES.law(a, b, ph);
    const fields = LAW_FIELDS.filter(f => f !== "hold" && JSON.stringify(x[f]) !== JSON.stringify(y[f]));
    if (a !== "seat.foam.bolster" && b !== "seat.foam.bolster") { assert.deepEqual(fields, [], `${a}×${b} ${ph ?? "static"} changed: ${fields.join(", ")}`); assert.equal(y.hold, 0); same++; }
    else if (fields.length) changed++;
  }
  assert.ok(same > 3000 && changed > 0, `${same} unchanged, ${changed} bolster reads changed`);
});

test("the bolster compression law (contact engineer, NOTES 2026-12-05 12:10): static 15 / 21 mm; in / out 30 / 36 mm held 0.25 s", () => {
  const L = SURFACE_CLASSES.law;
  assert.equal(SURFACE_CLASSES.cls("seat.foam.bolster").compress, .012);
  for (const body of ["skin", "fabric", "fabric.denim", "fabric.nylon"]) {
    for (const ph of [undefined, "seated", "recline", "waiting", "latch", "departure"]) {
      const l = L(body, "seat.foam.bolster", ph);
      assert.deepEqual([l.allowance, l.tolerance, l.hold], [.015, .021, 0], `${body} ${ph ?? "static"}`);
    }
    for (const ph of ["transfer", "egress", "stand"]) {
      const l = L(body, "seat.foam.bolster", ph);
      assert.deepEqual([l.allowance, l.tolerance, l.hold], [.030, .036, .25], `${body} ${ph}`);
      assert.match(l.name, /during transfer\|egress\|stand/);
    }
  }
  // The cushion, the back and hair are not loosened.
  for (const ph of [undefined, "transfer"]) {
    assert.deepEqual([L("skin", "seat.foam", ph).allowance, L("skin", "seat.foam", ph).tolerance], [.010, .012]);
    assert.deepEqual([L("skin", "seat.foam.back", ph).allowance, L("skin", "seat.foam.back", ph).tolerance], [.010, .012]);
    assert.deepEqual([L("strand.hair", "seat.foam.bolster", ph).allowance, L("strand.hair", "seat.foam.bolster", ph).tolerance], [.005, .012]);
  }
  assert.deepEqual([...SURFACE_CLASSES.phases], ["egress", "stand", "transfer"]);
});

test("phase rows: outrank static rows only in their phases; transient cap 2 x compress + tissue + 4 mm; hold at most 0.5 s", () => {
  const base = { id: "fixture/phases", version: "1.0.0", classes: [
    { id: "skin", kind: "skin" as const, compress: .003 }, { id: "fabric", kind: "cloth" as const, compress: .001, thickness: .001 },
    { id: "seat", kind: "compliant" as const, compress: .012 }, { id: "rigid", kind: "rigid" as const },
  ] };
  const T = defineClassTable({ ...base, pairs: [
    { a: "skin", b: "seat", law: { allowance: .015, tolerance: .021 } },
    { a: "skin", b: "seat", during: ["transfer"], law: { allowance: .031 } },
  ] });
  assert.equal(T.law("skin", "seat").allowance, .015);
  assert.equal(T.law("skin", "seat", "seated").allowance, .015, "a phase no row names is static");
  assert.equal(T.law("skin", "seat", "transfer").allowance, .031, "31 mm = 2 x 12 + 3 + 4: at the skin transient cap");
  assert.equal(T.law("skin", "seat", "transfer").tolerance, .021, "a field the phase row leaves out falls through to the static row");
  assert.equal(transientCap(T.cls("fabric"), T.cls("seat"), .003), .032, "a garment's tissue is its give plus the skin's");
  assert.equal(transientCap(T.cls("skin"), T.cls("rigid"), .003), allowanceCap(T.cls("skin"), T.cls("rigid")), "no compliant side: no transient loosening");
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "seat", during: ["transfer"], law: { allowance: .032 } }] }), /during transfer: allowance 32\.0 mm is past/);
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "seat", law: { allowance: .031 } }] }), /allowance 31\.0 mm is past/, "the static cap still holds without a phase");
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "seat", during: ["transfer"], law: { hold: .6 } }] }), /hold 0\.6 s is outside/);
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "seat", during: [], law: { allowance: .01 } }] }), /during must list phase names/);
  assert.throws(() => defineClassTable({ ...base, pairs: [
    { a: "skin", b: "seat", during: ["transfer"], law: { allowance: .02 } }, { a: "skin", b: "seat", during: ["transfer", "stand"], law: { allowance: .025 } },
  ] }), /ambiguous allowance for skin×seat/);
  // The hold travels through the codec and the hash.
  const H = defineClassTable({ ...base, pairs: [{ a: "skin", b: "seat", during: ["transfer"], law: { allowance: .03, hold: .25 } }] });
  const H2 = defineClassTable({ ...base, pairs: [{ a: "skin", b: "seat", during: ["transfer"], law: { allowance: .03, hold: .2 } }] });
  const H3 = defineClassTable({ ...base, pairs: [{ a: "skin", b: "seat", during: ["stand"], law: { allowance: .03, hold: .25 } }] });
  assert.equal(new Set([H.hash, H2.hash, H3.hash]).size, 3);
});

test("codec layouts: an old table keeps its pinned hash as the codec grows (SYSTEM §1)", () => {
  const as0 = (version: string, over: Partial<ClassTableInput> = {}): ClassTableInput => ({ id: SURFACE_CLASSES.id, version, classes: SURFACE_CLASSES.classes, pairs: SURFACE_CLASSES.pairs, byMaterial: SURFACE_CLASSES.byMaterial, byRole: SURFACE_CLASSES.byRole, ...over });
  // keel/surface-classes@1.1.0 as pinned at 8d1df447, and @1.0.0 as pinned at 910a910d (the bolster at .008, no bolster rows).
  // 1.3.0's sit fields (foam, halfPressure) are the only class change since 1.1.0: without them it is 1.1.0 / 1.2.0.
  // 1.5.0 added only the strand x fabric rows: without them the table is 1.4.0, byte for byte.
  const pre15 = SURFACE_CLASSES.pairs.filter(r => !(r.a === "strand" && r.b.startsWith("fabric")));
  assert.equal(SURFACE_CLASSES.pairs.length - pre15.length, 5);
  assert.equal(classTableHash(as0("1.4.0", { pairs: pre15 })), "08152e6ddcf5d6bd", "1.4.0 as accepted (a3b7fe32)");
  assert.equal(classTableLayout(as0("1.4.0", { pairs: pre15 })).version, "1.4.0");
  assert.equal(classTableLayout(as0("1.5.0")).version, "1.5.0");
  // A row without the flag fits the 1.4.0 layout (the row field alone picks the new layout).
  const noFlag = SURFACE_CLASSES.pairs.map(({ unverified: _u, ...r }) => r);
  assert.equal(classTableLayout(as0("1.5.0", { pairs: noFlag })).version, "1.4.0");
  // 1.4.0 added only the classes skin.glute / skin.thigh: without them the table is 1.3.0, byte for byte.
  const pre14 = SURFACE_CLASSES.classes.filter(c => c.id !== "skin.glute" && c.id !== "skin.thigh");
  assert.equal(classTableHash(as0("1.3.0", { classes: pre14, pairs: pre15 })), "c5c447461a6591da", "1.3.0 as accepted (05aaf55d)");
  assert.equal(classTableLayout(as0("1.3.0", { classes: pre14, pairs: pre15 })).version, "1.3.0");
  const no13 = pre14.map(({ foam: _f, halfPressure: _h, ...c }) => c);
  const as = (version: string, over: Partial<ClassTableInput> = {}): ClassTableInput => as0(version, { classes: no13, pairs: pre15, ...over });
  assert.equal(classTableHash(as("1.1.0")), "b6006352d52d2bf5");
  assert.equal(classTableLayout(as("1.1.0")).version, "1.1.0");
  assert.equal(classTableHash(as("1.2.0")), "8159d689961c89f1", "1.2.0 as accepted (e52a5d11)");
  const v10 = as("1.0.0", {
    classes: no13.map(c => c.id === "seat.foam.bolster" ? { ...c, compress: .008 } : c),
    pairs: pre15.filter(r => !(r.b === "seat.foam.bolster" && (r.a === "skin" || r.a === "fabric"))),
  });
  assert.equal(classTableLayout(v10).version, "1.0.0");
  assert.equal(classTableHash(v10), "82064bc257fe0e0d");
  // A table that uses a newer field takes the layout that holds it (and its bytes round-trip there).
  const v12 = as("1.2.0", { pairs: [...pre15, { a: "strand", b: "strand", law: { behaviour: "ignore" } }] });
  assert.equal(classTableLayout(v12).version, "1.2.0");
  assert.notEqual(classTableHash(v12), SURFACE_CLASSES.hash);
  const v12t = as("1.2.0", { pairs: [...pre15, { a: "skin", b: "rigid.panel", law: { tierTolerance: { mid: .011 } } }] });
  assert.equal(classTableLayout(v12t).version, "1.2.0");
  const rec = { id: "x", version: "1.2.0", classes: [], pairs: [{ a: "skin", b: "rigid", law: { tolerance: .004, behaviour: "soft", tierTolerance: { mid: .008 } } }], byMaterial: {}, byRole: {} };
  assert.deepEqual(JSON.parse(JSON.stringify(decode(CLASS_TABLE, encode(CLASS_TABLE, rec as never)))), rec);
});

test("heldVerdict: a held law is red only above the allowance for longer than the hold, or 2 cm past it at all", () => {
  const held = SURFACE_CLASSES.law("skin", "seat.foam.bolster", "transfer"), still = SURFACE_CLASSES.law("skin", "seat.foam.bolster");
  const series = (mm: number, ticks: number, pad = 10) => [...Array(pad).fill(0), ...Array(ticks).fill(mm / 1000), ...Array(pad).fill(0)];
  assert.deepEqual(heldVerdict(held, series(40, 15)), { red: false, amber: true, worst: .04, longestAbove: .25 }, "40 mm for exactly 0.25 s: amber (above 36), not red");
  assert.equal(heldVerdict(held, series(40, 16)).red, true, "held past 0.25 s");
  assert.equal(heldVerdict(held, series(33, 12)).amber, false, "33 mm briefly: within the tolerance");
  assert.equal(heldVerdict(held, series(51, 2)).red, true, "2 cm past the allowance is red at once: a hold never hides a 2 cm+ defect");
  assert.equal(heldVerdict(still, series(22, 1)).red, true, "a static law is red above its tolerance at once, as before");
  assert.equal(heldVerdict(still, series(21, 60)).red, false);
});

test("solver phases: step / pairs take the take's phase; the bolster reads 30 mm only in transfer|egress|stand", () => {
  const body: Body = { joints: {}, spine: [], chains: {}, proxies: ["pelvis", "thigh.left"].map(id => ({ id, from: id, to: id, radius: .05 })), strands: { "hair.0": { points: [], radius: .01 } } };
  const ball = { kind: "sphere", center: [0, 0, 0], radius: .1 } as const;
  const layers: PlacedLayer[] = ["seat.cushion", "seat.bolster.left", "seat.back"].map(id => ({ id, prim: ball, allowance: .01, set: "fixture", hash: "0" }));
  const solver = createLayerSolver(), at = (phase?: string) => Object.fromEntries(solver.pairs(body, layers, phase).map(p => [`${p.proxy}|${p.layer}`, p.allowance]));
  const stat = at();
  assert.deepEqual([stat["thigh.left|seat.bolster.left"], stat["thigh.left|seat.cushion"], stat["hair.0|seat.back"]], [.015, .010, .005]);
  assert.deepEqual(at("seated"), stat, "a phase without rows is static");
  for (const ph of ["transfer", "egress", "stand"]) {
    const t = at(ph);
    assert.equal(t["thigh.left|seat.bolster.left"], .030, ph);
    assert.equal(t["thigh.left|seat.cushion"], .010, `${ph}: the cushion is not loosened`);
    assert.equal(t["hair.0|seat.back"], .005);
  }
  assert.deepEqual(at(), stat, "back to static after a phase (the pair cache follows the phase)");
});
