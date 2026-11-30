// Importance and crisp layers: classes and recipe tagging, the legibility guard's routes, the ladder's
// order of degradation (unimportant first, text last), keel/lod's tolerances, the GPU decision's parity
// with the CPU's, keel/lit material patching, and the crisp layer's frame (targets, uniforms, state
// restored). Pixels are checked in the browser: tools/crisp-sheet.mjs.

import { test } from "node:test";
import assert from "node:assert/strict";
import { LitMaterial, Mesh, PerspectiveCamera, Stage, box, Geometry, Attribute, Group } from "@keel-engine/lit";
import {
  CRISP_BAND, CRISP_CODE, CRISP_COMPOSITE_GLSL, CRISP_DECODE_GLSL, CRISP_FRAGMENT_GLSL, CRISP_GLSL, CRISP_LADDER, CRISP_LAYER, CRISP_VERTEX_GLSL,
  IMPORTANCE_CLASSES, IMPORTANCE_RULES, LAYER_DEPTH, createCrispLayer, createCrispUniforms, crispAttribute, crispMaterial, crispRungAt, decodeCode,
  featurePixels, importanceOf, importanceOfPart, importancePaint, importanceRank, importanceRules, lodTau, markCrispParts, markImportance,
  partImportance, planCrisp, routeFor, veilCoverage,
} from "../src/index.ts";
import type { CrispPlan, Importance } from "../src/index.ts";

test("crisp: classes rank least important first, and rules validate", () => {
  assert.deepEqual([...IMPORTANCE_CLASSES], ["background", "normal", "detail", "face", "text"]);
  assert.equal(importanceRank("text"), 4);
  assert.throws(() => importanceRank("hero" as Importance), RangeError);
  const r = importanceRules({ text: { dissolvePx: 0 } });
  assert.equal(r.text.dissolvePx, 0); assert.equal(r.text.route, "crisp"); assert.deepEqual(r.face, IMPORTANCE_RULES.face);
  assert.throws(() => importanceRules({ face: { route: "blur" as never } }), RangeError);
  assert.throws(() => importanceRules({ face: { minPx: -1 } }), RangeError);
});

test("crisp: a recipe's table names parts by their longest dotted prefix; hints are opt-in", () => {
  const table = { plate: "detail", "plate.text": "text", head: "normal", "head.eye": "face" } as const;
  assert.equal(importanceOfPart("plate", table), "detail");
  assert.equal(importanceOfPart("plate.text.line2", table), "text");
  assert.equal(importanceOfPart("head.eye.L", table), "face");
  assert.equal(importanceOfPart("head.ear", table), "normal");
  assert.equal(importanceOfPart("body"), "normal");
  assert.equal(importanceOfPart("badge.logo"), "normal");
  assert.equal(importanceOfPart("badge.logo", {}, { hints: true }), "text");
  assert.equal(importanceOfPart("mask.eye.L", {}, { hints: true }), "face");
  assert.equal(importanceOfPart("head.eye", { head: "background" }, { hints: true }), "background"); // a table entry wins
  assert.throws(() => importanceOfPart("a", { a: "hero" as Importance }), RangeError);
  const codes = partImportance([0, 0, 1, 2, 2], ["body", "plate.text", "head.eye"], table);
  assert.deepEqual([...codes], [1, 1, 4, 3, 3]);
  assert.deepEqual([...crispAttribute(codes, 0.05)].map((v) => +v.toFixed(3)), [1, 0.05, 1, 0.05, 4, 0.05, 3, 0.05, 3, 0.05]);
});

test("crisp: the sprite path's paint drops the screen for protected classes only", () => {
  const p = { look: 1, screen: "bayer4", dither: 0.9 };
  assert.equal(importancePaint(p, "normal"), p);
  assert.deepEqual(importancePaint(p, "text"), { look: 1, screen: "none", dither: 0 });
  assert.deepEqual(importancePaint(p, "face"), { look: 1, screen: "none", dither: 0 });
});

test("crisp: the scene-alpha code and veils decode as SKYWAY's post reads them", () => {
  assert.equal(CRISP_CODE, 0.3); assert.deepEqual([...CRISP_BAND], [0.15, 0.62]);
  assert.deepEqual(decodeCode(1), { crisp: false, veil: 0 });
  assert.deepEqual(decodeCode(0), { crisp: false, veil: 0 });
  const g = decodeCode(0.3 + 0.2 * 0.5);
  assert.equal(g.crisp, true); assert.ok(Math.abs(g.veil - 0.1) < 1e-12);
  assert.equal(veilCoverage(0.1), 0.5); assert.equal(veilCoverage(-0.08), 1); assert.equal(veilCoverage(0.9), 1); assert.equal(veilCoverage(0), 0);
});

test("crisp: the legibility guard routes by size in output pixels", () => {
  const ctx = { scenePx: 2, crispPx: 1 };
  // text: crisp at any legible size; below dissolvePx part of the world
  assert.deepEqual(routeFor(IMPORTANCE_RULES.text, 24, ctx), { route: "crisp", exempt: true, layer: true, px: 24, enlarge: 1 });
  assert.equal(routeFor(IMPORTANCE_RULES.text, 2, ctx).route, "dissolve");
  assert.equal(routeFor(IMPORTANCE_RULES.text, 5, ctx).enlarge, 7 / 5); // legible needs 7 px: draw it 1.4x (a size ladder's hint)
  // no crisp layer: text stays protected in the scene, and the guard says how far short it is
  const noLayer = routeFor(IMPORTANCE_RULES.text, 10, { scenePx: 2 });
  assert.equal(noLayer.route, "protect"); assert.equal(noLayer.layer, false); assert.equal(noLayer.px, 5); assert.equal(noLayer.enlarge, 7 / 5);
  // a face is protected in the scene while the scene's pixels hold it, then promoted
  assert.equal(routeFor(IMPORTANCE_RULES.face, 20, ctx).route, "protect");
  assert.equal(routeFor(IMPORTANCE_RULES.face, 10, ctx).route, "crisp"); // 5 scene px < 6
  assert.equal(routeFor(IMPORTANCE_RULES.face, 10, { scenePx: 1, crispPx: 1 }).route, "protect");
  // a rung that keeps the class off the layer
  assert.equal(routeFor({ ...IMPORTANCE_RULES.face, layer: false }, 10, ctx).route, "protect");
  assert.equal(routeFor(IMPORTANCE_RULES.normal, 1, ctx).route, "stylize");
});

test("crisp: plans at 1080p and 4K across the ladder", () => {
  const sizes = (w: number, h: number) => CRISP_LADDER.map((r) => { const p = planCrisp(w, h, r, { pixel: 2 }); return [p.scene, p.crisp, +p.scenePx.toFixed(3), +p.crispPx.toFixed(3)]; });
  assert.deepEqual(sizes(1920, 1080), [
    [[960, 540], [1920, 1080], 2, 1], [[816, 459], [1920, 1080], 2.353, 1], [[720, 405], [1920, 1080], 2.667, 1],
    [[634, 356], [1920, 1080], 3.03, 1], [[557, 313], [1920, 1080], 3.448, 1], [[480, 270], [1920, 1080], 4, 1],
  ]);
  // 4K: the crisp layer follows the rung down to its 1440-row floor
  assert.deepEqual(sizes(3840, 2160).map((s) => s[1]), [[3840, 2160], [3840, 2160], [3840, 2160], [3840, 2160], [3264, 1836], [2880, 1620]]);
  // the semi grid: a pixel-art look sets lettering on round(pixel / 2) output pixels, shown nearest, on every rung
  const semi = planCrisp(1920, 1080, CRISP_LADDER[5]!, { pixel: 4, grid: "semi" });
  assert.deepEqual(semi.crisp, [960, 540]); assert.equal(semi.crispPx, 2); assert.equal(semi.crispFilter, "nearest");
  assert.equal(planCrisp(1920, 1080, { ...CRISP_LADDER[0]!, crisp: 0 }).crisp, null);
  assert.equal(crispRungAt(0.8), CRISP_LADDER[2]); assert.equal(crispRungAt(1), CRISP_LADDER[0]); assert.equal(crispRungAt(0.1), CRISP_LADDER[5]);
});

test("crisp: lowering the scale takes protection from the least important classes first; text keeps it to the end", () => {
  const plans = CRISP_LADDER.map((r) => planCrisp(1920, 1080, r, { pixel: 2 }));
  const kept = (p: CrispPlan, k: "layer" | "exempt") => IMPORTANCE_CLASSES.filter((c) => (k === "layer" ? p.rules[c].layer : p.rules[c].route !== "stylize"));
  assert.deepEqual(plans.map((p) => kept(p, "layer")), [["detail", "face", "text"], ["detail", "face", "text"], ["face", "text"], ["face", "text"], ["text"], ["text"]]);
  assert.deepEqual(plans.map((p) => kept(p, "exempt")), [["detail", "face", "text"], ["detail", "face", "text"], ["detail", "face", "text"], ["detail", "face", "text"], ["face", "text"], ["face", "text"]]);
  for (let i = 1; i < plans.length; i += 1) {
    for (const k of ["layer", "exempt"] as const) for (const c of kept(plans[i]!, k)) assert.ok(kept(plans[i - 1]!, k).includes(c), `rung ${i} ${k} ${c}`);
    assert.ok(plans[i]!.scene[1] < plans[i - 1]!.scene[1]);
  }
  // the packed rules for the GPU
  assert.deepEqual([...plans[4]!.ruleData], [0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 1, 6, 0, 0, 2, 7, 3, 1]);
});

test("crisp: keel/lod tolerances coarsen background first and never the lettering", () => {
  const p = planCrisp(1920, 1080, CRISP_LADDER[5]!, { pixel: 2 });
  const t = (c: Importance) => lodTau(p, c);
  assert.deepEqual([t("background"), t("normal"), t("detail"), t("face"), t("text")], [8, 4, 4, 4, 1]);
  const top = planCrisp(1920, 1080, CRISP_LADDER[0]!, { pixel: 2 });
  assert.deepEqual(IMPORTANCE_CLASSES.map((c) => lodTau(top, c)), [4, 2, 1, 1, 1]);
  // a 6 cm glyph 20 m away, 1080 rows, 50 degrees: about 3.5 px (pixelsPerMetre, as keel/lod measures)
  const view = { kind: "persp", origin: [0, 0, 0], forward: [0, 0, 1], k: 0, tanHalfFov: Math.tan((25 * Math.PI) / 180), height: 1080 } as const;
  assert.ok(Math.abs(featurePixels(view, 0.06, 20) - (0.06 * 1080) / (2 * 20 * view.tanHalfFov)) < 1e-9);
});

// The GPU's decision (CRISP_FRAGMENT_GLSL crispRoute / crispMasked) transcribed: it must agree with routeFor.
function gpuRoute(rules: Float32Array, cls: number, outPx: number, scenePx: number): [number, number] {
  const r = rules.subarray(cls * 4, cls * 4 + 4);
  if (r[0]! < 0.5) return [0, 0];
  if (r[2]! > 0 && outPx < r[2]!) return [0, 0];
  return [1, r[3]! * (r[0]! > 1.5 ? 1 : outPx / scenePx <= r[1]! - 1e-3 ? 1 : 0)];
}
test("crisp: the GPU route agrees with routeFor on every rung, class and size", () => {
  for (const rung of CRISP_LADDER) {
    const p = planCrisp(1920, 1080, rung, { pixel: 2 });
    IMPORTANCE_CLASSES.forEach((c, i) => {
      for (let px = 0.5; px < 64; px *= 1.13) {
        const cpu = routeFor(p.rules[c], px, { scenePx: p.scenePx, crispPx: p.crispPx });
        const [keep, layer] = gpuRoute(p.ruleData, i, px, p.scenePx);
        assert.equal(keep === 1, cpu.exempt, `${c} ${px} exempt`);
        assert.equal(keep * layer === 1, cpu.layer, `${c} ${px} layer`);
      }
    });
  }
});

test("crisp: the GLSL chunks carry the codec and the functions their readers call", () => {
  const balanced = (s: string) => [...s].reduce((n, ch) => n + (ch === "{" ? 1 : ch === "}" ? -1 : 0), 0);
  for (const s of [CRISP_GLSL, CRISP_FRAGMENT_GLSL, CRISP_VERTEX_GLSL, CRISP_DECODE_GLSL, CRISP_COMPOSITE_GLSL]) assert.equal(balanced(s), 0);
  assert.match(CRISP_GLSL, /uniform vec4 uCrispRules\[5\]/);
  assert.match(CRISP_GLSL, /#define CRISP_CODE 0\.3/);
  for (const fn of ["crispTexture", "crispTexelPx", "crispMetrePx", "crispRoute", "crispMasked", "crispDepth"]) assert.match(CRISP_FRAGMENT_GLSL, new RegExp(`\\b${fn}\\(`));
  assert.match(CRISP_DECODE_GLSL, /step\(0\.15, a\) \* step\(a, 0\.62\)/);
  assert.match(CRISP_COMPOSITE_GLSL, new RegExp(`abs\\(cr\\.a - ${LAYER_DEPTH.toFixed(1)}\\)`));
  assert.doesNotMatch(CRISP_COMPOSITE_GLSL, /CRISP_LAYER_DEPTH_C/);
  // (modelled lettering reads its veil off the code of the surface behind it, a piece's integer style class included)
  assert.match(CRISP_COMPOSITE_GLSL, /veilCov = crispVeilCov\(sa - floor\(sa \+ 0\.5\)\)/);
});

test("crisp: crispMaterial patches a keel/lit material once, sharing one program across classes", () => {
  const u = createCrispUniforms();
  const a = crispMaterial(new LitMaterial(), u, "text", 0.05), b = crispMaterial(new LitMaterial(), u, "face");
  assert.equal(crispMaterial(a, u, "detail", 0.02), a);
  const shader = { uniforms: {} as Record<string, { value: unknown }>, vertexShader: "void main() {\n#include <project_vertex>\n}", fragmentShader: "void main() {\n  gl_FragColor = vec4(1.0);\n}" };
  a.onCompile(shader, null);
  assert.equal(shader.uniforms.uCrispRules, u.uCrispRules);
  assert.equal((shader.uniforms.uCrispClass as { value: number }).value, importanceRank("detail"));
  assert.equal((shader.uniforms.uCrispFeature as { value: number }).value, 0.02);
  assert.match(shader.fragmentShader, /gl_FragColor = crispMasked\(gl_FragColor\.rgb, uCrispClass, crispMetrePx\(vCrispWorld, uCrispFeature\)\);\n}$/);
  assert.match(shader.vertexShader, /vCrispWorld = \(modelMatrix \* crispW\)\.xyz; }\n}$/);
  assert.ok(shader.vertexShader.startsWith("\nuniform float uCrispPass;"));
  assert.equal(a.customProgramCacheKey(), b.customProgramCacheKey());
  assert.notEqual(a.customProgramCacheKey(), new LitMaterial().customProgramCacheKey());
});

test("crisp: marking puts meshes on the crisp layer; part classes do it per geometry", () => {
  const u = createCrispUniforms();
  const sign = new Group(), panel = new Mesh(box(1, 1, 0.1), new LitMaterial()), post = new Mesh(box(0.1, 2, 0.1), new LitMaterial());
  sign.add(panel); sign.add(post);
  markImportance(panel, "text", u, { featureM: 0.1 });
  assert.equal(importanceOf(panel), "text"); assert.equal(importanceOf(post), null);
  assert.ok(panel.layers.isEnabled(CRISP_LAYER) && panel.layers.isEnabled(0));
  assert.ok(!post.layers.isEnabled(CRISP_LAYER));
  const body = new Geometry(), plain = new Geometry();
  body.setAttribute("crisp", new Attribute(crispAttribute([1, 1, 4], 0.03), 2));
  plain.setAttribute("crisp", new Attribute(crispAttribute([1, 1, 1], 0), 2));
  const car = new Group(), a = new Mesh(body, new LitMaterial()), b = new Mesh(plain, new LitMaterial());
  car.add(a); car.add(b);
  markCrispParts(car);
  assert.ok(a.layers.isEnabled(CRISP_LAYER)); assert.ok(!b.layers.isEnabled(CRISP_LAYER));
  assert.throws(() => markImportance(post, "hero" as Importance, u), RangeError);
});

test("crisp: the layer allocates from the plan, draws only its layer, and restores the renderer", () => {
  const log: string[] = [];
  let bound: unknown = "canvas", clearA = 1, auto = true;
  const renderer = {
    get autoClear() { return auto; }, set autoClear(v: boolean) { auto = v; log.push(`autoClear ${v}`); },
    getRenderTarget: () => bound as never,
    setRenderTarget: (t: unknown) => { bound = t; log.push(`target ${t === null ? "canvas" : (t as { width?: number }).width ?? String(t)}`); },
    getClearColor: <T>(c: T) => c, getClearAlpha: () => clearA,
    setClearColor: (_c: unknown, a?: number) => { clearA = a ?? 1; log.push(`clearColor ${a}`); },
    clear: () => { log.push("clear"); },
    render: (_s: unknown, cam: { layers: { mask: number } }) => { log.push(`render mask ${cam.layers.mask} pass ${layer.uniforms.uCrispPass.value} px ${layer.uniforms.uCrispPassPx.value}`); },
  };
  const layer = createCrispLayer(renderer as never);
  const stage = new Stage(), cam = new PerspectiveCamera(50, 16 / 9, 0.1, 500);
  layer.render(stage, cam);
  assert.deepEqual(log, []); // no plan, no layer
  const plan = planCrisp(1920, 1080, CRISP_LADDER[3]!, { pixel: 2 });
  layer.setPlan(plan);
  const t = layer.target!;
  assert.deepEqual([t.width, t.height], [1920, 1080]);
  assert.ok(t.depthTexture);
  assert.equal(layer.bytes, 1920 * 1080 * 12);
  assert.equal(layer.uniforms.uCrispPassPx.value, plan.scenePx);
  layer.setPlan(planCrisp(1920, 1080, CRISP_LADDER[4]!, { pixel: 2 }));
  assert.equal(layer.target, t); // same size: kept
  layer.render(stage, cam);
  assert.deepEqual(log, ["target 1920", "clearColor 0", "clear", "autoClear false", `render mask ${1 << CRISP_LAYER} pass 1 px 1`, "autoClear true", "clearColor 1", "target canvas"]);
  assert.equal(cam.layers.mask, 1); assert.equal(layer.uniforms.uCrispPass.value, 0);
  const uni: Record<string, { value: unknown }> = { tCrispLayer: { value: null }, uCrispCamera: { value: null }, uCrispLowRes: { value: null } };
  const scene = { texture: "scene", depthTexture: "depth", width: 557, height: 313 };
  layer.bind(uni, scene as never, cam);
  assert.equal(uni.tCrispLayer!.value, t.texture);
  assert.deepEqual(uni.uCrispCamera!.value, [0.1, 500, 0, 1]);
  assert.deepEqual(uni.uCrispLowRes!.value, [557, 313]);
  layer.setPlan(planCrisp(1920, 1080, { ...CRISP_LADDER[0]!, crisp: 0 }));
  assert.equal(layer.target, null); assert.equal(layer.bytes, 0);
});
