// Writes the maths vectors from references that are none of the three engines: dmath.ts for sine and cosine, and exact
// BigInt arithmetic for rounding and for what a fused a*b+c would be. Usage: node make-vectors.mjs
import { writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { dcos, dsin } from '../../../packages/core/src/dmath.ts'

const out = join(dirname(fileURLToPath(import.meta.url)), 'vectors')
const view = new DataView(new ArrayBuffer(8))
const bits = (x) => { view.setFloat64(0, x); return '0x' + view.getBigUint64(0).toString(16).padStart(16, '0') }
const save = (name, cases) => writeFileSync(join(out, name), JSON.stringify({ cases }, null, 0).replaceAll('},{', '},\n{') + '\n')
let seed = 20261101
const u32 = () => (seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0)
const unit = () => u32() / 4294967296

// A double as m * 2^e, exactly.
function parts(x) {
  view.setFloat64(0, x)
  const raw = view.getBigUint64(0), exp = Number((raw >> 52n) & 0x7ffn), low = raw & 0xfffffffffffffn
  const m = exp === 0 ? low : low | (1n << 52n)
  return [raw >> 63n ? -m : m, (exp === 0 ? 1 : exp) - 1075]
}
// m * 2^e as the nearest double, ties to even. Only for values well inside the normal range.
function nearest(m, e) {
  const neg = m < 0n
  let n = neg ? -m : m
  if (n === 0n) return 0
  const length = n.toString(2).length
  if (length > 53) {
    const drop = BigInt(length - 53), rest = n & ((1n << drop) - 1n), half = 1n << (drop - 1n)
    n >>= drop
    if (rest > half || (rest === half && (n & 1n))) n += 1n
    e += length - 53
  }
  const v = Number(n) * 2 ** e
  return neg ? -v : v
}
function fused(a, b, c) {
  const [ma, ea] = parts(a), [mb, eb] = parts(b), [mc, ec] = parts(c)
  const mp = ma * mb, ep = ea + eb, low = Math.min(ep, ec)
  return nearest((mp << BigInt(ep - low)) + (mc << BigInt(ec - low)), low)
}
function half_up(x) {
  if (Object.is(x, -0)) return -0
  const [m, e] = parts(x)
  if (e >= 0) return x
  const twice = 2n * m + (1n << BigInt(-e)), by = BigInt(1 - e)
  const down = twice >= 0n ? twice >> by : -((-twice + (1n << by) - 1n) >> by)
  return Number(down)
}

const angles = [0, -0, 1e-300, 5e-324, 1e-9, 0.5, 0.7853981633974483, 0.7853981633974484, 1.5707963267948966, 3.141592653589793, 6.283185307179586, 100, 1e5, 823549.6]
for (let i = 0; i < 498; i += 1) angles.push((unit() * 2 - 1) * 2 ** (u32() % 20))
save('sin.json', angles.map((x) => ({ in: [bits(x)], out: bits(dsin(x)) })))
save('cos.json', angles.map((x) => ({ in: [bits(x)], out: bits(dcos(x)) })))

// Only cases where fusing would change the answer, so a contracted a*b+c can't pass.
const fma = []
while (fma.length < 256) {
  const a = 1 + unit(), b = 1 + unit() * 2 ** -(u32() % 8), c = fma.length % 2 ? -(a * b) : (unit() - 0.5) * 8
  if (fused(a, b, c) !== a * b + c) fma.push({ in: [bits(a), bits(b), bits(c)], out: bits(a * b + c) })
}
save('fma.json', fma)

const rounds = [0, -0, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, 3.5, -3.5, 0.49999999999999994, -0.49999999999999994, 0.5000000000000001, 4503599627370495.5, -4503599627370495.5, 4503599627370496, 9007199254740991, 9007199254740992, -9007199254740992, 1e300, 5e-324, -5e-324]
for (let i = 0; i < 234; i += 1) rounds.push(((u32() % 20001) - 10000) / 2 + (i % 3 === 0 ? 0 : (unit() - 0.5) * 2 ** -(u32() % 50)))
save('round.json', rounds.map((x) => ({ in: [bits(x)], out: bits(half_up(x)) })))

const cuts = [0, 0.5, -0.5, 0.99999, -0.99999, 1.5, -1.5, 2147483647.5, -2147483648.5]
for (let i = 0; i < 247; i += 1) cuts.push((unit() * 2 - 1) * 2 ** (u32() % 31))
save('cut.json', cuts.map((x) => ({ in: [bits(x)], out: Math.trunc(x) })))
console.log('fused differs on all', fma.length, 'fma cases')
