// Footwear: last-based shoes build byte-identically twice, every program is a closed real shoe standing flat on its
// floor, the recipe's choices are seeded per field, a colourway never touches geometry, the fit stage caches by
// geometry | foot | lock and morphs a person's shoe off the canonical build, and the binding flexes the forefoot at
// the ball crease while the tread stays on the floor, and no covered foot point comes out through the closed shoe
// (upper + footbed) standing or at toe-off.
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  bindShoe, buildShoe, OPEN_PROGRAMS, openFootCheck, FOOT_MEAN, footPokeThrough, footwearOf, FootwearStage, fitAnatomyFoot, geometryKey, PROGRAMS, rigidApply, rigidMul, rotateAbout, scaleFoot, skinShoe, IDENTITY,
  RES, CLOSURE_KINDS, MAT, upperSoleLap, type ProgramId, type ShoeGeometry, type ShoeMesh,
} from "@keel-engine/entity/footwear";
import { sha256 } from "../src/wardrobe/sha256.ts";

const hashMesh = (m: ShoeMesh) => {
  const parts = [m.positions, m.normals, m.index, m.mat, m.slot, m.pat, m.seam, m.psd, m.bend];
  const bytes = parts.reduce((n, a) => n + a.byteLength, 0), out = new Uint8Array(bytes);
  let o = 0; for (const a of parts) { out.set(new Uint8Array(a.buffer, a.byteOffset, a.byteLength), o); o += a.byteLength; }
  return sha256(out);
};
const progs = Object.keys(PROGRAMS) as ProgramId[];
const closed = progs.filter((p) => !OPEN_PROGRAMS.has(p));
/** the closed lasts Her's seeded pool builds on (SKYWAY footwear.ts poolProgram) */
const POOL_LASTS: ProgramId[] = ["sneaker", "hightop", "blockboot", "combat"];

test("every program builds byte-identically twice", () => {
  for (const p of progs) {
    const a = buildShoe(FOOT_MEAN, PROGRAMS[p]), b = buildShoe(FOOT_MEAN, PROGRAMS[p]);
    assert.equal(hashMesh(a.mesh), hashMesh(b.mesh), p);
    assert.ok(a.mesh.positions.length / 3 > (OPEN_PROGRAMS.has(p) ? 5000 : 20000), `${p} has a real resolution`);
    for (let i = 0; i < a.mesh.positions.length; i++) assert.ok(Number.isFinite(a.mesh.positions[i]!), `${p} finite`);
  }
});

test("each shoe stands flat on its floor: the lowest points under the heel and the ball are on it (within 2 mm)", () => {
  for (const p of progs) {
    const s = buildShoe(FOOT_MEAN, PROGRAMS[p]), m = s.mesh, st = s.stance;
    const lowest = (z0: number, z1: number) => { let y = Infinity; for (let i = 0; i < m.positions.length / 3; i++) { const z = m.positions[i * 3 + 2]!; if (z >= z0 && z <= z1) y = Math.min(y, m.positions[i * 3 + 1]!); } return y - st.floor; };
    assert.ok(Math.abs(lowest(st.heelContact, st.heelContact + 0.03)) < 0.002, `${p} heel on the floor`);
    assert.ok(Math.abs(lowest(st.crease - 0.015, st.crease + 0.015)) < 0.002, `${p} ball on the floor`);
    assert.ok(lowest(-1, 1) > -0.0005, `${p} nothing below the floor`);
    // the lift (the footbed under the ankle) lies between the forefoot stack and the heel seat's height
    assert.ok(st.lift >= PROGRAMS[p].sole - 1e-9 && st.lift <= Math.max(PROGRAMS[p].heel, PROGRAMS[p].sole) + 1e-9, `${p} lift ${st.lift}`);
  }
});

test("the recipe draws each field from its own stream; explicit values win; colour is not geometry", () => {
  const a = footwearOf("seed-a", { family: "SYNTH" }), b = footwearOf("seed-a", { family: "SYNTH" });
  assert.deepEqual(a, b);
  const seen = new Set<string>();
  for (let i = 0; i < 40; i++) seen.add(footwearOf(`s${i}`, { family: "SYNTH" }).geometry.program);
  assert.ok(seen.size >= 5, `SYNTH draws its programs (${seen.size})`);
  assert.equal(footwearOf("x", { program: "chelsea", heel: 0.03 }).geometry.heel, 0.03);
  const c0 = footwearOf("x", { program: "sneaker", colourway: 0 }), c1 = footwearOf("x", { program: "sneaker", colourway: 1 });
  assert.notDeepEqual(c0.look.palette, c1.look.palette);
  assert.equal(geometryKey(c0.geometry), geometryKey(c1.geometry), "a colourway keeps the geometry key");
});

test("the fit stage: one canonical build per geometry, morphs per foot, cache hits, a colour change is a hit", () => {
  const stage = new FootwearStage({ lock: "test" });
  const g = PROGRAMS.sneaker, big = scaleFoot(FOOT_MEAN, 1.06), small = scaleFoot(FOOT_MEAN, 0.95);
  const a = stage.shoe(g, big), b = stage.shoe(g, small), c = stage.shoe(g, big);
  assert.equal(a.source, "morph"); assert.equal(b.source, "morph");
  assert.equal(c, a, "same geometry + foot + lock hits");
  // the same geometry under another colourway is the same key
  const look = footwearOf("y", { program: "sneaker", colourway: 2, heel: g.heel });
  assert.equal(stage.key(look.geometry, big), stage.key(g, big));
  assert.equal(stage.stats.canonicalBuilds, 1);
  assert.equal(stage.stats.hits, 1);
  // the morph lengthens the shoe with the foot
  const len = (m: ShoeMesh) => { let lo = Infinity, hi = -Infinity; for (let i = 2; i < m.positions.length; i += 3) { lo = Math.min(lo, m.positions[i]!); hi = Math.max(hi, m.positions[i]!); } return hi - lo; };
  assert.ok(len(a.mesh) > len(b.mesh) * 1.08);
  assert.notEqual(stage.key(g, big), new FootwearStage({ lock: "other" }).key(g, big), "the lock is in the key");
});

test("bound to a foot, the forefoot flexes at the ball crease and its tread stays on the floor", () => {
  // a synthetic anatomy foot: a box of vertices along +z, toes past the ball
  const fv: number[] = [], toe: number[] = [], lv: number[] = [];
  const ankle: [number, number, number] = [0.1, 0.075, 0], ball: [number, number, number] = [0.1, 0.02, 0.135];
  for (let z = -0.055; z <= 0.19; z += 0.005) for (let x = -0.045; x <= 0.045; x += 0.009) for (const y of [0.002, 0.03, 0.055]) {
    if (y > 0.04 && z > 0.15) continue;
    fv.push(0.1 + x * (z < 0 ? 0.65 : 1), y, z); toe.push(z > ball[2] ? 1 : 0);
  }
  for (let y = 0.07; y < 0.2; y += 0.01) for (let a = 0; a < 6.28; a += 0.4) lv.push(0.1 + 0.032 * Math.cos(a), y, -0.005 + 0.04 * Math.sin(a));
  const g = PROGRAMS.sneaker;
  const fit = fitAnatomyFoot({ side: "l", ankle, ball, footVerts: fv, toe, legVerts: lv }, g);
  assert.ok(fit.pose.pitch > 0.02 && fit.pose.pitch < 0.2, `heel height is a foot pose: pitch ${fit.pose.pitch}`);
  const shoe = buildShoe(fit.spec, g);
  const bind = bindShoe(shoe, fit, g, "l", ball, toe);
  const floor = fit.frame.origin[1] + shoe.stance.floor;
  // heel up 30 deg about the posed ball joint
  const b1 = rigidApply(bind.delta.foot, ball);
  const sk = skinShoe(bind, { foot: rotateAbout(fit.pose.axis, 0.52, b1), ball: IDENTITY, calf: IDENTITY });
  let fore = Infinity, heel = -Infinity;
  const m = shoe.mesh, st = shoe.stance;
  for (let i = 0; i < m.positions.length / 3; i++) {
    const z = m.positions[i * 3 + 2]!;
    if (z > st.crease + 0.02 && z < st.toeTip - 0.02) fore = Math.min(fore, sk.positions[i * 3 + 1]!);
    if (z < st.heelContact + 0.02) heel = Math.max(heel, sk.positions[i * 3 + 1]!);
  }
  assert.ok(Math.abs(fore - floor) < 0.002, `forefoot tread on the floor (${((fore - floor) * 1000).toFixed(1)} mm)`);
  assert.ok(heel - floor > 0.08, "the heel rose");
});

test("the closed-interior check: no covered foot point comes out through the shoe, standing or at toe-off (synthetic anatomy foot)", () => {
  // (the box foot stands for a real foot only on low heels: pitched 4 cm and more its flat-topped box is not a foot,
  // and the heeled programs are held by the anatomy check, pairing/footwear: the anatomy feet's skin, ankle bones
  // included, against the upper in stance, toe-off and pedal)
  // the synthetic anatomy foot of the crease test
  const fv: number[] = [], toe: number[] = [], lv: number[] = [];
  const ankle: [number, number, number] = [0.1, 0.075, 0], ball: [number, number, number] = [0.1, 0.02, 0.135];
  for (let z = -0.055; z <= 0.19; z += 0.005) for (let x = -0.045; x <= 0.045; x += 0.009) for (const y of [0.002, 0.03, 0.055]) {
    if (y > 0.04 && z > 0.15) continue;
    fv.push(0.1 + x * (z < 0 ? 0.65 : 1), y, z); toe.push(z > ball[2] ? 1 : 0);
  }
  for (let y = 0.07; y < 0.2; y += 0.01) for (let a = 0; a < 6.28; a += 0.4) lv.push(0.1 + 0.032 * Math.cos(a), y, -0.005 + 0.04 * Math.sin(a));
  for (const p of closed.filter((q) => PROGRAMS[q].heel - PROGRAMS[q].sole < 0.03)) {
    const g = PROGRAMS[p];
    const fit = fitAnatomyFoot({ side: "l", ankle, ball, footVerts: fv, toe, legVerts: lv }, g);
    const shoe = buildShoe(fit.spec, g);
    // the foot skinned as a body is: the ball bone's weight blends in over 24 mm round the ball joint (rest z)
    const wBall = toe.map((_, k) => { const u = (fv[k * 3 + 2]! - (ball[2] - 0.012)) / 0.024, c = Math.min(1, Math.max(0, u)); return c * c * (3 - 2 * c); });
    const bind = bindShoe(shoe, fit, g, "l", ball, wBall);
    // the foot standing in the shoe, in the world (the shoe frame: origin at the ankle, y up)
    const o = fit.frame.origin, X = fit.frame.x, Z = fit.frame.z, n = fit.posed.length / 3;
    const stand = new Float64Array(n * 3);
    for (let i = 0; i < n; i++) {
      const x = fit.posed[i * 3]!, y = fit.posed[i * 3 + 1]!, z = fit.posed[i * 3 + 2]!;
      stand[i * 3] = o[0] + x * X[0] + z * Z[0]; stand[i * 3 + 1] = o[1] + y; stand[i * 3 + 2] = o[2] + x * X[2] + z * Z[2];
    }
    const still = footPokeThrough(shoe, skinShoe(bind, { foot: IDENTITY, ball: IDENTITY, calf: IDENTITY }), stand, fit.posed);
    assert.ok(still.covered > 150, `${p}: the shoe covers the foot (${still.covered})`);
    assert.equal(still.through, 0, `${p} standing: ${still.through} through, worst ${(still.worst * 1000).toFixed(1)} mm`);
    // toe-off: heel up 30 deg about the ball; the toes stay down (linear blend by the foot's own ball weight)
    const foot = rotateAbout(fit.pose.axis, 0.52, rigidApply(bind.delta.foot, ball));
    const off = new Float64Array(n * 3);
    for (let i = 0; i < n; i++) {
      const s0: [number, number, number] = [stand[i * 3]!, stand[i * 3 + 1]!, stand[i * 3 + 2]!], r = rigidApply(foot, s0), w = wBall[i]!;
      off.set([r[0] + (s0[0] - r[0]) * w, r[1] + (s0[1] - r[1]) * w, r[2] + (s0[2] - r[2]) * w], i * 3);
    }
    // the shin follows the heel up, less 16 deg at the ankle (a real toe-off, not a frozen leg)
    const calf = rigidMul(rotateAbout(fit.pose.axis, -0.28, rigidApply(foot, [o[0], o[1], o[2]])), foot);
    // (the box foot has no ankle blend into the shin, as a body's skin has: its points within 25 mm of the ankle are
    // left to the anatomy check, the foot proper below them is held here)
    const keep: number[] = []; for (let i = 0; i < n; i++) if (fit.posed[i * 3 + 1]! < -0.025) keep.push(i);
    const pick = (A: ArrayLike<number>) => Float64Array.from(keep.flatMap((i) => [A[i * 3]!, A[i * 3 + 1]!, A[i * 3 + 2]!]));
    const lifted = footPokeThrough(shoe, skinShoe(bind, { foot, ball: IDENTITY, calf }), pick(off), pick(fit.posed));
    assert.equal(lifted.through, 0, `${p} toe-off: ${lifted.through} through, worst ${(lifted.worst * 1000).toFixed(1)} mm`);
  }
});

test("the closed-interior check catches a point pushed out of the shoe (a skin 3 mm inside the mean last: none through; one pushed 8 mm out: caught)", () => {
  for (const p of closed) {
    const shoe = buildShoe(FOOT_MEAN, PROGRAMS[p]), L = shoe.last, st = shoe.stance;
    // a stand-in foot: lattice points 2.5-4 mm inside the last, below its collar
    const pts: number[] = [];
    for (let z = L.z0; z <= L.z1; z += 0.003) for (let x = -0.07; x <= 0.07; x += 0.003) for (let y = st.floor; y <= st.floor + 0.12; y += 0.003) {
      const f = L.f(x, y, z); if (f < -0.0025 && f > -0.004) pts.push(x, y, z);
    }
    const P = Float64Array.from(pts);
    const r = footPokeThrough(shoe, shoe.mesh, P, P);
    assert.ok(r.covered > 300, `${p}: covered ${r.covered}`);
    assert.equal(r.through, 0, `${p}: ${r.through} through, worst ${(r.worst * 1000).toFixed(1)} mm`);
    // the outermost lateral covered point on the forefoot above the sole's wall, pushed 8 mm out sideways
    let side = -1;
    for (let i = 0; i < P.length / 3; i++) {
      const y = P[i * 3 + 1]!, z = P[i * 3 + 2]!;
      const yb = st.floor + L.bed(z);
      if (z < st.crease || z > st.toeTip - 0.03 || y < yb + 0.01 || y > yb + 0.03) continue;
      if (side < 0 || P[i * 3]! > P[side * 3]!) side = i;
    }
    const out = Float64Array.from(P); out[side * 3]! += 0.008;
    assert.equal(footPokeThrough(shoe, shoe.mesh, out, P).through, 1, `${p}: a point pushed out through the side is caught`);
  }
});

test("open programs: the straps clear a foot inside the last, the foot stands on the footbed; straps into the foot and a sunk sole are caught", () => {
  for (const p of progs.filter((q) => OPEN_PROGRAMS.has(q))) {
    const shoe = buildShoe(FOOT_MEAN, PROGRAMS[p]), L = shoe.last, st = shoe.stance;
    // a stand-in foot skin: a shell of points at a level of the last (the foot inside it), its normals, the plantar ones
    const skin = (lo: number, hi: number) => {
      const P: number[] = [], N: number[] = [], pl: number[] = [];
      for (let z = L.z0; z <= L.z1; z += 0.0025) for (let x = -0.07; x <= 0.07; x += 0.0025) for (let y = st.floor; y <= st.floor + 0.2; y += 0.0025) {
        const f = L.f(x, y, z); if (f < lo || f > hi) continue;
        const n = L.normal([x, y, z]); P.push(x, y, z); N.push(...n); pl.push(n[1] < -0.7 ? 1 : 0);
      }
      return { positions: Float64Array.from(P), normals: Float64Array.from(N), plantar: Float64Array.from(pl) };
    };
    // (5-6.5 mm inside: the ease a last carries over a foot; the shell's normals are the last's, a little off in the
    // ankle's front crease, so the margin is the crease's, not the straps')
    let foot = skin(-0.0065, -0.005), skip: ((i: number) => boolean) | undefined;
    // a thong's post stands in the cleft between the first two toes and its straps leave it over the toes' bases; the
    // stand-in shell has no toes (it is the toe box), so it gets the cleft cut round the post: 8 mm about it, all the
    // way up (the anatomy foot's own check, footwear spike openCheck, covers the real cleft)
    if (p === "flipflop") {
      const M = shoe.mesh, post: number[][] = [];
      for (let i = 0; i < M.positions.length / 3; i++) if (M.psd[i * 8]! > 0) post.push([M.positions[i * 3]!, M.positions[i * 3 + 1]!, M.positions[i * 3 + 2]!]);
      const keep = (i: number) => { const x = foot.positions[i * 3]!, z = foot.positions[i * 3 + 2]!; return !post.some((q) => Math.hypot(q[0]! - x, q[2]! - z) < 0.008); };
      const ids = [...Array(foot.positions.length / 3).keys()].filter(keep), pick = (a: Float64Array, k: number) => Float64Array.from(ids.flatMap((i) => Array.from(a.subarray(i * k, i * k + k))));
      foot = { positions: pick(foot.positions, 3), normals: pick(foot.normals, 3), plantar: pick(foot.plantar, 1) };
      assert.ok(post.length > 20, "flipflop: the post is built");
      // (and the strap over that cleft is not tested against the toe box's walls either side of the cut)
      skip = (i) => post.some((q) => Math.hypot(q[0]! - M.positions[i * 3]!, q[2]! - M.positions[i * 3 + 2]!) < 0.008);
    }
    const r = openFootCheck(shoe, shoe.mesh, foot, undefined, skip);
    assert.ok(r.straps > 50, `${p}: straps ${r.straps}`);
    assert.ok(r.sole > 50, `${p}: sole ${r.sole}`);
    assert.equal(r.inside, 0, `${p}: ${r.inside} strap points inside the foot, worst ${(r.worst * 1000).toFixed(1)} mm`);
    assert.equal(r.sink, 0, `${p}: ${r.sink} sole points sunk, worst ${(r.sinkWorst * 1000).toFixed(1)} mm`);
    // a fat foot (its skin 5 mm outside the last, above the bed): the straps are inside it
    const fat = skin(0.004, 0.0055);
    assert.ok(openFootCheck(shoe, shoe.mesh, fat).inside > 0, `${p}: straps inside a fat foot are caught`);
    // the sole pushed 6 mm down into the bed
    const sunk = { ...foot, positions: Float64Array.from(foot.positions, (v, i) => (i % 3 === 1 && foot.plantar[(i - 1) / 3]! > 0.5 ? v - 0.0105 : v)) };
    assert.ok(openFootCheck(shoe, shoe.mesh, sunk).sink > 0, `${p}: a sunk sole is caught`);
  }
});

test("the upper laps the sole all the way round: the upper starts >= 1 mm under the sole's top, every closed last (pool soles 4-8 cm, every closure, too)", () => {
  // Per 1 cm station along the shoe and per side: where the upper's shell begins, against the top of the sole there
  // (check.ts upperSoleLap). A gap between them is a line of daylight through the shoe in a side view (the film's
  // Chelsea, b6.5 diagnose: the upper began 1.2 mm over the welt's ledge).
  const lasts: [string, ProgramId, Partial<ShoeGeometry>, number][] = [];
  for (const p of closed) lasts.push([p, p, {}, 1]);
  // Her's seeded pool (SYSTEM.md 9.y): the platform fronts 4 and 8 cm at the flattest and the steepest pitch, on every
  // last the pool uses, with every closure
  for (const sole of [0.04, 0.08]) for (const pitch of [0.009, 0.05]) for (const p of POOL_LASTS) for (const closure of CLOSURE_KINDS)
    lasts.push([`${p} ${closure} sole ${sole} pitch ${pitch}`, p, { sole, heel: sole + pitch, closure, ...(closure === "maryjane" ? { shaft: -0.024 } : {}) }, 1]);
  lasts.push(["chelsea long foot", "chelsea", {}, 1.08]);
  for (const [name, p, over, k] of lasts) {
    const s = buildShoe(scaleFoot(FOOT_MEAN, k), { ...PROGRAMS[p], ...over }, RES[1]);
    const r = upperSoleLap(s.mesh, s.stance.floor);
    assert.ok(r.stations > 20, `${name}: ${r.stations} stations measured`);
    assert.ok(r.worst <= 1e-9, `${name}: ${r.at}`);
  }
});

test("closures (9.y): straps and buckles replace the laces, a mary-jane is cut low with one buckled strap, every strap lies on the shoe", () => {
  const MATS = (m: ShoeMesh, mat: number) => { let c = 0; for (let i = 0; i < m.mat.length; i++) if (m.mat[i] === mat) c++; return c; };
  for (const p of POOL_LASTS) {
    for (const closure of ["strap", "buckle", "maryjane"] as const) {
      const g: ShoeGeometry = { ...PROGRAMS[p], sole: 0.06, heel: 0.08, closure, ...(closure === "maryjane" ? { shaft: -0.024 } : {}) };
      const a = buildShoe(FOOT_MEAN, g, RES[1]), b = buildShoe(FOOT_MEAN, g, RES[1]), m = a.mesh, n = m.positions.length / 3;
      assert.equal(hashMesh(m), hashMesh(b.mesh), `${p} ${closure}: byte-identical twice`);
      assert.notEqual(geometryKey(g), geometryKey({ ...g, closure: undefined }), `${p} ${closure}: the closure is in the key`);
      // no laces on a strapped shoe; a metal frame on every buckled one (more metal than the plain shoe)
      assert.equal(MATS(m, MAT.lace), 0, `${p} ${closure}: no laces`);
      if (closure !== "strap") assert.ok(MATS(m, MAT.metal) >= 60, `${p} ${closure}: a buckle frame`);
      else if (PROGRAMS[p].eyelets) assert.equal(MATS(m, MAT.metal), 0, `${p} strap: no eyelets`);
      // the straps (accent leather that is not a panel of the upper) lie on the shoe: outside the last, within 1.4 cm
      const L = a.last;
      let straps = 0, worstIn = 0, worstOut = 0;
      for (let i = 0; i < n; i++) {
        if (m.slot[i] !== 2 || m.mat[i] !== MAT.leather || m.psd[i * 8]! > -60) continue;
        straps++;
        const d = L.f(m.positions[i * 3]!, m.positions[i * 3 + 1]!, m.positions[i * 3 + 2]!);
        worstIn = Math.min(worstIn, d); worstOut = Math.max(worstOut, d);
      }
      assert.ok(straps > 100, `${p} ${closure}: straps built (${straps})`);
      assert.ok(worstIn > -0.0005, `${p} ${closure}: a strap inside the last (${(worstIn * 1000).toFixed(1)} mm)`);
      assert.ok(worstOut < 0.014, `${p} ${closure}: a strap floating off the shoe (${(worstOut * 1000).toFixed(1)} mm)`);
      // the shoe still stands on its floor
      let low = Infinity; for (let i = 0; i < n; i++) low = Math.min(low, m.positions[i * 3 + 1]!);
      assert.ok(low - a.stance.floor > -0.0005, `${p} ${closure}: nothing under the floor`);
      if (closure === "maryjane") {
        // cut low: the topline stays under the ankle all round and the instep is open (lower than the laced shoe's collar)
        const top = Math.max(...a.stance.collar.map((c) => c[1]));
        assert.ok(top < -0.006, `${p} mary-jane topline under the ankle (${(top * 1000).toFixed(1)} mm)`);
      }
    }
  }
  // a recipe without a closure keeps its old key (every cached shoe stays valid)
  assert.equal(geometryKey(PROGRAMS.sneaker), "sneaker|round|0.026000|0.017000|-0.006000|0.011000|6");
});
