// Test vectors for keel/crisp, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":44,"digest":"de461048c857abf8bff87947cccec6f85383a1bdf4ad78a248ce42e693f71229"},
  },
  {
    name: "its tables, constants and GLSL are intact",
    run: (api) => dataDigest(api),
    expect: "2c48a1d991d7413c72dab8a1cd2f12403d0a7641bab321de4816a2ab21ef8635",
  },
  {
    name: "the ladder's plans at 1080p and 4K: sizes and packed rules",
    run: async ({ CRISP_LADDER, planCrisp }) => digest(CRISP_LADDER.flatMap((r) => [planCrisp(1920, 1080, r, { pixel: 2 }), planCrisp(3840, 2160, r, { pixel: 4, grid: "semi" })].map((p) => [p.scene, p.crisp, p.scenePx, p.crispPx, p.crispFilter, [...p.ruleData]]))),
    expect: "53f73fe5ee19fe5c3f3cb9b6d9ec1112ff98cc94293b3f21defd618ede0f266c",
  },
  {
    name: "the legibility guard over sizes, and recipe tables",
    run: ({ IMPORTANCE_RULES, routeFor, importanceOfPart }) => [
      ...["text", "face", "detail"].flatMap((c) => [1, 2.5, 4, 8, 16, 40].map((px) => { const d = routeFor(IMPORTANCE_RULES[c], px, { scenePx: 3, crispPx: 1 }); return [d.route, +d.enlarge.toFixed(4)]; })),
      importanceOfPart("plate.text.l2", { plate: "detail", "plate.text": "text" }), importanceOfPart("mask.eye.L", {}, { hints: true }),
    ],
    expect: [["dissolve",3],["dissolve",1.2],["crisp",1.75],["crisp",1],["crisp",1],["crisp",1],["crisp",6],["crisp",2.4],["crisp",1.5],["crisp",1],["crisp",1],["protect",1],["crisp",3],["crisp",1.2],["crisp",1],["crisp",1],["protect",1],["protect",1],"text","face"],
  },
]);
