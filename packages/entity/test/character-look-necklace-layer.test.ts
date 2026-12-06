// The necklace's layer (SYSTEM.md §10.3): the recipe field, the outfit's allowed states, the seed, and the checks
// (air spans behind the neck, the layer's side, through the cloth's face), on the plain upper body of the necklace test.
import { test } from "bun:test";
import assert from "node:assert/strict";
import {
  CHAIN_GAUGES, ChainSim, HER_NECKLACE, backArc, backArcSupport, diagnoseNecklace, necklaceDesign, necklaceLayerOptions, parseNecklaceLayer,
  seedNecklaceLayer, defaultNecklaceLayer, type ChainShell, type NeckGarment, type NecklaceSpec,
} from "../src/character-look/index.ts";

const smin = (a: number, b: number, k: number) => { const h = Math.max(k - Math.abs(a - b), 0) / k; return Math.min(a, b) - (h * h * k) / 4; };
const rbox = (x: number, y: number, z: number, hx: number, hy: number, hz: number, r: number) => {
  const qx = Math.abs(x) - hx + r, qy = Math.abs(y - 0.27) - hy + r, qz = Math.abs(z) - hz + r;
  return Math.hypot(Math.max(qx, 0), Math.max(qy, 0), Math.max(qz, 0)) + Math.min(Math.max(qx, qy, qz), 0) - r;
};
const cap = (x: number, y: number, z: number) => Math.hypot(x, y - Math.max(0.4, Math.min(0.65, y)), z + 0.012) - 0.054;
const body = (x: number, y: number, z: number) => smin(rbox(x, y, z, 0.17, 0.2, 0.09, 0.07), cap(x, y, z), 0.05);
const shell: ChainShell = { d: body };
let nz = 0; while (body(0, 0.47, nz) < 0) nz += 0.0005;
let cz = 0; while (body(0, 0.5, cz) < 0) cz -= 0.0005;
const NECK = { notch: [0, 0.47, nz] as const, c7: [0, 0.5, cz] as const, halfWidth: 0.054 };
const friction = () => ({ static: 0.6, kinetic: 0.45 });
const sim = (spec: NecklaceSpec, sh = shell) => { const s = new ChainSim(spec, sh, NECK, { friction }); s.settle(); return s; };
const CREW: NeckGarment = { name: "top", neckline: "crew", depth: 0.012 };
const OPEN_JACKET: NeckGarment = { name: "outer", neckline: "v-neck", open: true, depth: 0.12 };
// (an open neck the seed draws on: a scoop top the front hangs below, no closed layer over it)
const SCOOP: NeckGarment = { name: "top", neckline: "scoop", depth: 0.02 };

test("necklace layer: the field's grammar and the design classes", () => {
  assert.deepEqual(parseNecklaceLayer("under:top"), { side: "under", layer: "top" });
  assert.deepEqual(parseNecklaceLayer("over:outer"), { side: "over", layer: "outer" });
  for (const bad of ["over", "under:", "inside:top", "over:Top", "under:top@front"]) assert.throws(() => parseNecklaceLayer(bad), bad);
  assert.equal(necklaceDesign(HER_NECKLACE), "pendant");
  assert.equal(necklaceDesign({ ...HER_NECKLACE, pendant: { kind: "none", size: 0, mass: 0 } }), "fine-chain");
  assert.equal(necklaceDesign({ ...HER_NECKLACE, pendant: { kind: "coin", size: 0.025, mass: 4 } }), "statement");
  assert.equal(necklaceDesign({ ...HER_NECKLACE, gauge: CHAIN_GAUGES.medium, pendant: { kind: "bar", size: 0.03, mass: 2 } }), "statement");
  assert.equal(necklaceDesign({ ...HER_NECKLACE, gauge: CHAIN_GAUGES.medium, pendant: { kind: "initial", size: 0.012, mass: 1 } }), "tag");
  assert.equal(necklaceDesign({ ...HER_NECKLACE, pendant: { kind: "locket", size: 0.018, mass: 2 } }), "locket");
});

test("necklace layer: the outfit gates the states; the seed draws only valid ones", () => {
  // a crew top: a princess may go over it or under it
  const crew = necklaceLayerOptions(HER_NECKLACE, [CREW]);
  assert.ok(crew.find((o) => o.layer === "over:top")!.valid && crew.find((o) => o.layer === "under:top")!.valid);
  // a choker: on the skin only
  const ch = necklaceLayerOptions({ ...HER_NECKLACE, length: 0.36 }, [CREW, OPEN_JACKET]);
  assert.deepEqual(ch.filter((o) => o.valid).map((o) => o.layer), ["under:top"]);
  // an open jacket: never over it
  const op = necklaceLayerOptions(HER_NECKLACE, [CREW, OPEN_JACKET]);
  assert.equal(op.find((o) => o.layer === "over:outer")!.valid, false);
  // the catalogue's shared gate (legalNecklaceLayers, open jacket: under:top | over:top): under:outer folded away
  const lg = necklaceLayerOptions(HER_NECKLACE, [CREW, OPEN_JACKET], { legal: ["under:top", "over:top"] });
  assert.deepEqual(lg.filter((o) => o.valid).map((o) => o.layer).sort(), ["over:top", "under:top"]);
  // an open jacket with a stand collar (hers): the collar is a back to rest on, so over it is legal (on the collar at
  // the back, into the open front); the catalogue's gate for it adds over:outer, under:outer still folded into over:top
  const STAND = { ...OPEN_JACKET, collar: "stand" as const };
  // (the owner's call: over it only for a statement chain a recipe picks explicitly; hers, a pendant, stays under)
  const sc = necklaceLayerOptions(HER_NECKLACE, [CREW, STAND], { legal: ["under:top", "over:top", "over:outer"] });
  assert.deepEqual(sc.filter((o) => o.valid).map((o) => o.layer).sort(), ["over:top", "under:top"]);
  assert.match(sc.find((o) => o.layer === "over:outer")!.why, /statement chain only/);
  const big = { ...HER_NECKLACE, pendant: { kind: "coin" as const, size: 0.025, mass: 4 } };
  assert.equal(necklaceLayerOptions(big, [CREW, STAND]).find((o) => o.layer === "over:outer")!.valid, false);
  const sx = necklaceLayerOptions(big, [CREW, STAND], { explicit: true, legal: ["under:top", "over:top", "over:outer"] });
  assert.deepEqual(sx.filter((o) => o.valid).map((o) => o.layer).sort(), ["over:outer", "over:top", "under:top"]);
  assert.match(sx.find((o) => o.layer === "over:outer")!.why, /stand collar/);
  // the fixed default: a stand collar or a closed neck is under the innermost, every seed; an open neck is seeded
  assert.equal(defaultNecklaceLayer([CREW, STAND]), "under:top");
  assert.equal(defaultNecklaceLayer([SCOOP, STAND]), "under:top");
  assert.equal(defaultNecklaceLayer([CREW]), "under:top");
  assert.equal(defaultNecklaceLayer([SCOOP, { ...OPEN_JACKET, open: false }]), "under:top");
  assert.equal(defaultNecklaceLayer([SCOOP, OPEN_JACKET]), null);
  assert.equal(defaultNecklaceLayer([SCOOP]), null);
  for (let k = 0; k < 50; k++) assert.equal(seedNecklaceLayer(k, big, [SCOOP, STAND]), "under:top");
  assert.equal(necklaceLayerOptions({ ...HER_NECKLACE, length: 0.36 }, [CREW, STAND]).find((o) => o.layer === "over:outer")!.valid, false);
  // a deep scoop the front stays above: not over it either (the chain is on the skin in the opening)
  assert.equal(necklaceLayerOptions(HER_NECKLACE, [{ name: "top", neckline: "scoop", depth: 0.07 }], { drop: 0.025 }).find((o) => o.layer === "over:top")!.valid, false);
  // the seed: deterministic, always valid, both states drawn across seeds; design and cluster tilt the odds
  const ops = necklaceLayerOptions(HER_NECKLACE, [SCOOP, OPEN_JACKET]);
  const valid = new Set(ops.filter((o) => o.valid).map((o) => o.layer));
  const seen = new Map<string, number>();
  for (let s = 0; s < 400; s++) {
    const l = seedNecklaceLayer(s, HER_NECKLACE, [SCOOP, OPEN_JACKET])!;
    assert.equal(l, seedNecklaceLayer(s, HER_NECKLACE, [SCOOP, OPEN_JACKET]));
    assert.ok(valid.has(l), l);
    seen.set(l, (seen.get(l) ?? 0) + 1);
  }
  assert.ok(seen.size >= 2, JSON.stringify([...seen]));
  const over = (spec: NecklaceSpec, cluster: string) => { let k = 0; for (let s = 0; s < 600; s++) if (seedNecklaceLayer(s, spec, [SCOOP], { cluster, drop: 0.05 })!.startsWith("over")) k++; return k / 600; };
  const fine = { ...HER_NECKLACE, pendant: { kind: "none" as const, size: 0, mass: 0 } };
  assert.ok(over(HER_NECKLACE, "traditional") > over(fine, "traditional") + 0.15);
  assert.ok(over(HER_NECKLACE, "maximalist") > over(HER_NECKLACE, "minimal"));
  assert.equal(seedNecklaceLayer(1, HER_NECKLACE, []), null);
});

test("necklace back arc: rests on its support under gravity; an air span is found", () => {
  const s = sim(HER_NECKLACE), c = s.curve();
  const b = backArcSupport(c, NECK, body, s.radius);
  assert.ok(backArc(c, NECK).length > s.n * 0.3, `back nodes ${backArc(c, NECK).length}`);
  assert.ok(b.onFrac >= 0.85 && b.maxSpan <= 0.015, JSON.stringify(b));
  // lift the back arc 4 mm off the body: the check reports it
  const lifted = c.map((p, i) => (backArc(c, NECK).includes(i) ? ([p[0], p[1] + 0.004, p[2] - 0.004] as const) : p));
  const d = diagnoseNecklace({ curve: lifted, radius: s.radius, neck: NECK, layer: "under:top", layers: [{ name: "top", d: (x, y, z) => body(x, y, z) - 0.004 }], skin: body, support: body });
  assert.ok(d.findings.some((f) => f.code === "necklace.air-span"), JSON.stringify(d.findings));
});

test("necklace layer checks: on the wrong side, through the face, clean when right", () => {
  const s = sim(HER_NECKLACE), c = s.curve();
  // a top: the body plus 3 mm below the neck's base (a crew), its own field
  const top = (x: number, y: number, z: number) => (y < 0.455 ? body(x, y, z) - 0.003 : Math.max(body(x, y, z) - 0.003, 0.455 - y));
  // under the top, resting on the skin: clean (the top's face 3 mm over a 0.55 mm chain)
  const ok = diagnoseNecklace({ curve: c, radius: s.radius, neck: NECK, layer: "under:top", layers: [{ name: "top", d: top }], skin: body, support: body });
  assert.ok(!ok.findings.some((f) => f.code !== "necklace.air-span"), JSON.stringify(ok.findings));
  // "over:top" while it lies on the skin under it: the wrong side
  const wrong = diagnoseNecklace({ curve: c, radius: s.radius, neck: NECK, layer: "over:top", layers: [{ name: "top", d: top }], skin: body, support: top });
  assert.ok(wrong.findings.some((f) => f.code === "necklace.layer-violation"), JSON.stringify(wrong.findings));
  // a cloth 0.3 mm over the skin: the chain is through its face
  const tight = (x: number, y: number, z: number) => body(x, y, z) - 0.0003;
  const thr = diagnoseNecklace({ curve: c, radius: s.radius, neck: NECK, layer: "under:top", layers: [{ name: "top", d: tight }], skin: body, support: body });
  assert.ok(thr.findings.some((f) => f.code === "necklace.through-cloth"), JSON.stringify(thr.findings));
});

test("chain sim: a moving support (the neck turning) pushes the chain round, never through", () => {
  const s = sim(HER_NECKLACE);
  s.freeze();
  // the neck's column turns into an ellipse whose long axis swings to the back
  for (let i = 0; i < 120; i++) {
    const a = Math.min(1, i / 60) * 0.9, ca = Math.cos(a), sa = Math.sin(a);
    const neck = (x: number, y: number, z: number) => { const u = ca * x - sa * (z + 0.012), v = sa * x + ca * (z + 0.012); return Math.hypot(u / 0.06, v / 0.045) * 0.045 - 0.045 + (y > 0.65 ? y - 0.65 : 0); };
    s.setDynamic(neck);
    s.step(1 / 60);
    let worst = Infinity;
    for (let k = 0; k < s.n; k++) { const p = s.at(k); if (p[1] > 0.46) worst = Math.min(worst, neck(p[0], p[1], p[2]) - s.radius); }
    assert.ok(worst > -0.0006, `frame ${i}: ${worst}`);
  }
});
