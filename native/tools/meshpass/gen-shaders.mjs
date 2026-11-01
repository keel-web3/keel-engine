// Generates KEEL native's mesh pass shaders from the TypeScript engine's OWN GLSL -- the strings drawMeshes links
// (@keel-engine/bake mesh.ts MESH_VS / MESH_GFS / MESH_SHADOW_FS, draw-mesh.ts MESH_FS / FULLSCREEN_VS, bloom.ts) -- so the
// native pass runs the same shader math, token for token. The translation from GLSL ES 3.00 to GLSL 450 for SDL's GPU layer
// is mechanical and nothing else:
//
//   uniforms   loose uniforms -> one std140 block a stage (vertex set 1, fragment set 3), members keeping their names;
//              samplers -> their own bindings in declaration order (vertex set 0, fragment set 2): WebGL's texture units
//   varyings   vertex outs numbered in order, fragment ins matched by name; a lone fragment out -> location 0
//   built-ins  gl_VertexID -> gl_VertexIndex
//   maths      Pixels Level 1, the same as the live set: gles.mjs's exactMaths and native/gpu/shaders_gles/exact.glsl, highp, invariant
//              gl_Position. So SDL's SPIR-V and MSL run the same sequence of steps as GLSL ES, and no banned built-in survives
//   clip       every vertex shader ends by flipping clip y and mapping GL's -w..w depth onto 0..w. With both, a target's
//              memory rows, gl_FragCoord, texelFetch coordinates, the shadow map's texels and the window depth are exactly
//              WebGL's -- the G-buffer is laid out row for row as the browser lays it out
//   final      a pass that writes the caller's target (top row first, as SDL shows it) reads gl_FragCoord through kFragCoord,
//              WebGL's bottom-up coordinate (kFlip = (1, target height)); its reads of the G-buffer stay WebGL's. Geometry
//              drawn straight into that target (volumes, particles) keeps its clip y: only its depth is remapped
//
//   node native/tools/meshpass/gen-shaders.mjs     writes native/gpu/shaders/keelmesh_*.{vert,frag} and
//                                                  native/gpu/src/mesh_pass_shaders.cpp (the blocks' std140 layout)
//   then: node native/tools/shaders.mjs            (compiles every shader in the folder to SPIR-V + MSL)
//   node native/tools/meshpass/gen-shaders.mjs --check    fails when the engine's shaders moved since the last generation
//
//   node native/tools/meshpass/gen-shaders.mjs --gles     writes ONLY the live GLSL ES 3.00 set (gles.mjs): generated/gles_text.inc and
//                                                         mesh_pass_gles.cpp. --check works with it too; --dump <dir> also writes
//                                                         each shader to a file (native/tools/meshpass/compile-gles.mjs)

import { build } from "esbuild";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { bannedLists, exactFor, exactMaths, GLES_PROGRAMS, glesSet, glesTable, glesTextInc, noDerivatives, noneBanned, parseExact, SPRITE_FS, SPRITE_VS, stripComments } from "./gles.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, "..", "..", "..");
const bake = join(root, "packages", "bake", "src");
const particles = join(root, "packages", "particles", "src");
const core = join(root, "packages", "core", "src");
const shaderDir = join(here, "..", "..", "gpu", "shaders");
const tableOut = join(here, "..", "..", "gpu", "src", "mesh_pass_shaders.cpp");
const check = process.argv.includes("--check");
const stale = [];
/** Write a generated file, or (--check) note it when it differs from what is there. */
function emit(path, text) {
  if (!check) return writeFileSync(path, text);
  if (!existsSync(path) || readFileSync(path, "utf8") !== text) stale.push(path);
}

// ---------------------------------------------------------------- the engine's strings

// draw-mesh.ts and bloom.ts keep their shaders module-private: the bundle appends exports for them (the files are untouched).
const EXTRA_EXPORTS = {
  "draw-mesh.ts": "\nexport { MESH_FS as __MESH_FS, FULLSCREEN_VS as __FULLSCREEN_VS };\n",
  "bloom.ts": "\nexport { BLOOM_VS as __BLOOM_VS, BLOOM_FS as __BLOOM_FS, EMISSION_FS as __EMISSION_FS, REDUCE_FS as __REDUCE_FS, MASK_FS as __MASK_FS, CACHED_FS as __CACHED_FS, HORIZONTAL_FS as __HORIZONTAL_FS, VERTICAL_FS as __VERTICAL_FS, TILE as __TILE, REDUCE as __REDUCE };\n",
};
const entry = `
export { MESH_VS, MESH_GFS, MESH_SHADOW_FS, MESH_LIGHTS } from ${JSON.stringify(join(bake, "mesh.ts"))};
export { __MESH_FS, __FULLSCREEN_VS } from ${JSON.stringify(join(bake, "draw-mesh.ts"))};
export { __BLOOM_VS, __BLOOM_FS, __EMISSION_FS, __REDUCE_FS, __MASK_FS, __CACHED_FS, __HORIZONTAL_FS, __VERTICAL_FS, __TILE, __REDUCE, BLOOM_REACH } from ${JSON.stringify(join(bake, "bloom.ts"))};
export { SLOTS } from ${JSON.stringify(join(bake, "indexed.ts"))};
export { VOLUME_VS, VOLUME_FS } from ${JSON.stringify(join(bake, "volumes.ts"))};
export { PARTICLE_VS, PARTICLE_FS } from ${JSON.stringify(join(particles, "gpu-shaders.ts"))};
export { CURVE_SAMPLES, MAX_STYLES, STYLE_WIDTH } from ${JSON.stringify(join(particles, "pool-internal.ts"))};
export { SPRITE_CELL } from ${JSON.stringify(join(particles, "palette.ts"))};
export { STATE_WIDTH } from ${JSON.stringify(join(particles, "gpu-shaders.ts"))};
export { FLOW_PERIOD } from ${JSON.stringify(join(core, "curl.ts"))};
export { PALETTE_ROW } from ${JSON.stringify(join(bake, "looks.ts"))};
`;
const bundled = await build({
  stdin: { contents: entry, resolveDir: bake, loader: "ts" },
  bundle: true, format: "esm", platform: "node", write: false, logLevel: "error",
  plugins: [{
    name: "export-private-shaders",
    setup(b) {
      b.onLoad({ filter: /(draw-mesh|bloom)\.ts$/ }, async (args) => {
        const { readFile } = await import("node:fs/promises");
        const name = args.path.endsWith("draw-mesh.ts") ? "draw-mesh.ts" : "bloom.ts";
        return { contents: (await readFile(args.path, "utf8")) + EXTRA_EXPORTS[name], loader: "ts" };
      });
    },
  }],
});
const S = await import(`data:text/javascript;base64,${Buffer.from(bundled.outputFiles[0].text).toString("base64")}`);
if (S.__BLOOM_VS !== S.__FULLSCREEN_VS) throw new Error("bloom.ts's vertex shader is no longer the mesh pass's fullscreen one");

// ---------------------------------------------------------------- GLSL ES 3.00 -> GLSL 450

const SCALAR = { float: [4, 4], int: [4, 4], uint: [4, 4], bool: [4, 4], vec2: [8, 8], ivec2: [8, 8], uvec2: [8, 8], vec3: [12, 16], ivec3: [12, 16], uvec3: [12, 16], vec4: [16, 16], ivec4: [16, 16], uvec4: [16, 16], mat4: [64, 16], mat3: [48, 16] };
const roundUp = (v, a) => Math.ceil(v / a) * a;

/** std140 offsets of a block's members, in order. */
function layout(members) {
  let at = 0;
  return {
    fields: members.map((m) => {
      const [size, align] = SCALAR[m.type] ?? (() => { throw new Error(`no std140 rule for ${m.type}`); })();
      if (m.count > 0) {
        const stride = roundUp(size, 16);
        at = roundUp(at, Math.max(align, 16));
        const f = { ...m, offset: at, stride };
        at += stride * m.count;
        at = roundUp(at, 16);
        return f;
      }
      at = roundUp(at, align);
      const f = { ...m, offset: at, stride: 0 };
      at += size;
      return f;
    }),
    size: roundUp(Math.max(at, 16), 16),
  };
}

/** The `void main() { ... }` body's span: [index of its opening brace, index of its closing brace]. */
function mainSpan(src) {
  const m = /void\s+main\s*\(\s*\)\s*\{/.exec(src);
  if (!m) throw new Error("no main()");
  const open = m.index + m[0].length - 1;
  let depth = 0;
  for (let i = open; i < src.length; i++) {
    if (src[i] === "{") depth++;
    else if (src[i] === "}" && --depth === 0) return [open, i];
  }
  throw new Error("unbalanced main()");
}

const varyingSets = new Map(); // vertex shader -> (varying name -> location)
const exactSections = parseExact(), banned = bannedLists();

function translate(src, { stage, final = false, pair }) {
  if (!varyingSets.has(pair)) varyingSets.set(pair, new Map());
  const varyings = varyingSets.get(pair);
  if (!src.startsWith("#version 300 es")) throw new Error("not GLSL ES 3.00");
  let s = stripComments(src.replace(/^#version 300 es\n/, ""));
  s = s.replace(/precision\s+(lowp|mediump|highp)\s+\w+\s*;[ \t]*/g, "");
  s = s.replace(/\b(lowp|mediump)\b/g, "highp");
  // (Several uniform statements on one line: one a line, so each is read below.)
  s = s.replace(/;[ \t]*uniform\b/g, ";\nuniform");
  const block = [], samplers = [];
  // Uniform declarations (one statement a line, maybe several names): pulled out, re-declared at the top.
  s = s.replace(/^[ \t]*uniform\s+(?:(?:lowp|mediump|highp)\s+)?(\w+)\s+([^;]+);[^\n]*\n?/gm, (_, type, list) => {
    for (const decl of list.split(",")) {
      const d = /^\s*(\w+)\s*(?:\[\s*(\d+)\s*\])?\s*$/.exec(decl);
      if (!d) throw new Error(`uniform declarator ${decl}`);
      const entry = { name: d[1], type, count: d[2] ? Number(d[2]) : 0 };
      (/sampler/.test(type) ? samplers : block).push(entry);
    }
    return "";
  });
  if (final && stage === "frag") block.push({ name: "kFlip", type: "vec2", count: 0 });
  // Varyings and outputs.
  let next = 0;
  s = s.replace(/^([ \t]*)(flat\s+)?(in|out)\s+(\w+)\s+(\w+)\s*;/gm, (all, ind, flat, dir, type, name) => {
    if (stage === "vert" && dir === "out") {
      if (!varyings.has(name)) varyings.set(name, varyings.size);
      return `${ind}layout(location = ${varyings.get(name)}) ${flat ?? ""}out ${type} ${name};`;
    }
    if (stage === "frag" && dir === "in") {
      if (!varyings.has(name)) throw new Error(`fragment input ${name} has no vertex output`);
      return `${ind}layout(location = ${varyings.get(name)}) ${flat ?? ""}in ${type} ${name};`;
    }
    if (stage === "frag" && dir === "out") return `${ind}layout(location = ${next++}) out ${type} ${name};`;
    return all;
  });
  s = s.replace(/\bgl_VertexID\b/g, "gl_VertexIndex").replace(/\bgl_InstanceID\b/g, "gl_InstanceIndex");
  s = exactMaths(s);
  noDerivatives(s);
  // The engine's main() is kept whole (early returns and all) as keel_main(); main() wraps it.
  if (stage === "vert") {
    mainSpan(s);
    s = s.replace(/void\s+main\s*\(\s*\)/, "void keel_main()");
    // (A vertex shader that draws into the caller's target -- top row first -- keeps its y: only the intermediate targets
    // are laid out as WebGL's. Either way its fragments read WebGL's gl_FragCoord through kFragCoord.)
    s += final
      ? `\nvoid main() {\n  keel_main();\n  // (KEEL native: WebGL's depth; drawn straight into the caller's target, so y stays -- see gen-shaders.mjs.)\n  gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n}\n`
      : `\nvoid main() {\n  keel_main();\n  // (KEEL native: WebGL's rows and depth -- see gen-shaders.mjs.)\n  gl_Position.y = -gl_Position.y;\n  gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n}\n`;
  }
  if (final && stage === "frag") {
    s = s.replace(/\bgl_FragCoord\b/g, "kFragCoord");
    mainSpan(s);
    s = s.replace(/void\s+main\s*\(\s*\)/, "void keel_main()");
    s += `\nvoid main() {\n  kFragCoord = kFlip.x > 0.5 ? vec4(gl_FragCoord.x, kFlip.y - gl_FragCoord.y, gl_FragCoord.z, gl_FragCoord.w) : gl_FragCoord;\n  keel_main();\n}\n`;
  }
  const { fields, size } = layout(block);
  const head = ["#version 450"];
  if (fields.length) {
    head.push(`layout(std140, set = ${stage === "vert" ? 1 : 3}, binding = 0) uniform KeelUniforms {`);
    for (const f of fields) head.push(`  ${f.type} ${f.name}${f.count ? `[${f.count}]` : ""};  // offset ${f.offset}`);
    head.push("};");
  }
  samplers.forEach((t, i) => head.push(`layout(set = ${stage === "vert" ? 0 : 2}, binding = ${i}) uniform ${t.type} ${t.name};`));
  if (final && stage === "frag") head.push("vec4 kFragCoord;  // WebGL's gl_FragCoord (bottom-up), for a pass that writes the caller's target");
  if (stage === "vert" && !/\binvariant\s+gl_Position\b/.test(s)) head.push("invariant gl_Position;");
  const body = s.replace(/[ \t]+$/gm, "").replace(/\n{2,}/g, "\n").replace(/^\n+/, "");
  const glsl = `${head.join("\n")}\n${exactFor(body, exactSections)}${body}`;
  noneBanned(glsl, banned);
  return { glsl, fields, size, samplers: samplers.map((t) => t.name) };
}

// ---------------------------------------------------------------- the passes

const SOURCES = [
  ["mesh", "vert", S.MESH_VS, false, "mesh.ts MESH_VS: the G-buffer and the sun's pass"],
  ["fullscreen", "vert", S.__FULLSCREEN_VS, false, "draw-mesh.ts FULLSCREEN_VS (= bloom.ts BLOOM_VS)"],
  ["gbuffer", "frag", S.MESH_GFS, false, "mesh.ts MESH_GFS: pass 1, the G-buffer"],
  ["shadow", "frag", S.MESH_SHADOW_FS, false, "mesh.ts MESH_SHADOW_FS: the sun's depth"],
  ["paint", "frag", S.__MESH_FS, true, "draw-mesh.ts MESH_FS: pass 2, the G-buffer painted through the looks"],
  ["bloom", "frag", S.__BLOOM_FS, true, "bloom.ts BLOOM_FS: pass 3, direct"],
  ["bloom_cached", "frag", S.__CACHED_FS, true, "bloom.ts CACHED_FS: pass 3 over the cached emission"],
  ["bloom_vertical", "frag", S.__VERTICAL_FS, true, "bloom.ts VERTICAL_FS: pass 3, separable"],
  ["bloom_emission", "frag", S.__EMISSION_FS, false, "bloom.ts EMISSION_FS"],
  ["bloom_reduce", "frag", S.__REDUCE_FS, false, "bloom.ts REDUCE_FS"],
  ["bloom_mask", "frag", S.__MASK_FS, false, "bloom.ts MASK_FS"],
  ["bloom_horizontal", "frag", S.__HORIZONTAL_FS, false, "bloom.ts HORIZONTAL_FS"],
  ["volume", "vert", S.VOLUME_VS, true, "volumes.ts VOLUME_VS: ray-marched puffs (drawVolumes)"],
  ["volume", "frag", S.VOLUME_FS, true, "volumes.ts VOLUME_FS (with core curl.ts CURL_GLSL)"],
  ["particle", "vert", S.PARTICLE_VS, true, "@keel-engine/particles gpu-shaders.ts PARTICLE_VS (createParticleRenderer)"],
  ["particle", "frag", S.PARTICLE_FS, true, "@keel-engine/particles gpu-shaders.ts PARTICLE_FS"],
  // (The same two vertex shaders for a picture laid out as WebGL's -- MeshTarget::bottom_up: y flipped like the G-buffer's.)
  ["volume_gl", "vert", S.VOLUME_VS, false, "volumes.ts VOLUME_VS, for a bottom-up picture"],
  ["particle_gl", "vert", S.PARTICLE_VS, false, "@keel-engine/particles gpu-shaders.ts PARTICLE_VS, for a bottom-up picture"],
  // (Keeps its y whatever the target: its rectangle is already in the target's rows.)
  ["sprite", "vert", SPRITE_VS, true, "native/tools/meshpass/gles.mjs SPRITE_VS"],
  ["sprite", "frag", SPRITE_FS, false, "native/tools/meshpass/gles.mjs SPRITE_FS"],
];

if (process.argv.includes("--gles")) {
  const set = glesSet(SOURCES, layout);
  emit(join(here, "..", "..", "gpu", "src", "generated", "gles_text.inc"), glesTextInc(set));
  emit(join(here, "..", "..", "gpu", "src", "mesh_pass_gles.cpp"), glesTable(set));
  const dump = process.argv.indexOf("--dump");
  if (dump > 0) {
    const dir = process.argv[dump + 1];
    mkdirSync(dir, { recursive: true });
    for (const s of set) writeFileSync(join(dir, `${s.id}.glsl`), s.glsl);
    writeFileSync(join(dir, "set.json"), JSON.stringify({ programs: GLES_PROGRAMS, shaders: set }));
  }
  if (check && stale.length) {
    console.error(`the live GLES shaders changed: node native/tools/meshpass/gen-shaders.mjs --gles\n  ${stale.join("\n  ")}`);
    process.exit(1);
  }
  console.log(`${check ? "checked" : "wrote"} ${set.length} GLES shaders, ${GLES_PROGRAMS.length} programs`);
  for (const s of set) console.log(`  ${s.id}: ${s.glsl.length} chars, block ${s.fields.length ? s.size : 0} bytes, ${s.fields.length} uniforms, samplers [${s.samplers.join(", ")}]`);
  process.exit(0);
}

const out = [];
// (Which vertex shader each fragment shader runs behind: their varyings are numbered together.)
const PAIR = { gbuffer: "mesh", shadow: "mesh", volume: "volume", particle: "particle", sprite: "sprite" };
for (const [name, stage, src, final, what] of SOURCES) {
  const t = translate(src, { stage, final, pair: stage === "vert" ? name : PAIR[name] ?? "fullscreen" });
  const file = `keelmesh_${name}.${stage}`;
  emit(join(shaderDir, file), `${t.glsl.replace("#version 450\n", `#version 450\n// Generated by native/tools/meshpass/gen-shaders.mjs from ${what.startsWith("native/") ? "" : "@keel-engine/bake "}${what}. Do not edit.\n`)}`);
  out.push({ id: `keelmesh_${name}_${stage}`, stage, ...t });
}

// ---------------------------------------------------------------- the C++ reflection table

const TYPE = { float: "f1", int: "i1", uint: "u1", bool: "i1", vec2: "f2", ivec2: "i2", uvec2: "u2", vec3: "f3", ivec3: "i3", uvec3: "u3", vec4: "f4", ivec4: "i4", uvec4: "u4", mat4: "m4", mat3: "m3" };
const cpp = [
  "// Generated by native/tools/meshpass/gen-shaders.mjs from @keel-engine/bake's shaders. Do not edit.",
  "// Each mesh pass shader's uniform block (std140) and samplers, as the generator laid them out.",
  "",
  '#include "keel/gpu/mesh_pass.hpp"',
  "",
  "namespace keel::gpu::detail {",
  "namespace {",
];
for (const s of out) {
  cpp.push(`constexpr UniformField k_${s.id}_fields[] = {`);
  for (const f of s.fields) cpp.push(`    {"${f.name}", UniformType::${TYPE[f.type]}, ${f.count}, ${f.offset}, ${f.stride}},`);
  if (!s.fields.length) cpp.push('    {"", UniformType::f1, 0, 0, 0},');
  cpp.push("};");
  cpp.push(`constexpr const char* k_${s.id}_samplers[] = {${s.samplers.length ? s.samplers.map((n) => `"${n}"`).join(", ") : "nullptr"}};`);
}
cpp.push("constexpr ShaderReflection kShaders[] = {");
for (const s of out) cpp.push(`    {"${s.id}", ${s.fields.length ? s.size : 0}, k_${s.id}_fields, ${s.fields.length}, k_${s.id}_samplers, ${s.samplers.length}},`);
cpp.push("};");
cpp.push("}  // namespace", "");
cpp.push("const ShaderReflection* mesh_shader(std::string_view name) {");
cpp.push("  for (const auto& s : kShaders)");
cpp.push("    if (name == s.name) return &s;");
cpp.push("  return nullptr;");
cpp.push("}", "");
cpp.push(`/** Engine constants the shaders were generated with (bake: SLOTS, MESH_LIGHTS, BLOOM_REACH, bloom TILE / REDUCE). */`);
cpp.push(`static_assert(kCurveSamples == ${S.CURVE_SAMPLES} && kMaxStyles == ${S.MAX_STYLES} && kStyleWidth == ${S.STYLE_WIDTH} && kSpriteCell == ${S.SPRITE_CELL} && kStateWidth == ${S.STATE_WIDTH} && kFlowPeriod == ${S.FLOW_PERIOD} && kPaletteRow == ${S.PALETTE_ROW}, "regenerate: the particle or volume constants moved");`);
cpp.push(`static_assert(kMeshSlots == ${S.SLOTS} && kMeshLights == ${S.MESH_LIGHTS} && kBloomReach == ${S.BLOOM_REACH} && kBloomTile == ${S.__TILE} && kBloomReduce == ${S.__REDUCE}, "regenerate: the engine's constants moved");`);
cpp.push("}  // namespace keel::gpu::detail", "");
emit(tableOut, cpp.join("\n"));
if (check) {
  if (stale.length) {
    console.error(`the engine's mesh pass shaders changed: regenerate (node native/tools/meshpass/gen-shaders.mjs, then node native/tools/shaders.mjs)\n  ${stale.join("\n  ")}`);
    process.exit(1);
  }
  console.log("keelmesh shaders match @keel-engine/bake");
  process.exit(0);
}
console.log(`wrote ${out.length} shaders to ${shaderDir} and ${tableOut}`);
for (const s of out) console.log(`  ${s.id}: block ${s.size} bytes, ${s.fields.length} uniforms, samplers [${s.samplers.join(", ")}]`);
