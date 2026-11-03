// Writes melted_cpp and melted_ts: test/melt/numbers.* as melt writes them, and vectors of what the sources answer.
// The vectors come from the original C++ and JS, so each backend is held to the source. Usage: node test/numbers/make-melted.mjs
import { execFileSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const compiler = resolve(here, '../..')
const molten = join(compiler, 'build/molten')
const work = mkdtempSync(join(tmpdir(), 'melted-'))
const small = { u8: [0, 1, 2, 100, 255], i8: [0, 1, -1, 100, -128], u16: [0, 1, 255, 1000, 65535], i16: [0, 1, -1, 1000, -32768], i32: [0, 1, -1, 300, 100000], u32: [0, 1, 300, 1000000, 4294967295], i64: [0, 1, -1, 1000000], u64: [0, 1, 4294967295], f64: [0, 1, -1, 0.5, 2.5, 300], f32: [0, 1, 0.5], bool: [false, true] }
const rows = (params) => {
  let out = [[]]
  for (const p of params) out = out.flatMap((r) => small[p.type].map((v) => [...r, v]))
  return out.slice(0, 40)
}
const defined = (line) => !line.startsWith('counted 4294967295')  // Its int count overflows, so the source has no answer.
const real = (v) => (Number.isNaN(v) ? 'nan' : v === Infinity ? 'inf' : v === -Infinity ? '-inf' : Object.is(v, -0) ? '-0' : String(v))

function melted(rule, source) {
  const out = join(work, rule)
  execFileSync(molten, ['melt', source, '--module', rule, '-o', out], { encoding: 'utf8' })
  const report = JSON.parse(readFileSync(join(out, `${rule}.melt.json`), 'utf8'))
  const fns = report.functions.filter((f) => f.status === 'converted' && f.params.every((p) => p.type in small) && (f.returns in small))
  const keep = new Set(fns.map((f) => f.name))
  // Only what numbers reach: a stub or a list has no place in a vector rule.
  const mol = readFileSync(join(out, `${rule}.mol`), 'utf8').replace(/^use stubs\n\n?/m, '')
  const blocks = mol.split(/\n(?=fn |type |const )/)
  const kept = blocks.filter((b) => {
    const name = b.match(/^fn (\w+)\(/)?.[1]
    if (!name) return true
    return keep.has(name) || keep.has(name.replace(/_turn\d*$/, ''))
  })
  return { fns, text: `// Rule: melted code gives what its source gives, on each backend. Written by make-melted.mjs.\n${kept.join('\n').replace(/^\/\/ Melted.*\n\n?/, '')}` }
}

function cppAnswers(fns) {
  const lines = fns.flatMap((f) => rows(f.params).map((r) => {
    const args = r.map((v, k) => `(${{ u8: 'uint8_t', i8: 'int8_t', u16: 'uint16_t', i16: 'int16_t', i32: 'int32_t', u32: 'uint32_t', i64: 'int64_t', u64: 'uint64_t', f64: 'double', f32: 'float', bool: 'bool' }[f.params[k].type]})${v}`).join(', ')
    return `show("${f.name} ${r.map(real).join(' ')} -> ", ${f.name}(${args}));`
  }))
  const file = join(work, 'answers.cpp')
  writeFileSync(file, `#include <cstdint>\n#include <cstdio>\n#include <cmath>\n#include <vector>\n#include "${join(here, '../melt/numbers.cpp')}"\n
static void show(const char* s, double v) { if (std::isnan(v)) printf("%snan\\n", s); else if (std::isinf(v)) printf("%s%sinf\\n", s, v < 0 ? "-" : ""); else if (v == 0 && std::signbit(v)) printf("%s-0\\n", s); else printf("%s%.17g\\n", s, v); }
static void show(const char* s, float v) { show(s, (double)v); }
static void show(const char* s, bool v) { printf("%s%s\\n", s, v ? "true" : "false"); }
template <class T> static void show(const char* s, T v) { printf("%s%lld\\n", s, (long long)v); }
static void show(const char* s, unsigned long v) { printf("%s%lu\\n", s, v); }
static void show(const char* s, unsigned long long v) { printf("%s%llu\\n", s, v); }
int main() {\n${lines.join('\n')}\n}\n`)
  execFileSync('clang++', ['-std=c++20', '-w', '-fwrapv', '-ffp-contract=off', file, '-o', join(work, 'answers')])
  return execFileSync(join(work, 'answers'), { encoding: 'utf8' }).trim().split('\n')
}

const c = melted('melted_cpp', join(here, '../melt/numbers.cpp'))
writeFileSync(join(here, 'melted_cpp.mol'), c.text)
const reals = c.fns.filter((f) => [...f.params.map((p) => p.type), f.returns].some((t) => t === 'f64' || t === 'f32' || t === 'i64' || t === 'u64')).map((f) => f.name)
reals.push('counted')  // A cut has no fold over a call.
writeFileSync(join(here, 'melted_cpp.vec'), `# Rule: melted code gives what its C++ source gives.\n# no-cut: ${reals.join(' ')}\n${cppAnswers(c.fns).filter(defined).join('\n')}\n`)

const t = melted('melted_ts', join(here, '../melt/numbers.ts'))
writeFileSync(join(here, 'melted_ts.mol'), t.text)
writeFileSync(join(work, 'ans.mjs'), `import * as S from ${JSON.stringify(pathToFileURL(join(here, '../melt/numbers.ts')).href)}
const fns = ${JSON.stringify(t.fns.map((f) => ({ name: f.name, rows: rows(f.params) })))}
const real = ${real}
for (const f of fns) for (const r of f.rows) console.log(f.name, ...r.map(real), '->', real(S[f.name](...r)))\n`)
const answers = execFileSync('node', [...(process.allowedNodeEnvironmentFlags.has('--experimental-transform-types') ? ['--experimental-transform-types'] : []), '--no-warnings', join(work, 'ans.mjs')], { encoding: 'utf8' }).trim().replace(/ {2,}/g, ' ')
writeFileSync(join(here, 'melted_ts.vec'), `# Rule: melted code gives what its JS source gives.\n# no-cut: ${t.fns.map((f) => f.name).join(' ')}\n${answers}\n`)
rmSync(work, { recursive: true, force: true })
