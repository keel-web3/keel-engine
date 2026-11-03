// Writes vectors/suites/*.vec and vectors/manifest.json from the TypeScript engine, or with --check says whether they're current.
//
//   node vectors/tools/generate.ts           on Apple silicon: the js.* suite pins that host's Math, see ../README.md
//   node vectors/tools/generate.ts --check
//   node vectors/tools/generate.ts --follow  also moves the pin to the keel-modules found, see keel-modules.ts
//
// Inputs are fixed here; every output comes from ops.ts, so a suite can't record anything the engine doesn't compute. Numbers are
// IEEE bit patterns, never decimal text.

import "./pin-math.ts";
import { drawnRecord } from "./bake-hybrid-ops.ts";
import { BAKE_SHADERS } from "./bake-shaders-ops.ts";
import { CITY_CATALOGUE } from "../../packs/buildings/src/city/index.ts";
import { CITY_STREETS } from "../../packs/buildings/src/city/street.ts";
import { LIT_SHADER_NAMES } from "./lit-shader-ops.ts";
import { lodCases } from "./lod-ops.ts";
import { shapesCases } from "./shapes-ops.ts";
import { cameraCases } from "./camera-ops.ts";
import { worldRuntimeCases, worldSettingCases } from "./world-ops.ts";
import { levelCases } from "./level-ops.ts";
import { worldgenCases } from "./worldgen-ops.ts";
import { drawer } from "./maths-ops.ts";
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { COURSE, SKIM, YARD, slab } from "../../packages/physics/test/fixtures.ts";
import { compatInputs } from "./retro-ops.ts";
import { SOURCE_STATE, writePin } from "./keel-modules.ts";
import { ARM64_ONLY, OPS, d, dOf, s, u, type Tokens } from "./ops.ts";
import { TREE_GROWTH_CASES } from "./tree-growth-cases.ts";
import { TREE_RENDER_CASES } from "./tree-render-cases.ts";
import { TERRAIN_SUITES } from "./terrain-ops.ts";
import { ENVELOPE_FILES, KEY_CASES, glbFixture } from "./generate-ops.ts";
import { canonical } from "../../packages/keel/src/envelope.ts";

import { R180 } from "../../packages/lit/src/constants.ts";
import { PLANT_KINDS } from "../../packages/flora/src/plants.ts";
import { BIOME_IDS, BIOMES, PLANTER_SOILS } from "../../packages/biome/src/index.ts";

const HERE = dirname(fileURLToPath(import.meta.url));
const ROOT = join(HERE, "..");
const line = (op: string, input: Tokens): string => `${op} ${input.join(" ")} = ${OPS[op]!(input).join(" ")}`;

/** dmath-table.txt: fdlibm's own outputs, compiled without contraction. It is the reference, so its expected values are kept. */
function dmathTable(): string[] {
  const text = readFileSync(join(ROOT, "..", "packages", "core", "test", "dmath-table.txt"), "utf8");
  const out: string[] = [];
  for (const row of text.split("\n")) {
    if (!row || row.startsWith("#")) continue;
    const [fn, ins, want] = row.split(/\s+/) as [string, string, string];
    const args = ins.split(",").map((h) => d(Buffer.from(h, "hex").readDoubleBE()));
    let expected = d(Buffer.from(want, "hex").readDoubleBE());
    // C says 1 for these; ECMAScript, which the engine follows, says NaN. dmath.test.ts applies the same rule.
    if (fn === "pow" && Math.abs(dOf(args[0]!)) === 1 && !Number.isFinite(dOf(args[1]!))) expected = "d:nan";
    out.push(`dmath.${fn} ${args.join(" ")} = ${expected}`);
  }
  return out;
}

function dmathBuilt(): string[] {
  let state = 0x3c6ef372;
  const u32 = (): number => { state ^= state << 13; state >>>= 0; state ^= state >>> 17; state ^= state << 5; state >>>= 0; return state; };
  const unit = (): number => (u32() * 2 ** 21 + (u32() >>> 11)) / 2 ** 53;
  const logU = (lo: number, hi: number): number => (unit() < 0.5 ? -1 : 1) * 2 ** (lo + (hi - lo) * unit());
  const out: string[] = [];
  const put = (fn: string, ...args: number[]): void => { out.push(line(`dmath.${fn}`, args.map(d))); };
  const many = (fn: string, n: number, gen: () => number): void => { for (let i = 0; i < n; i += 1) put(fn, gen()); };
  const special = [0, -0, 1, -1, 0.5, -0.5, 2, 3, 10, Math.PI, -Math.PI, 1e-300, 5e-324, 2.2250738585072014e-308, 1e300, Number.MAX_VALUE, Infinity, -Infinity, Number.NaN];
  for (const fn of ["asin", "acos", "log2", "cbrt"]) for (const x of special) put(fn, x);
  many("asin", 450, () => unit() * 2 - 1);
  many("acos", 450, () => unit() * 2 - 1);
  many("asin", 50, () => logU(-60, 0));
  many("acos", 50, () => logU(-60, 0));
  many("log2", 300, () => Math.abs(logU(-1074, 1023)));
  many("log2", 100, () => 0.5 + unit());
  for (let k = -1074; k <= 1023; k += 1) put("log2", 2 ** k);
  many("cbrt", 400, () => logU(-1074, 1023));
  many("cbrt", 100, () => (unit() - 0.5) * 2000);
  put("hypot", Infinity, Number.NaN);
  put("hypot", 1, Number.NaN);
  put("hypot", -0, -0);
  for (let i = 0; i < 400; i += 1) put("hypot", (unit() - 0.5) * 20, (unit() - 0.5) * 20, (unit() - 0.5) * 20);
  for (let i = 0; i < 200; i += 1) put("hypot", logU(-300, 300), logU(-300, 300));
  for (let i = 0; i < 200; i += 1) put("hypot", logU(-300, 300), logU(-300, 300), logU(-300, 300));
  for (const fn of ["sin", "cos", "tan"]) { many(fn, 500, () => (unit() - 0.5) * 4 * Math.PI); many(fn, 100, () => logU(-30, 40)); }
  many("atan", 300, () => logU(-30, 30));
  for (let i = 0; i < 500; i += 1) put("atan2", (unit() - 0.5) * 20, (unit() - 0.5) * 20);
  many("exp", 300, () => (unit() - 0.5) * 60);
  many("log", 300, () => Math.abs(logU(-200, 200)));
  many("log10", 300, () => Math.abs(logU(-200, 200)));
  for (let i = 0; i < 300; i += 1) put("pow", unit() * 4, (unit() - 0.5) * 12);
  for (let i = 0; i < 100; i += 1) put("pow", (unit() - 0.5) * 4, 3);
  for (let i = 0; i < 100; i += 1) put("pow", unit(), 1 / 2.4);
  return out;
}

const SWEEPS: Array<[string, number, [number, number], [number, number]?]> = [
  ["sin", 0x9e3779b9, [-64, 64]], ["sin", 0x85ebca6b, [-1e6, 1e6]], ["sin", 0x2545f491, [-1e300, 1e300]],
  ["cos", 0xc2b2ae35, [-64, 64]], ["cos", 0x68e31da4, [-1e9, 1e9]], ["cos", 0x27d4eb2f, [-0.01, 0.01]],
  ["exp", 0x165667b1, [-40, 4]], ["exp", 0x7feb352d, [-760, 720]],
  ["pow", 0xd3a2646c, [0, 1.5], [-3, 30]], ["pow22", 0xfd7046c5, [0, 1]], ["pow0.75", 0xb55a4f09, [0, 1]],
  ["atan2", 0x6a09e667, [-2, 2], [-2, 2]], ["atan2", 0xbb67ae85, [-1e3, 1e3], [-1e-3, 1e-3]],
  ["pow-round", 0x3c6ef372, [-4, 4], [-400, 400]],
];

function jsMath(): string[] {
  if (process.platform !== "darwin" || process.arch !== "arm64") throw new Error("the js-math suite pins Node on Apple silicon: generate it there");
  const out: string[] = SWEEPS.map(([fn, seed, range, range2]) => line("js.sweep", [s(fn), u(seed), u(200_000), d(range[0]), d(range[1]), d(range2?.[0] ?? 0), d(range2?.[1] ?? 0)]));
  for (const x of [0, -0, Infinity, -Infinity, Number.NaN, 1e-310, -1e-310, 1e-30, Math.PI / 4, Math.PI / 2, -Math.PI / 2, Math.PI, (3 * Math.PI) / 4, (2 ** 19 * Math.PI) / 2, 1e22, -1e22, 1.7976931348623157e308]) {
    out.push(line("js.sin", [d(x)]), line("js.cos", [d(x)]));
  }
  for (const x of [0, -0, 1, -1, Infinity, -Infinity, Number.NaN, 709.78, 709.79, -745.1, -745.2, 1e-300, 0.5 * Math.LN2, 1.5 * Math.LN2]) out.push(line("js.exp", [d(x)]));
  for (const [x, y] of [[1, Number.NaN], [-1, Infinity], [1, -Infinity], [Number.NaN, 0], [0, -1], [-0, -1], [-0, -2], [-8, 1 / 3], [-2, 3], [-2, 4], [2, -1074], [2, -1075], [2, 1023], [0.5, 0.5], [4, 0.5], [-4, 0.5], [Infinity, -0.5], [-Infinity, 3], [-Infinity, -3], [1.0000001, 1e10], [0.9999999, 1e10], [3, 2], [-3, 2], [1e-310, 2], [1e-310, 0.75]] as const) {
    out.push(line("js.pow", [d(x), d(y)]));
  }
  for (const [y, x] of [[0, 0], [-0, 0], [0, -0], [-0, -0], [1, 0], [-1, -0], [Infinity, Infinity], [Infinity, -Infinity], [-Infinity, Infinity], [-Infinity, -Infinity], [1, Infinity], [1, -Infinity], [-1, -Infinity], [Infinity, 1], [Number.NaN, 1], [1, Number.NaN], [1e300, 1e-300], [-1e-300, -1e300], [1e-300, -1e300], [3, 1]] as const) {
    out.push(line("js.atan2", [d(y), d(x)]));
  }
  return out;
}

function palettes(): string[] {
  const out: string[] = [];
  const r = drawer(0x7a11);
  for (let i = 0; i < 300; i += 1) { const a = r() * 1.1, b = r() * 0.4, c = (r() - 0.5) * 800; out.push(line("palette.oklch", [d(a), d(b), d(c)]), line("palette.cmax", [d(a), d(c)]), line("palette.hue-name", [d(c)])); }
  for (let i = 0; i < 400; i += 1) out.push(line("palette.make", [s((0x5eed00 + i).toString(16)), u(i % 7), s(""), s(""), d(0)]));
  for (const name of ["Monochrome", "Nocturne", "Duotone", "Split", "Triad", "Two Worlds", "Neon Noir", "Spectrum", "Prism", "Nothing"]) {
    for (let i = 0; i < 20; i += 1) out.push(line("palette.make", [s((0xf0ce00 + i).toString(16)), u(1), s(name), s("hue"), d(i * 18.5)]));
  }
  return out;
}

function rng(): string[] {
  const out: string[] = [];
  const raw = ["0x2a", "2A", "0x5eed", "deadbeef", `0x${"f".repeat(64)}`, "0"];
  const tokens: Array<[number, string]> = [[0, "keel:abc"], [3, "keel:3ae9ef9d"], [12345, "nocturnes-v0"], [0, ""]];
  const seeds: string[] = [];
  const answer = (op: string, input: Tokens): string => { const row = line(op, input); seeds.push(row.split(" = ")[1]!); return row; };
  for (const r of raw) out.push(answer("rng.normalize", [s(r)]));
  for (const [t, c] of tokens) out.push(answer("rng.token", [u(t), s(c)]));
  for (const seed of seeds) {
    for (let slot = 0; slot < 40; slot += 1) out.push(line("rng.at", [seed, u(slot)]));
    for (const slot of [100, 1000, 65535, 70000]) out.push(line("rng.at", [seed, u(slot)]));
    out.push(line("rng.sub", [seed, u(5), u(12)]), line("rng.stream", [seed, u(0), u(12)]));
    out.push(line("rng.between", [seed, u(31), u(6), d(0.92), d(1.08)]));
    out.push(line("rng.derive", [seed, s("vectors")]), line("rng.derive_n", [seed, u(7)]));
  }
  return out;
}

function colour(): string[] {
  const out: string[] = [];
  for (let L = 0; L <= 1.0001; L += 0.0625) {
    for (const C of [0, 0.012, 0.045, 0.1, 0.15, 0.25, 0.4]) {
      for (let h = -30; h < 400; h += 23) out.push(line("colour.oklch", [d(L), d(C), d(h)]));
    }
  }
  for (const finish of ["matte", "cloth", "leather", "metal", "glow"]) {
    for (const hue of [0, 37.5, 85, 120, 195, 250, 285, 300, 359]) {
      for (const [chroma, light, span] of [[0.012, 0.82, 0.4], [0.1, 0.6, 0.4], [0.15, 0.47, 0.5], [0.2, 0.3, 0.12], [0.06, 0.92, 0.6]] as const) {
        for (const len of [1, 3, 5, 8]) out.push(line("colour.ramp", [d(hue), d(chroma), d(light), d(span), s(finish), u(len)]));
      }
    }
  }
  return out;
}

function codec(): string[] {
  const texts = ["", "abc", "a".repeat(55), "a".repeat(56), "a".repeat(64), "a".repeat(1000), "héllo wörld", "ключ", "\u{1f30a} keel"];
  const documents = [
    "null", "true", "0", "-0", "1.5", "1e21", "1e-7", "123456789012345680000", "0.1", "[]", "{}", "\"\"", "\"a\\\"b\\\\c\\n\\u0001\"", "\"héllo\"",
    "{\"b\":1,\"a\":[1,2,{\"z\":null,\"y\":true}],\"c\":\"text\"}", "{\"aa\":1,\"a\":2,\"B\":3,\"é\":4}", "[[[[1.25]]]]", "{\"n\":-1.7976931348623157e308,\"m\":5e-324}",
  ];
  return [...texts.map((t) => line("sha256", [s(t)])), ...documents.map((t) => line("json.canonical", [s(t)]))];
}

/** Public programs: bake's own test fixtures, plus one of every finish, emitter and matter flow, so no suite carries game data. */
function programs(): Array<{ name: string; program: Record<string, unknown> }> {
  const golden = JSON.parse(readFileSync(join(ROOT, "..", "packages", "bake", "test", "specimen-detail.golden.json"), "utf8")) as { programs: Array<{ concept: string; program: Record<string, unknown> }> };
  const out = golden.programs.map((p) => ({ name: p.concept, program: p.program }));
  const key = (at: number, z: number) => ({ at, rot: [0, 0, z], off: [0, 0, 0] });
  const base = (i: number, extra: Record<string, unknown>) => ({
    version: 2, hue: (i * 47) % 360, variation: 0.04, materials: [{ finish: "matte", screen: "auto", pattern: "none" }],
    joints: [{ name: "arm", parent: "root", pivot: [0, 0.4, 0] }],
    parts: [{ kind: "box", c: [0, 0.2, 0], h: [0.2, 0.2, 0.2], yaw: 0.3, lo: 0.1, tone: 1, material: 0, joint: "root" }, { kind: "capsule", a: [0, 0.4, 0], b: [0.3, 0.5, 0], r: 0.05, tone: 0, material: 0, joint: "arm" }, { kind: "wedge", c: [0.3, 0.5, 0], h: [0.05, 0.08, 0.06], yaw: -0.4, lo: 0.2, tone: 2, material: 0, joint: "arm" }],
    motion: { action: "Sweep", period: 1.6, tracks: [i % 2 ? { joint: "arm", keys: [key(0, 0), key(0.5, Math.PI), key(1, Math.PI * 2)], easing: "linear" } : { joint: "arm", keys: [key(0, 0), key(0.5, 0.4), key(1, 0)], easing: "smooth" }] }, emitters: [], dynamics: [], ...extra,
  });
  ["matte", "wood", "leaf", "water", "glass", "metal", "glow", "vapor"].forEach((finish, i) => out.push({ name: `finish-${finish}`, program: base(i, { materials: [{ finish, screen: "bayer4", pattern: "grain" }] }) }));
  ["ember", "smoke", "rain", "splash", "spark", "dust", "bubble"].forEach((kind, i) => out.push({ name: `emitter-${kind}`, program: base(i, { emitters: [{ kind, joint: "arm", at: [0.2, 0.5, 0], velocity: [0, 0.2, 0], count: 2, spread: 0.1 }] }) }));
  ["fall", "pour", "jet", "viscous", "molten", "wave"].forEach((flow, i) => out.push({ name: `liquid-${flow}`, program: base(i, { dynamics: [{ kind: "liquid", joint: "root", at: [0, 0.2, 0], size: 0.5, material: 0, flow }] }) }));
  for (const kind of ["combustion", "vapor"]) out.push({ name: `matter-${kind}`, program: base(3, { dynamics: [{ kind, joint: "arm", at: [0.2, 0.4, 0], size: 0.4, material: 0 }] }) });
  return out;
}
const moving = (p: Record<string, unknown>): boolean => ((p.emitters as unknown[] | undefined)?.length ?? 0) + ((p.dynamics as unknown[] | undefined)?.length ?? 0) > 0;
const SEEDS = ["0x5eed", "9"];

function specimen(): string[] {
  const out = [line("specimen.schema", [])];
  for (const { program } of programs()) {
    const text = s(JSON.stringify(program));
    out.push(line("specimen.pack", [text]), line("specimen.read", [text]));
    if (moving(program)) continue;
    for (const seed of SEEDS) for (const detail of [0, 1, 2]) out.push(line("specimen.compile", [text, s(seed), u(detail)]));
    for (const index of [0, 1]) for (const frame of [0, 5, 11]) out.push(line("specimen.part", [text, s("0x5eed"), u(2), u(index), u(frame)]));
  }
  for (const { program } of programs()) {
    const text = s(JSON.stringify(program));
    for (const level of [0, 1, 2]) out.push(line("specimen.manifest", [text, u(level)]));
    if (!moving(program)) out.push(line("specimen.saved", [text, s("0x5eed"), u(2)]));
  }
  out.push(line("specimen.shared", [s(JSON.stringify(programs().find((p) => p.name === "finish-metal")!.program)), s("0x5eed")]));
  const good = programs().find((p) => p.name === "finish-matte")!.program;
  const bad: Array<Record<string, unknown>> = [{ ...good, hue: 400 }, { ...good, version: 3 }, { ...good, parts: [] }, { ...good, joints: [{ name: "Bad", parent: "root", pivot: [0, 0, 0] }] }, { ...good, materials: [] }, { ...good, motion: { action: "x", period: 1, tracks: [] } }];
  for (const b of bad) out.push(line("specimen.read", [s(JSON.stringify(b))]));
  return out;
}

function specimenMatter(): string[] {
  const out: string[] = [];
  for (const { program } of programs()) {
    if (!moving(program)) continue;
    for (const seed of SEEDS) out.push(line("specimen.compile-matter", [s(JSON.stringify(program)), s(seed), u(2)]));
    out.push(line("specimen.compile-matter.saved", [s(JSON.stringify(program)), s("9"), u(1)]));
  }
  for (const [drag, curl, gravity] of [[0, 0, 9.8], [0.8, 0, 0], [0.5, 1.7, 0], [0, 2.2, 1], [1.5, -0.6, 3]] as const) {
    for (const tau of [0, 0.37, 2.5]) out.push(line("particles.motion", [s("[0.1,0.2,0.3]"), s("[1,2,-0.5]"), s("[0.2,-1,0.1]"), d(drag), d(curl), d(gravity), d(tau), d(2)]));
  }
  return out;
}

function mesh(): string[] {
  const worlds = [
    { boxes: [{ c: [0.1, 0.2, -0.3], h: [0.4, 0.25, 0.3], yaw: 0.7, mat: 2 }, { c: [-0.5, 0, 0.2], h: [0.2, 0.3, 0.45], yaw: -1.3, lo: 0.25, mat: 1, kind: "wedge" }],
      wedges: [{ c: [0, 0.5, 0], h: [0.3, 0.2, 0.4], yaw: 0, lo: 0, mat: 3 }, { c: [0.3, -0.2, 0.1], h: [0.25, 0.15, 0.2], yaw: 2.5, lo: 0.99, mat: 4 }, { c: [0.6, 0.1, -0.4], h: [0.3, 0.3, 0.25], yaw: 0.4, lo: 0.3, top: [-0.4, 0.6], mat: 5 }, { c: [-0.2, 0.3, 0.6], h: [0.35, 0.2, 0.3], yaw: -0.2, lo: 0.5, skin: 0.05, top: [0.8, -0.9], mat: 6 }],
      capsules: [{ a: [0, 0, 0], b: [0, 0.8, 0.1], r: 0.12, mat: 7 }, { a: [0.2, 0.1, 0.3], b: [0.2, 0.1, 0.3], r: 0.2, mat: 8 }, { a: [-0.4, 0.2, 0.1], b: [0.5, -0.3, 0.6], r: 0.05, mat: 9 }] },
    { capsules: [{ a: [0, 0, 0], b: [1, 0, 0], r: 0.4 }, { a: [0, 0.5, 0], b: [0.02, 0.5, 0.01], r: 0.01 }, { a: [0.3, 0.3, 0.3], b: [0.3, 1.3, 0.3], r: 0.003 }] },
    { boxes: [{ c: [0, 0, 0], h: [1, 0.5, 0.25] }], wedges: [{ c: [0, 1, 0], h: [0.5, 0.5, 0.5], yaw: Math.PI / 3, lo: 0.1, skin: 0.3 }] },
  ];
  const options = [{}, { around: 7, rings: 2, chordError: 0.01 }, { around: 16, rings: 4, bounds: [-2, -1, -1.5, 2, 1.5, 1] }];
  const out: string[] = [];
  for (const w of worlds) for (const o of options) out.push(line("mesh.look", [s(JSON.stringify(w)), s(JSON.stringify(o))]));
  out.push(line("mesh.merge", [s(JSON.stringify(worlds))]));
  for (const o of options) out.push(line("mesh.bounds", [s(JSON.stringify(worlds)), s(JSON.stringify(o))]));
  return out;
}

const LOOK_NONE = { kind: "none", freq: 1, angle: 0, width: 4, shift: 0, ink: null };
const role = (hue: number, chroma: number, light: number, span: number, finish: string, pattern: Record<string, unknown> = {}) => ({ hue, chroma, light, span, finish, pattern: { ...LOOK_NONE, ...pattern } });

function looks(): string[] {
  const details = ["none", "brick", "panel", "corrugated", "siding", "stucco", "glass", "stone", "barrier"];
  const screens = ["style", "none", "bayer2", "bayer4", "bayer8", "chunky", "lines", "diagonal", "hatch", "ign", "checker", "weave", "halftone", "coarseDot"];
  const kinds = ["stripes", "bands", "spots", "checks", "camo", "gradient", "trim", "windows"];
  const finishes = ["matte", "cloth", "leather", "metal", "glow"];
  const decal = (w: number, h: number, k: number) => ({ width: w, height: h, texels: Array.from({ length: w * h }, (_, i) => [(i * k) % 5, 128 + ((i * 3) % 32), (i * 7) % 256, 255]).flat() });
  const towers = details.map((material, k) => ({ look: role(25 + k * 40, 0.06, 0.5, 0.45, "matte", { kind: "windows", freq: 4 + (k % 5), angle: k % 6, width: 7 + (k % 6) }), ink: role(55, 0.12, 0.78, 0.3, "glow"), detail: { material, ...(k % 2 ? { grime: 0.3 + 0.1 * k } : {}), ...(k % 3 ? { foot: 0.2 * k } : {}), edge: k % 2 === 0, scale: [1, 2, 0.5, 4][k % 4] } }));
  const swatches = Array.from({ length: 32 }, (_, n) => {
    const base = { look: role((n * 47) % 360, 0.12, 0.55, 0.5, finishes[n % 5]!), ink: null };
    if (n < 14) return { ...base, screen: screens[n], ...(n % 3 ? { dither: 0.25 * (n % 9) } : {}) };
    if (n < 22) return { ...base, look: role(n * 11, 0.1, 0.5, 0.4, "matte", { kind: kinds[n - 14], freq: 2 + (n % 4), angle: n % 8, width: 2 + (n % 5), shift: n % 2 ? -2 : 2 }), ink: n % 2 ? role(200, 0.1, 0.4, 0.3, "matte") : null };
    if (n < 25) return { ...base, sheen: ["side", "top", "glass"][n - 22], mirror: 0.1 * n - 2 };
    if (n === 25) return { ...base, space: "body" };
    if (n < 29) return { ...base, decal: { decal: decal(5 + n, 3 + (n % 4), n), rect: [0.1, 0.2, 0.9 - 0.1 * (n % 2), 1.2], flipU: n % 2 === 0, flipV: n === 27, inks: [role(10, 0.18, 0.5, 0.4, "matte"), role(200, 0.15, 0.6, 0.4, "matte")] } };
    if (n === 29) return null;
    return { ...base, screen: screens[n % 14], mirror: 3 };
  });
  const calls = [{ add: towers }, { add: swatches }, { ramp: role(240, 0.012, 0.93, 0.3, "matte") }, { add: towers }, { add: swatches.slice(0, 7) }, { add: [] }, { ramp: role(-0, 0.104, 0.6, 0.5, "metal") }];
  const out = [5, 6].map((n) => line("look.table", [u(n), s(JSON.stringify(calls))]));
  for (const texture of ["palette", "looks", "paints", "places", "decals"]) out.push(line("look.texture", [u(6), s(JSON.stringify(calls)), s(texture)]));
  const named = { order: ["primary", "accent", "dark", "glow"], roles: { primary: role(210, 0.12, 0.5, 0.4, "matte", { kind: "stripes", freq: 2, angle: 1, width: 2, shift: 0, ink: "accent" }), accent: role(30, 0.15, 0.6, 0.4, "metal"), dark: role(280, 0.05, 0.25, 0.3, "leather"), glow: role(60, 0.2, 0.8, 0.3, "glow") } };
  out.push(line("look.roles", [s(JSON.stringify(named))]));
  return out;
}

function sprites(): string[] {
  const out = ["bayer2", "bayer4", "bayer8", "chunky", "halftone", "coarseDot", "lines", "diagonal", "hatch", "stipple", "ign", "checker", "weave"].map((id) => line("screen.tile", [s(id)]));
  for (const { program } of programs()) {
    const text = s(JSON.stringify(program));
    for (const size of [32, 64]) out.push(line("sprite.framing", [text, s("0x5eed"), u(size)]));
    out.push(line("sprite.audit", [text, s("0x5eed")]));
    for (const [size, phase, view, views, look] of [[32, 0, 0, 16, "full"], [32, 7, 5, 16, "full"], [64, 5, 3, 16, "full"], [32, 2, 4, 16, "noshadows"], [32, 2, 4, 16, "nocast"], [32, 6, 3, 8, "full"]] as const) {
      out.push(line("sprite.draw", [text, s("0x5eed"), u(size), u(phase), u(view), u(views), s(look)]));
    }
  }
  return out;
}

function elevation(): string[] {
  const probes = Array.from({ length: 40 }, (_, i) => [-130 + i * 7.3, -90 + ((i * 37) % 200)]);
  const rays = Array.from({ length: 24 }, (_, i) => { const a = i * 0.5, l = Math.sqrt(1 + 0.09); return [Math.cos(a) * 40, 60, Math.sin(a) * 40, -Math.cos(a) / l * 0.8, -0.6, -Math.sin(a) / l * 0.6, 400, i % 3]; });
  const boxes = [[0, 0, 20, 10, 1, 0], [30, -20, 15, 40, 0.8, 0.6], [-200, 300, 5, 5, 0, 1]];
  const road = { xs: [-120, -40, 10, 90, 130], zs: [-80, -30, 20, 25, 100] };
  const cases: Array<Record<string, unknown>> = [
    { grid: [-150, -120, 4, 80, 64, 0], hills: { seed: "keel-hills", amplitude: 18, scale: 180, octaves: 4, slice: 8192 } },
    { grid: [-150, -120, 4, 80, 64, 0], hills: { seed: "keel-hills", amplitude: 18, scale: 180, octaves: 4, slice: 37 } },
    { grid: [-150, -120, 4, 80, 64, 2.5], hills: { seed: 77, amplitude: 40, slice: 1000 } },
    { grid: [-150, -120, 4, 80, 64, 0], hills: { seed: "ключ", amplitude: 9, scale: 90, octaves: 6, slice: 500 } },
    { grid: [-150, -120, 4, 80, 64, 0], hills: { seed: "\u{1f30a}", amplitude: 9, slice: 500 } },
    { grid: [-150, -120, 4, 80, 64, 0], hills: { seed: "shaped", amplitude: 22, scale: 200, slice: 8192 }, lock: true, shapes: [
      { kind: "disc", x: 10, z: 20, r: 14, blend: 12 },
      { kind: "corridor", ...road, half: 6, blend: 10, maxGrade: 0.08, ends: [null, null] },
      { kind: "rect", x: -60, z: 50, width: 30, depth: 18, yaw: 0.6, blend: 8 },
      { kind: "corridor", xs: [10, 30, 40], zs: [20, -40, -100], half: 4, blend: 8, maxGrade: 0.12, smoothing: 20, ends: [3, null], endFlat: [14, 0] },
      { kind: "disc", x: 40, z: -100, r: 9, height: 12, blend: 5 },
      { kind: "corridor", xs: [40, -20, -100], zs: [-100, -90, -60], half: 3, blend: 6, maxGrade: 0.02, ends: [12, 40], endFlat: [9, 5] },
    ] },
    { grid: [-150, -120, 4, 80, 64, 0], hills: { seed: "nolock", amplitude: 12, slice: 8192 }, shapes: [{ kind: "corridor", ...road, half: 2, blend: 0, maxGrade: 0.05, ends: [null, null] }, { kind: "rect", x: 0, z: 0, width: 10, depth: 40, yaw: -2.2, height: -5, blend: 0 }] },
  ];
  return cases.flatMap((c) => ["elevation.build", "elevation.saved"].map((op) => line(op, [s(JSON.stringify({ ...c, probes, rays, boxes }))])));
}

function maths(): string[] {
  const out: string[] = [];
  for (const kind of ["hash2", "hash3", "vnoise2", "wrap", "fbm2", "loop"]) for (const seed of [1, 7]) out.push(line("maths.noise", [s(kind), u(seed), u(20_000)]));
  for (const kind of ["sphere", "box", "torus", "cylinder", "capsule", "capsuleBall", "hex", "smin", "polygon", "lathe", "planes"]) for (const seed of [2, 11]) out.push(line("maths.sdf", [s(kind), u(seed), u(20_000)]));
  for (const text of ["", "a", "keel", "héllo wörld", "ключ", "\u{1f338} blossom", "x".repeat(300)]) out.push(line("maths.fnv", [s(text)]), line("maths.tag", [s(text), s("hull")]));
  for (const seed of [0, 1, 0x5eed, 4294967295]) out.push(line("maths.mulberry", [u(seed), u(1000)]));
  for (const [width, height, colours, frames, seed, loop, once] of [[16, 16, 4, 1, 1, 0, false], [64, 48, 32, 12, 2, 0, false], [64, 48, 20, 12, 3, 3, true], [128, 128, 32, 8, 4, 0, false], [200, 150, 33, 6, 5, 0, false], [96, 96, 255, 5, 6, 1, false], [64, 32, 2, 30, 7, 0, false]] as const) {
    out.push(line("gif.encode", [s(JSON.stringify({ width, height, colours, frames, seed, loop, once }))]));
  }
  let word = 11;
  const colours = Array.from({ length: 300 }, () => [0, 0, 0].map(() => { word = (Math.imul(word, 1103515245) + 12345) & 0x7fffffff; return (word >> 8) & 255; }));
  const text = s(JSON.stringify(colours)), few = s(JSON.stringify(colours.slice(0, 12)));
  for (const id of ["native", "8-bit", "16-bit", "32-bit", "64-bit", "game-boy", "game-boy-color", "chromatic"]) out.push(line("target.profile", [s(id)]), line("target.adapt", [text, s(id)]), line("target.adapt", [few, s(id)]));
  out.push(line("target.555", [text]));
  for (const limit of [1, 2, 4, 16, 64, 299, 300, 400]) out.push(line("target.reduce", [text, u(limit)]));
  return out;
}

const COLOURS = [null, [0, 0, 0], [12, 20, 40], [60, 80, 120], [120, 140, 170], [200, 210, 220], [255, 255, 255], [40, 10, 10], [120, 30, 20], [220, 90, 40], [250, 200, 120], [10, 40, 20], [30, 110, 60], [180, 240, 160], [255, 120, 200], [90, 0, 140]];
const RAMPS = { key: [1, 5], accent: [6, 4], outside: [11, 3], accent2: [13, 3] };
const ROLES = [
  { band: "near", family: "wood" }, { band: "near", family: "wood", side: "shade" }, { band: "near", family: "metal", side: "edge" }, { band: "near", family: "organic" }, { band: "near", family: "organic", side: "shade" },
  { band: "mid", family: "stone" }, { band: "mid", family: "cloth", side: "shade" }, { band: "mid", family: "glow" }, { band: "far", family: "sky" }, { band: "far", family: "fog" }, { band: "far", family: "stone", side: "shade" },
  { band: "near", family: "glass", side: "shade" }, { band: "near", family: "cloth", object: "7", part: "hem" }, { band: "mid", family: "wood", object: "door" },
];
const PLANS = [
  { seed: "scene-7" }, { seed: "scene-8", steps: { near: 5, mid: 4 } }, { seed: "x", steps: { far: 3 }, bias: { near: 1, far: 2 } }, { seed: "calm", variety: 0 }, { seed: "half", variety: 0.4, shade: "hatch" },
  { seed: "plain", shade: false, edge: false, aerial: false },
  { seed: "ov", overrides: { all: { contrast: 0.9 }, bands: { far: { steps: 4.4, flat: 3 } }, families: { wood: { id: "weave", gamma: 1.3 } }, sides: { edge: { solid: false, scale: 2.4 } }, objects: { door: { phase: [3, 5], bias: 1 } }, parts: { "7/hem": { id: "hatch", pivot: 0.3 } } } },
];

function screens(): string[] {
  const out = [line("screen.index", [u(9), u(40_000)]), line("screen.pairs", []), line("screen.solid", [u(4), u(20_000)]), line("screen.lums", [s(JSON.stringify(COLOURS))])];
  for (const id of ["bayer2", "bayer4", "bayer8", "chunky", "halftone", "coarseDot", "lines", "diagonal", "hatch", "stipple", "ign", "checker", "weave"]) {
    out.push(line("screen.measure", [s(id)]));
    for (const [w, h] of [[32, 32], [64, 200], [128, 128], [320, 240]]) out.push(line("screen.target", [u(w!), u(h!), s(id)]));
  }
  for (const family of ["ordered", "dot", "line", "noise", "pattern"]) for (const [w, h] of [[48, 48], [49, 200], [128, 128], [129, 129]]) out.push(line("screen.target", [u(w!), u(h!), s(family)]));
  for (const accent of [0, 1, 2, 3]) for (const share of [999, 0, 1, 8, 16, 31, 32]) out.push(line("screen.accent", [u(accent), u(share)]));
  for (const m of ["glass", "brass", "oak", "plastic", "bone", "wool", "fire", "ice-cream", "Tinfoil", "", "ROSEWOOD", "pcb", "memfoam", "nothing"]) out.push(line("screen.family", [s(m)]));
  const layers = [{ id: "stipple", steps: 5, bias: 0 }, { id: "bayer4", steps: 6, bias: 1 }, { id: "halftone", steps: 7, bias: 0 }, { id: "ign", steps: 5, bias: 2 }, { id: "diagonal", steps: 4, bias: 0 }];
  for (const seed of [1, 2]) for (const [t, region] of [[0, undefined], [0.37, [4, 3, 40, 22]]] as const) out.push(line("screen.quantize", [s(JSON.stringify({ width: 48, height: 32, seed, t, ...(region ? { region } : {}), ramps: RAMPS, colours: COLOURS, screens: layers }))]));
  for (const plan of PLANS) {
    out.push(line("screen.plan", [s(JSON.stringify({ plan, roles: ROLES }))]));
    for (const moved of [false, true]) out.push(line("screen.depth", [s(JSON.stringify({ width: 48, height: 32, seed: 3, t: 0.25, ramps: RAMPS, colours: COLOURS, plan, roles: ROLES, moved }))]));
  }
  return out;
}

function retro(): string[] {
  const out: string[] = [];
  for (const seed of [1, 2]) for (const [stride, rows] of [[1, 500], [4, 300], [12, 120], [32, 40]]) for (const signed of [0, 1]) out.push(line("codec.columns", [u(seed), u(stride!), u(rows!), u(signed)]));
  for (const seed of [3, 4, 5]) for (const [stride, rows] of [[4, 500], [12, 400], [32, 300]]) out.push(line("codec.float-runs", [u(seed), u(stride!), u(rows!)]));
  for (const [seed, count, bank] of [[1, 8, 64], [2, 40, 256], [3, 100, 1024]]) out.push(line("codec.banks", [u(seed!), u(count!), u(bank!)]));
  for (let seed = 1; seed <= 40; seed += 1) out.push(line("retro.frame", [u(seed)]));
  for (const [seed, count, views, anchor] of [[1, 16, 4, 4], [2, 32, 8, 2], [3, 24, 1, 3], [4, 16, 0, 0], [5, 40, 0, 0]]) out.push(line("retro.clip", [u(seed!), u(count!), u(views!), u(anchor!)]));
  for (const views of [8, 16]) out.push(line("retro.asset", [u(views + 1), u(views)]));
  for (const count of [0, 1, 2, 3, 4, 200]) out.push(line("codec.base64", [u(7), u(count)]));
  for (const [a, b] of compatInputs()) out.push(line("codec.compat-of", [s(a!), s(b!)]));
  for (const [seed, rest, turn] of [[1, 3, 8], [2, 0, 12], [3, 7, 0], [4, 12, 24]]) out.push(line("retro.ctx", [u(seed!), u(rest!), u(turn!)]));
  return out;
}

function physics(): string[] {
  const clean = (w: unknown): string => s(JSON.stringify(w));
  const ramps = {
    boxes: [slab(-12, 12, -12, 30, 0), { kind: "wedge", c: [0, 0.8, 8], h: [3, 0.8, 3], yaw: 0, lo: 0 }, { kind: "wedge", c: [-5, 1, 14], h: [2, 1, 2.2], yaw: 2.2, lo: 0.2 }, { c: [0, 0.8, 3.7], h: [3, 0.8, 1.3] }, { kind: "wedge", c: [6, 2, 4], h: [2, 2, 1], yaw: 0.6 }, { c: [8, 3, 12], h: [0.4, 3, 6], yaw: 0.2 }],
    wedges: [{ kind: "wedge", c: [0, 0.6, 20], h: [4, 0.6, 3], yaw: Math.PI }], rails: [[[-8, 1.2, 2], [-8, 1.6, 12], [-4, 1.4, 20]], [[1, 1, 1]]], waterY: -2, spawn: [0, 0.5, 0],
  };
  const out = [
    line("physics.run", [clean(COURSE), s("course"), u(0), u(4000), clean({})]), line("physics.run", [clean(YARD), s("wander"), u(1), u(4000), clean({})]),
    line("physics.run", [clean(YARD), s("wander"), u(2), u(4000), clean({ runSpeed: 12, jump: 10, wallMin: 3 })]), line("physics.run", [clean(YARD), s("wander"), u(3), u(4000), clean({ gravity: 12, railSnap: 0.9, radius: 0.56 })]),
    line("physics.run", [clean(SKIM), s("skim"), u(0), u(1000), clean({})]), line("physics.run", [clean(SKIM), s("wander"), u(7), u(3000), clean({ skimMin: 4 })]),
  ];
  for (const seed of [4, 5, 6, 8]) out.push(line("physics.run", [clean(ramps), s("wander"), u(seed), u(4000), clean({})]));
  out.push(line("physics.saved", [clean(YARD), s("wander"), u(1), u(4000), clean({})]), line("physics.saved", [clean(ramps), s("wander"), u(4), u(4000), clean({})]), line("physics.saved", [clean(COURSE), s("course"), u(0), u(4000), clean({})]));
  for (const seed of [1, 2]) for (const op of ["physics.box", "physics.wedge", "physics.rail", "physics.frame"]) out.push(line(op, [u(seed), u(20_000)]));
  return out;
}

function roads(): string[] {
  const ring = { xs: [0, 60, 90, 60, 0, -60, -90, -60], zs: [-70, -60, 0, 60, 70, 60, 0, -60], closed: true };
  const bend = { xs: [-120, -40, 0, 30, 120], zs: [20, 26, 0, -40, -44] };
  const paths = [ring, bend, { ...bend, per: 12, smooth: 0 }, { xs: [0, 300], zs: [0, 0] }, { xs: [0, 40, 40, 0], zs: [0, 0, 40, 40], closed: true, per: 8, smooth: 9 }];
  const graphs = [
    { nodes: [{ id: 0, x: 0, z: -70 }], edges: [{ a: 0, b: 0, cls: "arterial", path: ring }] },
    { nodes: [{ id: 3, x: -120, z: 20 }, { id: 8, x: 120, z: -44 }, { id: 9, x: 0, z: 0 }, { id: 1, x: 0, z: 90 }, { id: 2, x: 0, z: -90 }], edges: [
      { a: 3, b: 8, cls: "street", path: bend }, { a: 9, b: 1, cls: "alley", path: { xs: [0, 0], zs: [0, 90] }, half: 3, oneWay: true }, { a: 9, b: 2, cls: "freeway", path: { xs: [0, 8, 0], zs: [0, -40, -90] }, lanes: 4, bridge: true }, { a: 9, b: 3, cls: "ramp", path: { xs: [0, -120], zs: [0, 20] } },
    ] },
  ];
  const out: string[] = [];
  for (const p of paths) out.push(line("road.path", [s(JSON.stringify(p)), u(3), u(600)]));
  for (const g of graphs) {
    const text = s(JSON.stringify(g));
    out.push(line("road.graph", [text]), line("road.parts", [text]), line("road.at", [text, u(5), u(4000)]));
    for (const list of ["0,0;-1,0;0,-1;-1,-1;2,1", "-2,-1;1,0"]) out.push(line("road.chunks", [text, s(list)]));
    for (const [x0, z0, w, h, tpm, reach] of [[-130, -100, 260, 200, 1, 34], [-20, -20, 80, 60, 2, 12], [-40, -30, 90, 40, 0.5, 34]]) {
      out.push(line("road.window", [text, d(x0!), d(z0!), u(w!), u(h!), d(tpm!), d(reach!)]));
    }
  }
  return out;
}

function trees(): string[] {
  const small = { seed: 11, trunk: 5, limbs: 3, twigs: 2 };
  const big = { seed: 29, trunk: 8, limbs: 4, twigs: 3, leaves: true };
  const scenes = [
    { tree: small, script: [{ steps: 90, wind: 0.3 }] },
    { tree: big, script: [{ steps: 30 }, { steps: 120, wind: 0.8, dir: 1.2 }, { steps: 60, wind: 0.2, foliage: 0.4 }] },
    { tree: small, options: { pliancy: 2.5, sail: 1.6, woodSail: 1.3, limp: 0.2, creep: 0.4, damping: 0.03, band: [0.4, 2.2], maxBend: 0.2 }, script: [{ steps: 200, wind: 0.9, dt: 0.03 }, { steps: 60, dt: 0.016 }] },
    { tree: big, options: { breaks: { cooldown: 0.5, most: 6, lieFor: 1, rotFor: 2 }, gale: 70, wood: { strength: 3e5 }, groundRadius: 4, ground: -0.2 }, script: [{ steps: 400, wind: 1, dir: 0.4, dt: 0.02 }, { steps: 200, wind: 0.1, dt: 0.05 }] },
    { tree: small, options: { wood: { strength: 2e5, deadStrength: 0.3 }, snowDepth: 0.5, snowDensity: 400 }, script: [{ steps: 200, snow: 1, foliage: 0.7, loads: [{ node: 9, mass: 300 }, { node: -1, mass: 9 }, { node: 12, mass: 0 }] }, { steps: 200, loads: [{ node: 20, mass: 900 }], dt: 0.03 }] },
    { tree: big, options: { breaks: { live: false, most: 30 }, gale: 60, wood: { strength: 4e5 } }, script: [{ steps: 10, wind: 0.2 }, { storm: { seed: 7 }, wind: 1, dir: 2.2, at: 100 }, { steps: 90, wind: 0.1 }, { storm: { gust: 2, seed: 8 }, wind: 1, snow: 0.5, at: 200 }, { steps: 60 }, { heal: true }, { steps: 40, wind: 0.5 }] },
    { tree: big, options: { breaks: false, seed: 77, leafPerTip: 3, leafArea: 0.03, leafMass: 0.01 }, script: [{ steps: 40, wind: 1 }, { frame: 1, steps: 40, wind: 1 }, { frame: 2, steps: 40, wind: 0.6 }, { dt: 0, wind: 0.5 }] },
  ];
  const out: string[] = [];
  for (const [e, a] of [[0, 0], [1.5, 3], [12.25, -8], [100, 40], [3000.5, 0.1]]) out.push(line("tree.gust", [d(e!), d(a!)]));
  for (const scene of scenes) out.push(line("tree.scene", [s(JSON.stringify(scene))]));
  return out;
}

function bakeStore(): string[] {
  const designs = [
    { key: "unit", clips: [{ name: "idle", frames: 2 }, { name: "walk", frames: 3, loop: true }], height: 1.8, radius: 0.4 },
    { key: "unit", clips: [{ name: "ignored", frames: 9 }], height: 9, radius: 9 },
    { key: "barrel", clips: [{ name: "rest", frames: 1 }], height: 1, radius: 0.5, symmetric: true },
    { key: "é|ü", clips: [{ name: "a b", frames: 1 }], height: 2.25, radius: 1.125 },
  ];
  const out = [line("store.box", [u(3), u(5000)]), line("store.camera-size", [u(4), u(2000)])];
  for (const o of [{ pixelsPerMetre: 24 }, { pixelsPerMetre: 0.1, directions: 3, pitch: 0.03125 }, { pixelsPerMetre: 12.5, directions: 16, pitch: 1e-5, style: "s" }]) out.push(line("store.plan", [s(JSON.stringify(designs)), s(JSON.stringify(o))]));
  for (const [k, pitch] of [[24, 0.6], [1e21, 0.03125], [1.5e-7, -0.00005], [3, 0.00015], [0.1, 2.00005], [7, 0], [7, -0]]) out.push(line("store.key", [s("d"), s("c"), u(1), u(2), u(8), d(k!), d(pitch!), s("st")]));
  for (const [seed, count, size, pad, pow2, spread] of [[1, 200, 512, 1, 0, 40], [2, 600, 256, 1, 1, 30], [3, 80, 2048, 0, 0, 400], [4, 300, 64, 2, 1, 20], [5, 0, 64, 1, 0, 1], [6, 1, 64, 1, 1, 1]]) out.push(line("store.atlas", [u(seed!), u(count!), u(size!), u(pad!), u(pow2!), u(spread!)]));
  for (const [seed, count, size, pages, pad] of [[1, 3000, 256, 2, 1], [2, 3000, 128, 4, 0], [3, 800, 2048, 16, 1], [4, 3000, 64, 1, 2]]) out.push(line("store.shelf", [u(seed!), u(count!), u(size!), u(pages!), u(pad!)]));
  for (const seed of [1, 2, 3]) out.push(line("store.queue", [u(seed), u(2500)]));
  for (const [seed, o] of [[1, {}], [2, { frame: 16.6, margin: 2, floor: 1, ceiling: 9, loading: 25 }]] as const) out.push(line("store.budget", [u(seed), u(3000), s(JSON.stringify(o))]));
  out.push(line("bake.host.camera", [u(7), u(4000)]));
  const world = { boxes: [{ c: [1, 2, 3], h: [0.5, 0.01, 1], yaw: 0.5 }], wedges: [{ c: [0, 0, 0], h: [0.2, 0.2, 0.02] }], capsules: [{ a: [0, 0, 0], b: [0, 1, 0], r: 0.015 }] };
  for (const eps of [0, 0.02, -1, 0.3]) out.push(line("store.thinned", [s(JSON.stringify(world)), d(eps)]));
  for (const c of [[], [[255, 0, 255]], [[255, 0, 255], [0, 2, 1], [1, 1, 1]], [[300, -1, 255.5]]]) out.push(line("store.key-colour", [s(JSON.stringify(c))]));
  out.push(line("store.trim", [u(9), u(300)]));
  for (const [seed, count, heights, size, pad, pow2] of [[1, 60, 0, 256, 1, 0], [2, 60, 1, 256, 1, 1], [3, 200, 1, 128, 0, 0], [4, 1, 0, 64, 1, 1]]) out.push(line("store.cache", [u(seed!), u(count!), u(heights!), u(size!), u(pad!), u(pow2!)]));
  for (const o of [{}, { margin: 4 }, { distance: 12.5, compensate: false, sun: [1, 2, 0.25] }, { style: { dither: 0.5, screen: "hatch", outline: true }, fx: [{ kind: "halo", r: 1.5 }] }]) out.push(line("store.style-key", [s(JSON.stringify(o))]));
  return out;
}

function bakeView(): string[] {
  const out: string[] = [];
  for (const [seed, lo, hi] of [[1, -4, 4], [2, -1e-3, 1e-3], [3, -1e6, 1e6], [4, 1, 1.6]] as const) out.push(line("js.sweep", [s("tan"), u(seed), u(400_000), d(lo), d(hi), d(0), d(0)]));
  for (const x of [0, -0, 1e-300, 2 ** -29, -(2 ** -29), 0.6744, 0.7, Math.PI / 4, Math.PI / 2, 1.5, 1e22, Infinity, Number.NaN]) out.push(line("js.tan", [d(x)]));
  for (const seed of [1, 2]) out.push(line("view.pixel", [u(seed), u(2000)]), line("bake.host.projection", [u(seed), u(3000)]), line("bake.host.cull", [u(seed), u(600)]), line("view.parts", [u(seed), u(3000)]), line("bake.host.lod", [u(seed), u(6000)]), line("view.shadow", [u(seed), u(2000)]), line("view.fx", [u(seed), u(5000)]));
  for (const [seed, cell, cap] of [[1, 4, 64], [2, 1.5, 512], [3, 16, 4096], [4, 0.25, 32]] as const) out.push(line("view.grid", [u(seed), u(5000), s(String(cell)), u(cap)]));
  const filters: unknown[] = ["soft", "toon", "comic", "ghost", "wraith", "off", { kind: "cel" }, { kind: "ghost" }, { kind: "cel", cel: { bands: 12.6, terminator: 2, hardness: -1, specular: 99, rim: -1, rimWidth: 3, floor: 2, fill: 0.5, ink: 9, inkEntry: 70000 } }, { kind: "ghost", ghost: { body: 2, edge: -3, drain: 0.25, entry: 12.5, glitch: 99, rate: 99, ink: 0, inkEntry: -9 } }];
  for (const f of filters) out.push(line("view.filter", [s(JSON.stringify(f))]));
  out.push(line("view.filter-off", []));
  return out;
}

function bakeIndexed(): string[] {
  const body = { capsules: [{ a: [0, 0.2, 0], b: [0, 1.2, 0], r: 0.25, mat: 1 }, { a: [0.3, 0.9, 0.1], b: [0.7, 0.6, 0.3], r: 0.08, mat: 40 }, { a: [-0.4, 0.5, 0.2], b: [-0.4, 0.5, 0.2], r: 0.12 }], boxes: [{ c: [0, 1.5, 0], h: [0.2, 0.15, 0.18], yaw: 0.4, mat: 3 }, { c: [0.1, 0.1, 0.5], h: [0.3, 0.1, 0.2], yaw: 1.2, mat: 2, kind: "wedge", lo: 0.2 }] };
  const house = { boxes: [{ c: [0, 1.5, 0], h: [2, 1.5, 1.5], yaw: 0.2, mat: 5 }, { c: [3, 0.5, 1], h: [0.5, 0.5, 0.5], mat: 6 }], wedges: [{ c: [0, 3.5, 0], h: [2, 0.5, 1.5], yaw: 0.2, lo: 0.1, mat: 7, top: [-0.5, 0.25] }, { c: [-3, 1, 0], h: [1, 1, 1], lo: 0.4, skin: 0.1, mat: 8 }], capsules: [{ a: [2, 0, -2], b: [2, 5, -2], r: 0.2, mat: 9 }] };
  const empty = {};
  const worlds = [body, house, empty].map((w) => s(JSON.stringify(w)));
  const out = [line("indexed.codec", [u(1), u(5000)]), line("indexed.trim", [u(2), u(300)]), line("depth.view", [u(3), u(3000)]), line("depth.pick", [u(4), u(300)]), line("depth.layers", []), line("bake.host.sway", [u(5), u(5000)])];
  for (const w of worlds) out.push(line("indexed.slot-world", [w]), line("stage.world", [w]), line("ray.world", [w, u(6), u(4000)]), line("bake.host.soft", [w, u(7), u(12)]));
  for (const w of worlds.slice(0, 2)) {
    for (const o of [{}, { way: "side", frames: 3.4, lie: 1.1 }, { clip: "die", from: "walk", frames: 1 }]) out.push(line("stage.fall", [w, s(JSON.stringify(o))]));
    for (const o of [{ mechanic: "scaffold", scaffold: 2 }, { mechanic: "grow", scaffold: 1, accent: 3 }, { mechanic: "warp", scaffold: 4, accent: 5, clip: "up" }, { mechanic: "grow", scaffold: 1, fractions: [0.2, 0.5, 0.8, 0.9] }, { mechanic: "scaffold", scaffold: 0, fractions: [0.06, 0.42, 0.78], from: "walk" }]) out.push(line("stage.stages", [w, s(JSON.stringify(o))]));
  }
  return out;
}

function bakeStream(): string[] {
  const out = [line("stream.tier", [u(1), u(4000)])];
  for (const l of [[], [8, 8], [0, 1], [2, 1], [1]]) out.push(line("stream.ladder", [s(JSON.stringify(l))]));
  for (let i = 0; i < 24; i += 1) out.push(line("stream.play", [u(100 + i), u(300), u(i % 3 === 0 ? 256 * 256 * 4 : i % 3 === 1 ? 128 * 128 * 4 * 2 : 1 << 22), u(i % 3 === 0 ? 256 : i % 3 === 1 ? 128 : 512)]));
  return out;
}

function bakeShapes(): string[] {
  const out = [line("shape.slots", [s(JSON.stringify(["head", "forearm.L", "tail.tip", "tail", "upper.FL", "lower", "nope", "metal", "secondary", "clothAlt", "trim", "dark", "primary", "furAlt", "hair", ""]))])];
  for (const t of ["", "a", "keel", "é|ü", "😀 x"]) out.push(line("shape.hash", [s(t)]));
  out.push(line("shape.maths", [u(1), u(4000)]), line("shape.socket", [u(2), u(3000)]), line("shape.attribute", [u(3), u(500)]));
  return out;
}

function bakePortrait(): string[] {
  const out = [line("bake.host.entity-palette", [u(1), u(300)]), line("bake.host.portrait-paint", [u(2), u(120)]), line("bake.host.portrait-plan", [u(3), u(2000)]), line("bake.host.head-of", [u(4), u(2000)])];
  for (let i = 0; i < 30; i += 1) out.push(line("bake.host.portrait", [u(1000 + i), u(i % 3 === 2 ? 40 : 60), u(i % 3 === 2 ? 32 : 56)]));
  return out;
}

function bakeArt(): string[] {
  const out = [line("art.wall", []), line("art.ground", []), line("art.instances", [u(1), u(400)]), line("art.unit-frame", [u(2), u(4000)])];
  for (const layer of ["body", "wear", "anim", "wear/beanie"]) for (const seed of ["42", "é x"]) out.push(line("art.stream", [s(seed), s(layer)]));
  return out;
}

function bakeMesh(): string[] {
  const out: string[] = [];
  const shapes = [[1, 3, 2, 4], [2, 0, 0, 40], [3, 20, 4, 0], [4, 40, 10, 40], [5, 80, 0, 3]] as const;
  shapes.forEach(([seed, b, w, c], i) => {
    const args = [u(seed), u(b), u(w), u(c)];
    for (const [around, rings] of [[12, 3], [16, 4], [6, 1]] as const) for (const chord of [0, 0.02]) for (const lod of [1, 0]) out.push(line("bake.host.mesh.look", [...args, u(around), u(rings), d(chord), u(lod)]), line("bake.host.mesh.steps", [...args, u(around), u(rings), d(chord), u(lod)]));
    for (const e of [1e-4, 0.01, 0.2]) out.push(line("bake.host.mesh.capsule-shader", [...args, u(12 + i * 2), u(3), d(e)]));
    out.push(line("bake.host.mesh.pose", args), line("bake.host.mesh.report", args), line("bake.host.mesh.prepare", [...args, d(0.03)]));
  });
  for (const seed of [6, 7, 8]) {
    out.push(line("bake.host.mesh.merge", [u(seed), u(5)]), line("bake.host.mesh.merge-refuses", [u(seed)]), line("bake.host.mesh.layered", [u(seed), u(4), u(2)]), line("bake.host.mesh.pool", [u(seed)]));
    out.push(line("bake.host.mesh.solid-lod", [u(seed), u(40), u(0)]), line("bake.host.mesh.solid-lod", [u(seed), u(40), u(1)]));
    out.push(line("bake.host.mesh.cards", [u(seed), u(300), u(2)]), line("bake.host.mesh.cards", [u(seed), u(300), u(3)]));
  }
  out.push(line("bake.host.mesh.matrix", [u(9), u(2000)]), line("bake.host.mesh.capsule-error", [u(10), u(4000)]), line("bake.host.mesh.solids", [u(11), u(200)]), line("bake.host.mesh.cloud", [u(12), u(40)]));
  return out;
}

function bakeDraw(): string[] {
  const out = [line("bake.host.draw.rules", [u(21), u(4000)]), line("bake.host.draw.bloom", [u(22), u(3000)]), line("bake.host.draw.caches", [u(23), u(2000)])];
  const flags = [0, 2, 4, 6, 3, 512 | 2, 512 | 2 | 4, 512 | 3, 8, 16, 8 | 4, 16 | 4, 32, 64, 64 | 4, 128, 256, 1024, 1024 | 4, 2048, 4096, 4096 | 4, 8192, 16384, 128 | 512 | 2, 8 | 512 | 2, 32768 | 2, 32768, 32768 | 512 | 2, 32768 | 4, 32768 | 128];
  flags.forEach((bits, i) => { for (const count of [12, 60, 240]) for (const seed of [1, 2]) out.push(line("bake.host.draw.plan", [u(100 + i * 10 + seed), u(bits), u(count)])); });
  return out;
}

function bakeShaders(): string[] {
  return [line("shaders.names", []), line("shaders.instanced", []), ...Object.keys(BAKE_SHADERS).sort().map((name) => line("shaders.one", [s(name)]))];
}

function bakeHybrid(): string[] {
  const out = [line("bake.hybrid.schema", [])];
  for (const [seed, count, keep] of [[1, 40, 10], [2, 300, 299], [3, 1000, 1], [4, 12, 12], [5, 5000, 2500]] as const) {
    const text = s(drawnRecord(seed, count));
    out.push(line("bake.hybrid.record", [text, u(keep)]), line("bake.hybrid.refuses", [text, u(count + 1)]));
  }
  return out;
}

function mathsHost(): string[] {
  return [line("maths.host.ellipsoid", [u(3), u(50_000)]), line("maths.host.curl", [u(5), u(20_000)]), line("maths.host.srgb", [])];
}

function architecture(): string[] {
  const out = [line("architecture.catalogues", [s(JSON.stringify(CITY_CATALOGUE)), s(JSON.stringify(CITY_STREETS))])];
  const neon = s(JSON.stringify({ seed: "neon" })), harbour = s(JSON.stringify({ seed: "harbour", size: 1800, bridges: 2 })), marked = s(JSON.stringify({ seed: "marked", wants: [{ kind: "plaza", name: "Old Square", halfL: 40, halfD: 30, districts: ["oldtown", "midtown"] }] }));
  const flat = d(0), ground = d(4);
  for (const [city, cell] of [[neon, flat], [neon, ground], [harbour, flat], [harbour, ground], [marked, ground]] as const) {
    out.push(line("architecture.city", [city, cell, u(0)]));
    out.push(line("architecture.streets", [city, cell, s("{}")]));
    out.push(line("architecture.parts", [city, cell]));
  }
  out.push(line("architecture.city", [neon, ground, u(3)]), line("architecture.city", [harbour, flat, u(2)]));
  out.push(line("architecture.lot", [neon, ground, u(0), s("3:1:0")]), line("architecture.lot", [neon, flat, u(2), s("17:0:0")]), line("architecture.lot", [harbour, ground, u(1), s("3:1:0")]));
  for (const block of [0, 3, 17, 35]) out.push(line("architecture.block", [neon, ground, u(0), u(block)]));
  out.push(line("architecture.block", [harbour, flat, u(0), u(3)]));
  const grid = { driveways: [{ x: 120, z: -80, fx: 0, fz: 1 }, { x: -60, z: 40, fx: 1, fz: 0, length: 30, halfWidth: 4 }], substations: [{ x: 300, z: -200 }, { x: 40, z: 90 }], feeds: [{ x: 900, z: 400 }] };
  out.push(line("architecture.streets", [neon, flat, s(JSON.stringify(grid))]), line("architecture.streets", [harbour, ground, s(JSON.stringify({ substations: grid.substations }))]));
  out.push(line("architecture.paint", [neon]), line("architecture.paint", [harbour]));
  out.push(line("architecture.signs", [u(220)]), line("architecture.protection", [u(600)]), line("architecture.guards", [u(160), u(0)]), line("architecture.guards", [u(160), u(1)]));
  return out;
}

const PLOW_SPECS: object[] = [{ seed: "polar", size: 1200 }, { seed: "ridge", size: 1500 }, { seed: "neon" }];
function cities(): string[] {
  const out: string[] = [];
  const neon = { seed: "neon" }, wants = [{ kind: "speedway", name: "Neon Oval", halfL: 80, halfD: 40, road: "arterial" }, { kind: "plaza", name: "Old Square", halfL: 40, halfD: 30, districts: ["oldtown", "midtown"] }];
  const specs = [neon, { seed: "harbour", size: 1800, bridges: 2 }, { seed: "cell-city", size: 1500, cell: { world: "atlas", x: 2, z: -1 } }, { seed: "marked", wants }, { seed: "linked", size: 2400, edges: [{ trait: "ocean", bearing: 1.1 }], links: [{ bearing: 1.1, bridge: true }, { bearing: 4, bridge: false }] }];
  for (const [seed, size, world, x, z] of [["neon", 1500, "", 0, 0], ["ridge", 2200, "", 0, 0], ["cell", 1500, "atlas", 3, -2], ["delta", 900, "atlas", -1, 0]] as const) out.push(line("city.site", [s(seed), d(size), s(world), d(x), d(z), u(600)]));
  for (const spec of specs) {
    const text = s(JSON.stringify(spec));
    out.push(line("city.whole", [text]), line("city.streets", [text]), line("city.parts", [text]));
    out.push(line("city.blocks", [text, s("0,3,17,40")]), line("city.lot", [text, s("3:1:0")]), line("city.lot", [text, s("17:0:0")]));
    out.push(line("city.junctions", [text, u(800)]));
  }
  for (const spec of [neon, { seed: "harbour", size: 1800, bridges: 2 }, { seed: "marked", wants }]) out.push(line("city.height", [s(JSON.stringify(spec)), d(4), u(400)]));
  for (const spec of [neon, { seed: "harbour", size: 1800, bridges: 2 }, { seed: "cell-city", size: 1500, cell: { world: "atlas", x: 2, z: -1 } }]) out.push(line("city.weather", [s(JSON.stringify(spec)), u(120), d(3)]));
  for (const spec of PLOW_SPECS) out.push(line("city.plows", [s(JSON.stringify(spec)), d(270), d(300), u(40)]));
  for (const spec of [neon, { seed: "harbour", size: 1800, bridges: 2 }, { seed: "cell-city", size: 1500, cell: { world: "atlas", x: 2, z: -1 } }, { seed: "polar", size: 1200 }, { seed: "ridge", size: 1500 }]) out.push(line("city.region", [s(JSON.stringify(spec)), u(300)]));
  for (const [seed, places] of [["redline:world:2", 0], ["atlas", 3], ["webbed", 9], ["two", 2]] as const) {
    out.push(line("city.world", [s(seed), u(places), u(300)]));
    out.push(line("city.place", [s(seed), u(places), u(1)]));
  }
  out.push(line("city.place-region", [s("atlas"), u(3), u(1), u(200)]));
  return out;
}
function litMath(): string[] {
  const out: string[] = [];
  for (const [name, count] of [["vector2", 300], ["vector3", 300], ["vector4", 300], ["quaternion", 300], ["euler", 300], ["matrix3", 300], ["matrix4", 200], ["sphere", 300], ["plane", 300], ["box3", 300], ["ray", 300], ["frustum", 300], ["color", 300]] as const) {
    for (const seed of [1, 0x9e3779b9, 0x85ebca6b]) out.push(line(`lit.math.${name}`, [u(seed), u(count)]));
  }
  for (const [fn, seed, lo, hi] of [["asin", 11, -1, 1], ["asin", 12, -1e-3, 1e-3], ["asin", 13, 0.9, 1], ["acos", 14, -1, 1], ["acos", 15, -0.6, 0.6], ["acos", 16, 0.4, 1], ["tan", 17, -0.8, 0.8], ["tan", 18, -6.4, 6.4], ["tan", 19, -1e6, 1e6], ["log", 20, 0, 1], ["log", 21, 0.9, 1.1], ["log", 22, 0, 1e6], ["log", 23, 0, 1e-300]] as const) {
    out.push(line("lit.math.host", [s(fn), u(seed), u(200000), s(String(lo)), s(String(hi))]));
  }
  for (const fn of ["asin", "acos", "tan", "log"]) for (const x of ["0", "-0", "1", "-1", "2", "-2", "0.5", "-0.5", "Infinity", "-Infinity", "NaN", "1e-300", "5e-324", "1.5707963267948966", "1e300"]) out.push(line("lit.math.host1", [s(fn), s(x)]));
  for (const seed of [3, 5, 8]) out.push(line("lit.math.utils", [u(seed), u(500)]));
  for (const text of ["rgb(255,0,0)", "rgb(300, 12 , 7)", "rgba(10,20,30,0.5)", "rgb(100%,0%,50%)", "rgba(120%, 5%, 7%, 0.2)", "hsl(120,50%,50%)", "hsla(10.5,33%,75.25%,0.5)", "#ff0", "#FF8000", "#12345", "red", "RebeccaPurple", "nosuch", "cmyk(1,2)", "rgb(1,2)", " "]) for (const space of [0, 1, 2]) out.push(line("lit.math.style", [s(text), u(space)]));
  out.push(line("lit.math.management", []));
  return out;
}

function litCore(): string[] {
  const out: string[] = [];
  for (const [name, count] of [["attribute", 200], ["layers", 200], ["emitter", 20], ["geometry", 60], ["node", 100], ["bounds", 40]] as const) {
    for (const seed of [2, 0x9e3779b9]) out.push(line(`lit.core.${name}`, [u(seed), u(count)]));
  }
  for (const [table, rows] of Object.entries(R180)) for (const name of Object.keys(rows)) out.push(line("lit.core.r180", [s(table), s(name)]));
  for (const seed of [1, 9]) out.push(line("lit.core.uuid", [u(seed)]));
  return out;
}

function litGeometry(): string[] {
  const out: string[] = [];
  for (const [name, count] of [["curves2", 200], ["curves3", 200], ["paths", 60], ["earcut", 300], ["primitives", 30], ["polyhedra", 10], ["sweeps", 30], ["shapes", 30]] as const) {
    for (const seed of [4, 0x85ebca6b]) out.push(line(`lit.geometry.${name}`, [u(seed), u(count)]));
  }
  for (const [kind, parts] of [["box", ["px", "nx", "py", "ny", "pz", "nz"]], ["cylinder", ["side", "top", "bottom"]], ["cone", ["side", "bottom"]], ["extrude", ["caps", "walls"]]] as const) {
    for (const name of parts) for (const seed of [6, 7]) out.push(line("lit.geometry.part", [s(kind), u(seed), s(name)]));
  }
  for (const kind of ["box", "sphere", "cylinder", "torus"]) for (const seed of [8, 12]) out.push(line("lit.geometry.saved", [s(kind), u(seed)]));
  return out;
}

function litSweeps(prefix: string, rows: ReadonlyArray<readonly [string, number]>): string[] {
  const out: string[] = [];
  for (const [name, count] of rows) for (const seed of [3, 0xc2b2ae35]) out.push(line(`lit.${prefix}.${name}`, [u(seed), u(count)]));
  return out;
}
const litTexture = (): string[] => litSweeps("texture", [["transform", 100], ["clone", 20], ["data", 10], ["depth", 20], ["target", 20], ["uniforms", 10]]);
const litMaterial = (): string[] => litSweeps("material", [["defaults", 1], ["values", 20], ["alphatest", 20], ["custom", 10]]);
const litScene = (): string[] => litSweeps("scene", [["perspective", 40], ["ortho", 40], ["lights", 30], ["mesh", 30], ["billboard", 30], ["instances", 30], ["stage", 20]]);

function litShader(): string[] {
  const out = litSweeps("shader", [["build", 400], ["order", 200], ["lights", 100]]);
  for (const name of LIT_SHADER_NAMES.chunks) out.push(line("lit.shader.chunk", [s(name)]));
  for (const name of LIT_SHADER_NAMES.prefixes) out.push(line("lit.shader.prefix", [s(name)]));
  for (const name of LIT_SHADER_NAMES.programs) for (const op of ["program", "uniforms", "banned"]) out.push(line(`lit.shader.${op}`, [s(name)]));
  out.push(line("lit.shader.tree", []));
  return out;
}

function materials(): string[] {
  const out: string[] = [];
  const small = { families: ["bark", "foliage", "autumn", "blossom", "snow"], columns: 2, pixels: 16, size: 256, seed: 3, variance: 0.5 };
  const atlases = [{}, small, { ...small, seed: 4294967296 + 9, variance: 0, size: 300 }, { ...small, columns: 3, pixels: 24, variance: 1, size: 512 }, { ...small, families: ["snow"], columns: 1, pixels: 8, size: 16 }, { families: ["foliage", "bark"], columns: 4, pixels: 9, size: 128, seed: 0, variance: 0.25, palettes: { bark: { ramp: ["#102030", "#405060", "#a0b0c0"], accent: ["#300000", "#ff0000"] } } }];
  for (const o of atlases) {
    const t = s(JSON.stringify(o));
    out.push(line("materials.atlas", [t]));
    const count = ((o as { families?: string[] }).families ?? ["bark", "foliage", "autumn", "snow"]).length;
    for (let f = 0; f < count; f += 1) out.push(line("materials.family", [t, u(f)]), line("materials.cell", [t, u(f), u(f * 2 + 1)]));
    out.push(line("materials.parts", [t]), line("materials.steps", [t]), line("materials.shared", [t]));
  }
  for (const f of ["bark", "foliage", "autumn", "blossom", "snow"]) for (const [p, c, v] of [[16, 2, 0.5], [9, 3, 0], [24, 1, 1]] as const) out.push(line("materials.field", [s(f), u(p), u(c), u(p + c), d(v)]));
  for (const [seed, w, h, c, tw, th] of [[1, 64, 48, 8, 32, 24], [2, 40, 40, 16, 64, 64], [3, 33, 17, 256, 7, 5], [4, 16, 16, 2, 16, 16]] as const) out.push(line("materials.raster", [u(seed), u(w), u(h), u(c), u(tw), u(th)]));
  for (const [seed, n, scale, side] of [[1, 9, 4, 32], [2, 5, 8, 32], [3, 17, 1, 16]] as const) out.push(line("materials.upsample", [u(seed), u(n), u(scale), u(side)]));
  const albedo = { name: "albedo", colours: 12 }, wide = { name: "albedo", colours: 40 }, light = { name: "light", scale: 4 }, top = { name: "top", colours: 6, holes: 0.5 }, glow = { name: "glow", scale: 2 };
  const lit = [{ layer: "albedo", blend: "base" }, { layer: "light", blend: "multiply" }];
  const specs = [
    { pixels: 16, columns: 3, blocks: 2, seed: 11, families: [
      { name: "plates", layers: [albedo, light], compose: lit, recipe: [{ layer: "strips", band: 1 }, { layer: "lean", share: 0.4, target: "albedo" }], finish: { colours: 8, dither: "bayer4", amount: 0.35, clean: true } },
      { name: "framed", layers: [wide, light], compose: lit, recipe: [{ layer: "cells", band: 1 }, { layer: "quilt", share: 0.5 }, { layer: "paint", painter: "snow", share: 0.5, target: "light" }], finish: { colours: 16, dither: "bayer8", amount: 1, clean: false } },
      { name: "open", layers: [albedo, top, glow], compose: [{ layer: "albedo", blend: "base" }, { layer: "top", blend: "over", strength: 0.75 }, { layer: "glow", blend: "screen", strength: 0.5 }, { layer: "glow", blend: "add", strength: 0.25 }, { layer: "top", blend: "multiply" }], recipe: [{ layer: "cells" }, { layer: "paint", painter: "bark", share: 0.6 }, { layer: "paint", painter: "foliage", share: 0.4, target: "top" }, { layer: "strips", layers: ["top"] }] },
      { name: "bare", layers: [top], compose: [{ layer: "top", blend: "base" }], recipe: [{ layer: "cells", band: 0, layers: ["top"] }], finish: { colours: 4, dither: "bayer2", amount: 0.5, clean: true, holes: true } },
      { name: "flat", layers: [albedo], compose: [{ layer: "albedo", blend: "base" }], recipe: [{ layer: "lean", share: 1 }], finish: { colours: 2, dither: "none", amount: 0, clean: true } },
    ] },
    { pixels: 8, columns: 1, blocks: 1, seed: 12, families: [{ name: "one", layers: [albedo, light], compose: lit, recipe: [{ layer: "strips", band: 2 }, { layer: "cells" }, { layer: "quilt", share: 1 }] }] },
  ];
  for (const spec of specs) {
    const t = s(JSON.stringify(spec));
    for (const [size, seed, variance, plain] of [[128, 1, 0.5, 0], [64, 2, 1, 0], [96, 3, 0, 1], [128, 4294967295, 0.25, 1]] as const) out.push(line("materials.exemplar", [t, u(size), d(seed), d(variance), u(plain)]));
    spec.families.forEach((_, f) => out.push(line("materials.exemplar.family", [t, d(5), d(0.75), u(f)])));
  }
  const four = { families: ["bark", "foliage", "autumn", "snow"], columns: 3, pixels: 16, size: 192, seed: 5, variance: 0.5 };
  const sheets = [
    { atlas: four, width: 576, height: 576, way: "nearest" },
    { atlas: four, width: 353, height: 353, way: "area", noise: 12, seed: 6 },
    { atlas: { ...four, families: ["foliage"], columns: 2 }, width: 128, height: 128, way: "area", holes: 8 },
    { atlas: { ...four, families: ["autumn", "bark"], columns: 2 }, width: 220, height: 110, way: "area", noise: 24, seed: 7 },
  ];
  for (const sheet of sheets) out.push(line("materials.analyze", [s(JSON.stringify(sheet))]));
  out.push(line("materials.distill", [s(JSON.stringify(sheets[0])), s("bark,foliage,autumn,snow")]), line("materials.distill", [s(JSON.stringify(sheets[1])), s("bark,foliage,autumn,snow")]), line("materials.distill", [s(JSON.stringify(sheets[2])), s("sprite")]));
  out.push(line("materials.gauntlet", [s(JSON.stringify(four)), u(5), u(6)]), line("materials.gauntlet", [s(JSON.stringify(four)), u(5), u(5)]));
  for (const [seed, count, sprite, knee, cell] of [[1, 40, 0, 0, 42.5], [2, 40, 0, 16, 40], [3, 40, 1, 0, 10], [4, 40, 1, 12, 64]] as const) out.push(line("materials.rules", [u(seed), u(count), u(sprite), u(knee), d(cell)]));
  return out;
}

function tiles(): string[] {
  const out = [line("tiles.systems", []), line("tiles.a2", [])];
  const grid = { width: 14, depth: 11, materials: ["sand", "dirt", "grass", "path"], seed: 7, edits: 30 };
  out.push(line("tiles.grid", [s(JSON.stringify(grid))]), line("tiles.grid", [s(JSON.stringify({ width: 1, depth: 3, materials: ["a"], seed: 2, edits: 4 }))]), line("tiles.grid", [s(JSON.stringify({ width: 9, depth: 9, materials: ["a", "b"], seed: 3, edits: 0 }))]));
  const paints = [{}, { tile: 8, seed: 5, rough: 0.3, grow: 0.1, round: 0.2, rim: false, shadow: 0 }, { tile: 5, seed: 2.5, rough: 0, grow: -0.05, round: 1, shadow: 3 }];
  for (const system of ["blob47", "wang16", "cardinal16", "dual16"]) {
    out.push(line("tiles.parts", [s(system)]));
    for (const p of paints) {
      const t = s(JSON.stringify(p));
      out.push(line("tiles.atlas", [s(system), t]), line("tiles.steps", [s(system), t]), line("tiles.shared", [s(system), t]));
      for (const i of [0, 7, 15]) out.push(line("tiles.tile", [s(system), u(i), t]));
    }
  }
  out.push(line("tiles.import", [u(1), u(96), u(96), s("rpgmaker-a2"), u(16), u(1), u(0), u(2), s("")]), line("tiles.import", [u(2), u(64), u(64), s("wang16"), u(8), u(0), u(4), u(1), s("3,2,1,0,4,5,6,7,8,9,10,11,12,13,15,14")]), line("tiles.import", [u(3), u(128), u(32), s("dual16"), u(8), u(0), u(0), u(2), s("")]), line("tiles.import", [u(4), u(160), u(60), s("blob47"), u(10), u(0), u(0), u(1), s("")]));
  const ramp = ["#2b1d0e", "#4a3216", "#6b4c24", "#94703c"], green = ["#16361a", "#245226", "#3d7a34", "#62a34a"];
  const blend = { sand: { ramp, pattern: "speckle", scale: 2 }, dirt: { ramp, rough: 0.6, shadow: 5, rim: false }, grass: { ramp: green, pattern: "tufts", rough: 0.3, shadow: 2 }, path: { ramp, pattern: "cobble", scale: 3 } };
  const tiled = { sand: { ramp }, dirt: { ramp, system: "blob47", atlas: { tile: 8 } }, grass: { ramp: green, system: "dual16", atlas: { tile: 8, seed: 3 }, pattern: "ripple" }, path: { ramp, system: "cardinal16", atlas: { tile: 8, rim: false } } };
  for (const surface of [
    { grid, materials: blend },
    { grid, materials: tiled, cell: 2, origin: [-5, 3], texels: 8.4, height: 1.5, clip: 9, roughness: 0.5 },
    { grid, materials: blend, cell: 0.5, height: "drawn", texels: 4, clip: 2 },
  ]) out.push(line("tiles.surface", [s(JSON.stringify(surface))]));
  return out;
}

function flora(): string[] {
  const out = [line("flora.kinds", []), line("flora.errors", []), line("flora.atlas_shared", [])];
  const atlases = [{}, { variants: 2, cell: [8, 8], seed: 5 }, { kinds: ["grass", "reed", "mushroom"], variants: 16, cell: [32, 48], seed: 2.5 }, { kinds: ["daisy"], variants: 1, cell: [64, 64], seed: 77777 }];
  for (const a of atlases) {
    const t = s(JSON.stringify(a));
    out.push(line("flora.atlas", [t]), line("flora.atlas_steps", [t]), line("flora.cells", [t]));
    out.push(line("flora.sprite", [t, u(0), u(0)]));
  }
  for (let k = 0; k < 11; k += 1) out.push(line("flora.sprite", [s(JSON.stringify({ variants: 3, seed: 11 })), u(k), u(k % 3)]));
  for (const c of [{}, { aspect: 1, tilt: 0.3, rows: 5 }]) for (const planes of [1, 2, 3, 4]) {
    const t = s(JSON.stringify(c));
    out.push(line("flora.cards", [u(planes), t]));
    for (let p = 0; p < planes; p += 1) out.push(line("flora.card", [u(planes), u(p), t]));
  }
  for (const c of [{}, { blades: 11, width: 0.1, spread: 0.3, bend: 0.5, segments: 5, seed: 99 }, { seed: 0 }]) {
    const t = s(JSON.stringify(c));
    out.push(line("flora.blades", [t]));
    for (const b of [0, 3, 6]) out.push(line("flora.blade", [t, u(b)]));
  }
  const walk = { spec: { bounds: [-10, -8, 10, 12], cells: 32 }, script: [["step", 0.1], ["wind", 0.6, 1.1], ["time", 3.5], ["bodies", [{ x: 1, z: 2, radius: 3 }, { x: -2, z: 0, radius: 2, strength: 0.7, vx: 1.5, vz: -0.5 }]], ["step", 0.05], ["step", 0.2], ["step", 0.016], ["bodies", []], ["impact", { x: 3, z: 3, radius: 5, strength: 1.3 }], ["step", 0.1], ["impact", { x: -3, z: 1, radius: 4, direction: 0.8 }], ...Array.from({ length: 40 }, () => ["step", 0.05])] };
  out.push(line("flora.motion", [s(JSON.stringify(walk))]), line("flora.motion", [s(JSON.stringify({ ...walk, spec: { bounds: [0, 0, 5, 5], cells: 8, stiffness: 60, damping: 1, coupling: 10, recovery: 0.2 } }))]));
  out.push(line("flora.hash3", [u(3), u(4000)]));
  for (const c of [{ bounds: [-5, -5, 5, 5], spacing: 0.5 }, { bounds: [0, 0, 20, 7], spacing: 0.7, seed: 12, jitter: 0.3, radius: 15 }, { bounds: [-3, 2, 9, 8], spacing: 0.25, seed: 5.5, limit: 40 }, { bounds: [0, 0, 2, 2], spacing: 3 }]) {
    out.push(line("flora.scatter", [s(JSON.stringify(c))]), line("flora.scatter_steps", [s(JSON.stringify(c))]));
  }
  out.push(line("flora.pick", [s(JSON.stringify([["a", 1], ["b", 2.5], ["c", -1], ["d", 0.5]])), u(4)]), line("flora.pick", [s(JSON.stringify([["a", 0]])), u(5)]));
  for (const kind of PLANT_KINDS.filter((k) => k !== "vector-plant")) {
    out.push(line("flora.plant", [s(kind), d(1), d(1)]), line("flora.plant", [s(kind), d(4080218931), d(0.22)]));
    for (const p of [0, 0.5, 1]) out.push(line("flora.part", [s(kind), d(7), d(0.7), d(p)]));
  }
  out.push(line("flora.plant_shared", []), line("flora.define", []));
  const motion = { bounds: [-30, -30, 30, 30], cells: 16 };
  const plants = { n: 60, seed: 3, area: 40, kinds: ["boxwood", "boulder", "poppy", "liana", "bunchgrass", "scree"], field: { variants: 2 }, motion, views: [[0, 3, 0], [0.1, 3, 0.1], [10, 2, 10], [40, 2, -30]], grow: 0.6 };
  const crowd = { n: 450, seed: 8, area: 200, kinds: ["bunchgrass"], field: { variants: 1, detail: 0.5, reach: 0.5, seed: 17, shadows: false }, motion, views: [[0, 1, 0], [50, 1, 50]] };
  for (const c of [plants, crowd]) out.push(line("flora.plants", [s(JSON.stringify(c))]), line("flora.plants_prepared", [s(JSON.stringify(c))]));
  const lone = { n: 12, seed: 5, area: 8, kinds: ["boxwood"], field: { variants: 1, reach: 10 }, motion, views: [] };
  for (const at of [0, 5, 11]) out.push(line("flora.instance", [s(JSON.stringify(lone)), u(at)]));
  const fields = [
    { n: 30, seed: 2, area: 12, kinds: ["grass", "daisy"], atlas: {}, field: {} },
    { n: 30, seed: 4, area: 12, kinds: ["grass", "fern", "reed"], atlas: { variants: 2 }, field: { style: "both", planes: 3, normals: "volume", lod: { near: 4, band: 1 }, thin: { from: 5, to: 20, keep: 0.3 }, accent: "#123456", root: { shade: 0.5, height: 0.2 }, capacity: 20, castShadow: true, seed: 6 }, motion, pushers: [{ x: 1, z: 2, radius: 3 }, { x: 0, z: 0, radius: 1, strength: 0.5 }], wind: [0.7, 2.2], time: 9.5, grow: 0.5, again: { n: 10, seed: 7, area: 6, kinds: ["reed"] } },
    { n: 5, seed: 6, area: 3, kinds: ["tall-grass"], atlas: {}, field: { style: "blades", normals: "card" }, wind: [0.2, -1], time: 1, grow: -1 },
    { n: 3, seed: 9, area: 3, kinds: ["clover"], atlas: {}, field: { planes: 1, normals: "card", capacity: 8 } },
  ];
  for (const c of fields) out.push(line("flora.field", [s(JSON.stringify(c))]));
  out.push(line("flora.shells", [s(JSON.stringify({ motion, width: 7, depth: 5, cell: 0.5, origin: [-1, 2], seed: 4, looks: [null, { kind: "fuzz", low: "#112233", high: "#445566" }, { kind: "cracks", scale: 12, height: 0.7, give: 0.2, low: "#654321", high: "#abcdef" }], layers: 8, height: 0.3, texels: 16, far: 25 }))]), line("flora.shells", [s(JSON.stringify({ motion, width: 3, depth: 3, cell: 1, origin: [0, 0], seed: 1, looks: [{ kind: "litter", low: "#000000", high: "#ffffff" }] }))]));
  const crawls = [{ surface: "sphere", start: [1.1, 0, 0], steps: 30, seed: 3 }, { surface: "wall", start: [0, 0, 0.5], toward: [0.3, 1, 0], steps: 50, step: 0.06, wander: 0.8, gap: 0.03, seed: 9 }, { surface: "trunk", start: [0.5, 0, 0], steps: 17 }];
  for (const c of crawls) out.push(line("flora.crawl", [s(JSON.stringify(c))]));
  const vines = [{ motion, crawls, tint: "#3f7a34" }, { motion, crawls: crawls.slice(1), tint: "#6b8f3a", bloom: "#c94f7c", stem: "#222222", leaves: 2.2, leaf: [0.1, 0.03], blooms: 0.2, tendrils: 0.3, seed: 44, far: 10, reach: 0.4 }];
  for (const v of vines) {
    out.push(line("flora.vines", [s(JSON.stringify(v))]));
    for (const p of [0, 0.31, 0.77, 1]) out.push(line("flora.vine_part", [s(JSON.stringify(v)), d(p)]));
  }
  return out;
}

function biome(): string[] {
  const ids = [...BIOME_IDS];
  const out = [line("biome.ids", []), line("biome.errors", []), line("biome.shared", []), line("biome.noise", [u(5), u(2000)])];
  for (const [kind, amp, scale] of [["plain", 1.2, 18], ["hills", 5, 30], ["ridges", 9, 40], ["dunes", 3, 14], ["hummocks", 0.8, 6], ["terraces", 4, 22], ["crags", 12, 28]] as const) out.push(line("biome.relief", [s(kind), d(amp), d(scale), u(9), u(1000)]));
  for (const id of ids) out.push(line("biome.spec", [s(id)]));
  for (const [t, r] of [[-20, 100], [0, 30], [5, 900], [14, 700], [27, 80], [27, 2600], [15, 1500], [40, 0], [-5, 0.2]]) out.push(line("biome.climate", [d(t!), d(r!)]));
  for (const m of [...Object.keys(PLANTER_SOILS), "nope"]) out.push(line("biome.soil", [s(m)]));
  const small = (id: string, more: object = {}): string => JSON.stringify({ id, size: 12, cell: 1, seed: 3, layers: 4, detail: 0.5, ...more });
  ids.forEach((id, i) => {
    const c = small(id);
    out.push(line("biome.parts", [s(c)]), line("biome.steps", [s(c)]));
    out.push(line("biome.whole", [s(c), s(["whole", "steps", "saved", "prepared"][i % 4]!)]));
    const spec = BIOMES[id]!;
    const count = spec.ground.length + (spec.ground.some((l) => l.shell) ? 1 : 0) + (spec.trees?.length ?? 0) + spec.plants.length + (spec.cover ? 1 : 0) + (spec.vines ? 1 : 0) + (spec.water ? 1 : 0);
    for (let part = 0; part < count; part += 1) out.push(line("biome.part", [s(JSON.stringify({ ...(JSON.parse(c) as object), part }))]));
  });
  for (const id of ["oasis", "bamboo"]) for (const made of ["whole", "steps", "saved", "prepared"]) out.push(line("biome.whole", [s(small(id, { size: 21, cell: 0.75, seed: 8, thick: 1.5, reach: 0.6, shadows: false, tall: 7 })), s(made)]));
  for (const id of ids.slice(0, 6)) out.push(line("biome.update", [s(small(id, { frames: [{ time: 0.1, dt: 0.1, view: [1, 2, 3] }, { time: 0.2, dt: 0.1, wind: 1.4, direction: 2, bodies: [{ x: 1, z: 1, radius: 1 }], impact: { x: -1, z: 0, radius: 2 } }, { time: 0.4, dt: 0.2, view: [30, 2, 3] }] }))]));
  for (const [id, soil] of [[ids[0], "soil"], [ids[3], "sand"], [ids[7], "stone"], [ids[9], "gem"], [ids[11], "ice"], [ids[12], "fire"], [ids[14], "unreal"], ["oasis", "soil"], ["bamboo", "soil"]]) out.push(line("biome.plot", [s(JSON.stringify({ id, soil, round: 1.5, height: 0.4, seed: 2 }))]), line("biome.plot", [s(JSON.stringify({ id, soil, round: 0.7, height: 0, scale: 0.3, thick: 6, detail: 0.5 }))]));
  out.push(line("biome.define", []));
  return out;
}

function input(): string[] {
  const keys = ["w", "W", " ", "space", "SPACE", "spacebar", "shift", "Shift", "arrowup", "ArrowUp", "UP", "left", "KeyW", "keyw", "ShiftRight", "ShiftLeft", "q", "", { code: "KeyD" }, { key: "a" }, { key: "x", code: "KeyS" }, { key: "a", code: "KeyQ" }, { code: "" }, {}];
  const out = [line("input.keys", []), line("input.code", [s(JSON.stringify(keys))])];
  for (const [idle, start, dt, reals] of [[6, "autopilot", 1 / 120, "0010000"], [2 / 60, "player", 1 / 60, "000100"], [1, "autopilot", 0.25, "1000t0000g10000"]] as const) out.push(line("input.arbiter", [d(idle), s(start), d(dt), s(reals)]));
  const script = (seed: number, count: number): unknown[] => {
    const r = drawer(seed), list: unknown[] = [];
    const held = ["w", "ArrowDown", "KeyA", "d", " ", "Shift", "ShiftRight", "ArrowLeft", "Meta", "ControlLeft", "AltRight", "Tab"];
    const event = (i: number): unknown => (i < 4 ? held[i] : i < 8 ? { key: held[i], code: "" } : i === 8 ? { key: "Meta", code: "MetaLeft" } : i === 9 ? { key: "a", code: "KeyA", ctrlKey: true } : i === 10 ? { key: "w", code: "KeyW", metaKey: true } : { key: "d", code: "KeyD", altKey: true });
    for (let n = 0; n < count; n += 1) {
      const events = Math.floor(r() * 4);
      for (let e = 0; e < events; e += 1) {
        const k = Math.floor(r() * 8), a = (r() - 0.5) * 900, b = (r() - 0.5) * 900;
        if (k === 0) list.push(["key", event(Math.floor(r() * 12)), r() < 0.6]);
        else if (k === 1) list.push(["look", a, b]);
        else if (k === 2) list.push(["touch", a / 10, b / 10]);
        else if (k === 3) list.push(["stick", a / 450, b / 450]);
        else if (k === 4 && r() < 0.2) list.push(["tap"]);
        else if (k === 5) list.push(["pad", r() < 0.2 ? null : { axes: [a / 450, b / 450, b / 300, a / 500].slice(0, Math.floor(r() * 5)), buttons: [r() < 0.5 ? 1 : 0.2, 0, 0, 0, 0, { pressed: r() < 0.5 }, 0, 0, 0, 0, null, { pressed: true }].slice(0, Math.floor(r() * 13)) }]);
        else if (k === 6 && r() < 0.05) list.push(["blur"]);
      }
      list.push(["sample", r() < 0.5 ? 1 / 120 : 1 / 60, (r() - 0.5) * 7]);
    }
    return list;
  };
  for (const [seed, options, count] of [[3, {}, 400], [4, { invertY: true, sensitivity: 0.004, lookSpeed: 3, deadzone: 0.3, idle: 0.5, start: "player", touchSensitivity: 0.01, maxMouse: 50 }, 600], [5, { idle: 0.05 }, 300]] as const) {
    const text = s(JSON.stringify(script(seed, count)));
    out.push(line("input.run", [s(JSON.stringify(options)), text, u(0)]), line("input.run", [s(JSON.stringify(options)), text, u(Math.floor(count / 2))]));
  }
  return out;
}

function generateSuite(): string[] {
  const out: string[] = [];
  for (const [path, args, engine] of KEY_CASES) out.push(line("generate.key", [s(path), s(canonical(args)), s(engine)]));
  for (const [kind, seed, detail] of [["boxwood", 3, 1], ["boxwood", 3, 0.5], ["fern", 9, 0.25]] as const) out.push(line("generate.plant", [s(kind), d(seed), d(detail)]));
  out.push(line("generate.atlas", [s(canonical({ seed: 7, variants: 2 }))]));
  return out;
}

function envelopeSuite(): string[] {
  return [...ENVELOPE_FILES.map((file) => line("envelope.read", [`x:${file}`])), line("levels.glb", [`x:${Buffer.from(glbFixture()).toString("hex")}`])];
}

const SUITES: Array<{ name: string; ts: "any" | "darwin-arm64"; cases: () => string[]; source?: "keel-modules" }> = [
  { name: "dmath-table", ts: "any", cases: dmathTable },
  { name: "dmath-built", ts: "any", cases: dmathBuilt },
  { name: "js-math", ts: "darwin-arm64", cases: jsMath },
  { name: "rng", ts: "any", cases: rng },
  { name: "palette", ts: "darwin-arm64", cases: palettes },
  { name: "colour", ts: "any", cases: colour },
  { name: "codec", ts: "any", cases: codec },
  { name: "mesh", ts: "any", cases: mesh },
  { name: "specimen", ts: "any", cases: specimen },
  { name: "specimen-matter", ts: "darwin-arm64", cases: specimenMatter },
  { name: "looks", ts: "any", cases: looks },
  { name: "sprites", ts: "darwin-arm64", cases: sprites },
  { name: "elevation", ts: "any", cases: elevation },
  { name: "maths", ts: "any", cases: maths },
  { name: "maths-host", ts: "darwin-arm64", cases: mathsHost },
  { name: "screens", ts: "darwin-arm64", cases: screens },
  { name: "retro", ts: "any", cases: retro },
  { name: "physics", ts: "any", cases: physics },
  { name: "road", ts: "any", cases: roads },
  { name: "generate", ts: "darwin-arm64", cases: generateSuite },
  { name: "envelope", ts: "any", cases: envelopeSuite },
  ...TERRAIN_SUITES.map((x) => ({ name: x.name, ts: x.ts, cases: () => x.cases(line) })),
  { name: "city", ts: "any", cases: cities },
  { name: "architecture", ts: "any", cases: architecture },
  { name: "tree-mechanics", ts: "darwin-arm64", cases: trees },
  { name: "tree-growth", ts: "darwin-arm64", cases: () => TREE_GROWTH_CASES(line), source: "keel-modules" },
  { name: "tree-render", ts: "darwin-arm64", cases: () => TREE_RENDER_CASES(line), source: "keel-modules" },
  { name: "materials", ts: "darwin-arm64", cases: materials },
  { name: "lod", ts: "any", cases: () => lodCases(line) },
  { name: "shapes", ts: "darwin-arm64", cases: () => shapesCases(line) },
  { name: "tiles", ts: "darwin-arm64", cases: tiles },
  { name: "flora", ts: "darwin-arm64", cases: flora },
  { name: "biome", ts: "darwin-arm64", cases: biome },
  { name: "input", ts: "any", cases: input },
  { name: "camera", ts: "darwin-arm64", cases: () => cameraCases(line) },
  { name: "world-settings", ts: "darwin-arm64", cases: () => worldSettingCases(line) },
  { name: "world-runtime", ts: "darwin-arm64", cases: () => worldRuntimeCases(line) },
  { name: "level", ts: "darwin-arm64", cases: () => levelCases(line) },
  { name: "worldgen", ts: "darwin-arm64", cases: () => worldgenCases(line) },
  { name: "bake-store", ts: "darwin-arm64", cases: bakeStore },
  { name: "bake-view", ts: "darwin-arm64", cases: bakeView },
  { name: "bake-indexed", ts: "darwin-arm64", cases: bakeIndexed },
  { name: "bake-stream", ts: "any", cases: bakeStream },
  { name: "bake-shapes", ts: "any", cases: bakeShapes },
  { name: "bake-portrait", ts: "darwin-arm64", cases: bakePortrait },
  { name: "bake-art", ts: "any", cases: bakeArt },
  { name: "bake-mesh", ts: "darwin-arm64", cases: bakeMesh },
  { name: "bake-draw", ts: "darwin-arm64", cases: bakeDraw },
  { name: "bake-shaders", ts: "any", cases: bakeShaders },
  { name: "bake-hybrid", ts: "any", cases: bakeHybrid },
  { name: "lit-math", ts: "darwin-arm64", cases: litMath },
  { name: "lit-core", ts: "darwin-arm64", cases: litCore },
  { name: "lit-geometry", ts: "darwin-arm64", cases: litGeometry },
  { name: "lit-texture", ts: "darwin-arm64", cases: litTexture },
  { name: "lit-material", ts: "darwin-arm64", cases: litMaterial },
  { name: "lit-scene", ts: "darwin-arm64", cases: litScene },
  { name: "lit-shader", ts: "darwin-arm64", cases: litShader },
];

const check = process.argv.includes("--check");
const manifest = { format: "keel-vectors@1", suites: [] as unknown[] };
const committed = JSON.parse(readFileSync(join(ROOT, "manifest.json"), "utf8")) as { suites: Array<{ name: string }> };
let stale = 0;
mkdirSync(join(ROOT, "suites"), { recursive: true });
for (const suite of SUITES) {
  // A suite whose TypeScript isn't here stays exactly as committed: see keel-modules.ts. It's kept, not checked, and says which.
  if (suite.source && SOURCE_STATE !== "here") {
    const kept = committed.suites.find((entry) => entry.name === suite.name);
    if (kept) manifest.suites.push(kept);
    console.log(`${suite.name}: kept as committed, not checked (${suite.source} source ${SOURCE_STATE})`);
    continue;
  }
  const rows = suite.cases();
  if (suite.ts === "any" && rows.some((r) => ARM64_ONLY.test(r))) throw new Error(`${suite.name}: host-bound op in a suite marked any`);
  const text = `# keel-vectors@1 suite=${suite.name}\n${rows.join("\n")}\n`;
  const file = `suites/${suite.name}.vec`;
  manifest.suites.push({ name: suite.name, file, sha256: createHash("sha256").update(text).digest("hex"), cases: rows.length, ts: suite.ts, ...(suite.source ? { source: suite.source } : {}) });
  if (check) {
    const same = readFileSync(join(ROOT, file), "utf8") === text;
    if (!same) stale += 1;
    console.log(`${suite.name}: ${same ? "current" : "STALE"} (${rows.length} cases)`);
  } else {
    writeFileSync(join(ROOT, file), text);
    console.log(`${suite.name}: ${rows.length} cases`);
  }
}
if (!check) writeFileSync(join(ROOT, "manifest.json"), `${JSON.stringify(manifest, null, 1)}\n`);
if (!check && process.argv.includes("--follow")) writePin();
process.exit(stale ? 1 : 0);
