// Writes the conversion rules, .mol and .vec, from a model in exact BigInt that shares nothing with the compiler.
// Run it by hand: node compiler/test/numbers/make-words.mjs. One rule a word family, each conversion its own fn.
import { writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const INTS = { u8: [8, false], i8: [8, true], u16: [16, false], i16: [16, true], u32: [32, false], i32: [32, true], u64: [64, false], i64: [64, true] }
const FIXED = { q8: 8, q4: 4 }
const REALS = ['f32', 'f64']
const intNames = Object.keys(INTS)
const fit = (v, [bits, signed]) => (signed ? BigInt.asIntN(bits, v) : BigInt.asUintN(bits, v))
const limits = ([bits, signed]) => (signed ? [-(1n << BigInt(bits - 1)), (1n << BigInt(bits - 1)) - 1n] : [0n, (1n << BigInt(bits)) - 1n])
const stop = (v, [lo, hi]) => (v < lo ? lo : v > hi ? hi : v)
const FIX = [16, true]
const fixedLimits = limits(FIX)

function intEdges(name) {
  const [bits, signed] = INTS[name]
  const [lo, hi] = limits(INTS[name])
  const out = new Set([lo, hi, lo + 1n, hi - 1n, 0n, 1n, 2n, 100n, 127n, 128n, 255n, 256n, 2047n, 2048n, 32767n, 32768n, 65535n, 65536n, 2147483647n, 2147483648n, 4294967295n, 4294967296n, -1n, -2n, -128n, -129n, -2049n, -32768n, -32769n, -2147483648n, -2147483649n, 9007199791611905n, 1152921573326323713n, -9007199791611905n])
  return [...out].filter((v) => v >= lo && v <= hi)
}
const reals = (type) => {
  const raw = [0, -0, 1, -1, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, 0.25, -0.25, 0.75, -0.75, 127.5, -128.5, 127.99609375, 128, -128, 255.5, 256, 15.5, 2047.96875, 2048, -2048, 32767.5, -32768.5, 65535.5, 2147483647.5, -2147483648.5, 4294967295.5, 1e10, -1e10, 2 ** 53, 2 ** 63, -(2 ** 63), 2 ** 64, -(2 ** 64), 1e30, -1e30, NaN, Infinity, -Infinity]
  if (type === 'f64') raw.push(1e300, -1e300, 2 ** -60, 16777217)
  return [...new Set(raw.map((v) => (type === 'f32' ? Math.fround(v) : v)).map((v) => (Object.is(v, -0) ? '-0' : String(v))))]
}
const fixedRaw = [-32768, -32767, -4096, -257, -256, -255, -129, -128, -127, -24, -17, -16, -15, -8, -7, -1, 0, 1, 7, 8, 9, 15, 16, 17, 24, 127, 128, 129, 255, 256, 257, 4095, 4096, 32767]
const realText = (v) => (Number.isNaN(v) ? 'nan' : v === Infinity ? 'inf' : v === -Infinity ? '-inf' : Object.is(v, -0) ? '-0' : String(v))
const number = (t) => (t === 'nan' ? NaN : t === 'inf' ? Infinity : t === '-inf' ? -Infinity : t === '-0' ? -0 : Number(t))

const wholeOf = {
  trunc: (x) => Math.trunc(x),
  floor: (x) => Math.floor(x),
  ceil: (x) => Math.ceil(x),
  round: (x) => { const d = Math.floor(x); return x - d >= 0.5 ? d + 1 : d },
}
const bigOf = (x) => BigInt(Object.is(x, -0) ? 0 : x)
function nearStep(x, frac) {
  const scaled = x * 2 ** frac
  if (!Number.isFinite(scaled)) return 0n
  let whole = Math.trunc(scaled)
  if (Math.abs(scaled - whole) >= 0.5) whole += scaled < 0 ? -1 : 1
  return bigOf(whole)
}
function stepDown(raw, by, word) {
  const unit = 1n << BigInt(by), half = unit >> 1n, down = raw >> BigInt(by), rest = raw - (down << BigInt(by))
  if (word === 'floor') return down
  if (word === 'ceil') return rest !== 0n ? down + 1n : down
  if (word === 'trunc') return raw < 0n && rest !== 0n ? down + 1n : down
  if (word === 'round') return rest >= half ? down + 1n : down
  return (raw < 0n ? rest > half : rest >= half) ? down + 1n : down
}
// A whole number to f32, rounded once, ties to even.
function f32OfBig(v) {
  const negative = v < 0n
  let m = negative ? -v : v
  if (m < (1n << 24n)) return Math.fround(Number(v))
  const size = m.toString(2).length, by = BigInt(size - 24)
  let top = m >> by
  const rest = m - (top << by), half = 1n << (by - 1n)
  if (rest > half || (rest === half && (top & 1n) === 1n)) top += 1n
  const out = Number(top) * 2 ** Number(by)
  return negative ? -out : out
}

class Rule {
  constructor(name, about) { this.name = name; this.about = about; this.fns = []; this.lines = []; this.noCut = [] }
  fn(name, type, to, word, body, cases) {
    this.fns.push(`fn ${name}(x: ${type}) -> ${to} {\n  return ${body}\n}\n`)
    for (const [input, want] of cases) this.lines.push(`${name} ${input} -> ${want}`)
  }
  save() {
    writeFileSync(join(here, `${this.name}.mol`), `// ${this.about}\nmodule ${this.name}\n\n${this.fns.join('\n')}`)
    writeFileSync(join(here, `${this.name}.vec`), [`# Rule: ${this.about}`, ...this.lines, ''].join('\n'))
  }
}
const short = (w, from, to) => `${w}_${to}_of_${from}`
const raws = fixedRaw.map(BigInt)
const inFixed = (raw, type) => raw

// wrap: the low bits. Between whole numbers, whole number to fixed point, and fixed point up a scale.
{
  const r = new Rule('cast_wrap', 'wrap keeps the low bits, for every pair of widths.')
  for (const from of intNames) {
    for (const to of intNames) r.fn(short('w', from, to), from, to, 'wrap', `${to}(x, wrap)`, intEdges(from).map((v) => [v, fit(v, INTS[to])]))
    for (const [q, frac] of Object.entries(FIXED)) r.fn(short('w', from, q), from, q, 'wrap', `${q}(x, wrap)`, intEdges(from).map((v) => [v, fit(v * (1n << BigInt(frac)), FIX)]))
  }
  r.fn('w_q8_of_q4', 'q4', 'q8', 'wrap', 'q8(x, wrap)', raws.map((v) => [v, fit(v * 16n, FIX)]))
  r.save()
}

// clamp: stops at the ends of the type, from anything to anything that isn't real.
{
  const r = new Rule('cast_clamp', 'clamp stops at the ends of the type. NaN gives 0, and a fraction goes the way the same pair does with no word.')
  for (const from of intNames) {
    for (const to of intNames) r.fn(short('c', from, to), from, to, 'clamp', `${to}(x, clamp)`, intEdges(from).map((v) => [v, stop(v, limits(INTS[to]))]))
    for (const [q, frac] of Object.entries(FIXED)) r.fn(short('c', from, q), from, q, 'clamp', `${q}(x, clamp)`, intEdges(from).map((v) => [v, stop(v * (1n << BigInt(frac)), fixedLimits)]))
  }
  for (const [q, frac] of Object.entries(FIXED)) {
    for (const to of intNames) r.fn(short('c', q, to), q, to, 'clamp', `${to}(x, clamp)`, raws.map((v) => [v, stop(v >> BigInt(frac), limits(INTS[to]))]))
  }
  r.fn('c_q8_of_q4', 'q4', 'q8', 'clamp', 'q8(x, clamp)', raws.map((v) => [v, stop(v * 16n, fixedLimits)]))
  r.fn('c_q4_of_q8', 'q8', 'q4', 'clamp', 'q4(x, clamp)', raws.map((v) => [v, v >> 4n]))
  for (const from of REALS) {
    for (const to of intNames) {
      const [lo, hi] = limits(INTS[to])
      r.fn(short('c', from, to), from, to, 'clamp', `${to}(x, clamp)`, reals(from).map((t) => {
        const x = number(t)
        if (Number.isNaN(x)) return [t, 0n]
        if (x === Infinity) return [t, hi]
        if (x === -Infinity) return [t, lo]
        return [t, stop(bigOf(Math.trunc(x)), [lo, hi])]
      }))
    }
    for (const [q, frac] of Object.entries(FIXED)) {
      r.fn(short('c', from, q), from, q, 'clamp', `${q}(x, clamp)`, reals(from).map((t) => {
        const x = number(t)
        if (Number.isNaN(x)) return [t, 0n]
        const scaled = x * 2 ** frac
        return [t, scaled >= 32767 ? 32767n : scaled <= -32768 ? -32768n : fit(nearStep(x, frac), FIX)]
      }))
    }
  }
  r.save()
}

// trunc, floor, ceil and round: a real or fixed point to a whole number. Past the type it wraps, and NaN and infinity give 0.
{
  const r = new Rule('cast_whole', 'trunc, floor, ceil and round pick a whole number, then wrap to the type. NaN and infinity give 0.')
  for (const word of Object.keys(wholeOf)) {
    for (const to of intNames) {
      for (const from of REALS) {
        r.fn(short(word, from, to), from, to, word, `${to}(x, ${word})`, reals(from).map((t) => {
          const x = number(t)
          return [t, Number.isFinite(x) ? fit(bigOf(wholeOf[word](x)), INTS[to]) : 0n]
        }))
      }
      for (const [q, frac] of Object.entries(FIXED)) r.fn(short(word, q, to), q, to, word, `${to}(x, ${word})`, raws.map((v) => [v, fit(stepDown(v, frac, word), INTS[to])]))
    }
  }
  r.save()
}

// near: the nearest value the type holds.
{
  const r = new Rule('cast_near', 'near is the nearest value the type holds: to a real by IEEE, to a step with halves away from zero.')
  for (const from of intNames) {
    const wideInt = INTS[from][0] === 64
    r.fn(short('n', from, 'f32'), from, 'f32', 'near', 'f32(x, near)', intEdges(from).map((v) => [v, realText(wideInt ? f32OfBig(v) : Math.fround(Number(v)))]))
    r.fn(short('n', from, 'f64'), from, 'f64', 'near', 'f64(x, near)', intEdges(from).map((v) => [v, realText(Number(v))]))
  }
  r.fn('n_f32_of_f64', 'f64', 'f32', 'near', 'f32(x, near)', reals('f64').map((t) => [t, realText(Math.fround(number(t)))]))
  r.fn('n_f64_of_f32', 'f32', 'f64', 'near', 'f64(x, near)', reals('f32').map((t) => [t, t]))
  for (const [q, frac] of Object.entries(FIXED)) {
    for (const to of REALS) r.fn(short('n', q, to), q, to, 'near', `${to}(x, near)`, raws.map((v) => [v, realText(Number(v) / 2 ** frac)]))
    for (const from of REALS) r.fn(short('n', from, q), from, q, 'near', `${q}(x, near)`, reals(from).map((t) => [t, fit(nearStep(number(t), frac), FIX)]))
  }
  r.fn('n_q4_of_q8', 'q8', 'q4', 'near', 'q4(x, near)', raws.map((v) => [v, stepDown(v, 4, 'near')]))
  r.fn('f_q4_of_q8', 'q8', 'q4', 'floor', 'q4(x, floor)', raws.map((v) => [v, v >> 4n]))
  r.save()
}

// known: in a shipped build it's what the same pair does with no check.
{
  const r = new Rule('cast_known', 'known, shipped, does what the first word for that pair does, with no check.')
  for (const from of intNames) for (const to of intNames) r.fn(short('k', from, to), from, to, 'known', `${to}(x, known)`, intEdges(from).map((v) => [v, fit(v, INTS[to])]))
  for (const from of REALS) {
    for (const to of intNames) r.fn(short('k', from, to), from, to, 'known', `${to}(x, known)`, reals(from).map((t) => { const x = number(t); return [t, Number.isFinite(x) ? fit(bigOf(Math.trunc(x)), INTS[to]) : 0n] }))
    r.fn(short('k', from, 'q8'), from, 'q8', 'known', 'q8(x, known)', reals(from).map((t) => [t, fit(nearStep(number(t), 8), FIX)]))
  }
  for (const to of intNames) r.fn(short('k', 'q8', to), 'q8', to, 'known', `${to}(x, known)`, raws.map((v) => [v, fit(v >> 8n, INTS[to])]))
  r.fn('k_q8_of_q4', 'q4', 'q8', 'known', 'q8(x, known)', raws.map((v) => [v, fit(v * 16n, FIX)]))
  r.fn('k_q4_of_q8', 'q8', 'q4', 'known', 'q4(x, known)', raws.map((v) => [v, v >> 4n]))
  r.save()
}
