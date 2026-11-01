// The live mesh pass shaders, GLSL ES 3.00, Pixels Level 1 -- from the same engine strings gen-shaders.mjs reads. The translation is
// mechanical again, and fails loudly on anything it doesn't know:
//
//   uniforms   loose uniforms -> one std140 block a stage: KeelVertex (instance kv), KeelFragment (instance kf). Members keep their
//              names; a use becomes kv.uName, so a name in both stages needn't clash. Samplers stay loose, in declaration order
//   precision  highp everywhere, and invariant gl_Position
//   maths      every built-in on the banned and inexact lists -> its own function from native/gpu/shaders_gles/exact.glsl
//   hashes     fract(sin(x) * 43758.5453) -> khash(x), integer bits
//   sampling   texture() and textureLod() -> our own nearest or linear over texelFetch, chosen per sampler below
//   clip       nothing: this backend's targets are WebGL's own, so no y flip, no depth remap and no kFragCoord
//
// The lists aren't repeated here: they are read from native/keel/src/bake/shaders.cpp and native/keel/src/lit/program.cpp.

import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const native = join(here, "..", "..");

/** What each sampled uniform reads as: NEAREST samplers, LINEAR ones, and the array read at level 0. */
const SAMPLED = { uShadow: "ktexnearest", sprite: "ktexnearest", uWxMap: "ktexlinear", uWallArt: "ktexarray" };
const CALLS = { sin: "ksin", cos: "kcos", tan: "ktan", asin: "kasin", acos: "kacos", pow: "kpow", exp: "kexp", exp2: "kexp2", log: "klog", log2: "klog2", sqrt: "ksqrt", inversesqrt: "kinversesqrt", length: "klength", distance: "kdistance", normalize: "knormalize" };
/** The one exception to the banned lists: lit's list bans every read of a texture, and a shader has to read its texels somehow. texelFetch is Pixels' "texels read directly": no filter, no anisotropy, no card in it. */
export const ALLOWED = new Set(["texelFetch"]);

function list(file, pattern) {
  const m = pattern.exec(readFileSync(join(native, file), "utf8"));
  if (!m) throw new Error(`can't find the banned list in ${file}`);
  return [...m[1].matchAll(/"(\w+)"/g)].map((n) => n[1]);
}
export function bannedLists() {
  const bake = list("keel/src/bake/shaders.cpp", /kBanned\{([^}]*)\}/);
  const inexact = list("keel/src/bake/shaders.cpp", /kInexact\{([^}]*)\}/);
  const lit = list("keel/src/lit/program.cpp", /static const std::set<std::string, std::less<>> names\{([^}]*)\}/);
  return new Set([...bake, ...inexact, ...lit]);
}

export const stripComments = (s) => s.replace(/\/\*[\s\S]*?\*\//g, " ").replace(/\/\/[^\n]*/g, "");

/** The arguments of the call whose "(" is at `open`: [end index past ")", top-level comma positions]. */
function callSpan(s, open) {
  let depth = 0;
  const commas = [];
  for (let i = open; i < s.length; i++) {
    if ("([{".includes(s[i])) depth++;
    else if (")]}".includes(s[i]) && --depth === 0) return [i + 1, commas];
    else if (s[i] === "," && depth === 1) commas.push(i);
  }
  throw new Error("unbalanced call");
}

/** Replaces each call of a built-in, innermost text kept: `fn` gets the argument strings and returns the new call. */
function rewriteCalls(s, name, fn) {
  const re = new RegExp(`(?<![\\w.])${name}\\s*\\(`, "g");
  let out = "", at = 0, m;
  while ((m = re.exec(s))) {
    const open = m.index + m[0].length - 1;
    const [end, commas] = callSpan(s, open);
    const cuts = [open, ...commas, end - 1];
    const args = cuts.slice(0, -1).map((c, i) => s.slice(c + 1, cuts[i + 1]).trim());
    out += s.slice(at, m.index) + fn(args);
    at = end;
    re.lastIndex = end;
  }
  return out + s.slice(at);
}

export function exactMaths(s) {
  // sin hashes first, while their sin is still there.
  s = rewriteCalls(s, "fract", (args) => {
    const hash = /^sin\s*\(([\s\S]*)\)\s*\*\s*43758\.5453$/.exec(args[0]);
    if (!hash) return `fract(${args.join(", ")})`;
    const [end] = callSpan(args[0], args[0].indexOf("("));
    if (args[0].slice(end).trim().replace(/\s/g, "") !== "*43758.5453") throw new Error(`a sin hash this can't read: ${args[0]}`);
    return `khash(${hash[1]})`;
  });
  if (/43758/.test(s)) throw new Error("a sin hash the rewrite missed");
  for (const name of ["texture", "textureLod"])
    s = rewriteCalls(s, name, (args) => {
      const f = SAMPLED[args[0]];
      if (!f) throw new Error(`no filter chosen for ${name}(${args[0]}, ...): add it to SAMPLED`);
      if (name === "textureLod" && f !== "ktexarray") throw new Error("a mip read without a filter of its own");
      return `${f}(${args[0]}, ${args[1]})`;
    });
  s = rewriteCalls(s, "atan", (args) => (args.length === 2 ? `katan2(${args[0]}, ${args[1]})` : `katan(${args[0]})`));
  // (Nested calls in the arguments: repeat until nothing changes.)
  for (const [from, to] of Object.entries(CALLS)) s = s.replace(new RegExp(`(?<![\\w.])${from}(\\s*\\()`, "g"), `${to}$1`);
  return s;
}

/** The sections of exact.glsl a text reaches, in the file's order. */
export function exactFor(text, sections) {
  const need = new Set();
  const scan = (t) => {
    for (const m of t.matchAll(/\b(?:k[a-z0-9]+|KOVER)\b/g)) {
      const name = m[0] === "kinversesqrt" ? "kisqrt" : m[0];
      if (sections.has(name) && !need.has(name)) {
        need.add(name);
        scan(sections.get(name));
      }
    }
  };
  scan(text);
  return [...sections].filter(([n]) => need.has(n)).map(([, body]) => body).join("\n");
}

export function parseExact() {
  const lines = stripComments(readFileSync(join(native, "gpu", "shaders_gles", "exact.glsl"), "utf8").replace(/^\/\/@ (\w+)$/gm, "@@$1")).split("\n");
  const sections = new Map();
  let current = null;
  for (const l of lines) {
    const m = /^@@(\w+)/.exec(l);
    if (m) { current = m[1]; sections.set(current, ""); continue; }
    if (current && l.trim()) sections.set(current, `${sections.get(current)}${l.trimEnd()}\n`);
  }
  return sections;
}

export function noDerivatives(s) {
  for (const f of ["dFdx", "dFdy", "fwidth"]) if (new RegExp(`\\b${f}\\s*\\(`).test(s)) throw new Error(`${f}: needs an analytic replacement`);
}
export function noneBanned(glsl, banned) {
  for (const m of glsl.matchAll(/(?<![\w.])(\w+)[ \t]*\(/g))
    if (banned.has(m[1]) && !ALLOWED.has(m[1])) throw new Error(`${m[1]} survived the translation`);
}

function translate(src, stage, layout, sections, banned) {
  if (!src.startsWith("#version 300 es")) throw new Error("not GLSL ES 3.00");
  let s = stripComments(src.replace(/^#version 300 es\n/, ""));
  s = s.replace(/precision\s+(lowp|mediump|highp)\s+\w+\s*;[ \t]*/g, "");
  s = s.replace(/\b(lowp|mediump)\b/g, "highp");
  s = s.replace(/;[ \t]*uniform\b/g, ";\nuniform");
  const block = [], samplers = [];
  s = s.replace(/^[ \t]*uniform\s+(?:highp\s+)?(\w+)\s+([^;]+);[^\n]*\n?/gm, (_, type, names) => {
    for (const decl of names.split(",")) {
      const d = /^\s*(\w+)\s*(?:\[\s*(\d+)\s*\])?\s*$/.exec(decl);
      if (!d) throw new Error(`uniform declarator ${decl}`);
      (/sampler/.test(type) ? samplers : block).push({ name: d[1], type, count: d[2] ? Number(d[2]) : 0 });
    }
    return "";
  });
  if (/\buniform\b/.test(s)) throw new Error("a uniform this translation didn't read");
  const inst = stage === "vert" ? "kv" : "kf", blockName = stage === "vert" ? "KeelVertex" : "KeelFragment";
  for (const f of block) s = s.replace(new RegExp(`(?<![\\w.])${f.name}\\b`, "g"), `${inst}.${f.name}`);
  s = exactMaths(s);
  noDerivatives(s);
  const { fields, size } = layout(block);
  const head = ["#version 300 es", "precision highp float;", "precision highp int;", "precision highp sampler2D;", "precision highp sampler2DArray;", "precision highp usampler2D;", "precision highp isampler2D;"];
  if (stage === "vert" && !/\binvariant\s+gl_Position\b/.test(s)) head.push("invariant gl_Position;");
  if (fields.length) {
    head.push(`layout(std140) uniform ${blockName} {`);
    for (const f of fields) head.push(`  ${f.type} ${f.name}${f.count ? `[${f.count}]` : ""};`);
    head.push(`} ${inst};`);
  }
  samplers.forEach((t) => head.push(`uniform ${t.type} ${t.name};`));
  const body = s.replace(/[ \t]+$/gm, "").replace(/\n{2,}/g, "\n").replace(/^\n+/, "");
  const glsl = `${head.join("\n")}\n${exactFor(body, sections)}${body}`;
  noneBanned(glsl, banned);
  return { glsl, fields, size, samplers: samplers.map((t) => t.name) };
}

// A specimen sprite (keel/sprite.hpp) placed in the picture after the meshes: one quad at a whole-pixel rectangle, at its anchor's depth
// (aPos: ndc x, ndc y, depth 0..1), and a texel of it is one picture pixel. Transparent texels aren't drawn and leave the depth alone.
export const SPRITE_VS = `#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
out vec2 vUv;
void main() {
  vUv = aUv;
  gl_Position = vec4(aPos.xy, aPos.z * 2.0 - 1.0, 1.0);
}
`;
export const SPRITE_FS = `#version 300 es
in vec2 vUv;
layout(location = 0) out vec4 outColor;
uniform sampler2D sprite;
void main() {
  vec4 c = texture(sprite, vUv);
  if (c.a < 0.5) discard;
  outColor = vec4(c.rgb, 1.0);
}
`;

/** Each shader once (the "_gl" variants of gen-shaders.mjs exist for SDL's flip alone): `sources` are its [name, stage, src, final, what]. */
export function glesSet(sources, layout) {
  const sections = parseExact(), banned = bannedLists();
  const list = sources.filter(([name]) => !name.endsWith("_gl")).map(([name, stage, src]) => [name, stage, src]);
  return list.map(([name, stage, src]) => ({ id: `keelmesh_${name}_${stage}`, stage, ...translate(src, stage, layout, sections, banned) }));
}
/** The programs MeshPass links. */
export const GLES_PROGRAMS = [["mesh", "gbuffer"], ["mesh", "shadow"], ["fullscreen", "paint"], ["fullscreen", "bloom"], ["fullscreen", "bloom_cached"], ["fullscreen", "bloom_vertical"], ["fullscreen", "bloom_emission"], ["fullscreen", "bloom_reduce"], ["fullscreen", "bloom_mask"], ["fullscreen", "bloom_horizontal"], ["volume", "volume"], ["particle", "particle"], ["sprite", "sprite"]].map(([v, f]) => [`keelmesh_${v}_vert`, `keelmesh_${f}_frag`]);

/** Raw-string chunks of a text, under MSVC's literal limit, cut at line ends. */
function chunks(text) {
  const out = [];
  let at = 0;
  while (at < text.length) {
    let end = Math.min(at + 12000, text.length);
    if (end < text.length) end = text.lastIndexOf("\n", end) + 1;
    out.push(text.slice(at, end));
    at = end;
  }
  return out;
}
export function glesTextInc(set) {
  const lines = ["// Generated by native/tools/meshpass/gen-shaders.mjs --gles from @keel-engine/bake's shaders. Do not edit.", ""];
  for (const s of set) {
    lines.push(`inline constexpr std::string_view k_${s.id}[] = {`);
    for (const c of chunks(s.glsl)) lines.push(`R"KEELGLES(${c})KEELGLES",`);
    lines.push("};", "");
  }
  lines.push("inline constexpr GlesText kGlesTexts[] = {");
  for (const s of set) lines.push(`  {"${s.id}", k_${s.id}},`);
  lines.push("};", "");
  return lines.join("\n");
}
const TYPE = { float: "f1", int: "i1", uint: "u1", bool: "i1", vec2: "f2", ivec2: "i2", uvec2: "u2", vec3: "f3", ivec3: "i3", uvec3: "u3", vec4: "f4", ivec4: "i4", uvec4: "u4", mat4: "m4", mat3: "m3" };
export function glesTable(set) {
  const cpp = [
    "// Generated by native/tools/meshpass/gen-shaders.mjs --gles from @keel-engine/bake's shaders. Do not edit.",
    "// The live GLSL ES 3.00 mesh pass shaders' uniform blocks (std140) and samplers. SDL's embedded set has its own table: mesh_pass_shaders.cpp.",
    "",
    '#include "keel/gpu/mesh_pass.hpp"',
    "",
    "namespace keel::gpu::detail {",
    "namespace {",
  ];
  for (const s of set) {
    cpp.push(`constexpr UniformField k_${s.id}_fields[] = {`);
    for (const f of s.fields) cpp.push(`    {"${f.name}", UniformType::${TYPE[f.type]}, ${f.count}, ${f.offset}, ${f.stride}},`);
    if (!s.fields.length) cpp.push('    {"", UniformType::f1, 0, 0, 0},');
    cpp.push("};");
    cpp.push(`constexpr const char* k_${s.id}_samplers[] = {${s.samplers.length ? s.samplers.map((n) => `"${n}"`).join(", ") : "nullptr"}};`);
  }
  cpp.push("constexpr ShaderReflection kShaders[] = {");
  for (const s of set) cpp.push(`    {"${s.id}", ${s.fields.length ? s.size : 0}, k_${s.id}_fields, ${s.fields.length}, k_${s.id}_samplers, ${s.samplers.length}},`);
  cpp.push("};", "}  // namespace", "");
  cpp.push("const ShaderReflection* gles_mesh_shader(std::string_view name) {", "  for (const auto& s : kShaders)", "    if (name == s.name) return &s;", "  return nullptr;", "}", "}  // namespace keel::gpu::detail", "");
  return cpp.join("\n");
}
