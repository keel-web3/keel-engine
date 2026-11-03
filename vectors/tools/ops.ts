// The TypeScript side of every public op: what native/keel/test/vectors/core_ops.cpp is held to.
// Tokens are typed text (format: ../README.md), so a case is compared as strings on every host.

import { createHash } from "node:crypto";
import { buildPalette, cmax, hueName, makePalette, DMATH, createRoll, deriveSeed, dcbrt, dhypot, normalizeSeed, oklch, rampColours, seedFromToken, stream } from "../../packages/core/src/index.ts";
import type { RoleLook } from "../../packages/core/src/index.ts";
import { canonicalJson } from "../../packages/replay/src/run.ts";

import { BAKE_ART_OPS } from "./bake-art-ops.ts";
import { BAKE_DRAW_OPS } from "./bake-draw-ops.ts";
import { BAKE_HYBRID_OPS } from "./bake-hybrid-ops.ts";
import { BAKE_MESH_OPS } from "./bake-mesh-ops.ts";
import { BAKE_SHADERS_OPS } from "./bake-shaders-ops.ts";
import { BAKE_INDEXED_OPS } from "./bake-indexed-ops.ts";
import { BAKE_PORTRAIT_OPS } from "./bake-portrait-ops.ts";
import { BAKE_STORE_OPS } from "./bake-store-ops.ts";
import { BAKE_STREAM_OPS } from "./bake-stream-ops.ts";
import { BAKE_VIEW_OPS } from "./bake-view-ops.ts";
import { CITY_OPS } from "./city-ops.ts";
import { ARCHITECTURE_OPS } from "./architecture-ops.ts";
import { ELEVATION_OPS } from "./elevation-ops.ts";
import { LIT_OPS } from "./lit-ops.ts";
import { LIT_GEO_OPS } from "./lit-geo-ops.ts";
import { LIT_SCENE_OPS } from "./lit-scene-ops.ts";
import { LIT_SHADER_OPS } from "./lit-shader-ops.ts";
import { LOOK_OPS } from "./look-ops.ts";
import { MATHS_OPS } from "./maths-ops.ts";
import { PHYSICS_OPS } from "./physics-ops.ts";
import { RETRO_OPS } from "./retro-ops.ts";
import { ROAD_OPS } from "./road-ops.ts";
import { TERRAIN_OPS } from "./terrain-ops.ts";
import { LOD_OPS } from "./lod-ops.ts";
import { SHAPES_OPS } from "./shapes-ops.ts";
import { MATERIALS_OPS } from "./materials-ops.ts";
import { TILES_OPS } from "./tiles-ops.ts";
import { FLORA_OPS } from "./flora-ops.ts";
import { BIOME_OPS } from "./biome-ops.ts";
import { INPUT_OPS } from "./input-ops.ts";
import { CAMERA_OPS } from "./camera-ops.ts";
import { WORLD_OPS } from "./world-ops.ts";
import { LEVEL_OPS_VECTORS } from "./level-ops.ts";
import { WORLDGEN_OPS } from "./worldgen-ops.ts";
import { GENERATE_OPS } from "./generate-ops.ts";
import { TREE_OPS } from "./tree-ops.ts";
import { TREE_GROWTH_OPS } from "./tree-growth-ops.ts";
import { TREE_RENDER_OPS } from "./tree-render-ops.ts";
import { SCREEN_OPS } from "./screen-ops.ts";
import { SPECIMEN_OPS } from "./specimen-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

export { d, dOf, s, sOf, u, uOf, type Op, type Tokens };

/** The sweeps' inputs: a 32-bit xorshift, each draw u turned into u / 2^32. */
function draws(seed: number, n: number): Float64Array {
  const out = new Float64Array(n);
  let x = seed >>> 0;
  for (let i = 0; i < n; i += 1) {
    x ^= x << 13; x >>>= 0;
    x ^= x >>> 17;
    x ^= x << 5; x >>>= 0;
    out[i] = x / 4294967296;
  }
  return out;
}

const SWEEP: Record<string, (a: number, b: number) => number> = {
  sin: (a) => Math.sin(a), tan: (a) => Math.tan(a), cos: (a) => Math.cos(a), exp: (a) => Math.exp(a), pow: (a, b) => Math.pow(a, b),
  pow22: (a) => Math.pow(a, 22), "pow0.75": (a) => Math.pow(a, 0.75), "pow-round": (a, b) => Math.pow(a, Math.round(b)), atan2: (a, b) => Math.atan2(a, b),
};

function jsSweep([fn, seed, count, lo, hi, lo2, hi2]: Tokens): Tokens {
  const f = SWEEP[sOf(fn!)]!, n = uOf(count!), a0 = dOf(lo!), a1 = dOf(hi!), b0 = dOf(lo2!), b1 = dOf(hi2!), two = b0 !== b1;
  const raw = draws(uOf(seed!), two ? n * 2 : n), out = new Float64Array(n);
  for (let i = 0; i < n; i += 1) {
    out[i] = f(a0 + raw[two ? i * 2 : i]! * (a1 - a0), two ? b0 + raw[i * 2 + 1]! * (b1 - b0) : 0);
  }
  return [s(createHash("sha256").update(Buffer.from(out.buffer)).digest("hex"))];
}

const unary = (f: (x: number) => number): Op => ([x]) => [d(f(dOf(x!)))];
const binary = (f: (x: number, y: number) => number): Op => ([x, y]) => [d(f(dOf(x!), dOf(y!)))];
const FLAT = { kind: "none" as const, freq: 1, angle: 0, width: 1, shift: 0, ink: null };

function streamValues(input: Tokens, draw: (st: ReturnType<typeof stream>) => number): Tokens {
  const st = stream(createRoll(sOf(input[0]!)), uOf(input[1]!));
  return Array.from({ length: uOf(input[2]!) }, () => d(draw(st)));
}

export const OPS: Record<string, Op> = {
  ...Object.fromEntries((["sin", "cos", "tan", "atan", "exp", "log", "log10", "log2", "asin", "acos"] as const).map((name) => [`dmath.${name}`, unary(DMATH[name])])),
  "dmath.cbrt": unary(dcbrt),
  "dmath.atan2": binary(DMATH.atan2),
  "dmath.pow": binary(DMATH.pow),
  "dmath.hypot": (input) => [d(dhypot(...(input.map(dOf) as [number, number])))],
  "js.sin": unary(Math.sin), "js.tan": unary(Math.tan), "js.cos": unary(Math.cos), "js.exp": unary(Math.exp),
  "js.pow": binary(Math.pow), "js.atan2": binary(Math.atan2),
  "js.sweep": jsSweep,
  "rng.normalize": ([v]) => [s(normalizeSeed(sOf(v!)))],
  "rng.token": ([t, c]) => [s(seedFromToken(uOf(t!), sOf(c!)))],
  "rng.at": ([seed, slot]) => [u(createRoll(sOf(seed!)).at(uOf(slot!)))],
  "rng.sub": ([seed, slot, n]) => {
    const sub = createRoll(sOf(seed!)).sub(uOf(slot!));
    return Array.from({ length: uOf(n!) }, () => u(sub.next()));
  },
  "palette.oklch": ([L, C, h]) => oklch(dOf(L!), dOf(C!), dOf(h!)).map(u),
  "palette.cmax": ([L, h]) => [d(cmax(dOf(L!), dOf(h!)))],
  "palette.hue-name": ([h]) => [s(hueName(dOf(h!)))],
  "palette.make": ([seed, slot, scheme, how, hue]) => {
    const st = stream(createRoll(sOf(seed!)), uOf(slot!)), name = sOf(scheme!);
    const h = makePalette(st, { ...(name ? { scheme: name } : {}), ...(sOf(how!) === "hue" ? { hue: dOf(hue!) } : {}) });
    const rampText = (r: { hues: number[]; chroma: number; lift: number; top: number; gamma: number; shift: number; coolTop?: boolean }): string => [...r.hues.map(d), ...[r.chroma, r.lift, r.top, r.gamma, r.shift].map(d), r.coolTop ? "1" : "0"].join(",");
    const p = buildPalette(h), r = h.ramps, slots = p.ramps;
    const slotText = (n: string, x: { base: number; len: number }): string => `${n}:${x.base}:${x.len};`;
    return [s(h.scheme), d(h.hue), u(h.hues), s(h.name), s(h.accentName), s(rampText(r.key)), s(rampText(r.accent)), s(r.outside ? rampText(r.outside) : ""), s(r.accent2 ? rampText(r.accent2) : ""), s(p.colours.map((c) => `${c.join(",")};`).join("")), s(slotText("key", slots.key) + slotText("accent", slots.accent) + (slots.outside ? slotText("outside", slots.outside) : "") + (slots.accent2 ? slotText("accent2", slots.accent2) : ""))];
  },
  "rng.stream": (input) => streamValues(input, (st) => st.f()),
  "rng.between": (input) => streamValues(input, (st) => st.between(dOf(input[3]!), dOf(input[4]!))),
  "rng.derive": ([seed, label]) => [s(deriveSeed(sOf(seed!), sOf(label!)))],
  "rng.derive_n": ([seed, label]) => [s(deriveSeed(sOf(seed!), uOf(label!)))],
  "colour.oklch": ([l, c, h]) => oklch(dOf(l!), dOf(c!), dOf(h!)).map(u),
  "colour.ramp": ([hue, chroma, light, span, finish, len]) => {
    const look = { hue: dOf(hue!), chroma: dOf(chroma!), light: dOf(light!), span: dOf(span!), finish: sOf(finish!) as RoleLook["finish"], pattern: FLAT };
    return rampColours(look as RoleLook, uOf(len!)).flat().map(u);
  },
  sha256: ([text]) => [s(createHash("sha256").update(sOf(text!), "utf8").digest("hex"))],
  "json.canonical": ([text]) => [s(canonicalJson(JSON.parse(sOf(text!))))],
  ...SPECIMEN_OPS,
  ...LOOK_OPS,
  ...ELEVATION_OPS,
  ...MATHS_OPS,
  ...SCREEN_OPS,
  ...RETRO_OPS,
  ...PHYSICS_OPS,
  ...ROAD_OPS,
  ...TERRAIN_OPS,
  ...BAKE_STORE_OPS,
  ...BAKE_VIEW_OPS,
  ...BAKE_INDEXED_OPS,
  ...BAKE_STREAM_OPS,
  ...BAKE_PORTRAIT_OPS,
  ...BAKE_ART_OPS,
  ...BAKE_MESH_OPS,
  ...BAKE_DRAW_OPS,
  ...BAKE_SHADERS_OPS,
  ...BAKE_HYBRID_OPS,
  ...CITY_OPS,
  ...ARCHITECTURE_OPS,
  ...TREE_OPS,
  ...TREE_GROWTH_OPS,
  ...TREE_RENDER_OPS,
  ...LIT_OPS,
  ...LIT_GEO_OPS,
  ...LIT_SCENE_OPS,
  ...LIT_SHADER_OPS,
  ...MATERIALS_OPS,
  ...LOD_OPS,
  ...SHAPES_OPS,
  ...TILES_OPS,
  ...FLORA_OPS,
  ...BIOME_OPS,
  ...INPUT_OPS,
  ...CAMERA_OPS,
  ...WORLD_OPS,
  ...LEVEL_OPS_VECTORS,
  ...WORLDGEN_OPS,
  ...GENERATE_OPS,
};

/** Ops the JavaScript host computes differently off Apple silicon, on purpose: see ../README.md. */
export const ARM64_ONLY = /^(palette\.|bake\.host\.|js\.|maths\.host\.|specimen\.compile-matter|particles\.|sprite\.|screen\.|tree\.|tree-growth\.|tree-render\.|lit\.math\.|lit\.geometry\.|lit\.core\.|lit\.scene\.|lit\.texture\.|lit\.material\.|lit\.shader\.|terrain\.(?:shader|ground|baker|gpu)|materials\.|tiles\.|flora\.|biome\.|camera\.|world\.|level\.|worldgen\.)/;
