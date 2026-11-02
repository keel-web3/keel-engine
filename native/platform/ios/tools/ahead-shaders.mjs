#!/usr/bin/env node
// Compiles GLSL ES text to MSL ahead of time, so a phone runs passes written for the GL backend with no GLSL on it.
//   node ahead-shaders.mjs PROGRAMS.json OUT.inc [--spirv]
// --spirv keeps SPIR-V for SDL's Vulkan instead, with the same flip of clip y and remap of clip z done in the vertex stage.
// PROGRAMS.json is what keel_app_capture wrote: [{"vertex": text, "fragment": text, "names": ["keelmesh_mesh_vert", ...]}].
// Bindings follow SDL's rules, as native/tools/shaders.mjs does. The optimiser stays off: it fuses multiply-adds.
import { execFileSync, spawnSync } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { homedir, tmpdir } from 'node:os'
import { join } from 'node:path'

const glslc = process.env.GLSLC ?? 'glslc'
const spirvCross = process.env.SPIRV_CROSS ?? 'spirv-cross'
const [input, output, mode] = process.argv.slice(2)
if (!output) throw new Error('usage: ahead-shaders.mjs PROGRAMS.json OUT.inc [--spirv]')
const spirv = mode === '--spirv'
// spirv-val: named, on the path, or the Android NDK's.
const ndkVal = join(homedir(), 'Library/Android/sdk/ndk/28.2.13676358/shader-tools/darwin-x86_64/spirv-val')
const spirvVal = process.env.SPIRV_VAL ?? (spawnSync('spirv-val', ['--version']).status === 0 ? 'spirv-val' : existsSync(ndkVal) ? ndkVal : null)
if (spirv && !spirvVal) throw new Error('spirv-val is needed for --spirv: put it on the path or set SPIRV_VAL')
const programs = JSON.parse(readFileSync(input, 'utf8'))

// FNV-1a, 64 bits, as ahead.cpp finds a text by it.
export const key = (text) => {
  let h = 0xcbf29ce484222325n
  for (const byte of Buffer.from(text, 'utf8')) h = ((h ^ BigInt(byte)) * 0x100000001b3n) & 0xffffffffffffffffn
  return h
}

const VARYING = /^[ \t]*((?:flat\s+|smooth\s+|centroid\s+|invariant\s+)*)(in|out)\s+((?:highp\s+|mediump\s+|lowp\s+)?\w+)\s+(\w+)\s*(\[[^\]]*\])?\s*;/gm
const OUTPUT_AT = /layout\s*\(\s*location/

// Where each varying goes. The vertex stage names them, and the fragment stage finds them by name.
function places(vertex) {
  const at = new Map()
  let next = 0
  for (const m of vertex.matchAll(VARYING)) {
    if (m[2] === 'out' && !OUTPUT_AT.test(m[0])) at.set(m[4], next++)
  }
  return at
}

function toVulkan(text, stage, at) {
  const fragment = stage === 'frag'
  const samplers = []
  let out = text.replace(/^#version 300 es/, '#version 310 es')
  out = out.replace(/\bgl_VertexID\b/g, 'gl_VertexIndex').replace(/\bgl_InstanceID\b/g, 'gl_InstanceIndex')
  out = out.replace(/layout\s*\(\s*std140\s*\)\s*uniform\s+(Keel(?:Vertex|Fragment))/g, (_, name) => `layout(std140, set = ${name === 'KeelVertex' ? 1 : 3}, binding = 0) uniform ${name}`)
  out = out.replace(/^[ \t]*uniform\s+((?:highp\s+|mediump\s+|lowp\s+)?[iu]?sampler\w+)\s+(\w+)\s*;/gm, (_, type, name) => {
    samplers.push(name)
    return `layout(set = ${fragment ? 2 : 0}, binding = ${samplers.length - 1}) uniform ${type} ${name};`
  })
  let outputs = 0
  out = out.replace(VARYING, (line, qualifiers, way, type, name, size = '') => {
    if (fragment && way === 'out') return `layout(location = ${outputs++}) ${qualifiers}${way} ${type} ${name}${size};`
    if (fragment ? way !== 'in' : way !== 'out') return line
    if (!at.has(name)) throw new Error(`varying ${name} has no vertex output`)
    return `layout(location = ${at.get(name)}) ${qualifiers}${way} ${type} ${name}${size};`
  })
  if (spirv && !fragment) {
    // What spirv-cross's --flip-vert-y and --fixup-clipspace do for MSL, as the stage's last step.
    out = out.replace(/\bvoid\s+main\s*\(\s*\)/, 'void keel_ahead_main()') + '\nvoid main() {\n  keel_ahead_main();\n  gl_Position.y = -gl_Position.y;\n  gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n}\n'
  }
  return { text: out, samplers }
}

const dir = mkdtempSync(join(tmpdir(), 'keel-ahead-'))
const done = new Map()
const stage = (text, kind, at, names) => {
  const id = key(text)
  if (done.has(id)) {
    done.get(id).names.push(...names)
    return
  }
  const vulkan = toVulkan(text, kind, at)
  const source = join(dir, `s${done.size}.${kind}`)
  const spv = `${source}.spv`
  writeFileSync(source, vulkan.text)
  try {
    execFileSync(glslc, [`-fshader-stage=${kind}`, '--target-env=vulkan1.0', '-o', spv, source], { stdio: 'pipe' })
  } catch (e) {
    throw new Error(`${e.stderr}\n${vulkan.text.slice(0, 600)}`)
  }
  let msl = null
  let bytes = null
  if (spirv) {
    execFileSync(spirvVal, ['--target-env', 'vulkan1.0', spv], { stdio: 'pipe' })
    bytes = readFileSync(spv)
  } else {
    const flips = kind === 'vert' ? ['--flip-vert-y', '--fixup-clipspace'] : []
    msl = execFileSync(spirvCross, ['--msl', '--msl-version', '20100', '--msl-decoration-binding', ...flips, spv], { encoding: 'utf8', maxBuffer: 1 << 26 })
  }
  done.set(id, { id, msl, bytes, samplers: vulkan.samplers, uniforms: /uniform\s+Keel(Vertex|Fragment)/.test(vulkan.text), names: [...names] })
}

for (const p of programs) {
  const at = places(p.vertex)
  stage(p.vertex, 'vert', at, p.vertexName ? [p.vertexName] : [])
  stage(p.fragment, 'frag', at, p.fragmentName ? [p.fragmentName] : [])
}
rmSync(dir, { recursive: true, force: true })

const lines = ['// Generated by native/platform/ios/tools/ahead-shaders.mjs. Do not edit.', '']
const all = [...done.values()]
all.forEach((s, i) => {
  if (s.msl !== null) lines.push(`const char kMsl${i}[] = R"KEELMSL(${s.msl})KEELMSL";`)
  if (s.bytes !== null) {
    lines.push(`const unsigned char kSpv${i}[] = {`)
    for (let at = 0; at < s.bytes.length; at += 24) lines.push(`  ${[...s.bytes.subarray(at, at + 24)].join(',')},`)
    lines.push('};')
  }
  lines.push(`const char* const kSamplers${i}[] = {${[...s.samplers.map((n) => JSON.stringify(n)), 'nullptr'].join(', ')}};`)
})
lines.push('const AheadEntry kAhead[] = {')
const code = (s, i) => (s.bytes !== null ? `nullptr, kSpv${i}, sizeof(kSpv${i})` : `kMsl${i}, nullptr, 0`)
all.forEach((s, i) => lines.push(`  {0x${s.id.toString(16)}ull, ${code(s, i)}, kSamplers${i}, ${s.samplers.length}, ${s.uniforms ? 1 : 0}},`))
lines.push('};', '')
writeFileSync(output, lines.join('\n'))
console.log(`${all.length} shaders compiled ahead${spirv ? ' as SPIR-V, spirv-val clean' : ''}, from ${programs.length} programs`)
