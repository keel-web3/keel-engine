// Writes maths_int.vec from an exact BigInt model, and maths_d.mol and .vec from packages/core/src/dmath.ts: all the
// inputs KEEL's own suites use, then seeded ones until each fn has 512. Run by hand: node compiler/test/numbers/make-maths.mjs.
import { readFileSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import * as dmath from '../../../packages/core/src/dmath.ts'

const here = dirname(fileURLToPath(import.meta.url))
const fit = (v, bits, signed) => (signed ? BigInt.asIntN(bits, v) : BigInt.asUintN(bits, v))

// --- Whole numbers. ---
{
  const WIDTHS = { u8: [8, false], i8: [8, true], u16: [16, false], i16: [16, true], u32: [32, false], i32: [32, true], u64: [64, false], i64: [64, true] }
  const edges = (bits, signed) => {
    const out = new Set([0n, 1n, 2n, 3n, 7n, 100n, 127n, 128n, -1n, -2n, -7n, -128n])
    for (const b of [bits - 1, bits]) for (const d of [-1n, 0n, 1n]) { out.add((1n << BigInt(b)) + d); out.add(-(1n << BigInt(b)) + d) }
    return [...new Set([...out].map((v) => fit(v, bits, signed)))]
  }
  const lines = ['# Rule: div is toward zero and rem takes the sign of what is divided, by 0 both give 0, the lowest value by -1 wraps, and clz and rotl work at the type\'s width.']
  lines.push(`# no-cut: big div_i64 rem_i64 div_u64 rem_u64 clz_i64 clz_u64 rotl_i64 rotl_u64 bits_f64 bits_f32 bits_back bits_back32 bits_sign bits_unsign`)
  lines.push(`big -> ${(1n << 63n) - 1n}`)
  for (const [t, [bits, signed]] of Object.entries(WIDTHS)) {
    const has = (kind) => (kind === 'div' ? t !== '' : kind === 'rem' ? t !== 'u8' : true)
    for (const a of edges(bits, signed)) {
      for (const b of edges(bits, signed)) {
        const d = b === 0n ? 0n : fit(a / b, bits, signed), r = b === 0n ? 0n : fit(a % b, bits, signed)
        if (has('div')) lines.push(`div_${t} ${a} ${b} -> ${d}`)
        if (has('rem')) lines.push(`rem_${t} ${a} ${b} -> ${r}`)
      }
      const u = BigInt.asUintN(bits, a)
      if (t !== 'i16') lines.push(`clz_${t} ${a} -> ${bits - (u === 0n ? 0 : u.toString(2).length)}`)
      if (t !== 'i16') {
        for (const n of [0, 1, 3, bits - 1, bits, bits + 1, 33, -1, -bits]) {
          const by = BigInt(BigInt.asUintN(32, BigInt(n)) & BigInt(bits - 1))
          lines.push(`rotl_${t} ${a} ${n} -> ${fit((u << by) | (u >> (BigInt(bits) - by)), bits, signed)}`)
        }
      }
    }
  }
  for (const a of [-1000n, -999n, -8n, -7n, -1n, 0n, 1n, 6n, 7n, 1000n]) {
    for (const b of [1n, 2n, 3n, 7n]) lines.push(`div_range ${a} ${b} -> ${a / b}`, `rem_range ${a} ${b} -> ${a % b}`)
  }
  const buffer = new DataView(new ArrayBuffer(8))
  for (const x of [0, -0, 1, -1, 0.1, 1e300, 5e-324, Infinity, -Infinity]) {
    buffer.setFloat64(0, x)
    lines.push(`bits_f64 ${Object.is(x, -0) ? '-0' : x === Infinity ? 'inf' : x === -Infinity ? '-inf' : String(x)} -> ${buffer.getBigUint64(0)}`)
    lines.push(`bits_back ${buffer.getBigUint64(0)} -> ${Object.is(x, -0) ? '-0' : x === Infinity ? 'inf' : x === -Infinity ? '-inf' : String(x)}`)
  }
  for (const x of [0, -0, 1, -1, 0.5, Infinity]) {
    buffer.setFloat32(0, x)
    const spelled = Object.is(x, -0) ? '-0' : x === Infinity ? 'inf' : String(x)
    lines.push(`bits_f32 ${spelled} -> ${buffer.getUint32(0)}`, `bits_back32 ${buffer.getUint32(0)} -> ${spelled}`)
  }
  lines.push('bits_sign 4294967295 -> -1', 'bits_sign 2147483648 -> -2147483648', 'bits_unsign -1 -> 18446744073709551615')
  writeFileSync(join(here, 'maths_int.vec'), `${lines.join('\n')}\n`)
}

// --- dmath. ---
{
  const FNS = { sin: 1, cos: 1, tan: 1, atan: 1, atan2: 2, exp: 1, log: 1, log2: 1, log10: 1, pow: 2, cbrt: 1, asin: 1, acos: 1, hypot: 2, hypot3: 3 }
  const seen = Object.fromEntries(Object.keys(FNS).map((f) => [f, []]))
  const fromHex = (h) => { if (!/^[0-9a-f]+$/.test(h)) return { nan: NaN, inf: Infinity, "-inf": -Infinity }[h]; const v = new DataView(new ArrayBuffer(8)); v.setBigUint64(0, BigInt(`0x${h}`)); return v.getFloat64(0) }
  for (const suite of ['dmath-built', 'dmath-table']) {
    for (const line of readFileSync(join(here, `../../../vectors/suites/${suite}.vec`), 'utf8').split('\n')) {
      const m = line.match(/^dmath\.(\w+) ((?:d:\w+ ?)+)= /)
      if (!m) continue
      const inputs = m[2].trim().split(' ').map((d) => fromHex(d.slice(2)))
      const name = m[1] === 'hypot' && inputs.length === 3 ? 'hypot3' : m[1]
      // Past 2^19 pi/2, dsin and dcos stop on purpose. Every other input stays.
      if ((name === 'sin' || name === 'cos') && Math.abs(inputs[0]) > 823549.6) continue
      if (name in FNS && inputs.length === FNS[name]) seen[name].push(inputs)
    }
  }
  // mulberry32, so the file comes out the same each time.
  let state = 0x9e3779b9
  const random = () => { state = (state + 0x6d2b79f5) | 0; let t = Math.imul(state ^ (state >>> 15), 1 | state); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296 }
  const pick = () => { const r = random(); if (r < 0.5) return (random() - 0.5) * 20; if (r < 0.7) return random(); if (r < 0.8) return random() * 1e6; if (r < 0.9) return Math.exp((random() - 0.5) * 80); return -Math.exp((random() - 0.5) * 80) }
  const real = (x) => (Number.isNaN(x) ? 'nan' : x === Infinity ? 'inf' : x === -Infinity ? '-inf' : Object.is(x, -0) ? '-0' : String(x))
  const lines = ['# Rule: dmath gives the bits of packages/core/src/dmath.ts on every backend with doubles.']
  const source = []
  const names = Object.keys(FNS).map((f) => `m_${f}`)
  lines.push(`# no-cut: ${names.join(' ')}`)
  for (const [f, count] of Object.entries(FNS)) {
    const params = ['a', 'b', 'c'].slice(0, count)
    source.push(`fn m_${f}(${params.map((p) => `${p}: f64`).join(', ')}) -> f64 {\n  return d${f.replace('3', '')}(${params.join(', ')})\n}\n`)
    const take = seen[f]
    while (take.length < 512) {
      const inputs = Array.from({ length: count }, pick)
      if (!(f === 'sin' || f === 'cos') || Math.abs(inputs[0]) < 823549) take.push(inputs)
    }
    const call = dmath[`d${f.replace('3', '')}`]
    for (const inputs of take) lines.push(`m_${f} ${inputs.map(real).join(' ')} -> ${real(call(...inputs))}`)
  }
  writeFileSync(join(here, 'maths_d.mol'), `module maths_d\n\n${source.join('\n')}`)
  writeFileSync(join(here, 'maths_d.vec'), `${lines.join('\n')}\n`)
}
