#!/usr/bin/env node
// GLSL ES 3.00 programs to WGSL ahead of time, from the very text the GL backend compiles, so gfx_webgpu.js runs passes written
// for WebGL unchanged. The same route as native/platform/ios/tools/ahead-shaders.mjs (its rewrite to Vulkan GLSL, glslc with the
// optimiser off, since it fuses multiply-adds), then naga (pinned: naga-cli 30.0.1) to WGSL, which naga validates.
//   node wgsl-ahead.mjs OUT.js [PROGRAMS.json ...] [--keelmesh]
// PROGRAMS.json: [{ vertex, fragment }], as gfx_webgl2.js's captured() gives. --keelmesh adds every program MeshPass makes.
//
// Rewrite, besides ahead-shaders' varyings by location and gl_VertexID:
//   bindings   KeelVertex group 0 binding 0, KeelFragment group 0 binding 1. A sampler is a texture unit u, numbered as GL numbers
//              them (each name once, vertex stage first): its texture at group 1 binding 2u, and its sampler at 2u + 1 only when
//              the text samples through it (texture(), textureLod()). naga reads no combined image samplers, and keel's shaders
//              filter by hand (Pixels, Level 1), so texelFetch and textureSize read the texture alone
//              (GL_EXT_samplerless_texture_functions).
//   rows       the vertex stage ends with y = -y and z = (z + w) / 2: memory row 0 is the picture's bottom row, as on WebGL, and
//              depth is 0..1. The backend culls with the winding flipped to match. (naga runs with --keep-coordinate-space: by
//              default its SPIR-V reader flips y as well, which would undo this one.)
//   floats     naga writes FLT_MAX as 340282350000000000000000000000000000000f, past FLT_MAX, which Chrome's WGSL parser refuses; it
//              becomes FLT_MAX's exact decimal.
//   arrays     naga writes a std140 float[N] or ivec2[N] as array<f32, N>, which WGSL lays out 4 bytes apart and a uniform buffer
//              refuses; each becomes array<vec4<T>, N> read through .x or .xy, so every offset is std140's again. naga checks the result.
// Output: `export const ahead = { KEY: { vertex, fragment, units, vertex_units, fragment_units, outputs } }`, KEY the FNV-1a 64 keys
// of the vertex and fragment texts, 32 hex digits (gfx.js text_key, the hash ahead.cpp uses); outputs the fragment's colour outputs,
// [{ location, kind }].
import { execFileSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { declared_samplers, text_key } from '../gfx.js'
import { gles_shader_text } from '../gles_text.js'

const glslc = process.env.GLSLC ?? 'glslc'
const naga = process.env.NAGA ?? 'naga'
const args = process.argv.slice(2)
const output = args.find((a) => !a.startsWith('--'))
if (!output) throw new Error('usage: wgsl-ahead.mjs OUT.js [PROGRAMS.json ...] [--keelmesh]')
const programs = []
for (const file of args.filter((a) => !a.startsWith('--') && a !== output)) programs.push(...JSON.parse(readFileSync(file, 'utf8')))
if (args.includes('--keelmesh')) {
  const pairs = [
    ['mesh_vert', 'gbuffer_frag'], ['mesh_vert', 'shadow_frag'], ['fullscreen_vert', 'paint_frag'], ['fullscreen_vert', 'bloom_frag'],
    ['fullscreen_vert', 'bloom_cached_frag'], ['fullscreen_vert', 'bloom_vertical_frag'], ['fullscreen_vert', 'bloom_emission_frag'],
    ['fullscreen_vert', 'bloom_reduce_frag'], ['fullscreen_vert', 'bloom_mask_frag'], ['fullscreen_vert', 'bloom_horizontal_frag'],
    ['volume_vert', 'volume_frag'], ['particle_vert', 'particle_frag'], ['sprite_vert', 'sprite_frag'],
  ]
  for (const [v, f] of pairs) programs.push({ vertex: gles_shader_text(`keelmesh_${v}`), fragment: gles_shader_text(`keelmesh_${f}`), name: `keelmesh_${v} + keelmesh_${f}` })
}

const VARYING = /^[ \t]*((?:flat\s+|smooth\s+|centroid\s+|invariant\s+)*)(in|out)\s+((?:highp\s+|mediump\s+|lowp\s+)?\w+)\s+(\w+)\s*(\[[^\]]*\])?\s*;/gm
const OUTPUT_AT = /layout\s*\(\s*location/
const TEXTURE_OF = { sampler2D: 'texture2D', isampler2D: 'itexture2D', usampler2D: 'utexture2D', sampler2DArray: 'texture2DArray', isampler2DArray: 'itexture2DArray', usampler2DArray: 'utexture2DArray', sampler3D: 'texture3D' }
const SAMPLING = ['texture', 'textureLod', 'textureGrad', 'textureOffset', 'textureLodOffset', 'textureProj', 'textureProjLod']

function places(vertex) {
  const at = new Map()
  let next = 0
  for (const m of vertex.matchAll(VARYING)) if (m[2] === 'out' && !OUTPUT_AT.test(m[0])) at.set(m[4], next++)
  return at
}

/** The Vulkan GLSL for one stage, and which units it samples through. */
function toVulkan(text, kind, at, unit_of) {
  const fragment = kind === 'frag'
  const sampled = new Set()
  let out = text.replace(/^#version 300 es/, '#version 310 es\n#extension GL_EXT_samplerless_texture_functions : require')
  out = out.replace(/\bgl_VertexID\b/g, 'gl_VertexIndex').replace(/\bgl_InstanceID\b/g, 'gl_InstanceIndex')
  out = out.replace(/layout\s*\(\s*std140\s*\)\s*uniform\s+(Keel(?:Vertex|Fragment))/g, (_, name) => `layout(std140, set = 0, binding = ${name === 'KeelVertex' ? 0 : 1}) uniform ${name}`)
  // Which samplers are sampled through (a filtering read): they keep a sampler.
  for (const name of unit_of.keys()) {
    if (new RegExp(`\\b(?:${SAMPLING.join('|')})\\s*\\(\\s*${name}\\b`).test(out)) sampled.add(name)
  }
  const types = new Map()
  out = out.replace(/^[ \t]*uniform\s+((?:highp\s+|mediump\s+|lowp\s+)?)([iu]?sampler\w+)\s+(\w+)\s*;/gm, (_, precision, type, name) => {
    const u = unit_of.get(name)
    // naga 30's SPIR-V reader panics on a 2D array image when the vec2 coordinate type isn't declared before it (it splits the layer
    // off a vec3). These unused globals declare every coordinate type first.
    const first = types.size === 0 ? 'ivec2 keel_ahead_i2; vec2 keel_ahead_f2; ivec3 keel_ahead_i3; vec3 keel_ahead_f3;\n' : ''
    types.set(name, type)
    // Texture and sampler types have no default precision in GLSL ES, where sampler2D has lowp; highp is what desktop drivers and ANGLE run.
    let line = first + `layout(set = 1, binding = ${2 * u}) uniform ${precision || 'highp '}KEEL_TEXTURE_${type} ${name};`
    if (sampled.has(name)) line += `\nlayout(set = 1, binding = ${2 * u + 1}) uniform highp sampler ${name}_ks;`
    return line
  })
  // Every other sampler type (function parameters) becomes its texture type; precision statements keep theirs.
  out = out.replace(/\b([iu]?sampler(?:2D|2DArray|3D))\b/g, (m, type, offset, whole) => {
    const line_start = whole.lastIndexOf('\n', offset) + 1
    return /^\s*precision\b/.test(whole.slice(line_start, offset)) ? m : TEXTURE_OF[type]
  })
  out = out.replace(/KEEL_TEXTURE_(\w+)/g, (_, type) => TEXTURE_OF[type])
  for (const name of sampled) {
    out = out.replace(new RegExp(`\\b(${SAMPLING.join('|')})\\s*\\(\\s*${name}\\b`, 'g'), (_, fn) => `${fn}(${types.get(name)}(${name}, ${name}_ks)`)
  }
  let outputs = 0
  const written = []
  out = out.replace(VARYING, (line, qualifiers, way, type, name, size = '') => {
    if (fragment && way === 'out') {
      const at = OUTPUT_AT.test(line) ? Number(line.match(/location\s*=\s*(\d+)/)[1]) : outputs++
      const bare = type.replace(/^(?:highp|mediump|lowp)\s+/, '')
      written.push({ location: at, kind: /^u/.test(bare) ? 'uint' : /^i/.test(bare) ? 'sint' : 'float' })
      return OUTPUT_AT.test(line) ? line : `layout(location = ${at}) ${qualifiers}${way} ${type} ${name}${size};`
    }
    if (fragment ? way !== 'in' : way !== 'out') return line
    if (!at.has(name)) throw new Error(`varying ${name} has no vertex output`)
    return `layout(location = ${at.get(name)}) ${qualifiers}${way} ${type} ${name}${size};`
  })
  if (!fragment) {
    out = out.replace(/\bvoid\s+main\s*\(\s*\)/, 'void keel_ahead_main()') + '\nvoid main() {\n  keel_ahead_main();\n  gl_Position.y = -gl_Position.y;\n  gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n}\n'
  }
  if (fragment)
    for (const m of text.matchAll(/layout\s*\(\s*location\s*=\s*(\d+)\s*\)\s*out\s+(?:(?:highp|mediump|lowp)\s+)?(\w+)/g))
      written.push({ location: Number(m[1]), kind: /^u/.test(m[2]) ? 'uint' : /^i/.test(m[2]) ? 'sint' : 'float' })
  written.sort((a, b) => a.location - b.location)
  return { text: out, sampled, outputs: written }
}

const dir = mkdtempSync(join(tmpdir(), 'keel-wgsl-'))
const table = {}
const trouble = []
let n = 0
const compile = (text, kind, label) => {
  const source = join(dir, `s${n++}.${kind}`)
  writeFileSync(source, text)
  try {
    execFileSync(glslc, [`-fshader-stage=${kind}`, '--target-env=vulkan1.0', '-O0', '-o', `${source}.spv`, source], { stdio: 'pipe' })
  } catch (e) {
    throw new Error(`glslc, ${label} (${kind}):\n${e.stderr}`)
  }
  try {
    execFileSync(naga, ['--keep-coordinate-space', `${source}.spv`, `${source}.wgsl`], { stdio: 'pipe' })
  } catch (e) {
    throw new Error(`naga, ${label} (${kind}):\n${String(e.stderr).split('\n').filter((l) => !l.includes('RelaxedPrecision')).join('\n')}`)
  }
  const wgsl = widen(readFileSync(`${source}.wgsl`, 'utf8'), label)
  writeFileSync(`${source}.w.wgsl`, wgsl)
  try {
    execFileSync(naga, [`${source}.w.wgsl`], { stdio: 'pipe' })
  } catch (e) {
    throw new Error(`naga, widened, ${label} (${kind}):\n${e.stderr}`)
  }
  return wgsl
}

/** Uniform arrays of scalars and vec2s as arrays of vec4s, std140's stride (see `arrays` above). */
function widen(wgsl, label) {
  wgsl = wgsl.replace(/\b340282350000000000000000000000000000000(\.0*)?f\b/g, '340282346638528859811704183484516925440f')
  for (const [, v, s] of [...wgsl.matchAll(/var<uniform>\s+(\w+)\s*:\s*(\w+)\s*;/g)]) {
    const struct = wgsl.match(new RegExp(`struct ${s} \\{([^}]*)\\}`))
    if (!struct) continue
    const narrow = new Map()
    const body = struct[1].replace(/(\w+): array<(?:(f32|i32|u32)|vec2<(f32|i32|u32)>), (\d+)>/g, (_, name, scalar, pair, n) => {
      narrow.set(name, scalar ? '.x' : '.xy')
      return `${name}: array<vec4<${scalar ?? pair}>, ${n}>`
    })
    if (!narrow.size) continue
    wgsl = wgsl.replace(struct[0], `struct ${s} {${body}}`)
    for (const [name, swizzle] of narrow) {
      const reach = `${v}.${name}`
      let out = '', at = 0
      for (let i = wgsl.indexOf(reach); i >= 0; i = wgsl.indexOf(reach, at)) {
        const after = i + reach.length
        if (/\w/.test(wgsl[after] ?? '')) {
          out += wgsl.slice(at, after), (at = after)
          continue
        }
        if (wgsl[after] !== '[') throw new Error(`${label}: ${reach} read whole, not an element`)
        let depth = 0, j = after
        for (; j < wgsl.length; j++) {
          if (wgsl[j] === '[') depth++
          else if (wgsl[j] === ']' && --depth === 0) break
        }
        out += wgsl.slice(at, j + 1) + swizzle
        at = j + 1
      }
      wgsl = out + wgsl.slice(at)
    }
  }
  return wgsl
}
for (const p of programs) {
  const key = text_key(p.vertex) + text_key(p.fragment)
  if (table[key]) continue
  const label = p.name ?? key
  // Units as gfx_webgl2.js numbers them.
  const unit_of = new Map()
  const vertex_units = [], fragment_units = []
  for (const [text, slots] of [[p.vertex, vertex_units], [p.fragment, fragment_units]])
    for (const name of declared_samplers(text)) {
      if (!unit_of.has(name)) unit_of.set(name, unit_of.size)
      slots.push(unit_of.get(name))
    }
  try {
    const at = places(p.vertex)
    const v = toVulkan(p.vertex, 'vert', at, unit_of)
    const f = toVulkan(p.fragment, 'frag', at, unit_of)
    const vertex = compile(v.text, 'vert', label), fragment = compile(f.text, 'frag', label)
    const units = [...unit_of.keys()].map((name, u) => {
      const decl = (vertex + fragment).match(new RegExp(`@group\\(1\\) @binding\\(${2 * u}\\)\\s*var\\s+\\w+\\s*:\\s*([^;]+);`))
      const type = decl ? decl[1].trim() : null
      return {
        name, texture: 2 * u, sampler: v.sampled.has(name) || f.sampled.has(name) ? 2 * u + 1 : null,
        // (null: neither stage reads it, so naga dropped it and the layout leaves it out.)
        type, kind: type === null ? null : /<u32>/.test(type) ? 'uint' : /<i32>/.test(type) ? 'sint' : 'float', array: type !== null && /array/.test(type),
      }
    })
    table[key] = { name: p.name ?? null, vertex, fragment, units, vertex_units, fragment_units, outputs: f.outputs }
  } catch (e) {
    trouble.push(String(e.message ?? e))
  }
}
rmSync(dir, { recursive: true, force: true })
if (trouble.length) {
  console.error(trouble.join('\n\n'))
  process.exit(1)
}
const text = `// Generated by native/gpu/web/tools/wgsl-ahead.mjs (naga-cli 30.0.1, glslc -O0). Do not edit.\n// GLSL ES programs as WGSL, by text_key(vertex) + text_key(fragment).\nexport const ahead = ${JSON.stringify(table)}\n`
writeFileSync(output, text)
console.log(`${Object.keys(table).length} programs to WGSL, naga-valid, ${text.length} bytes`)
