// character-face: seeded determinism and field independence, the saved faces, bounds over many seeds, the stage keys
// (a tone or a mark never touches face.shape), rarity, the skin model's calibration on the Monk scale, the commission
// vocabulary and the validator.
import assert from "node:assert/strict";
import test from "node:test";
import {
  FACE_FIELDS, FIELD_RANGES, HER_FACE, HIM_FACE, HER_SKIN, MST, commissionFacePins, commissionSkinPins, faceOf, faceStages, monkColour, skinAlbedo, skinOf,
  validateFace, toneOfColour, albedoOf, ZERO_VAR,
} from "../src/character-face/index.ts";

test("face: the same seed gives the same recipe; another seed another face", () => {
  const a = faceOf(1234, { frame: "f" }), b = faceOf(1234, { frame: "f" }), c = faceOf(1235, { frame: "f" });
  assert.equal(JSON.stringify(a), JSON.stringify(b));
  assert.notEqual(JSON.stringify(a.var), JSON.stringify(c.var));
  assert.equal(JSON.stringify(skinOf(77, { frame: "m", face: a })), JSON.stringify(skinOf(77, { frame: "m", face: a })));
});

test("face: pinning a field moves no other field (own streams)", () => {
  const base = faceOf(99, { frame: "f" });
  const pinned = faceOf(99, { frame: "f" }, { var: { noseBridge: 0.002 } });
  assert.equal(pinned.var.noseBridge, 0.002);
  for (const f of FACE_FIELDS) if (f !== "noseBridge") assert.equal(pinned.var[f], base.var[f], f);
});

test("face: the saved faces are the base's own (no variety)", () => {
  for (const f of [HER_FACE, HIM_FACE]) for (const k of FACE_FIELDS) assert.equal(f.var[k], 0);
  assert.deepEqual(albedoOf(HER_SKIN), [0.52, 0.35, 0.25]);
});

test("face: every field inside its bounds over 3000 seeds, and the population covers the range", () => {
  const lo: Record<string, number> = {}, hi: Record<string, number> = {};
  for (let s = 0; s < 3000; s++) {
    const f = faceOf(s, { frame: s % 2 ? "m" : "f" });
    for (const k of FACE_FIELDS) {
      const v = f.var[k], r = FIELD_RANGES[k];
      assert.ok(v >= r.lo - 1e-12 && v <= r.hi + 1e-12, `${s} ${k} ${v}`);
      lo[k] = Math.min(lo[k] ?? 1, v); hi[k] = Math.max(hi[k] ?? -1, v);
    }
  }
  for (const k of FACE_FIELDS) if (!["cleft", "nasolabialDepth", "underEye", "cheekHollow", "hooded", "monolid"].includes(k)) assert.ok(hi[k]! - lo[k]! > 2.5 * FIELD_RANGES[k].sd, `${k} spread`);
});

test("stages: a tone or a mark change keeps face.shape; a shape change keeps skin.tone", () => {
  const f = faceOf(5, { frame: "f" }), s = skinOf(5, { frame: "f", face: f });
  const k0 = faceStages(f, s, "f");
  const k1 = faceStages(f, { ...s, tone: { mode: "rgb", albedo: [0.2, 0.1, 0.05] } }, "f");
  const k2 = faceStages(f, { ...s, marks: { ...s.marks, acne: 0.7 } }, "f");
  const k3 = faceStages({ ...f, var: { ...f.var, dorsum: 0.001 } }, s, "f");
  assert.equal(k1["face.shape"], k0["face.shape"]); assert.notEqual(k1["skin.tone"], k0["skin.tone"]);
  assert.equal(k2["face.shape"], k0["face.shape"]); assert.equal(k2["skin.tone"], k0["skin.tone"]); assert.notEqual(k2["skin.marks"], k0["skin.marks"]);
  assert.notEqual(k3["face.shape"], k0["face.shape"]); assert.equal(k3["skin.tone"], k0["skin.tone"]);
});

test("skin: the scale's ends are the Monk swatches; value falls with melanin (the swatches 2-3 within 0.03); a colour fits back", () => {
  for (const [m, i] of [[0, 0], [1, 9]] as const) for (let c = 0; c < 3; c++) assert.ok(Math.abs(monkColour(m)[c]! - MST[i]![c]!) < 1e-12);
  let last = 1;
  for (let i = 0; i <= 20; i++) { const a = skinAlbedo({ melanin: i / 20, undertone: "neutral", undertoneK: 0, blood: 0, carotene: 0 }); const y = 0.2126 * a[0] + 0.7152 * a[1] + 0.0722 * a[2]; assert.ok(y < last + 0.03, `${i}`); last = y; }
  for (const m of [0.1, 0.45, 0.8]) { const c = skinAlbedo({ melanin: m, undertone: "warm", undertoneK: 0.8, blood: 0, carotene: 0 }); const t = toneOfColour(c); assert.ok(Math.abs(t.melanin - m) < 0.06, `${m} -> ${t.melanin}`); }
});

test("rarity over 3000 seeds: every Monk tone, monolid, hooding, freckles, moles, rare marks", () => {
  const N = 3000, monk = new Array(10).fill(0); let mono = 0, hood = 0, fr = 0, mole = 0, cleft = 0, vit = 0, scar = 0;
  for (let s = 0; s < N; s++) {
    const f = faceOf(s, { frame: "f" }), k = skinOf(s, { frame: "f", face: f });
    if (k.tone.mode === "model") monk[Math.min(9, Math.floor(k.tone.spec.melanin * 9.999))]++;
    if (f.var.monolid > 0.5) mono++; if (f.var.hooded > 0) hood++; if (f.var.cleft > 0) cleft++;
    if (k.marks.freckles.density > 0) fr++; if (k.marks.moles.length) mole++; if (k.marks.vitiligo > 0) vit++; if (k.marks.scars.length) scar++;
  }
  for (const c of monk) assert.ok(c > N * 0.025, `monk ${monk}`);
  assert.ok(mono > N * 0.04 && mono < N * 0.2, `monolid ${mono}`);
  assert.ok(hood > N * 0.15 && hood < N * 0.6, `hooded ${hood}`);
  assert.ok(cleft > N * 0.05 && cleft < N * 0.11);
  assert.ok(fr > N * 0.05 && fr < N * 0.35, `freckles ${fr}`);
  assert.ok(mole > N * 0.45 && mole < N * 0.75, `moles ${mole}`);
  assert.ok(vit > 10 && vit < 80, `vitiligo ${vit}`); assert.ok(scar > N * 0.03 && scar < N * 0.09);
});

test("commission: words and measurements become pinned fields; unset fields stay seeded", () => {
  const pins = commissionFacePins({ features: { nose: ["roman"], eyes: ["hooded", "wide-set"] }, shape: "square" });
  const f = faceOf(3, { frame: "m" }, pins), g = faceOf(3, { frame: "m" });
  assert.ok(Math.abs(f.var.dorsum - 2 * FIELD_RANGES.dorsum.sd) < 1e-12);
  assert.equal(f.var.hooded, 0.8); assert.equal(f.shape, "square");
  assert.equal(f.var.upperLip === g.var.upperLip || g.shape !== "square", true);
  assert.throws(() => commissionFacePins({ features: { nose: ["wobbly"] } }));
  const sp = commissionSkinPins({ tone: "deep", undertone: "warm", freckles: "light", moles: [{ at: "above-lip-left" }] });
  const s = skinOf(3, { frame: "m", face: f }, sp);
  assert.equal(s.tone.mode, "model"); assert.equal(s.marks.moles.length, 1); assert.equal(s.marks.freckles.density, 0.45);
});

test("validate: bounds and distortion combinations are re-tuned when seeded, reported when pinned", () => {
  const doll = { ...HER_FACE, var: { ...ZERO_VAR, eyeSize: 0.11, eyeSpacing: 0.0032, eyeDepth: -0.0022 } };
  const a = validateFace(doll, HER_SKIN, { fix: true });
  assert.ok(a.face.var.eyeSize < 0.11 && a.issues.some((i) => i.check === "doll-eyes" && i.fixed));
  const b = validateFace(doll, HER_SKIN, { fix: true, pinned: new Set(["eyeSize"]) });
  assert.equal(b.face.var.eyeSize, 0.11); assert.ok(b.issues.some((i) => i.check === "doll-eyes" && !i.fixed));
  for (let s = 0; s < 400; s++) { const f = faceOf(s, { frame: "f" }); assert.ok(validateFace(f, skinOf(s, { frame: "f", face: f })).numbers.distinct! <= 6.01); }
});

test("catalogue: every primitive in range, unique ids, recipes set known primitives inside their ranges", async () => {
  const { faceCatalogue } = await import("../src/character-face/index.ts");
  const c = faceCatalogue(200);
  const prims = new Map<string, { range?: readonly [number, number]; values?: readonly string[] }>();
  for (const k of c.categories) for (const p of k.primitives) { assert.ok(!prims.has(p.id), p.id); prims.set(p.id, p); assert.ok(p.description.length > 8, p.id); }
  const ids = new Set<string>();
  for (const k of c.categories) for (const r of k.recipes) {
    assert.ok(!ids.has(r.id), r.id); ids.add(r.id);
    for (const [id, v] of Object.entries(r.sets)) {
      const p = prims.get(id); assert.ok(p, `${r.id} sets unknown ${id}`);
      if (typeof v === "number" && p!.range) assert.ok(v >= p!.range[0] - 1e-9 && v <= p!.range[1] + 1e-9, `${r.id} ${id}=${v}`);
      if (typeof v === "string") assert.ok(p!.values?.includes(v), `${r.id} ${id}=${v}`);
    }
    assert.ok(r.rarity.f >= 0 && r.rarity.f <= 1);
  }
  assert.ok(c.categories.find((k) => k.id === "face.shape")!.recipes.length === 6);
});

test("neck: deterministic per seed, bounded, the saved necks are all zero, bases read apart, the Adam's apple is the men's", async () => {
  const { neckOf, NECK_FIELDS, NECK_RANGES, HER_NECK, HIM_NECK, neckStage } = await import("../src/character-face/index.ts");
  assert.deepEqual(neckOf(77, { frame: "m", age: 40 }), neckOf(77, { frame: "m", age: 40 }));
  for (const n of [HER_NECK, HIM_NECK]) for (const f of NECK_FIELDS) assert.equal(n.var[f], 0);
  const w: Record<string, number[]> = {};
  let larM = 0, larF = 0;
  for (let s = 0; s < 2000; s++) for (const frame of ["f", "m"] as const) {
    const n = neckOf(s, { frame, age: 20 + (s % 50) });
    for (const f of NECK_FIELDS) assert.ok(n.var[f] >= NECK_RANGES[f].lo - 1e-12 && n.var[f] <= NECK_RANGES[f].hi + 1e-12, `${f} ${n.var[f]}`);
    (w[n.base!] ??= []).push(n.var.width);
    if (frame === "m") larM += n.var.laryngeal; else larF += n.var.laryngeal;
  }
  const mean = (a: number[]) => a.reduce((x, y) => x + y, 0) / a.length;
  assert.ok(mean(w.heavy!) - mean(w.slim!) > 0.2, "heavy necks well over slim ones");
  assert.ok(larM / 2000 > 0.003 && larF / 2000 < 0.0012, "men's Adam's apples, women's slight");
  assert.notEqual(neckStage(neckOf(1, { frame: "f" })), neckStage(neckOf(2, { frame: "f" })));
});
