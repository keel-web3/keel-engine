// Earrings: seeded piercings by sex and age, the geometry per kind, the hoop's rest against jaw / neck / collar, the drop's
// pendulum, and the diagnose rules that name a failure.
import { test } from "bun:test";
import assert from "node:assert/strict";
import {
  EARRING_KINDS, EAR_RANGES, DropSim, HoopSim, diagnoseEarJewellery, diagnoseEarring, earringKey, earringParts, earringMass, failed, hoopPath, hoopPoint, YAW_MAX,
  fitEarSite, resolveSite, seedEarJewellery, solveHoop, channelAngle, toWorld, dot, sub, nrm, crs, add, type BuiltEar, type EarModel, type EarShell, type EarringSpec, type V3,
} from "../src/character-look/jewellery/index.ts";

// A plain head: an ellipsoid, a neck column under it and a shoulder line with a jacket collar standing 1 cm off the neck.
const sdEll = (p: V3, c: V3, r: V3) => { const k = Math.hypot((p[0] - c[0]) / r[0], (p[1] - c[1]) / r[1], (p[2] - c[2]) / r[2]); return (k - 1) * Math.min(...r); };
const neck = (p: V3) => Math.hypot(p[0], p[2] + 0.03) - 0.052 + Math.max(0, p[1] + 0.07) * 0 + (p[1] > -0.06 ? 0 : 0);
const skin = (p: V3): number => {
  const head = sdEll(p, [0, 0.02, 0], [0.078, 0.11, 0.095]);
  const nk = Math.max(neck(p), -0.06 - p[1] * -1 < 0 ? 0 : 0, p[1] - -0.04 > 0 ? 9 : -9 + 0) ;
  void nk;
  const column = Math.max(Math.hypot(p[0], p[2] + 0.03) - 0.052, p[1] - 0.0);
  const shoulder = Math.max(p[1] + 0.16 + 0.35 * Math.max(0, Math.abs(p[0]) - 0.05), Math.abs(p[0]) - 0.2, Math.abs(p[2]) - 0.1);
  return Math.min(head, column, shoulder);
};
const outer = (p: V3): number => Math.min(skin(p), Math.max(p[1] + 0.145 + 0.35 * Math.max(0, Math.abs(p[0]) - 0.05), Math.abs(p[0]) - 0.205, Math.abs(p[2]) - 0.105));
const shell: EarShell = { skin, outer };

const ear = (side: "L" | "R"): EarModel => {
  const sx = side === "L" ? 1 : -1;
  const n = (() => { const v: V3 = [sx, 0, 0.35]; const l = Math.hypot(...v); return [v[0] / l, v[1] / l, v[2] / l] as V3; })();
  const c: V3 = [sx * 0.08, 0, -0.01];
  // the ear: a plate through c with normal n, 8 mm thick at the lobe
  const plate = (p: V3) => { const d = (p[0] - c[0]) * n[0] + (p[1] - c[1]) * n[1] + (p[2] - c[2]) * n[2]; return d; };
  return {
    side, lobe: [sx * 0.08, -0.03, -0.01], top: [sx * 0.08, 0.035, -0.01], tragus: [sx * 0.072, 0.0, 0.012],
    snap: (p) => { const d = plate(p) - 0.002; return { p: [p[0] - n[0] * d, p[1] - n[1] * d, p[2] - n[2] * d], n, d }; },
    thickness: () => 0.004,
  };
};
const earShell = (side: "L" | "R"): EarShell => { const m = ear(side); return { skin: (p) => Math.min(skin(p), Math.abs(m.snap(p).d + 0.0) - 0.002 > 0 && p[1] > -0.045 && p[1] < 0.04 ? Math.abs(m.snap(p).d) - 0.002 : 9), outer }; };
const spec = (o: Partial<EarringSpec>): EarringSpec => ({ kind: "stud", metal: "gold", size: 0.004, gauge: 0.001, stone: null, ornament: "none", pave: false, ...o });
const build = (s: EarringSpec, side: "L" | "R" = "L", site = "lobe1" as const): BuiltEar => {
  const m = ear(side), st = resolveSite(m, site), sh = earShell(side);
  const piercing = { site, item: s };
  if (s.kind === "hoop" || s.kind === "huggie") {
    const h = solveHoop(s, st.frame, shell), sim = new HoopSim(s, st.frame, h, shell);
    return { side, piercing, site: st, parts: earringParts(s, st.thick).parts, hoop: h, hoopSim: sim, layer: "accessory" };
  }
  void sh;
  if (s.kind === "drop") { const d = new DropSim(s, st.frame, shell); d.settle(); return { side, piercing, site: st, parts: earringParts(s, st.thick, { nodes: d.itemNodes() }).parts, drop: d, layer: "accessory" }; }
  return { side, piercing, site: st, parts: earringParts(s, st.thick).parts, layer: "accessory" };
};

test("seeded ears: deterministic, by sex and age, lobes first and contiguous", () => {
  const rate = (frame: "f" | "m", age: number) => { let n = 0; for (let i = 0; i < 600; i++) { const e = seedEarJewellery(i, { frame, age }); assert.deepEqual(e, seedEarJewellery(i, { frame, age })); if (e.L.length || e.R.length) n++; } return n / 600; };
  const f = rate("f", 25), m = rate("m", 25), f70 = rate("f", 70), m70 = rate("m", 70);
  assert.ok(f > 0.75 && f < 0.95, `f ${f}`);
  assert.ok(m > 0.1 && m < 0.3, `m ${m}`);
  assert.ok(f70 < f && m70 < m, `${f70} ${m70}`);
  let helix = 0, multi = 0, kinds = new Set<string>();
  for (let i = 0; i < 800; i++) {
    const e = seedEarJewellery(i, { frame: "f", age: 24 });
    assert.deepEqual(failed(diagnoseEarJewellery(e)), []);
    for (const p of [...e.L, ...e.R]) { kinds.add(p.item.kind); if (p.site === "helix") helix++; }
    if (e.L.length > 1) multi++;
  }
  assert.ok(helix > 20 && multi > 150, `${helix} ${multi}`);
  for (const k of EARRING_KINDS) assert.ok(kinds.has(k), k);
  // pinning one thing moves no other: the same seed's age stream is its own
  assert.equal(earringKey(seedEarJewellery(5, { frame: "f", age: 30 })), earringKey(seedEarJewellery(5, { frame: "f", age: 30 })));
});

test("every kind builds clean geometry on the lobe, with a mass in a believable range", () => {
  for (const kind of EARRING_KINDS) for (const stone of [null, { kind: "round" as const, colour: "diamond" as const, size: 0.003, setting: "prong" as const }, { kind: "pearl" as const, colour: "pearl" as const, size: 0.005, setting: "flat" as const }]) {
    const s = spec({ kind, size: kind === "hoop" ? 0.03 : kind === "huggie" ? 0.01 : kind === "drop" ? 0.04 : kind === "climber" ? 0.025 : 0.004, gauge: kind === "huggie" ? 0.0013 : 0.001, stone, ornament: kind === "drop" ? "teardrop" : "none", pave: kind === "huggie" });
    const b = earringParts(s, 0.004);
    assert.ok(b.parts.length > 0 && b.parts.every((p) => p.pos.length === p.nor.length && p.ix.every((i) => i < p.pos.length / 3)), kind);
    const m = earringMass(s);
    assert.ok(m > 0.01 && m < 4, `${kind} ${m} g`);
  }
});

test("the lobe sites are in the lobe, stacked upward, and on the ear's surface", () => {
  const m = ear("L"), s1 = resolveSite(m, "lobe1"), s2 = resolveSite(m, "lobe2"), s3 = resolveSite(m, "lobe3");
  assert.ok(s1.p[1] < s2.p[1] && s2.p[1] < s3.p[1]);
  assert.ok(Math.abs(s2.p[1] - s1.p[1] - 0.0078) < 0.003);
  assert.ok(s1.n[0] > 0.5, "a left hole axis points out of the left side");
  const r = resolveSite(ear("R"), "lobe1");
  assert.ok(r.n[0] < -0.5 && Math.abs(r.p[0] + s1.p[0]) < 1e-9);
});

test("a missing mesh lobe does not fall back to a cheek piercing", () => {
  const model: EarModel = {
    ...ear("L"),
    measureLobe: guess => guess[1] < 0
      ? { p: [0.092, guess[1], -0.01], n: [1, 0, 0], thick: 0.005 }
      : null,
  };
  const measured = fitEarSite(model, "lobe1");
  assert.ok(measured);
  assert.ok(Math.abs(measured.p[0] - 0.0895) < 1e-8);
  assert.equal(measured.p[2], -0.01);
  assert.equal(fitEarSite({ ...model, measureLobe: () => null }, "lobe1"), null);
});

test("measured lobe anchors stay on their separate bands and bound recipe adjustments", () => {
  for (const side of ["L", "R"] as const) {
    const base = ear(side), model: EarModel = { ...base, lobeRay: () => ({ outer: .092, inner: .086 }) };
    const first = fitEarSite(model, "lobe1", { gauge: .00121 })!;
    const second = fitEarSite(model, "lobe2", { gauge: .00117 })!;
    const third = fitEarSite(model, "lobe3")!;
    assert.ok(Math.abs(first.p[1] - base.lobe[1] - .0054) < 1e-8);
    assert.ok(Math.abs(second.p[1] - base.lobe[1] - .0168) < 1e-8);
    assert.ok(Math.abs(third.p[1] - base.lobe[1] - .0246) < 1e-8);
    assert.equal(first.n[0], side === "L" ? 1 : -1);
    const adjusted = fitEarSite(model, "lobe1", { gauge: .00121, padding: .0004, offset: [4, -2] })!;
    assert.ok(Math.abs(adjusted.p[1] - first.p[1] - .0015) < 1e-8);
    assert.ok(Math.abs(adjusted.p[2] - first.p[2] + .003) < 1e-8);
    assert.deepEqual(fitEarSite(model, "tragus", { offset: [4, -2] }), resolveSite(model, "tragus"));
    assert.equal(fitEarSite({ ...model, lobeRay: () => ({ outer: .092, inner: .0913 }) }, "lobe1"), null);
    assert.equal(fitEarSite({ ...model, lobeRay: (y,z) => Math.hypot(y - first.p[1], z - first.p[2]) < .00015 ? { outer: .092, inner: .086 } : null }, "lobe1", { gauge: .00121, padding: .0004 }), null);
    const joined = fitEarSite({ ...model, lobeRay: (y,z) => Math.hypot(y - second.p[1], z - second.p[2]) < .00062 ? { outer: .092, inner: .086 } : null }, "lobe2", { gauge: .00117 })!;
    assert.deepEqual(joined, second);
    const higher = fitEarSite({ ...model, lobeRay: (y) => y - base.lobe[1] >= .0077 && y - base.lobe[1] <= .0102 ? { outer: .092, inner: .086 } : null }, "lobe1", { gauge: .00121 })!;
    assert.ok(higher.p[1] > first.p[1] && higher.p[1] < second.p[1]);
  }
  const p = { site: "lobe1" as const, item: spec({}) };
  assert.notEqual(earringKey({ L: [p], R: [] }), earringKey({ L: [{ ...p, anchor: { offset: [.001, 0] } }], R: [] }));
});

test("Rook's solid bails span the chain ends while the original bar tracks a swung final link", () => {
  const s = spec({ kind: "drop", size: .04258, gauge: .00121, ornament: "bar" });
  const thick = .005725447755750373;
  for (const lean of [0, .42]) {
    const nodes = [[0, -.0014, .0012], [0, -.01, .0012], [0, -.0186, .0012], [0, -.0272, .0012], [0, -.0358, .0012],
      [Math.sin(lean) * .0086, -.0358 - Math.cos(lean) * .0086, .0012]] as V3[];
    const {parts,wireParts}=earringParts(s,thick,{nodes});
    const [post,head,chain,bar,upper,lower]=parts;
    assert.equal(parts.length,6);
    assert.equal(wireParts?.length,1);
    assert.equal(wireParts?.[0]?.part,chain);
    const xyz = (a: number[], i: number): V3 => [a[3 * i]!, a[3 * i + 1]!, a[3 * i + 2]!];
    const vertices = (part: typeof upper) => Array.from({ length: part!.pos.length / 3 }, (_, i) => xyz(part!.pos, i));
    const upward = nrm(sub(nodes[4]!,nodes[5]!));
    const h = (p:V3) => dot(sub(p,nodes[5]!),upward);
    const heights = (part:typeof upper) => vertices(part).map(h);
    assert.ok(Math.max(...heights(lower)) > .0051);
    assert.ok(Math.max(...heights(bar)) - Math.min(...heights(lower)) > .0012);
    assert.ok(Math.abs(Math.max(...heights(bar)) + .0006387) < 1e-7);
    const firstDown = nrm(sub(nodes[1]!,nodes[0]!));
    assert.ok(vertices(upper).some(p => dot(sub(p,nodes[0]!),firstDown) > .0014));
    assert.ok(vertices(upper).some(p => p[2] > thick / 2 + .0008));
    assert.ok(vertices(head).some(p => p[2] > thick / 2 + .002));
    assert.ok(vertices(post).some(p => p[2] < -thick / 2));
    for (const part of [chain,upper,lower]) for (let k = 0; k < part!.ix.length; k += 3) {
      const [a,b,c] = part!.ix.slice(k,k+3) as [number,number,number];
      const face = crs(sub(xyz(part!.pos,b),xyz(part!.pos,a)),sub(xyz(part!.pos,c),xyz(part!.pos,a)));
      const normal = add(xyz(part!.nor,a),add(xyz(part!.nor,b),xyz(part!.nor,c)));
      assert.ok(dot(face,normal) >= -1e-15);
    }
  }
});

test("a hoop hangs from its hole and stops against the neck, the jaw and the collar", () => {
  const m = ear("L"), st = resolveSite(m, "lobe1");
  const small = solveHoop(spec({ kind: "hoop", size: 0.02 }), st.frame, shell);
  assert.ok(small.valid && small.margin >= -0.0002, `${JSON.stringify(small)}`);
  const huge = spec({ kind: "hoop", size: 0.07, gauge: 0.0016 });
  const h = solveHoop(huge, st.frame, shell);
  assert.ok(h.valid, "a statement hoop finds a pose clear of the shell");
  // every point of the ring is outside the skin and the outer shell at its rest
  const Rc = huge.size / 2 + huge.gauge / 2;
  for (let k = 0; k < 40; k++) { const q = toWorld(st.frame, hoopPoint(Rc, channelAngle(huge, 0.004) + (k / 39) * (Math.PI * 2 - 2 * channelAngle(huge, 0.004)), h.phi, h.tilt)); assert.ok(skin(q) - 0.0008 >= -0.0004 && outer(q) - 0.0008 >= -0.0004, `k ${k}`); }
  // a hoop too big for the space between the lobe and the shoulder swings out (a lean away from the neck), never straight down through it
  const straight = [0, 0].map(() => 0);
  void straight;
  const sim = new HoopSim(huge, st.frame, h, shell);
  const g: V3 = [0, -9.81, 0];
  for (let i = 0; i < 300; i++) sim.step(1 / 60, [g[0] + (i < 30 ? 20 : 0), g[1], g[2]]);
  for (const q of sim.points(30)) assert.ok(skin(q) - 0.0008 >= -0.0006 && outer(q) - 0.0008 >= -0.0006);
});

test("a drop is a pendulum on the lobe: it settles clear of the shell, swings under the head's motion and never tunnels", () => {
  const m = ear("L"), st = resolveSite(m, "lobe1"), s = spec({ kind: "drop", size: 0.07, ornament: "pearl", metal: "gold" });
  const d = new DropSim(s, st.frame, shell);
  d.settle();
  assert.ok(d.clearance() >= -0.0005, `settle clearance ${d.clearance()}`);
  const end0 = d.at(d.n - 1);
  let swing = 0, minClear = Infinity;
  for (let i = 0; i < 360; i++) { d.step(1 / 60, [i > 30 && i < 60 ? 30 : 0, -9.81, 0]); const e = d.at(d.n - 1); swing = Math.max(swing, Math.hypot(e[0] - end0[0], e[1] - end0[1], e[2] - end0[2])); minClear = Math.min(minClear, d.clearance()); }
  assert.ok(swing > 0.004, `swing ${swing}`);
  assert.ok(minClear >= -0.0008, `min ${minClear}`);
});

test("diagnose: a clean lobe stud and hoop pass; a piece inside the neck, a wrong layer and an oversize hoop fail with owners", () => {
  const m = ear("L");
  for (const s of [spec({ kind: "stud", stone: { kind: "round", colour: "diamond", size: 0.004, setting: "prong" } }), spec({ kind: "hoop", size: 0.03 })]) {
    const b = build(s), f = diagnoseEarring(b, earShell("L"), m);
    assert.deepEqual(failed(f).map((x) => x.rule), [], JSON.stringify(failed(f)));
  }
  const b = build(spec({ kind: "hoop", size: 0.03 }));
  const bad = diagnoseEarring({ ...b, layer: "outer" }, earShell("L"), m);
  assert.deepEqual(failed(bad).map((x) => x.rule), ["ear.layer"]);
  assert.ok(failed(bad)[0]!.owner.includes("layers"));
  // an oversize hoop (a band error) and a hoop pushed into the neck
  const big = diagnoseEarring(build(spec({ kind: "hoop", size: 0.09 })), earShell("L"), m);
  assert.ok(failed(big).some((x) => x.rule === "ear.size-in-band"));
  const inside: EarShell = { skin: (p) => (p[1] < 0.0 && p[1] > -0.1 ? -0.01 : skin(p)), outer };
  const hit = diagnoseEarring(b, inside, m);
  assert.ok(failed(hit).some((x) => x.rule === "ear.clear-of-skin"), JSON.stringify(failed(hit)));
});

test("ranges: a hoop is a diameter range", () => {
  assert.ok(EAR_RANGES.hoop.large[0] > EAR_RANGES.hoop.medium[1] - 0.0011);
});

test("a collar that rises over a hoop's rest moves it to a clear swing (or the least-penetrating one), never leaves it inside", () => {
  const m = ear("L"), st = resolveSite(m, "lobe1"), s = spec({ kind: "hoop", size: 0.034, gauge: 0.001 });
  const h = solveHoop(s, st.frame, shell), sim = new HoopSim(s, st.frame, h, shell);
  // the same body with the collar 4 cm higher
  const outerUp = (p: V3): number => Math.min(skin(p), Math.max(p[1] + 0.105 + 0.35 * Math.max(0, Math.abs(p[0]) - 0.05), Math.abs(p[0]) - 0.205, Math.abs(p[2]) - 0.105));
  const up: EarShell = { skin, outer: outerUp };
  const Rc = s.size / 2 + s.gauge / 2, th0 = channelAngle(s, st.thick);
  const margin = (phi: number, tilt: readonly [number, number] = h.tilt) => { let mm = Infinity; for (let k = 0; k < 80; k++) { const th = th0 + (k / 79) * (Math.PI * 2 - 2 * th0); mm = Math.min(mm, outerUp(toWorld(st.frame, hoopPoint(Rc, th, phi, tilt))) - s.gauge / 2); } return mm; };
  sim.setShell(up);
  // pushed by the collar the hoop lies against it (0.2..1.5 mm off) near its hang pose; it does not stand out 80 degrees into the air
  const lie = margin(sim.phi, sim.rest.tilt);
  assert.ok(sim.rest.valid && Math.abs(sim.phi) < 0.5 && lie > 0.0002, `lies at phi ${sim.phi} tilt ${sim.rest.tilt} gap ${lie}`);
  let best = -Infinity; for (let a = -1.5; a <= 1.5; a += 0.03) best = Math.max(best, margin(a));
  assert.ok(margin(sim.phi, sim.rest.tilt) >= Math.min(-0.0003, best - 0.0006), `after the collar rose: ${margin(sim.phi)} (best possible ${best})`);
  // and the solve of a big hoop samples finely enough that diagnose finds nothing the solve missed
  const big = spec({ kind: "hoop", size: 0.037, gauge: 0.001 }), hb = solveHoop(big, st.frame, shell);
  if (hb.valid) {
    const sb = new HoopSim(big, st.frame, hb, shell), b: BuiltEar = { side: "L", piercing: { site: "lobe1", item: big }, site: st, parts: earringParts(big, st.thick).parts, hoop: hb, hoopSim: sb, layer: "accessory" };
    assert.deepEqual(failed(diagnoseEarring(b, shell, m)).filter((f) => f.rule.startsWith("ear.clear")), []);
  }
});

test("a hoop's opening is at the piercing, so the wire under the lobe is unbroken", () => {
  const Rc = 0.0135, path = hoopPath(Rc, 0.035, 64);
  const bottom = path[32]!;
  assert.ok(Math.abs(bottom[1] + 2 * Rc) < 1e-9 && Math.abs(bottom[2]) < 1e-9, "the bottom of the ring is a wire point");
  const ends = [path[0]!, path[64]!];
  for (const e of ends) assert.ok(e[1] > -0.0005 && Math.abs(e[2]) < 0.0006, `an end is at the piercing: ${e}`);
  for (let i = 1; i < path.length; i++) assert.ok(Math.hypot(path[i]![1] - path[i - 1]![1], path[i]![2] - path[i - 1]![2]) < 0.0025);
});

test("a hoop's plane lies along the skin below the lobe (turned about the vertical), and ear.hoop-plane checks it", () => {
  const b = build(spec({ kind: "hoop", size: 0.034, gauge: 0.001 }));
  const yaw = b.hoopSim!.rest.tilt[1];
  assert.ok(Math.abs(yaw) > 0.5 && Math.abs(yaw) <= YAW_MAX, `the ring turned to ${yaw}`);
  assert.ok(Math.abs(b.hoopSim!.rest.tilt[0]) <= 0.2605, "the channel tilt stays within 15 degrees");
  const f = diagnoseEarring(b, shell, ear("L")), plane = f.find((x) => x.rule === "ear.hoop-plane")!;
  assert.ok(plane && plane.ok, `plane ${plane?.value}`);
  assert.deepEqual(failed(f).map((x) => x.rule), []);
  // pushed off its plane by a head turn the swing returns to the rest plane
  const sim = b.hoopSim!, rest = sim.phi;
  for (let i = 0; i < 20; i++) sim.step(1 / 60, [0, -9.81, 30]);
  const swung = sim.phi;
  for (let i = 0; i < 400; i++) sim.step(1 / 60, [0, -9.81, 0]);
  assert.ok(Math.abs(swung - rest) > 0.02, `moved ${swung - rest}`);
  assert.ok(Math.abs(sim.phi - rest) < 0.05, `settled to ${sim.phi} from ${rest}`);
});

test("HoopSim.reset puts the hoop back at the recipe's rest whatever came before", () => {
  const shell = { skin: () => 1, outer: () => 1 } as never;
  const f = { o: [0, 0, 0], x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] } as never;
  const spec = { kind: "hoop", metal: "gold", size: 0.026, gauge: 0.0014, stone: null, ornament: "none", pave: false } as never;
  const rest = { phi: 0.1, tilt: [0, 0], valid: true, margin: 1 } as never;
  const a = new HoopSim(spec, f, rest, shell), b = new HoopSim(spec, f, rest, shell);
  for (let i = 0; i < 40; i++) b.step(1 / 60, [3, -9, 1]);
  assert.notEqual(a.phi, b.phi);
  b.reset(shell, [0, -1, 0]);
  a.reset(shell, [0, -1, 0]);
  assert.equal(a.phi, b.phi); assert.equal(b.vel, 0); assert.equal(a.rest.phi, b.rest.phi);
});

test("HoopSim.track follows a moving collar to the same clear swing range as a full limits pass, in a few evaluations", () => {
  const s = spec({ kind: "hoop", size: 0.026, gauge: 0.0014 });
  const st = resolveSite(ear("L"), "lobe1");
  const h = solveHoop(s, st.frame, shell);
  let rise = 0, calls = 0;
  const moving: EarShell = { skin, outer: (p) => { calls++; return Math.min(skin(p), Math.max(p[1] + 0.145 - rise + 0.35 * Math.max(0, Math.abs(p[0]) - 0.05), Math.abs(p[0]) - 0.205, Math.abs(p[2]) - 0.105)); } };
  const tracked = new HoopSim(s, st.frame, h, moving), full = new HoopSim(s, st.frame, h, moving);
  let trackCalls = 0, fullCalls = 0;
  for (let i = 0; i <= 30; i++) {
    rise = 0.0005 * i;   // the collar rises 1.5 cm over a second, 0.5 mm a frame
    calls = 0; tracked.track(moving); trackCalls += calls;
    calls = 0; full.setShell(moving); fullCalls += calls;
    tracked.step(1 / 60, [0, -9.8, 0]); full.step(1 / 60, [0, -9.8, 0]);
    assert.ok(tracked.lo >= full.lo - 0.031 && tracked.hi <= full.hi + 0.031, `frame ${i}: tracked [${tracked.lo}, ${tracked.hi}] vs full [${full.lo}, ${full.hi}]`);
    assert.ok(Math.abs(tracked.phi - full.phi) < 0.08, `frame ${i}: phi ${tracked.phi} vs ${full.phi}`);
  }
  assert.ok(trackCalls * 4 < fullCalls, `track ${trackCalls} shell queries vs limits ${fullCalls}`);
});
