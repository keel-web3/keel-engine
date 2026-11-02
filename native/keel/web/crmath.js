// pow, cbrt, atan2 and hypot rounded correctly, as the C library on Apple platforms gives them (where V8's Math can differ in the last
// bit): for C++ that calls std::pow, std::cbrt, std::atan2 or std::hypot and has to be matched bit for bit. BigInt fixed point, so
// slow (tens of microseconds a call); for colours and setup, not inner loops. Subnormal results aren't handled.
const P = 200n
const ONE = 1n << P

const view = new DataView(new ArrayBuffer(8))
/** A finite double > 0 as [M, E]: x = M * 2^E, M an integer. */
function parts(x) {
  view.setFloat64(0, x)
  const hi = view.getUint32(0), lo = view.getUint32(4)
  const e = (hi >>> 20) & 0x7ff
  const m = (BigInt(hi & 0xfffff) << 32n) | BigInt(lo)
  return e === 0 ? [m, -1074] : [m | (1n << 52n), e - 1075]
}
const shift = (v, s) => (s >= 0 ? v << BigInt(s) : v >> BigInt(-s))
/** x >= 0 as a fixed-point BigInt, x * 2^bits. */
function fix(x, bits = P) {
  const [m, e] = parts(x)
  return shift(m, e + Number(bits))
}
const bitlen = (v) => v.toString(2).length
/** v * 2^-p, v >= 0, rounded to nearest even; `inexact` says bits past v are nonzero. */
function round(v, p, inexact) {
  if (v === 0n) return 0
  const s = bitlen(v) - 53
  let m
  if (s <= 0) m = v << BigInt(-s)
  else {
    m = v >> BigInt(s)
    const rem = v - (m << BigInt(s)), half = 1n << BigInt(s - 1)
    if (rem > half || (rem === half && (inexact || (m & 1n) === 1n))) m += 1n
  }
  const e = s - p
  const a = Math.trunc(e / 2)
  return Number(m) * 2 ** a * 2 ** (e - a)
}
const mul = (a, b) => (a * b) >> P
const div = (a, b) => (a << P) / b
function isqrt(n) {
  if (n < 2n) return n
  let x = 1n << BigInt(Math.ceil(bitlen(n) / 2))
  for (;;) {
    const y = (x + n / x) >> 1n
    if (y >= x) return x
    x = y
  }
}
function icbrt(n) {
  if (n < 2n) return n
  let x = 1n << BigInt(Math.ceil(bitlen(n) / 3))
  for (;;) {
    const y = (2n * x + n / (x * x)) / 3n
    if (y >= x) return x
    x = y
  }
}
const floor_div = (a, b) => { const q = a / b; return (a % b !== 0n && (a < 0n) !== (b < 0n)) ? q - 1n : q }

function atanh_series(t) {
  let sum = 0n, pow = t
  const t2 = mul(t, t)
  for (let k = 1n; pow !== 0n; k += 2n) {
    sum += pow / k
    pow = mul(pow, t2)
  }
  return sum
}
const LN2 = 2n * atanh_series(div(ONE, 3n * ONE))
/** ln x, x > 0 finite, fixed point. */
function ln_fix(x) {
  const [m, e] = parts(x)
  const b = bitlen(m) - 1
  const k = BigInt(e + b)
  const f = shift(m, Number(P) - b)
  return k * LN2 + 2n * atanh_series(div(f - ONE, f + ONE))
}
/** e^z, z fixed point, as [V, p]: the value is V * 2^-p. */
function exp_fix(z) {
  const n = floor_div(z + LN2 / 2n, LN2)
  const r = (z - n * LN2) >> 10n
  let sum = ONE, term = ONE
  for (let k = 1n; term !== 0n; k += 1n) {
    term = mul(term, r) / k
    sum += term
  }
  for (let i = 0; i < 10; i += 1) sum = mul(sum, sum)
  return [sum, Number(P) - Number(n)]
}
function atan_fix(t) {
  for (let i = 0; i < 4; i += 1) t = div(t, ONE + isqrt((ONE + mul(t, t)) << P))
  let sum = 0n, pow = t, sign = 1n
  const t2 = mul(t, t)
  for (let k = 1n; pow !== 0n; k += 2n) {
    sum += (sign * pow) / k
    pow = mul(pow, t2)
    sign = -sign
  }
  return sum << 4n
}
const PI = 4n * atan_fix(ONE)

export function pow(x, y) {
  if (!(x > 0) || !Number.isFinite(x) || !Number.isFinite(y) || y === 0 || x === 1) return Math.pow(x, y)
  const [v, p] = exp_fix(mul(fix(y), ln_fix(x)))
  return round(v, p, true)
}
export function cbrt(x) {
  if (x === 0 || !Number.isFinite(x)) return Math.cbrt(x)
  const neg = x < 0
  const [m, e] = parts(neg ? -x : x)
  const s = Math.ceil((192 - e) / 3)
  const n = shift(m, e + 3 * s)
  const r = icbrt(n)
  const out = round(r, s, r * r * r !== n)
  return neg ? -out : out
}
export function hypot(a, b) {
  a = Math.abs(a), b = Math.abs(b)
  if (a === 0 || b === 0 || !Number.isFinite(a) || !Number.isFinite(b)) return Math.hypot(a, b)
  const [ma, ea] = parts(a), [mb, eb] = parts(b)
  const e = Math.min(ea, eb), g = 64
  const s = (shift(ma * ma, 2 * (ea - e)) + shift(mb * mb, 2 * (eb - e))) << BigInt(2 * g)
  const r = isqrt(s)
  return round(r, g - e, r * r !== s)
}
export function atan2(y, x) {
  if (y === 0 || x === 0 || !Number.isFinite(x) || !Number.isFinite(y)) return Math.atan2(y, x)
  const ay = Math.abs(y), ax = Math.abs(x)
  let t = ay <= ax ? atan_fix(div(fix(ay), fix(ax))) : PI / 2n - atan_fix(div(fix(ax), fix(ay)))
  if (x < 0) t = PI - t
  const out = round(t, Number(P), true)
  return y < 0 ? -out : out
}
