// Writes src/runtime_dmath.hpp from packages/core/src/dmath.ts, so the engine's maths and Molten's are one source: the
// JS with its types taken off, and the C++ a line-for-line reading of it (fdlibm's C, which it came from, is word
// arithmetic on int32 and doubles, and that's what comes back). Run it when dmath.ts changes.
// Usage: node compiler/tools/dmath_gen.mjs
import { readFileSync, writeFileSync } from 'node:fs'
import { stripTypeScriptTypes } from 'node:module'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const source = readFileSync(join(here, '../../packages/core/src/dmath.ts'), 'utf8')

const uncomment = (text) => text.replace(/\/\*[\s\S]*?\*\//g, '').replace(/^\s*\/\/.*$/gm, '').replace(/\s+\/\/.*$/gm, '').replace(/\n{2,}/g, '\n')

// --- JS: what dmath.ts is, in a closure so its names stay its own. ---
const names = ['dtan', 'datan', 'datan2', 'dexp', 'dlog', 'dlog10', 'dlog2', 'dpow', 'dcbrt', 'dasin', 'dacos', 'dhypot']
const stripped = uncomment(stripTypeScriptTypes(source, { mode: 'strip' })).replace(/^export /gm, '').replace(/^export const DMATH[\s\S]*$/m, '').replace(/^const DMATH[\s\S]*$/m, '').trim()
const js = `const dmath = (() => {\n${stripped}\nreturn { ${names.join(', ')} }\n})()\nconst { ${names.join(', ')} } = dmath\n`

// --- C++. What's kept starts at scalbn, and leaves out sin, cos and the argument reduction molten.hpp already has. ---
const between = (from, to) => {
  const a = source.indexOf(from), b = source.indexOf(to, a)
  if (a < 0 || b < 0) throw new Error(`no ${from} .. ${to}`)
  return source.slice(a, b)
}
let text = uncomment([
  between('const TWO54', 'const S1 ='),
  between('const PIO4 =', '// ---------------------------------------------------------------- sin, cos, tan'),
  between('/** Deterministic Math.tan', '/** Deterministic |v|'),
].join('\n'))

// A word of a double is an int32, and a loop's count is too. The rest are doubles.
const wordy = /hiWord|loWord|to_i32|>>|<<|&|\bfix\(/
function local(init) {
  if (/^(fromWords|withHi|withLo)\(/.test(init.trim())) return 'double'
  if (/loWord/.test(init) && !/hiWord|\|/.test(init)) return 'uint32_t'
  if (/^-?\d+$/.test(init.trim())) return 'int32_t'
  if (wordy.test(init)) return 'int32_t'
  return 'double'
}
const doubles = new Set(['k1', 'dk', 'fw', 's', 'comp'])  // Ints in fdlibm's maths that are doubles in its C.
// Where reading the types alone isn't enough, each one said here and checked to be there.
const swaps = [
  ['double n = remPio2(x);', 'int32_t n = remPio2(x);'],
  ['uint32_t lo = loWord(t) + 0x80000000;', 'uint64_t lo = uint64_t(loWord(t)) + 0x80000000u;'],
  ['t = fromWords(hi, lo & 0xc0000000);', 't = fromWords(uint32_t(hi), uint32_t(lo & 0xc0000000u));'],
  ['if (((hx - 0x3ff00000) | lx) == 0) return datan(y);', 'if ((uint32_t(hx - uint32_t(0x3ff00000)) | lx) == 0) return datan(y);'],
  ['double n = kRemPio2(tx, e0, nx);', 'int32_t n = kRemPio2(tx, e0, nx);'],
  ['double f = new Array<number>(20).fill(0);', 'double f[20] = {};'],
  ['double fq = new Array<number>(20).fill(0);', 'double fq[20] = {};'],
  ['double q = new Array<number>(20).fill(0);', 'double q[20] = {};'],
  ['double iq = new Array<number>(20).fill(0);', 'int32_t iq[20] = {};'],
  ['double tx = [0, 0, 0];', 'double tx[3] = {0, 0, 0};'],
  ['const double Y[] = {0, 0};', 'inline thread_local double Y[2] = {0, 0};'],
  ['inline double remPio2(double x) {', 'inline int remPio2(double x) {'],
  ['inline double kRemPio2(double x, double e0, double nx) {', 'inline int kRemPio2(const double* x, int32_t e0, int32_t nx) {'],
  ['inline double dhypot(double a, double b, double c) {', 'inline double dhypot(double a, double b, double c, bool three) {'],
  ['double j = 0x6b851 - hx;', 'int32_t j = 0x6b851 - hx;'],
  ['int32_t j = ly >>> (52 - k);', 'uint32_t j = ly >> (52 - k);'],
  ['if (uint32_t(((j << (52 - k)) >> 0)) == ly)', 'if (uint32_t(j << (52 - k)) == ly)'],
  ['t = fromWords(sign | (std::floor((hiWord(t) & 0x7fffffff) / 3) + B2), 0);', 't = fromWords(uint32_t(sign) | uint32_t(std::floor((hiWord(t) & 0x7fffffff) / 3.0) + B2), 0);'],
  ['t = fromWords(sign | (std::floor(hx / 3) + B1), 0);', 't = fromWords(uint32_t(sign) | uint32_t(std::floor(hx / 3.0) + B1), 0);'],

  ['double three = c != undefined;', ''],
]

text = text
  .replace(/^export function /gm, 'function ')
  .replace(/\bas const\b/g, '')
  .replace(/\]!/g, ']')
  .replace(/===/g, '==').replace(/!==/g, '!=').replace(/!==/g, '!=')
  .replace(/\bMath\.trunc\(/g, 'std::trunc(').replace(/\bMath\.abs\(/g, 'std::fabs(').replace(/\bMath\.sqrt\(/g, 'std::sqrt(').replace(/\bMath\.floor\(/g, 'std::floor(')
  .replace(/\bInfinity\b/g, 'kInf').replace(/\bNaN\b/g, 'kNaN')
  .replace(/\bHUGE\b/g, 'kHuge')
  .replace(/\(([^()]*(?:\([^()]*\)[^()]*)*)\) \| 0(?![x\d])/g, 'to_i32($1)')
  .replace(/\b(\w+) \| 0(?![x\d])/g, 'to_i32($1)')
  .replace(/([A-Za-z_][A-Za-z_0-9]*) >>> (\d+)/g, '(uint32_t($1) >> $2)')
  .replace(/\((.*?)\) >>> (\d+)/g, '(uint32_t($1) >> $2)')

const ints = new Set(['dscalbn.n', 'kTan.iy'])
{
  // kRemPio2 counts in everything but z, q, f and fw.
  const from = text.indexOf('function kRemPio2'), to = text.indexOf('function remPio2')
  text = text.slice(0, from) + text.slice(from, to).replace(/\b(?:let|const) (jk|jp|jx|jv|q0|j|m|jz|i|k|ih|carry|v)\b( = |: number;)/g, (_, name, rest) => `int32_t ${name}${rest === ' = ' ? ' = ' : ' = 0;'}`).replace(/let n: number;/, 'int32_t n = 0;') + text.slice(to)
}
text = text.replace(/^function (\w+)\((.*?)\): number \{$/gm, (_, name, params) => `inline double ${name}(${params.split(', ').map((p) => {
  const bare = p.split(/\??:/)[0]
  return `${ints.has(`${name}.${bare}`) ? 'int' : 'double'} ${bare}`
}).join(', ')}) {`)
text = text.replace(/^(?:export )?const (\w+) = \(x: number\): number => (.*);$/gm, 'inline double $1(double x) { return $2; }')
text = text.replace(/^const (\w+) = \[([\s\S]*?)\]\s*;?$/gm, 'const double $1[] = {$2};')
text = text.replace(/^const (\w+) = (.*);$/gm, 'constexpr double $1 = $2;')
text = text.replace(/^(\s+)(?:let|const) (\w+): number;$/gm, (_, pad, name) => `${pad}${name.length && /^[a-z]$|^[ijkn]\w?$/.test(name) && !/^[xyzt]$/.test(name) ? 'int32_t' : 'double'} ${name} = 0;`)
text = text.replace(/^(\s+)(for \()?(?:let|const) (\w+) = (.*)$/gm, (line, pad, loop, name, rest) => {
  const init = rest.replace(/;.*$/, '')
  const type = loop ? 'int32_t' : doubles.has(name) ? 'double' : local(init)
  return `${pad}${loop ?? ''}${type} ${name} = ${rest}`
})
for (const [from, to] of swaps) {
  if (!text.includes(from)) throw new Error(`dmath.ts changed: no ${from}`)
  text = text.replace(from, to)
}
text += `
inline double dhypot(double a, double b) { return dhypot(a, b, 0, false); }
inline double dhypot(double a, double b, double c) { return dhypot(a, b, c, true); }
`
const cpp = `namespace dm {
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
inline int32_t hiWord(double x) { return int32_t(uint32_t(std::bit_cast<uint64_t>(x) >> 32)); }
inline uint32_t loWord(double x) { return uint32_t(std::bit_cast<uint64_t>(x)); }
inline double fromWords(uint32_t hi, uint32_t lo) { return std::bit_cast<double>((uint64_t(hi) << 32) | lo); }
inline double withHi(double x, uint32_t hi) { return fromWords(hi, loWord(x)); }
inline double withLo(double x, uint32_t lo) { return fromWords(uint32_t(hiWord(x)), lo); }
inline double copysign(double x, double y) { return withHi(x, (uint32_t(hiWord(x)) & 0x7fffffffu) | (uint32_t(hiWord(y)) & 0x80000000u)); }
template <class T> inline int32_t to_i32(T x) { return int32_t(int64_t(x)); }
${text}
}  // namespace dm
`
const lines = (s) => s.trimEnd().split('\n').map((l) => ` \\\n  ${JSON.stringify(`${l}\n`)}`).join('')
writeFileSync(join(here, '../src/runtime_dmath.hpp'), `// Written by compiler/tools/dmath_gen.mjs from packages/core/src/dmath.ts. Change that, and run it, not this.
#pragma once

#define MOLTEN_DMATH_CPP${lines(cpp)}

#define MOLTEN_DMATH_JS${lines(js)}

#define MOLTEN_DMATH_NAMES "${names.join(', ')}, "
`)
if (process.argv[2]) writeFileSync(process.argv[2], cpp)
