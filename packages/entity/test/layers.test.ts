// Garment layers: an arm (two bones, skinned) under a top and a jacket sleeve that both start out
// poking through it. Fitted, every layer clears the one below by its gap, the sleeve takes the arm's
// weights, what the opaque sleeve covers is masked -- and bent through 0..105 degrees no covered
// vertex comes through its cover.
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  DEFAULT_STACK, GARMENT_LAYERS, LAYER_GAPS, LAYER_GUARD_GLSL, fitLayers, layerBias, layerClearance, layerOrder, layerStack, visibleIndices,
} from "../src/layers.ts";
import type { GarmentPiece, LayerFit, LayerSurface } from "../src/layers.ts";

/** A capped tube along +x from 0 to len, radius r(x) (rings of `seg`), two bones blended across x = len / 2. */
function tube(len: number, r: (x: number) => number, rings = 40, seg = 24, skin = true): LayerSurface {
  const pos: number[] = [], idx: number[] = [], bones: number[] = [], weights: number[] = [];
  for (let i = 0; i <= rings; i += 1) {
    const x = (len * i) / rings;
    for (let j = 0; j < seg; j += 1) {
      const a = (j / seg) * Math.PI * 2;
      pos.push(x, Math.cos(a) * r(x), Math.sin(a) * r(x));
      const w = Math.min(1, Math.max(0, (x - len / 2 + 0.06) / 0.12));   // (an elbow-wide blend)
      bones.push(0, 1, 0, 0); weights.push(1 - w, w, 0, 0);
    }
  }
  for (let i = 0; i < rings; i += 1) for (let j = 0; j < seg; j += 1) {
    const a = i * seg + j, b = i * seg + ((j + 1) % seg), c = a + seg, d = b + seg;
    idx.push(a, b, c, b, d, c);   // (outward)
  }
  return skin ? { positions: pos, indices: idx, bones, weights } : { positions: pos, indices: idx };
}
const LEN = 0.5;
const arm = () => tube(LEN, () => 0.04);
// the top's sleeve is shorter and, here and there, inside the skin; the jacket's longer, and inside the top in places
const top = (): GarmentPiece => ({ id: "top", layer: "base", ...tube(0.3, (x) => 0.0405 - 0.003 * Math.cos(x * 60), 30, 24, false) });
const jacket = (): GarmentPiece => ({ id: "jacket", layer: "outer", ...tube(0.46, (x) => 0.043 - 0.004 * Math.sin(x * 40), 46, 24, false) });

/** Linear-blend skinning of a fitted surface: bone 0 fixed, bone 1 bent `deg` about z at the middle. */
function pose(fit: LayerFit, deg: number): Float32Array[] {
  const th = (deg * Math.PI) / 180, c = Math.cos(th), s = Math.sin(th), o = LEN / 2;
  return fit.surfaces.map((f) => {
    const P = f.positions, out = new Float32Array(P.length);
    for (let i = 0; i < P.length / 3; i += 1) {
      const x = P[i * 3]!, y = P[i * 3 + 1]!, z = P[i * 3 + 2]!;
      const bx = o + (x - o) * c - y * s, by = (x - o) * s + y * c;
      let w1 = 0;
      for (let k = 0; k < 4; k += 1) if (f.weights![i * 4 + k]! > 0 && f.bones![i * 4 + k] === 1) w1 += f.weights![i * 4 + k]!;
      out[i * 3] = x * (1 - w1) + bx * w1; out[i * 3 + 1] = y * (1 - w1) + by * w1; out[i * 3 + 2] = z;
    }
    return out;
  });
}
const radial = (P: ArrayLike<number>, i: number) => Math.hypot(P[i * 3 + 1]!, P[i * 3 + 2]!);

test("the standard stack and custom stacks with an explicit order", () => {
  assert.deepEqual(DEFAULT_STACK.names, GARMENT_LAYERS);
  assert.ok(layerOrder(DEFAULT_STACK, "skin") < layerOrder(DEFAULT_STACK, "base"));
  assert.ok(layerOrder(DEFAULT_STACK, "outer") < layerOrder(DEFAULT_STACK, "accessory"));
  const custom = layerStack({ accessory: 40, skin: 0, outer: 30, jewellery: 15, base: 10 });
  assert.deepEqual(custom.names, ["skin", "base", "jewellery", "outer", "accessory"]);
  assert.deepEqual(layerStack(["skin", "base", "vest", "outer"]).order, { skin: 0, base: 1, vest: 2, outer: 3 });
  assert.throws(() => layerStack(["base", "skin"]), /lowest/);
  assert.throws(() => layerStack(["skin", "base", "base"]), /unique/);
  assert.throws(() => layerStack(["skin", "Outer"]), /lowercase/);
  assert.throws(() => layerStack({ skin: 0, base: 1, mid: 1 }), /share/);
  assert.throws(() => layerOrder(custom, "mid"), /No layer "mid"/);
  assert.ok(layerBias(3) > layerBias(1) && layerBias(0) === 0);
  assert.match(LAYER_GUARD_GLSL, /uniform float uLayerBias;/);
});

test("ordered push-out: every layer clears the one below by its gap and takes the body's skin", () => {
  const fit = fitLayers(arm(), [jacket(), top()]);
  const [body, jk, tp] = fit.surfaces;
  assert.equal(body!.id, "body"); assert.equal(jk!.id, "jacket"); assert.equal(tp!.id, "top");
  assert.ok(tp!.pushed > 0 && jk!.pushed > 0, "both pieces started inside what they're worn over");
  for (let i = 0; i < tp!.positions.length / 3; i += 1) {
    if (tp!.normals[i * 3]! ** 2 > 0.5) continue;   // (the cut ends face along the arm: not pushed)
    assert.ok(radial(tp!.positions, i) >= 0.04 + LAYER_GAPS.base - 1e-5, `top vertex ${i} at ${radial(tp!.positions, i)}`);
  }
  for (let i = 0; i < jk!.positions.length / 3; i += 1) {
    if (jk!.normals[i * 3]! ** 2 > 0.5) continue;
    const x = jk!.positions[i * 3]!;
    const under = x <= 0.3 ? Math.max(0.04, 0.0405 - 0.003 * Math.cos(x * 60)) + (x <= 0.3 ? LAYER_GAPS.base : 0) : 0.04;
    assert.ok(radial(jk!.positions, i) >= Math.min(under, 0.04 + LAYER_GAPS.base) + LAYER_GAPS.outer - 2e-4, `jacket vertex ${i} (x ${x.toFixed(3)}) at ${radial(jk!.positions, i)}`);
  }
  // the sleeve's weights are the arm's at the same x (rigid ends, the blend across the elbow)
  for (let i = 0; i < jk!.positions.length / 3; i += 7) {
    const x = jk!.positions[i * 3]!, want = Math.min(1, Math.max(0, (x - LEN / 2 + 0.06) / 0.12));
    let w1 = 0;
    for (let k = 0; k < 4; k += 1) if (jk!.bones![i * 4 + k] === 1) w1 += jk!.weights![i * 4 + k]!;
    assert.ok(Math.abs(w1 - want) < 0.06, `weight at x ${x.toFixed(3)}: ${w1} vs ${want}`);
  }
  assert.ok(jk!.bias > tp!.bias && tp!.bias > body!.bias);
});

test("masking: what the opaque sleeve covers is hidden, past its hem stays drawn", () => {
  const fit = fitLayers(arm(), [top(), jacket()]);
  const body = fit.surfaces[0]!, tri = body.triangles;
  let hiddenUnder = 0, drawnPast = 0;
  for (let t = 0; t < body.hidden.length; t += 1) {
    const x = Math.max(body.positions[tri[t * 3]! * 3]!, body.positions[tri[t * 3 + 1]! * 3]!, body.positions[tri[t * 3 + 2]! * 3]!);
    if (x < 0.4 && x > 0.03) { if (body.hidden[t]) hiddenUnder += 1; }
    if (x > 0.475) { assert.equal(body.hidden[t], 0, "the bare wrist past the hem is drawn"); drawnPast += 1; }
  }
  assert.ok(hiddenUnder > 0.9 * 24 * 2 * 29, `hidden under the sleeve: ${hiddenUnder}`);
  assert.ok(drawnPast > 0);
  assert.equal(body.indices.length / 3 + body.hidden.reduce((s, h) => s + h, 0), body.hidden.length);
  // the top is under the jacket everywhere: hidden too
  assert.ok(fit.surfaces[1]!.indices.length < fit.surfaces[1]!.triangles.length / 4);
  // region masks per piece: without the jacket, the top's region alone is hidden
  const topOnly = visibleIndices(fit, 0, ["top"]), none = visibleIndices(fit, 0, []);
  assert.equal(none.length, body.triangles.length);
  assert.ok(topOnly.length > body.indices.length && topOnly.length < none.length);
  assert.deepEqual(visibleIndices(fit, 0, ["top", "jacket"]), body.indices);
});

test("bent through 0..105 degrees nothing comes through its cover; deterministic", () => {
  const fit = fitLayers(arm(), [top(), jacket()]);
  for (let deg = 0; deg <= 105; deg += 15) {
    const c = layerClearance(fit, pose(fit, deg));
    assert.ok(c.checked > 1000);
    assert.ok(c.worst > -0.0005, `${deg} deg: worst ${c.worst} at surface ${c.surface} vertex ${c.vertex} under ${c.by}`);
  }
  const again = fitLayers(arm(), [top(), jacket()]);
  fit.surfaces.forEach((s, k) => {
    assert.deepEqual(again.surfaces[k]!.positions, s.positions);
    assert.deepEqual(again.surfaces[k]!.weights, s.weights);
    assert.deepEqual(again.surfaces[k]!.indices, s.indices);
  });
});

test("pieces that keep their skin, pierce, or don't hide; bad input is refused", () => {
  const ring = tube(0.02, () => 0.035, 2, 12, true);
  const fit = fitLayers(arm(), [{ id: "bangle", layer: "accessory", opaque: false, push: false, skin: "keep", ...ring }]);
  assert.equal(fit.surfaces[1]!.pushed, 0);
  assert.deepEqual(Array.from(fit.surfaces[1]!.weights!), Array.from(Float32Array.from(ring.weights!)));
  assert.equal(fit.surfaces[0]!.indices.length, fit.surfaces[0]!.triangles.length, "a non-opaque piece hides nothing");
  assert.throws(() => fitLayers(arm(), [{ ...top(), layer: "skin" }]), /body's own layer/);
  assert.throws(() => fitLayers(arm(), [{ ...top(), layer: "cape" }]), /No layer "cape"/);
  assert.throws(() => fitLayers(arm(), [top(), top()]), /unique/);
  assert.throws(() => fitLayers(arm(), [{ ...top(), skin: "keep" }]), /own bones/);
  assert.throws(() => fitLayers({ positions: [0, 0, 0], indices: [0, 0, 1] }, []), /past the 1 vertices/);
  const custom = layerStack({ skin: 0, base: 10, jewellery: 15, outer: 30 });
  const f2 = fitLayers(arm(), [{ ...top(), layer: "jewellery" }], { stack: custom });
  assert.equal(f2.surfaces[1]!.order, 2);
});

test("fitLayersSteps yields and returns the same fit as fitLayers", async () => {
  const { fitLayersSteps, fitLayers: fit2 } = await import("../src/layers.ts");
  const mk = (r: number, n = 40) => {
    const pos: number[] = [], idx: number[] = [];
    for (let j = 0; j <= n; j++) for (let i = 0; i <= n; i++) { const a = (i / n) * Math.PI * 2, y = j / n - 0.5; pos.push(Math.cos(a) * r, y, Math.sin(a) * r); }
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const a = j * (n + 1) + i, b = a + 1, c = a + n + 1, d = c + 1; idx.push(a, c, b, b, c, d); }
    return { positions: new Float32Array(pos), indices: new Uint32Array(idx) };
  };
  const b = mk(0.1), nb = b.positions.length / 3;
  const body = { ...b, bones: new Uint16Array(nb * 4), weights: new Float32Array(nb * 4).map((_, i) => (i % 4 === 0 ? 1 : 0)) };
  const piece = { id: "sleeve", layer: "outer", ...mk(0.1005, 33) };
  const steps = fitLayersSteps(body, [piece], { reach: 0.04, cover: 0.025, smooth: 1 });
  let yields = 0, r = steps.next();
  while (!r.done) { yields++; r = steps.next(); }
  const once = fit2(body, [piece], { reach: 0.04, cover: 0.025, smooth: 1 });
  assert.ok(yields > 0);
  assert.deepEqual(Array.from(r.value.surfaces[1]!.positions), Array.from(once.surfaces[1]!.positions));
  assert.deepEqual(Array.from(r.value.surfaces[0]!.hidden), Array.from(once.surfaces[0]!.hidden));
});
