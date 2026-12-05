// The visible foot (barefoot.ts) and toenail polish (polish.ts) on a synthetic foot (a signed-distance foot with five
// capsule toes, polygonized by surface nets at 1.5 mm, as fine as the body's foot): the build is deterministic and
// keyed; five toes are found in order; every toe gets a nail that is a closed plate (top, underside, walls) whose free
// edge passes the bed's end (and, for a long nail, the toe's tip); the toes' form never pushes one toe into another;
// every vertex carries skin weights; posing at rest gives back the rest; polish draws each field from its own stream and
// a polish (colour) change never touches geometry.
import { test } from "node:test";
import assert from "node:assert/strict";
import { barefootKey, barefootOf, buildBarefoot, footToeGap, poseBarefoot, THONG_POST, type FootSkinInput } from "../src/footwear/barefoot.ts";
import { NAIL_SHARE, nailPlateSize } from "../src/nail-plate.ts";
import { POLISH_KINDS, polishOf, polishUniformValues } from "../src/footwear/polish.ts";
import { barefootAttributes, barefootShaders, barefootUniformValues } from "../src/footwear/barefoot-glsl.ts";

// ------------------------------------------------------------------------------------------------ a synthetic foot
// left foot: +z toward the toes, +y up, +x lateral (the big toe at -x), the sole on y = 0, the ball at z = 0
const TOES = [
  { x: -0.03, r: 0.011, z1: 0.074 }, { x: -0.008, r: 0.0075, z1: 0.07 }, { x: 0.0085, r: 0.007, z1: 0.064 },
  { x: 0.0235, r: 0.0065, z1: 0.056 }, { x: 0.0365, r: 0.006, z1: 0.047 },
];
const capsule = (p: number[], a: number[], b: number[], r: number) => {
  const ab = [b[0]! - a[0]!, b[1]! - a[1]!, b[2]! - a[2]!], ap = [p[0]! - a[0]!, p[1]! - a[1]!, p[2]! - a[2]!];
  const t = Math.max(0, Math.min(1, (ap[0]! * ab[0]! + ap[1]! * ab[1]! + ap[2]! * ab[2]!) / (ab[0]! ** 2 + ab[1]! ** 2 + ab[2]! ** 2)));
  return Math.hypot(ap[0]! - ab[0]! * t, ap[1]! - ab[1]! * t, ap[2]! - ab[2]! * t) - r;
};
const smin = (a: number, b: number, k: number) => { const h = Math.max(0, Math.min(1, 0.5 + 0.5 * (b - a) / k)); return b * (1 - h) + a * h - k * h * (1 - h); };
function sdf(p: number[]): number {
  // the foot's body: a rounded box tapering to the ball, lower at the front
  const z = p[2]!, x = p[0]!, y = p[1]!;
  const hw = 0.045 - 0.012 * Math.max(0, -z - 0.05) / 0.12, top = 0.03 + 0.035 * Math.min(1, Math.max(0, (-z + 0.01) / 0.12));
  const qx = Math.abs(x) - hw + 0.012, qy = Math.abs(y - top / 2) - top / 2 + 0.012, qz = Math.abs(z + 0.065) - 0.095 + 0.012;
  const body = Math.hypot(Math.max(qx, 0), Math.max(qy, 0), Math.max(qz, 0)) + Math.min(Math.max(qx, qy, qz), 0) - 0.012;
  let toes = Infinity;
  for (const t of TOES) toes = Math.min(toes, capsule(p, [t.x, t.r + 0.001, 0.012], [t.x, t.r, t.z1 - t.r], t.r));
  return smin(body, toes, 0.004);
}
function syntheticFoot(): FootSkinInput {
  const h = 0.0015, x0 = -0.065, y0 = -0.004, z0 = -0.175, nx = Math.ceil(0.13 / h), ny = Math.ceil(0.08 / h), nz = Math.ceil(0.27 / h);
  const F = new Float64Array((nx + 1) * (ny + 1) * (nz + 1));
  const id = (i: number, j: number, k: number) => (k * (ny + 1) + j) * (nx + 1) + i;
  for (let k = 0; k <= nz; k++) for (let j = 0; j <= ny; j++) for (let i = 0; i <= nx; i++) F[id(i, j, k)] = sdf([x0 + i * h, y0 + j * h, z0 + k * h]);
  // surface nets: a vertex per sign-changing cell (the mean of its edge crossings), a quad per sign-changing edge
  const cellV = new Int32Array(nx * ny * nz).fill(-1), P: number[] = [];
  const cid = (i: number, j: number, k: number) => (k * ny + j) * nx + i;
  const E = [[0, 1], [2, 3], [4, 5], [6, 7], [0, 2], [1, 3], [4, 6], [5, 7], [0, 4], [1, 5], [2, 6], [3, 7]];
  for (let k = 0; k < nz; k++) for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++) {
    const c = [0, 1, 2, 3, 4, 5, 6, 7].map((m) => F[id(i + (m & 1), j + (m >> 1 & 1), k + (m >> 2 & 1))]!);
    if (c.every((v) => v > 0) || c.every((v) => v <= 0)) continue;
    let sx = 0, sy = 0, sz = 0, m = 0;
    for (const [a, b] of E) {
      const fa = c[a!]!, fb = c[b!]!; if ((fa > 0) === (fb > 0)) continue;
      const t = fa / (fa - fb), pa = [a! & 1, a! >> 1 & 1, a! >> 2 & 1], pb = [b! & 1, b! >> 1 & 1, b! >> 2 & 1];
      sx += pa[0]! + (pb[0]! - pa[0]!) * t; sy += pa[1]! + (pb[1]! - pa[1]!) * t; sz += pa[2]! + (pb[2]! - pa[2]!) * t; m++;
    }
    cellV[cid(i, j, k)] = P.length / 3;
    P.push(x0 + (i + sx / m) * h, y0 + (j + sy / m) * h, z0 + (k + sz / m) * h);
  }
  const I: number[] = [];
  const quad = (a: number, b: number, c: number, d: number, flip: boolean) => { if (a < 0 || b < 0 || c < 0 || d < 0) return; if (flip) I.push(a, c, b, a, d, c); else I.push(a, b, c, a, c, d); };
  for (let k = 1; k < nz; k++) for (let j = 1; j < ny; j++) for (let i = 1; i < nx; i++) {
    const f0 = F[id(i, j, k)]! > 0;
    if (f0 !== F[id(i + 1, j, k)]! > 0 && i < nx) quad(cellV[cid(i, j - 1, k - 1)]!, cellV[cid(i, j, k - 1)]!, cellV[cid(i, j, k)]!, cellV[cid(i, j - 1, k)]!, f0);
    if (f0 !== F[id(i, j + 1, k)]! > 0 && j < ny) quad(cellV[cid(i - 1, j, k - 1)]!, cellV[cid(i - 1, j, k)]!, cellV[cid(i, j, k)]!, cellV[cid(i, j, k - 1)]!, f0);
    if (f0 !== F[id(i, j, k + 1)]! > 0 && k < nz) quad(cellV[cid(i - 1, j - 1, k)]!, cellV[cid(i, j - 1, k)]!, cellV[cid(i, j, k)]!, cellV[cid(i - 1, j, k)]!, f0);
  }
  const n = P.length / 3, N = new Float32Array(n * 3), W = new Float32Array(n * 3);
  const e = 1e-4;
  for (let v = 0; v < n; v++) {
    const p = [P[v * 3]!, P[v * 3 + 1]!, P[v * 3 + 2]!];
    const g = [0, 1, 2].map((a) => { const q1 = [...p], q2 = [...p]; q1[a]! += e; q2[a]! -= e; return sdf(q1) - sdf(q2); });
    const l = Math.hypot(...g); for (let a = 0; a < 3; a++) N[v * 3 + a] = g[a]! / l;
    const ball = Math.max(0, Math.min(1, (p[2]! + 0.01) / 0.03)), calf = Math.max(0, Math.min(1, (p[1]! - 0.05) / 0.015)) * (p[2]! < -0.08 ? 1 : 0);
    W[v * 3 + 1] = ball * (1 - calf); W[v * 3 + 2] = calf; W[v * 3] = 1 - W[v * 3 + 1]! - calf;
  }
  return {
    side: "l", positions: Float32Array.from(P), normals: N, index: Uint32Array.from(I), weights: W,
    ankle: [0, 0.065, -0.12], ball: [0, 0.012, 0], toeTip: [-0.03, 0.011, 0.085], heelBack: [0, 0.02, -0.175], heelContact: [0, 0, -0.14],
  };
}
const FOOT = syntheticFoot();

// ------------------------------------------------------------------------------------------------ the foot
test("barefoot: deterministic, keyed by the foot and the recipe", () => {
  const r = barefootOf("seed-a");
  const a = buildBarefoot(FOOT, r), b = buildBarefoot(FOOT, r);
  assert.equal(a.key, b.key);
  assert.equal(a.key, barefootKey(FOOT, r));
  assert.deepEqual(Array.from(a.positions), Array.from(b.positions));
  assert.deepEqual(Array.from(a.index), Array.from(b.index));
  assert.deepEqual(barefootOf("seed-a"), r);
  assert.notEqual(buildBarefoot(FOOT, { ...r, nailShape: r.nailShape === "round" ? "square" : "round" }).key, a.key);
});

test("barefoot: the recipe's fields draw from their own streams (foot.*), explicit values win", () => {
  const forms = new Set<string>(), shapes = new Set<string>();
  for (let i = 0; i < 80; i++) { const r = barefootOf(`s${i}`); forms.add(r.toeForm); shapes.add(r.nailShape); assert.ok(r.nailFree >= 0.0002 && r.nailFree <= 0.0016); }
  assert.deepEqual([...forms].sort(), ["egyptian", "greek", "square"]);
  assert.deepEqual([...shapes].sort(), ["round", "square", "squoval"]);
  const a = barefootOf("x"), b = barefootOf("x", { toeForm: "greek" });
  assert.equal(b.toeForm, "greek"); assert.equal(b.nailShape, a.nailShape); assert.equal(b.nailFree, a.nailFree);
});

test("barefoot: five toes, big to little, each with a closed nail plate whose free edge passes the bed", () => {
  for (const seed of ["n1", "n2", "n3"]) {
    const r = barefootOf(seed), bf = buildBarefoot(FOOT, r);
    assert.equal(bf.toes.length, 5);
    assert.deepEqual(bf.toes.map((t) => t.id), [1, 2, 3, 4, 5]);
    assert.ok(bf.toes[0]!.width > Math.max(...bf.toes.slice(1).map((t) => t.width)), "the big toe is the widest");
    assert.ok(bf.toes[0]!.tip[0] < bf.toes[4]!.tip[0], "the big toe medial (-x), the little lateral");
    const n = bf.positions.length / 3;
    for (const t of bf.toes) {
      // the nail's triangles, welded by position: every edge shared by exactly two (closed)
      const key = (v: number) => [0, 1, 2].map((a) => Math.round(bf.positions[v * 3 + a]! * 1e7)).join(",");
      const edges = new Map<string, number>();
      let tris = 0, past = -1, maxS = -1;
      for (let q = 0; q < bf.index.length; q += 3) {
        const vs = [bf.index[q]!, bf.index[q + 1]!, bf.index[q + 2]!];
        if (!vs.every((v) => v >= bf.nRegion && bf.mat[v] === 1 && bf.crease[v * 4 + 3] === t.id)) continue;
        tris++;
        const ks = vs.map(key);
        if (new Set(ks).size < 3) continue;
        for (let k = 0; k < 3; k++) { const e = [ks[k]!, ks[(k + 1) % 3]!].sort().join("|"); edges.set(e, (edges.get(e) ?? 0) + 1); }
        for (const v of vs) {
          past = Math.max(past, bf.nail[v * 4 + 2]!);
          const d = [0, 1, 2].map((a) => bf.positions[v * 3 + a]! - t.tip[a]!);
          maxS = Math.max(maxS, d[0]! * t.axis[0] + d[1]! * t.axis[1] + d[2]! * t.axis[2]);
        }
      }
      assert.ok(tris > 40, `toe ${t.id}: a nail plate (${tris} triangles)`);
      const open = [...edges.values()].filter((c) => c !== 2).length;
      assert.equal(open, 0, `toe ${t.id}: the plate is closed (${open} open edges)`);
      const want = r.nailFree * 1000 * (t.id === 1 ? 1 : 0.7);
      assert.ok(Math.abs(past - want) < 0.05, `toe ${t.id}: the free edge ${past.toFixed(2)} mm past the bed (${want.toFixed(2)})`);
      assert.ok(maxS > -0.0025, `toe ${t.id}: the free edge reaches the toe's end`);
    }
    // the fold over each root, and the skin weights for every vertex
    let fold = 0;
    for (let v = bf.nRegion; v < n; v++) if (bf.mat[v] === 3) fold++;
    assert.ok(fold > 5 * 40, "the nail folds");
    for (let v = 0; v < n; v++) {
      const s = bf.weights[v * 3]! + bf.weights[v * 3 + 1]! + bf.weights[v * 3 + 2]!;
      assert.ok(Math.abs(s - 1) < 1e-4 && bf.weights[v * 3]! >= -1e-6, `weights at ${v}`);
    }
  }
  // a long nail: the free edge past the toe's tip
  const long = buildBarefoot(FOOT, { ...barefootOf("n1"), nailFree: 0.0032 });
  const big = long.toes[0]!;
  let maxS = -1;
  for (let v = long.nRegion; v < long.positions.length / 3; v++) if (long.mat[v] === 1 && long.crease[v * 4 + 3] === 1) {
    const d = [0, 1, 2].map((a) => long.positions[v * 3 + a]! - big.tip[a]!);
    maxS = Math.max(maxS, d[0]! * big.axis[0] + d[1]! * big.axis[1] + d[2]! * big.axis[2]);
  }
  assert.ok(maxS > 0.0005, `a long free edge overhangs the big toe's tip (${(maxS * 1000).toFixed(2)} mm)`);
});

test("barefoot: the toes' form (reach, splay) never pushes one toe into another", () => {
  // how far any toe's skin goes inside a neighbour's (the nearest neighbour vertex's side), on given positions
  const depth = (bf: ReturnType<typeof buildBarefoot>, Pa: ArrayLike<number>, Na: ArrayLike<number>) => {
    const byToe: number[][] = [[], [], [], [], [], []];
    for (let v = 0; v < bf.nRegion; v++) { const t = bf.crease[v * 4 + 3]!; if (t > 0) byToe[t]!.push(v); }
    const P = (v: number) => [Pa[v * 3]!, Pa[v * 3 + 1]!, Pa[v * 3 + 2]!];
    let worst = Infinity;
    for (let a = 1; a <= 5; a++) for (let b = 1; b <= 5; b++) {
      if (a === b) continue;
      const tb = bf.toes[b - 1]!;
      const distal = byToe[b]!.filter((w) => { const d = P(w).map((x, k) => x - tb.tip[k]!); return d[0]! * tb.axis[0] + d[1]! * tb.axis[1] + d[2]! * tb.axis[2] > -0.6 * tb.length; });
      for (const v of byToe[a]!) {
        const p = P(v);
        let best = -1, bd = Infinity;
        for (const w of distal) { const q = P(w), d = (p[0]! - q[0]!) ** 2 + (p[1]! - q[1]!) ** 2 + (p[2]! - q[2]!) ** 2; if (d < bd) { bd = d; best = w; } }
        if (best < 0 || bd > 0.003 ** 2) continue;
        const q = P(best);
        worst = Math.min(worst, (p[0]! - q[0]!) * Na[best * 3]! + (p[1]! - q[1]!) * Na[best * 3 + 1]! + (p[2]! - q[2]!) * Na[best * 3 + 2]!);
      }
    }
    return worst;
  };
  for (const toeForm of ["egyptian", "greek", "square"] as const) {
    const bf = buildBarefoot(FOOT, { ...barefootOf("t"), toeForm, splay: 0.06 });
    const base = depth(bf, FOOT.positions, FOOT.normals), formed = depth(bf, bf.positions, bf.normals);
    assert.ok(formed > base - 0.0002, `${toeForm}: the form pushes a toe ${((base - formed) * 1000).toFixed(2)} mm further into its neighbour`);
  }
});

test("nails: one sizing law for toes and fingers (75-85 % of the distal phalanx), the toenails follow it", () => {
  for (const d of Object.keys(NAIL_SHARE) as (keyof typeof NAIL_SHARE)[]) {
    const s = nailPlateSize(d, 0.02);
    assert.ok(s.width >= 0.75 * 0.02 - 1e-12 && s.width <= 0.85 * 0.02 + 1e-12, `${d}: ${s.width}`);
    assert.ok(nailPlateSize(d, 0.02, 0.01).width <= 0.0095 + 1e-12, `${d}: never past the dorsum`);
  }
  const bf = buildBarefoot(FOOT, barefootOf("n"));
  for (const t of bf.toes) assert.ok(t.nailWidth <= 0.85 * t.distalWidth + 1e-9 && t.nailWidth > 0.3 * t.distalWidth, `toe ${t.id}: nail ${t.nailWidth} on ${t.distalWidth}`);
});

test("barefoot: the toes lie together (closer than the body's own), and part round a thong's post", () => {
  const rest = footToeGap(FOOT);
  const plain = buildBarefoot(FOOT, barefootOf("g", { splay: 0 })), thong = buildBarefoot(FOOT, barefootOf("g", { splay: 0, thong: true }));
  const at = (bf: ReturnType<typeof buildBarefoot>) => footToeGap({ ...FOOT, positions: bf.positions.slice(0, bf.nRegion * 3) });
  // the mean over the four pairs of the least distance between neighbours' distal halves (rest vs built)
  const spread = (bf: ReturnType<typeof buildBarefoot>, P: ArrayLike<number>) => {
    const by: number[][] = [[], [], [], [], [], []];
    for (let v = 0; v < bf.nRegion; v++) { const t = bf.crease[v * 4 + 3]!; if (t > 0) by[t]!.push(v); }
    const distal = (k: number) => { const t = bf.toes[k - 1]!; return by[k]!.filter((v) => (P[v * 3]! - t.tip[0]) * t.axis[0] + (P[v * 3 + 1]! - t.tip[1]) * t.axis[1] + (P[v * 3 + 2]! - t.tip[2]) * t.axis[2] > -0.5 * t.length); };
    let sum = 0;
    for (let k = 2; k <= 5; k++) { let m = Infinity; for (const a of distal(k)) for (const b of distal(k - 1)) m = Math.min(m, Math.hypot(P[a * 3]! - P[b * 3]!, P[a * 3 + 1]! - P[b * 3 + 1]!, P[a * 3 + 2]! - P[b * 3 + 2]!)); sum += m; }
    return sum / 4;
  };
  const r0 = spread(plain, FOOT.positions), r1 = spread(plain, plain.positions);
  assert.ok(r1 <= r0 + 1e-6, `closed: ${(r1 * 1000).toFixed(2)} mm vs rest ${(r0 * 1000).toFixed(2)} mm`);
  // where the post stands (the cleft of the body's own foot), the thong foot's first two toes keep off its plane: within
  // the post's footprint (its length along the foot, base to top) the big toe stays medial of it and the second lateral
  const cleft = (bf: ReturnType<typeof buildBarefoot>) => {
    const P = bf.positions, ax = rest.across; let m = Infinity;
    for (let v = 0; v < bf.nRegion; v++) {
      const t = bf.crease[v * 4 + 3]!; if (t !== 1 && t !== 2) continue;
      const d = [P[v * 3]! - rest.base[0], P[v * 3 + 1]!, P[v * 3 + 2]! - rest.base[2]], a = d[0]! * ax[0] + d[2]! * ax[2];
      const along = Math.hypot(d[0]! - a * ax[0], d[2]! - a * ax[2]);
      if (along > THONG_POST.wide / 2 || d[1]! < rest.base[1] || d[1]! > rest.top[1]) continue;
      m = Math.min(m, t === 1 ? -a : a);
    }
    return m;
  };
  void at;
  assert.ok(cleft(thong) >= THONG_POST.thick / 2 - 0.0002 && cleft(thong) > cleft(plain), `the cleft holds the post: ${(cleft(thong) * 1000).toFixed(2)} mm off its plane (plain ${(cleft(plain) * 1000).toFixed(2)} mm)`);
  assert.notEqual(barefootKey(FOOT, barefootOf("g", { thong: true })), barefootKey(FOOT, barefootOf("g")));
});

test("barefoot: posed at rest it is the rest mesh; a moved skin carries the nails along", () => {
  const bf = buildBarefoot(FOOT, barefootOf("p"));
  const r = poseBarefoot(bf, FOOT.positions, FOOT.normals);
  let err = 0;
  for (let i = 0; i < r.positions.length; i++) err = Math.max(err, Math.abs(r.positions[i]! - bf.positions[i]!));
  assert.ok(err < 2e-6, `rest pose error ${err}`);
  // a translated, turned skin: every vertex follows rigidly
  const c = Math.cos(0.4), s = Math.sin(0.4), T = [0.1, 0.2, -0.05];
  const rot = (a: ArrayLike<number>, t: number[]) => { const o = new Float32Array(a.length); for (let i = 0; i < a.length; i += 3) { o[i] = c * a[i]! + s * a[i + 2]! + t[0]!; o[i + 1] = a[i + 1]! + t[1]!; o[i + 2] = -s * a[i]! + c * a[i + 2]! + t[2]!; } return o; };
  const q = poseBarefoot(bf, rot(FOOT.positions, T), rot(FOOT.normals, [0, 0, 0]));
  const want = rot(bf.positions, T);
  let e2 = 0;
  for (let i = 0; i < want.length; i++) e2 = Math.max(e2, Math.abs(q.positions[i]! - want[i]!));
  assert.ok(e2 < 2e-5, `rigid pose error ${e2}`);
});

// ------------------------------------------------------------------------------------------------ polish
test("polish: seeded per stream (footwear.polish.*), every kind reachable, explicit values win", () => {
  const kinds = new Set<string>();
  for (let i = 0; i < 400; i++) kinds.add(polishOf(`p${i}`).kind);
  assert.deepEqual([...kinds].sort(), [...POLISH_KINDS].sort());
  assert.deepEqual(polishOf("same"), polishOf("same"));
  // changing one field leaves the others (their own streams)
  const a = polishOf("q", { kind: "red" }), b = polishOf("q", { kind: "red", colour: 3 });
  assert.equal(a.finish, b.finish); assert.equal(a.chip, b.chip); assert.equal(a.pattern, b.pattern);
  const c = polishOf("q", { kind: "dark" });
  assert.equal(c.finish, a.finish); assert.equal(c.chip, a.chip);
  assert.equal(polishOf("q", { kind: "none" }).chip, 0);
  assert.equal(polishOf("q", { kind: "chrome" }).metal, 1);
  assert.ok(polishOf("q", { kind: "glitter" }).glitter > 0);
  const fr = polishOf("q", { kind: "french" });
  assert.notDeepEqual(fr.colour, fr.accent);
  // finish spans matte .. gloss, chip spans fresh .. worn
  const fin = [...Array(200).keys()].map((i) => polishOf(`f${i}`, { kind: "red" }).finish), chip = [...Array(200).keys()].map((i) => polishOf(`f${i}`, { kind: "red" }).chip);
  assert.ok(Math.min(...fin) < 0.25 && Math.max(...fin) > 0.9);
  assert.ok(Math.min(...chip) < 0.02 && Math.max(...chip) > 0.4);
});

test("polish: a polish or colour change is uniforms only, never geometry", () => {
  const r = barefootOf("g");
  const a = buildBarefoot(FOOT, r), b = buildBarefoot(FOOT, r);
  const tone = { albedo: [0.36, 0.25, 0.2], rough: 0.45 };
  const ua = barefootUniformValues(tone, r, polishOf("g", { kind: "red" })), ub = barefootUniformValues(tone, r, polishOf("g", { kind: "glitter", colour: 2 }));
  assert.deepEqual(Object.keys(ua).sort(), Object.keys(ub).sort());
  for (const k of Object.keys(ua)) if (!k.startsWith("uPolish")) assert.deepEqual(ua[k], ub[k], k);
  assert.notDeepEqual(ua.uPolishCol, ub.uPolishCol);
  assert.equal(a.key, b.key);
  assert.deepEqual(Array.from(a.positions), Array.from(b.positions));
  assert.deepEqual(Object.keys(polishUniformValues(polishOf("g"))).every((k) => k.startsWith("uPolish")), true);
  // the shader names every attribute and uniform it is given
  const sh = barefootShaders("vec3 footwearEnv(vec3 d, float r) { return vec3(0.2); }");
  for (const k of Object.keys(barefootAttributes(a))) assert.ok(sh.vertexShader.includes(`attribute `) && sh.vertexShader.includes(` ${k};`), k);
  for (const k of Object.keys(ua)) assert.ok(sh.fragmentShader.includes(` ${k};`), k);
});
