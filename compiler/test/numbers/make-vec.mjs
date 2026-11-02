// Writes the numbers .vec files from a model in exact BigInt, which shares nothing with the compiler. Run it by hand:
// node compiler/test/numbers/make-vec.mjs. The .vec files are what's checked in and what the runner reads.
import { readFileSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const WIDTHS = [['u8', 8, false], ['i8', 8, true], ['u16', 16, false], ['i16', 16, true], ['u32', 32, false], ['i32', 32, true], ['u64', 64, false], ['i64', 64, true]]
const fit = (v, bits, signed) => (signed ? BigInt.asIntN(bits, v) : BigInt.asUintN(bits, v))
function edges(bits, signed) {
  const out = new Set([0n, 1n, 2n, 3n, 5n, 7n, 100n, 200n, 255n, 256n, 1000n, 32767n, 32768n, 46341n, 65535n, 70000n, 2147483647n, 2147483648n, 4294967295n, (1n << 62n) + 1n])
  for (const b of [bits - 2, bits - 1, bits]) { out.add((1n << BigInt(b)) - 1n); out.add(1n << BigInt(b)); out.add(-(1n << BigInt(b))) }
  for (const v of [-1n, -2n, -5n, -128n, -1000n]) out.add(v)
  return [...new Set([...out].map((v) => fit(v, bits, signed)))]
}
const file = (name, head, lines) => writeFileSync(join(here, `${name}.vec`), [...head, ...lines, ''].join('\n'))
const types = (fn) => WIDTHS.map(([t, bits, signed]) => fn(t, bits, signed))

// shift_count: the count wraps to the width. Left keeps the low bits, right drags the sign in.
{
  const lines = []
  for (const [t, bits, signed] of WIDTHS) {
    const w = BigInt(bits)
    for (const a of edges(bits, signed)) {
      for (const n of [0n, 1n, 3n, w - 1n, w, w + 1n, w * 2n - 1n, 33n, 65n, 100n, -1n, -w, -33n]) {
        const by = BigInt.asUintN(32, n) & (w - 1n)
        lines.push(`shl_${t} ${a} ${n} -> ${fit(a << by, bits, signed)}`)
        lines.push(`shr_${t} ${a} ${n} -> ${fit(a >> by, bits, signed)}`)
      }
    }
    for (const n of [0n, 7n, 8n, 9n, 200n, 255n]) lines.push(`shl_${t}_by_u8 1 ${n} -> ${fit(1n << (n & (w - 1n)), bits, signed)}`)
    lines.push(`shl_${t}_by_u32 1 2147483649 -> ${fit(1n << (2147483649n & (w - 1n)), bits, signed)}`)
  }
  // Too many for one ROM's worth: a cut gets the set a run can finish, by keeping counts at the edges of narrow types.
  file('shift_count', ['# Rule: a shift count wraps to the type\'s width, on every backend.', `# no-cut: ${types((t) => `shl_${t} shr_${t} shl_${t}_by_u8 shl_${t}_by_u32`).filter((x) => /[ui]64/.test(x)).join(' ')}`], lines)
}

// wrap_count: floored for a positive count. A count of 0 or -1 is 0. A negative count keeps the old sum, wrapped to the type.
{
  const lines = []
  for (const [t, bits, signed] of WIDTHS) {
    for (const a of edges(bits, signed)) {
      for (const n of edges(bits, signed)) {
        const left = n === 0n || n === -1n ? 0n : a % n
        lines.push(`wrap_${t} ${a} ${n} -> ${fit(left < 0n ? left + n : left, bits, signed)}`)
      }
    }
  }
  file('wrap_count', ['# Rule: wrap by 0 and by -1 is 0, wrap never traps, and it works at the type\'s own width.', `# no-cut: wrap_u64 wrap_i64`], lines)
}

// width_maths: + - * neg, sum, product and ^ at every width, modulo the width.
{
  const lines = []
  for (const [t, bits, signed] of WIDTHS) {
    const all = edges(bits, signed)
    for (const a of all) {
      if (signed) lines.push(`neg_${t} ${a} -> ${fit(-a, bits, signed)}`)
      for (const b of all) {
        lines.push(`add_${t} ${a} ${b} -> ${fit(a + b, bits, signed)}`)
        lines.push(`sub_${t} ${a} ${b} -> ${fit(a - b, bits, signed)}`)
        lines.push(`mul_${t} ${a} ${b} -> ${fit(a * b, bits, signed)}`)
      }
      lines.push(`sum_${t} ${a} -> ${fit(a * 3n, bits, signed)}`)
      lines.push(`product_${t} ${a} -> ${fit(a * a * a, bits, signed)}`)
      lines.push(`pow_${t} ${a} -> ${fit(a ** 5n, bits, signed)}`)
    }
    // a ^ 5 is a * a^4. For u16 and i16 these go past an int on that last step, where the edges above stay small.
    if (bits === 16) {
      for (let a = 1000n, found = 0; found < 4; a += 1n) {
        if (BigInt.asUintN(16, a) * BigInt.asUintN(16, a ** 4n) >= 1n << 31n) { found += 1; lines.push(`pow_${t} ${fit(a, bits, signed)} -> ${fit(a ** 5n, bits, signed)}`) }
      }
    }
  }
  file('width_maths', ['# Rule: integer maths wraps at the type\'s width with no undefined behaviour, at every width.', `# no-cut: ${types((t) => `neg_${t} add_${t} sub_${t} mul_${t} sum_${t} product_${t} pow_${t}`).map((l, i) => (i >= 6 ? l : l.split(' ').filter((n) => /^(sum|product|pow)_/.test(n)).join(' '))).join(' ')}`], lines)
}

// neg_zero: an integer is never -0, and it stays that way through a real.
file('neg_zero', ['# Rule: no integer on the TS engine is ever -0.', '# no-cut: inv_wrap inv_sin inv_cos'], [
  'inv_wrap -5 5 -> inf', 'inv_wrap 5 5 -> inf', 'inv_wrap 0 5 -> inf', 'inv_wrap -2147483648 -1 -> inf', 'inv_wrap 5 0 -> inf', 'inv_wrap -5 0 -> inf',
  'inv_sin 0 -> inf', 'inv_sin 128 -> inf', 'inv_cos 64 -> inf', 'inv_cos 192 -> inf',
  'wrap_i32 -5 5 -> 0', 'wrap_i16 -4 2 -> 0', 'wrap_i8 -128 8 -> 0', 'sin_of 128 -> 0', 'sin_of 0 -> 0', 'cos_of 64 -> 0', 'cos_of 192 -> 0',
])

// f32_of_wide: one rounding, to nearest with ties to even, worked out exactly.
{
  const nearest = (x) => {
    const negative = x < 0n
    let m = negative ? -x : x
    if (m === 0n) return '0'
    const size = m.toString(2).length
    let exp = 0
    if (size > 24) {
      const by = BigInt(size - 24)
      const top = m >> by, rest = m - (top << by), half = 1n << (by - 1n)
      m = rest > half || (rest === half && (top & 1n)) ? top + 1n : top
      exp = size - 24
    }
    const v = Number(m) * 2 ** exp
    return String(negative ? -v : v)
  }
  const samples = []
  for (const size of [24n, 25n, 26n, 30n, 40n, 53n, 54n, 55n, 56n, 60n, 62n]) {
    const base = 1n << size
    const ulp = 1n << (size - 23n)
    for (let k = 0n; k < 6n; k += 1n) {
      const tie = base + ulp * (2n * k + 1n) / 2n + ulp * k * 2n
      for (const d of [-2n, -1n, 0n, 1n, 2n]) samples.push(tie + d)
      // A double rounds the first of these to the tie, and only the low bits say which way it really goes.
      if (size > 53n) for (const d of [1n, -1n]) samples.push(tie + d, tie + d * (1n << (size - 53n)) / 2n)
    }
  }
  samples.push(1152921573326323713n, 9007199791611905n, 9223372036854775807n, 0n, 1n, 16777217n, 16777219n)
  const lines = []
  for (const s of new Set(samples)) {
    const i = BigInt.asIntN(64, s), u = BigInt.asUintN(64, s)
    if (i === s) lines.push(`f32_i64 ${i} -> ${nearest(i)}`, `f32_i64 ${-i} -> ${nearest(-i)}`)
    lines.push(`f32_u64 ${u} -> ${nearest(u)}`)
  }
  lines.push('f32_u64 18446744073709551615 -> 18446744073709551616', 'f32_i64 -9223372036854775808 -> -9223372036854775808')
  file('f32_of_wide', ['# Rule: a 64-bit integer to f32 rounds once.', '# no-cut: f32_i64 f32_u64'], lines)
}

// literal_min: a literal reaches its type's lowest value, written plainly.
file('literal_min', ['# Rule: a literal can reach its type\'s lowest value.', '# no-cut: low_i64 sum_i64 low_i64_hex'], [
  'low_i8 -> -128', 'low_i16 -> -32768', 'low_i32 -> -2147483648', 'low_i64 -> -9223372036854775808', 'low_q8 -> -32768', 'low_q4 -> -32768',
  'sum_i8 1 -> -127', 'sum_i16 1 -> -32767', 'sum_i32 1 -> -2147483647', 'sum_i64 1 -> -9223372036854775807', 'const_i8 0 -> -128', 'const_i32 0 -> -2147483648',
  'next_i8 -> -127', 'next_i16 -> -32767', 'low_i64_hex -> -9223372036854775808',
])

// big_hex: hex past 64 bits is a value, not a crash.
{
  const lines = ['# Rule: a hex literal of any length is its value, in a real.', '# no-cut: hex_f64_big hex_f32_big hex_f64_top hex_f32_top hex_u64 hex_f64_tie']
  lines.push(`hex_f64_big -> ${Number(0x1ffffffffffffffffn)}`, `hex_f32_big -> ${Math.fround(Number(0x1ffffffffffffffffn))}`)
  lines.push(`hex_f64_top -> ${Number(0xffffffffffffffffn)}`, `hex_f32_top -> ${Math.fround(Number(0xffffffffffffffffn))}`)
  lines.push('hex_u64 -> 18446744073709551615', `hex_f64_tie -> ${Number(0x20000000000000001n)}`)
  writeFileSync(join(here, 'big_hex.vec'), [...lines, ''].join('\n'))
}

// fixed_cast: fixed point converts by value, each pair of q8, q4, reals and integer widths.
{
  const lines = []
  const fit16 = (v) => BigInt.asIntN(16, v)
  const rawEdges = [0n, 1n, -1n, 2n, 127n, 128n, -128n, 255n, 256n, -256n, 384n, -384n, 512n, 4096n, 32767n, -32768n, 16n, -16n, 24n, -24n]
  const nearest = (x, frac) => {
    const s = x * 2 ** frac
    if (!Number.isFinite(s)) return 0n
    const down = Math.floor(Math.abs(s))
    const whole = BigInt(Math.abs(s) - down >= 0.5 ? down + 1 : down)
    return fit16(s < 0 ? -whole : whole)
  }
  const show = (v) => (Object.is(v, -0) ? '-0' : Number.isNaN(v) ? 'nan' : v === Infinity ? 'inf' : v === -Infinity ? '-inf' : String(v))
  const reals = [0, -0, 1, -1, 1.5, -1.5, 0.1, -0.1, 0.5, 2.5, 0.25, 0.001, 1 / 512, -1 / 512, 3 / 512, 0.49999999999999994 / 256, 127.99609375, 128, -128, -128.5, 1000, 1e6, 1e300, -1e300, 1e308, NaN, Infinity, -Infinity]
  for (const [name, frac] of [['q8', 8], ['q4', 4]]) {
    for (const r of rawEdges) {
      lines.push(`f64_of_${name} ${r} -> ${show(Number(r) / 2 ** frac)}`, `f32_of_${name} ${r} -> ${show(Number(r) / 2 ** frac)}`)
      for (const [t, bits, signed] of WIDTHS) lines.push(`${t}_of_${name} ${r} -> ${fit(r >> BigInt(frac), bits, signed)}`)
    }
    for (const x of reals) lines.push(`${name}_of_f64 ${show(x)} -> ${nearest(x, frac)}`, `${name}_round ${show(x)} -> ${fit16(BigInt(Number.isFinite(x) ? Math.floor(x + 0.5) : 0) << BigInt(frac))}`.replace(/.*/, (l) => (Math.abs(x) > 1e15 || x !== x || Math.abs(x) === Infinity ? '' : l)))
    for (const x of reals.filter((v) => !Number.isFinite(v) || Math.fround(v) === v)) lines.push(`${name}_of_f32 ${show(x)} -> ${nearest(x, frac)}`)
    for (const [t, bits, signed] of WIDTHS) for (const v of edges(bits, signed)) lines.push(`${name}_of_${t} ${v} -> ${fit16(v << BigInt(frac))}`)
    lines.push(`${name}_tick -> ${120n << BigInt(frac)}`, `${name}_tick_plus -> ${121n << BigInt(frac)}`)
    for (const r of rawEdges) {
      const one = 1n << BigInt(frac)
      const q = (a, b) => fit16((a * b) >> BigInt(frac))
      lines.push(`${name}_product ${r} -> ${q(q(q(one, r), r), r)}`, `${name}_chain ${r} ${one * 2n} -> ${q(one * 2n, q(q(one, r), r))}`, `${name}_sum ${r} -> ${fit16(r * 3n)}`)
    }
  }
  for (const r of rawEdges) lines.push(`q8_of_q4 ${r} -> ${fit16(r * 16n)}`, `q4_of_q8 ${r} -> ${r >> 4n}`)
  lines.push('q8_tenth -> 26', 'q4_tenth -> 2', 'q8_half_lit -> 384')
  const realNames = []
  for (const n of ['q8', 'q4']) realNames.push(`f64_of_${n} f32_of_${n} ${n}_of_f64 ${n}_of_f32 ${n}_round ${n}_tick ${n}_tick_plus ${n}_product ${n}_chain ${n}_sum u64_of_${n} i64_of_${n} ${n}_of_u64 ${n}_of_i64`)
  file('fixed_cast', ['# Rule: fixed point converts by value, and scale is never lost.', `# no-cut: ${realNames.join(' ')} q8_tenth q4_tenth q8_half_lit`], lines.filter((l) => l !== ''))
}
