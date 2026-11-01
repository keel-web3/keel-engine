// The TypeScript side of packages/materials: what native/keel/test/vectors/materials_ops.cpp is held to. Input sheets and hand-made
// exemplars are drawn the same way on both sides; every answer is the engine's own.

import { analyzeMaterialSheet, checkExemplar, decodeMaterialExemplar, distillMaterial, encodeMaterialExemplar, materialCell, paintMaterialField, paintProceduralAtlas, paletteRaster, planMaterial, quantize, recombineMaterialAtlas, resampleArea, resampleNearest, sampleMode, scoreMaterial } from "../../packages/materials/src/index.ts";
import type { BlockEvidence, Composite, ExemplarFamily, ExemplarLayer, FamilyPlan, GauntletScore, MaterialAtlas, MaterialAtlasOptions, MaterialExemplar, MaterialFamily, MaterialLayer, Raster, SheetEvidence, SheetPlan } from "../../packages/materials/src/index.ts";
import { upsample } from "../../packages/materials/src/recipe.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

const optionsOf = (token: string): MaterialAtlasOptions => JSON.parse(sOf(token)) as MaterialAtlasOptions;

function cut(art: Raster, x0: number, y0: number, w: number, h: number): Uint8Array {
  const out = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; y += 1) out.set(art.rgba.subarray(((y0 + y) * art.width + x0) * 4, ((y0 + y) * art.width + x0 + w) * 4), y * w * 4);
  return out;
}
const blockIn = (a: MaterialAtlas, f: number): Uint8Array => { const q = a.pixels * a.columns; return cut(a.art, (f % a.blocks) * q, Math.floor(f / a.blocks) * q, q, q); };

type SheetSpec = { atlas: MaterialAtlasOptions; width: number; height: number; way: "nearest" | "area"; noise?: number; holes?: number; seed?: number };
function sheetOf(token: string): Raster {
  const spec = JSON.parse(sOf(token)) as SheetSpec;
  const art = paintProceduralAtlas(spec.atlas).art;
  const image = spec.way === "nearest" ? resampleNearest(art, spec.width, spec.height) : resampleArea(art, spec.width, spec.height);
  const rgba = Uint8Array.from(image.rgba), r = drawer(spec.seed ?? 1);
  for (let i = 0; i < rgba.length; i += 4) {
    if (spec.noise !== undefined) for (let k = 0; k < 3; k += 1) rgba[i + k] = Math.max(0, Math.min(255, Math.floor(rgba[i + k]! + (r() - 0.5) * spec.noise)));
    if (spec.holes !== undefined && ((i >> 2) % spec.width) % spec.holes < spec.holes >> 1) rgba[i + 3] = 0;
  }
  return { width: image.width, height: image.height, rgba };
}

type LayerSpec = { name: string; colours?: number; scale?: number; holes?: number };
type FamilySpec = { name: string; layers: LayerSpec[]; compose: Composite[]; recipe: MaterialLayer[]; finish?: { colours: number; dither: "none" | "bayer2" | "bayer4" | "bayer8"; amount: number; clean: boolean; holes?: boolean } };
type ExemplarSpec = { pixels: number; columns: number; blocks: number; seed: number; families: FamilySpec[] };

function exemplarOf(token: string): MaterialExemplar {
  const spec = JSON.parse(sOf(token)) as ExemplarSpec, r = drawer(spec.seed), side = spec.pixels * spec.columns;
  const families = spec.families.map((f): ExemplarFamily => {
    const layers = f.layers.map((l): ExemplarLayer => {
      if (l.colours === undefined) {
        const samples = Math.ceil(side / l.scale!) + 1, values = new Uint8Array(samples * samples);
        for (let i = 0; i < values.length; i += 1) values[i] = Math.floor(r() * 256);
        return { name: l.name, kind: "scalar", scale: l.scale!, values };
      }
      const colours = l.colours, half = colours >> 1, palette = new Uint8Array(colours * 4), indices = new Uint8Array(side * side);
      for (let i = 0; i < colours; i += 1) {
        const t = r();
        palette.set(i < half ? [Math.floor(200 * t), Math.floor(60 * t), Math.floor(30 * t)] : [Math.floor(30 * t), Math.floor(200 * t), Math.floor(60 * t)], i * 4);
        palette[i * 4 + 3] = l.holes !== undefined && r() < l.holes ? 0 : 255;
      }
      for (let i = 0; i < indices.length; i += 1) {
        const cell = Math.floor(Math.floor(i / side) / spec.pixels) * spec.columns + Math.floor((i % side) / spec.pixels);
        indices[i] = Math.floor(r() * half) + (cell % 2) * (colours - half);
      }
      return { name: l.name, kind: "palette", palette, indices };
    });
    const finish = f.finish === undefined ? undefined : (() => {
      const { colours, dither, amount, clean } = f.finish!, palette = new Uint8Array(colours * 4);
      for (let i = 0; i < colours * 4; i += 1) palette[i] = i % 4 === 3 ? (f.finish!.holes === true && i === 3 ? 0 : 255) : Math.floor(r() * 256);
      return { palette, dither, amount, clean };
    })();
    return { name: f.name, layers, compose: f.compose, recipe: f.recipe, ...(finish === undefined ? {} : { finish }) };
  });
  return checkExemplar({ pixels: spec.pixels, columns: spec.columns, blocks: spec.blocks, families });
}

const scoreText = (g: GauntletScore): string => [...g.families.map((f) => [f.name, d(f.meanCell), d(f.palette), d(f.edge), d(f.fine), d(f.coarse), d(f.spread), d(f.cellStd), f.failures.join(","), f.pass ? 1 : 0].join("|")), g.pass ? 1 : 0].join(";");
const stepText = (m: MaterialLayer): string => {
  const a = m as { band?: number; share?: number; target?: string; layers?: readonly string[] };
  return [m.layer, a.band === undefined ? "-" : d(a.band), a.share === undefined ? "-" : d(a.share), a.target ?? "-", a.layers?.join("+") ?? "-"].join(":");
};
const familyPlanText = (f: FamilyPlan): string => [f.lightLayer ? 1 : 0, f.lightScale, f.albedoColours.join(","), f.recipe.map(stepText).join(","), f.compose.map((c) => `${c.layer}:${c.blend}`).join(","), f.finish === undefined ? "-" : `${f.finish.dither}:${d(f.finish.amount)}:${f.finish.clean ? 1 : 0}:${f.finish.colours.join(",")}`].join("|");
const planText = (p: SheetPlan): string => `${p.pixels}|${p.sample}|${p.families.map(familyPlanText).join("/")}`;
const evidenceText = (e: BlockEvidence): string => [e.staggeredGaps, e.gaps, e.rowLightRange, e.hueSplit, e.rimContrast, e.lightStrength].map(d).join(",");

export const MATERIALS_OPS: Record<string, Op> = {
  "materials.atlas": ([o]) => {
    const a = paintProceduralAtlas(optionsOf(o!));
    return [u(a.width), u(a.height), u(a.blocks), s(a.families.join(",")), sha(a.rgba), sha(a.art.rgba as Uint8Array), u(a.art.width), u(a.art.height)];
  },
  // One family with nothing else painted: the same bytes as in the whole atlas, read from it here.
  "materials.family": ([o, f]) => [sha(blockIn(paintProceduralAtlas(optionsOf(o!)), uOf(f!)))],
  "materials.cell": ([o, f, c]) => {
    const a = paintProceduralAtlas(optionsOf(o!)), n = a.pixels, name = a.families[uOf(f!)]!, r = materialCell(a, name, uOf(c!));
    return [d(r.x), d(r.y), d(r.w), d(r.h), sha(cut(a.art, Math.round(r.x * a.art.width), Math.round(r.y * a.art.height), n, n))];
  },
  "materials.field": ([family, pixels, columns, seed, variance]) => [sha(paintMaterialField(sOf(family!) as MaterialFamily, uOf(pixels!), uOf(columns!), drawer(uOf(seed!)), dOf(variance!)))],
  "materials.parts": ([o]) => {
    const a = paintProceduralAtlas(optionsOf(o!)), cells = a.columns * a.columns, out: string[] = [];
    a.families.forEach((name, f) => {
      out.push(s(`${name}|family|${f}`));
      for (let c = 0; c < cells; c += 1) out.push(s(`${name}.cell[${c}]|cell|${f * cells + c}`));
    });
    return out;
  },
  "materials.steps": ([o]) => { const a = paintProceduralAtlas(optionsOf(o!)), n = a.families.length; return [u(n), s(Array.from({ length: n }, (_, i) => d((i + 1) / n)).join(",")), sha(a.rgba)]; },
  "materials.shared": ([o]) => [sha(paintProceduralAtlas(optionsOf(o!)).rgba), u(1)],
  "materials.raster": ([seed, width, height, colours, toWidth, toHeight]) => {
    const r = drawer(uOf(seed!)), w = uOf(width!), h = uOf(height!), rgba = new Uint8Array(w * h * 4);
    // Blobs of colour with a few clear holes, so median cut has boxes to split.
    for (let i = 0; i < w * h; i += 1) {
      const x = i % w, y = Math.floor(i / w), t = ((x >> 2) + (y >> 3)) % 5;
      rgba[i * 4] = Math.floor(t * 40 + r() * 30); rgba[i * 4 + 1] = Math.floor((4 - t) * 30 + r() * 40); rgba[i * 4 + 2] = Math.floor(r() * 90); rgba[i * 4 + 3] = r() < 0.1 ? 0 : 255;
    }
    const image = { width: w, height: h, rgba }, q = quantize(rgba, uOf(colours!)), tw = uOf(toWidth!), th = uOf(toHeight!);
    return [sha(q.palette), sha(q.indices), sha(sampleMode(q.indices, w, h, tw, th)), sha(paletteRaster(q.palette, q.indices, w, h).rgba as Uint8Array), sha(resampleArea(image, tw, th).rgba as Uint8Array), sha(resampleNearest(image, tw, th).rgba as Uint8Array)];
  },
  "materials.upsample": ([seed, samples, scale, side]) => {
    const r = drawer(uOf(seed!)), n = uOf(samples!), v = new Uint8Array(n * n);
    for (let i = 0; i < v.length; i += 1) v[i] = Math.floor(r() * 256);
    return [sha(upsample(v, n, uOf(scale!), uOf(side!)))];
  },
  // A hand-made exemplar: the C++ reads it back through its own bytes before recombining, so a match shows the round trip.
  "materials.exemplar": ([spec, size, seed, variance, unfinished]) => {
    const e = exemplarOf(spec!), bytes = encodeMaterialExemplar(e);
    const a = recombineMaterialAtlas({ exemplar: decodeMaterialExemplar(bytes), size: uOf(size!), seed: dOf(seed!), variance: dOf(variance!), unfinished: uOf(unfinished!) === 1 });
    return [sha(bytes), u(a.width), u(a.height), sha(a.rgba), sha(a.art.rgba as Uint8Array)];
  },
  "materials.exemplar.family": ([spec, seed, variance, f]) => {
    const a = recombineMaterialAtlas({ exemplar: exemplarOf(spec!), size: 64, seed: dOf(seed!), variance: dOf(variance!) });
    return [sha(blockIn(a, uOf(f!)))];
  },
  "materials.analyze": ([sheet]) => {
    const a = analyzeMaterialSheet(sheetOf(sheet!));
    return [s(a.kind), u(a.width), u(a.height), u(a.blocks.x), u(a.blocks.y), u(a.columns), u(a.evidence.transparent ? 1 : 0), a.evidence.knee === undefined ? s("-") : u(a.evidence.knee), d(a.evidence.cellTexels), s(a.rule), d(a.texelsPerArtPixel), u(a.colours), s(planText(a.plan)),
      ...a.blockAnalyses.map((b) => s([b.index, b.x, b.y, b.colour, b.looksLike.join(","), evidenceText(b.evidence), b.rules.join(",")].join("|")))];
  },
  "materials.distill": ([sheet, names]) => {
    const image = sheetOf(sheet!), a = analyzeMaterialSheet(image), r = distillMaterial(image, { names: sOf(names!).split(","), blocks: a.blocks, columns: a.columns, plan: a.plan });
    const again = (seed: number, variance: number): string => sha(recombineMaterialAtlas({ exemplar: decodeMaterialExemplar(encodeMaterialExemplar(r.exemplar)), seed, variance, size: 128 }).art.rgba as Uint8Array);
    return [sha(encodeMaterialExemplar(r.exemplar)), s(scoreText(r.fidelity)), s(scoreText(r.finished)), again(1, 0), again(7, 0.5), again(99, 1)];
  },
  "materials.gauntlet": ([o, seedA, seedB]) => {
    const spec = JSON.parse(sOf(o!)) as MaterialAtlasOptions, a = paintProceduralAtlas({ ...spec, seed: uOf(seedA!) }), b = paintProceduralAtlas({ ...spec, seed: uOf(seedB!) });
    const layout = { blocks: a.blocks, columns: a.columns, pixels: a.pixels, families: [...a.families] };
    return [s(scoreText(scoreMaterial(a.art, b.art, layout))), s(scoreText(scoreMaterial(a, b, layout)))];
  },
  "materials.rules": ([seed, count, transparent, knee, cellTexels]) => {
    const r = drawer(uOf(seed!)), blocks: BlockEvidence[] = [];
    for (let i = 0; i < uOf(count!); i += 1) {
      const gaps = r() < 0.5 ? 0 : Math.floor(r() * 9), staggeredGaps = r(), rowLightRange = r() * 0.5, hueSplit = r() * 24, rimContrast = r() * 0.5, lightStrength = r() * 0.12;
      blocks.push({ staggeredGaps, gaps, rowLightRange, hueSplit, rimContrast, lightStrength });
    }
    const sheet: SheetEvidence = { transparent: uOf(transparent!) === 1, knee: uOf(knee!) === 0 ? undefined : uOf(knee!), cellTexels: dOf(cellTexels!) };
    const { plan, fired } = planMaterial(sheet, blocks);
    return [s(fired.sheet), s(fired.blocks.map((b) => b.join(",")).join(";")), s(planText(plan))];
  },
};
