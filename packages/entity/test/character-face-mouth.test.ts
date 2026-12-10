// character-face/mouth: the recipe (determinism, own streams, bounds, the saved mouths, validation), the arch layout
// (measured occlusion equals the recipe's, contacts, behind the lips, jaw range), the geometry per tier (a pure function
// of the inputs, fixed topology), marks, and the diagnose over a seed sheet against the MouthMarks stub.
import assert from "node:assert/strict";
import test from "node:test";
import { mouth as M } from "../src/character-face/index.ts";

const MK = M.stubMouthMarks();
const MM = 0.001;

test("mouth recipe: the same seed gives the same mouth; another seed another", () => {
  const a = M.mouthOf(41, { frame: "f" }), b = M.mouthOf(41, { frame: "f" }), c = M.mouthOf(42, { frame: "f" });
  assert.equal(JSON.stringify(a), JSON.stringify(b));
  assert.notEqual(JSON.stringify(a), JSON.stringify(c));
});

test("mouth recipe: pinning one field moves no other (own streams)", () => {
  const a = M.mouthOf(7, { frame: "m" }), b = M.mouthOf(7, { frame: "m" }, { teeth: { shape: a.teeth.shape === "square" ? "ovoid" : "square" } });
  assert.notEqual(a.teeth.shape, b.teeth.shape);
  assert.equal(JSON.stringify({ ...a.teeth, shape: 0 }), JSON.stringify({ ...b.teeth, shape: 0 }));
  assert.deepEqual(a.occlusion, b.occlusion);
});

test("mouth recipe: 2000 seeds stay valid, every class and shape occurs", () => {
  const cls = new Set<string>(), shp = new Set<string>();
  for (let i = 0; i < 2000; i++) {
    const m = M.mouthOf(i, { frame: i % 2 ? "m" : "f" });
    assert.deepEqual(M.validateMouth(m), [], `seed ${i}`);
    cls.add(m.occlusion.cls); shp.add(m.teeth.shape);
  }
  assert.deepEqual([...cls].sort(), ["I", "II", "III"]);
  assert.equal(shp.size, 3);
});

test("mouth recipe: the saved mouths are valid and clean (class I, no marks)", () => {
  for (const m of [M.HER_MOUTH, M.HIM_MOUTH]) { assert.deepEqual(M.validateMouth(m), []); assert.equal(m.occlusion.cls, "I"); assert.equal(m.teeth.marks.length, 0); }
});

test("mouth recipe: an unbuildable occlusion pin is a validation error", () => {
  const m = M.mouthOf(1, { frame: "f" }, { occlusion: { cls: "I", overjet: 0.001, overbite: 0.004 } });
  assert.ok(M.validateMouth(m).some((e) => e.includes("too small for an overbite")));
});

test("mouth recipe: enamel shade darkens and yellows with age on average", () => {
  let y = 0, o = 0;
  for (let i = 0; i < 200; i++) {
    const a = M.mouthOf(i, { frame: "f", face: { version: "keel.character.face@1", lineage: null, shape: null, age: 22, var: {} as never } });
    const b = M.mouthOf(i, { frame: "f", face: { version: "keel.character.face@1", lineage: null, shape: null, age: 66, var: {} as never } });
    y += a.teeth.shadeL - b.teeth.shadeL; o += b.teeth.shadeB - a.teeth.shadeB;
  }
  assert.ok(y > 0 && o > 0);
});

test("arch: the measured overjet and overbite equal the recipe's (Her, Him, classes I-III)", () => {
  const rows = [M.HER_MOUTH, M.HIM_MOUTH, M.mouthOf(3, { frame: "f" }, { occlusion: { cls: "III" } }), M.mouthOf(9, { frame: "m" }, { occlusion: { cls: "II" } })];
  for (const m of rows) {
    const L = M.archLayout(m, MK, { seed: "t" });
    assert.ok(Math.abs(L.overjet - m.occlusion.overjet) < 0.3 * MM, `overjet ${L.overjet} vs ${m.occlusion.overjet}`);
    assert.ok(Math.abs(L.overbite - m.occlusion.overbite) < 0.3 * MM, `overbite ${L.overbite} vs ${m.occlusion.overbite}`);
  }
});

test("arch: 32 teeth for a full dentition; marked-missing teeth are absent", () => {
  const full = M.mouthOf(0, { frame: "f" }, { teeth: { marks: [] } });
  assert.equal(M.archLayout(full, MK).teeth.length, 32);
  const gap = M.mouthOf(0, { frame: "f" }, { teeth: { marks: [{ tooth: 12, kind: "missing" }, { tooth: 28, kind: "missing" }] } });
  const L = M.archLayout(gap, MK);
  assert.equal(L.teeth.length, 30);
  assert.ok(!L.teeth.some((t) => t.fdi === 12 || t.fdi === 28));
});

test("arch: a gold crown and a chip land on the named tooth", () => {
  const m = M.mouthOf(0, { frame: "m" }, { teeth: { marks: [{ tooth: 21, kind: "gold" }, { tooth: 11, kind: "chipped", k: 0.8 }] } });
  const L = M.archLayout(m, MK);
  assert.equal(L.teeth.find((t) => t.fdi === 21)!.material, "gold");
  assert.equal(L.teeth.find((t) => t.fdi === 11)!.chip, 0.8);
  const b = M.buildMouth(m, L, "hero");
  assert.deepEqual(b.meshes.find((q) => q.material === "gold")!.fdi, [21]);
});

test("arch: a midline diastema opens the gap between the centrals", () => {
  const a = M.archLayout(M.HER_MOUTH, MK), b = M.archLayout({ ...M.HER_MOUTH, teeth: { ...M.HER_MOUTH.teeth, spacing: 0.0015 } }, MK);
  const gap = (L: M.ArchLayout) => { const r = L.teeth.find((t) => t.fdi === 11)!, l = L.teeth.find((t) => t.fdi === 21)!; return l.frame.o[0] - r.frame.o[0]; };
  assert.ok(gap(b) - gap(a) > 1.2 * MM, `${gap(b) - gap(a)}`);
});

test("arch: jaw range: speech opening 15 mm at 8-14 deg, the 45 mm maximum under the anatomical limit", () => {
  const L = M.archLayout(M.HER_MOUTH, MK);
  assert.ok(Math.abs(M.jawOpening(L, 0) + M.HER_MOUTH.occlusion.overbite) < 0.05 * MM);
  const c = M.jawClamp(L);
  assert.ok(c.speech > (8 * Math.PI) / 180 && c.speech < (14 * Math.PI) / 180, `${c.speech}`);
  assert.ok(c.max < M.MOUTH_LIMITS.maxJawAngle && c.max > c.speech);
  for (let a = 0; a < 0.5; a += 0.05) assert.ok(M.jawOpening(L, a + 0.05) > M.jawOpening(L, a));
});

test("geometry: each tier's topology is a pure function of the inputs; tiers shrink with distance", () => {
  const L = M.archLayout(M.HIM_MOUTH, MK, { seed: "him" });
  const h1 = M.buildMouth(M.HIM_MOUTH, L, "hero"), h2 = M.buildMouth(M.HIM_MOUTH, M.archLayout(M.HIM_MOUTH, MK, { seed: "him" }), "hero");
  assert.equal(JSON.stringify(h1), JSON.stringify(h2));
  const n = M.buildMouth(M.HIM_MOUTH, L, "near"), f = M.buildMouth(M.HIM_MOUTH, L, "far"), p = M.buildMouth(M.HIM_MOUTH, L, "px128");
  assert.ok(h1.tris > n.tris && n.tris > f.tris && f.tris > 0 && p.tris === 0);
  assert.ok(h1.tris < 10000 && n.tris < 2500 && f.tris <= 80);
  // the same recipe on another seed's crowding stream differs only in positions, never in vertex or index counts
  const o = M.buildMouth(M.HIM_MOUTH, M.archLayout(M.HIM_MOUTH, MK, { seed: "other" }), "hero");
  assert.deepEqual(o.meshes.map((q) => [q.pos.length, q.ix.length]), h1.meshes.map((q) => [q.pos.length, q.ix.length]));
  for (const q of h1.meshes) for (const v of [...q.pos, ...q.nor]) assert.ok(Number.isFinite(v));
});

test("geometry: keep builds only the named crowns; gums and tongue keep their topology", () => {
  const L = M.archLayout(M.HER_MOUTH, MK);
  const all = M.buildMouth(M.HER_MOUTH, L, "hero"), front = M.buildMouth(M.HER_MOUTH, L, "hero", { keep: (f) => f % 10 <= 3 });
  assert.deepEqual(front.meshes.flatMap((q) => q.fdi ?? []).sort(), [11, 12, 13, 21, 22, 23, 31, 32, 33, 41, 42, 43]);
  const soft = (b: M.MouthBuild) => b.meshes.filter((q) => !q.fdi).map((q) => [q.name, q.pos.length, q.ix.length]);
  assert.deepEqual(soft(front), soft(all));
  assert.ok(front.tris < all.tris);
});

test("geometry: crowns face outward (normals point away from the crown's axis)", () => {
  const L = M.archLayout(M.HER_MOUTH, MK);
  const t = L.teeth.find((x) => x.fdi === 11)!;
  const pos: number[] = [], ix: number[] = [];
  M.crownMesh(t, { rings: 6, around: 16, cap: 3 }, pos, ix);
  // signed volume of the closed-but-for-the-cervix crown, measured about its cervical centre, is positive
  let vol = 0;
  const o = t.frame.o;
  for (let i = 0; i < ix.length; i += 3) {
    const a = [pos[ix[i]! * 3]! - o[0], pos[ix[i]! * 3 + 1]! - o[1], pos[ix[i]! * 3 + 2]! - o[2]];
    const b = [pos[ix[i + 1]! * 3]! - o[0], pos[ix[i + 1]! * 3 + 1]! - o[1], pos[ix[i + 1]! * 3 + 2]! - o[2]];
    const c = [pos[ix[i + 2]! * 3]! - o[0], pos[ix[i + 2]! * 3 + 1]! - o[1], pos[ix[i + 2]! * 3 + 2]! - o[2]];
    vol += a[0]! * (b[1]! * c[2]! - b[2]! * c[1]!) - a[1]! * (b[0]! * c[2]! - b[2]! * c[0]!) + a[2]! * (b[0]! * c[1]! - b[1]! * c[0]!);
  }
  assert.ok(vol > 0, `${vol}`);
});

test("diagnose: Her, Him and a 24-seed sheet are clean against the stub marks", () => {
  const rows: [string, M.CharacterMouth][] = [["her", M.HER_MOUTH], ["him", M.HIM_MOUTH]];
  for (let i = 0; i < 24; i++) rows.push([`s${i}`, M.mouthOf(i, { frame: i % 2 ? "m" : "f" })]);
  for (const [n, m] of rows) {
    const reds = M.diagnoseMouth(m, M.archLayout(m, MK, { seed: n })).filter((f) => f.level === "red");
    assert.deepEqual(reds.map((f) => f.message), [], n);
  }
});

test("diagnose: it catches a lip pushed into the teeth and a tooth past the lips", () => {
  const L = M.archLayout(M.HER_MOUTH, MK);
  const t = L.teeth.find((x) => x.fdi === 21)!;
  const inside: M.V3 = [t.frame.o[0] + t.frame.v[0] * t.dims.h * 0.5, t.frame.o[1] + t.frame.v[1] * t.dims.h * 0.5, t.frame.o[2] + t.frame.v[2] * t.dims.h * 0.5];
  const f = M.diagnoseMouth(M.HER_MOUTH, L, { lips: [{ points: [inside], jaw: 0 }] });
  assert.ok(f.some((x) => x.rule === "mouth.lip-through-teeth"));
  const forward = { ...L, teeth: L.teeth.map((x) => ({ ...x, frame: { ...x.frame, o: [x.frame.o[0], x.frame.o[1], x.frame.o[2] + 0.004] as M.V3 } })) };
  assert.ok(M.diagnoseMouth(M.HER_MOUTH, forward).some((x) => x.rule === "mouth.behind-lips"));
});
