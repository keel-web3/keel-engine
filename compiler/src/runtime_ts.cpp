// molten.js, the TS engine's runtime: what generated Molten calls, with the same meanings as molten.hpp and
// molten_run.hpp. It uses only what the language pins down exactly: + - * / on doubles, Math.sqrt, floor, ceil,
// fround and imul. Math.sin, cos and pow differ between engines, so none of them are here.
#include "lower_ts.hpp"

namespace molten {

const char* const kTsRuntime = R"RUNTIME(// molten.js: what generated Molten calls. Written by `molten build`. Do not edit.
export const TICK = 120

const cell = new DataView(new ArrayBuffer(8))
const hi_word = (x) => { cell.setFloat64(0, x); return cell.getInt32(0) }
const from_hi = (hi) => { cell.setUint32(0, hi); cell.setUint32(4, 0); return cell.getFloat64(0) }

// Types, as values. The digest, the JSON and the input reader all walk these, so they can't disagree.
const BOOL = 0, INT = 1, REAL = 2, TEXT = 3, VEC = 4, ENUM = 5, ROW = 6, HANDLE = 7, OPT = 8, LIST = 9, ARR = 10, STRUCT = 11
const bool = { k: BOOL }, text = { k: TEXT }, vec3 = { k: VEC }, row = { k: ROW }, handle = { k: HANDLE }, real = { k: REAL }
const int = (bits, signed) => ({ k: INT, bits, signed })
const i8 = int(8, true), i16 = int(16, true), i32 = int(32, true), i64 = int(64, true)
const u8 = int(8, false), u16 = int(16, false), u32 = int(32, false), u64 = int(64, false)
const opt = (of) => ({ k: OPT, of })
const list = (of) => ({ k: LIST, of })
const arr = (of, size) => ({ k: ARR, of, size })
const struct = (fields) => ({ k: STRUCT, fields })
const enumeration = (names) => ({ k: ENUM, names })

// T{}: what a value is before anything's said about it.
function zero(T) {
  switch (T.k) {
    case BOOL: return false
    case INT: return T.bits === 64 ? 0n : 0
    case REAL: case ENUM: return 0
    case TEXT: return ''
    case VEC: return { x: 0, y: 0, z: 0 }
    case HANDLE: return 0n
    case OPT: return null
    case LIST: return []
    case ARR: return Array.from({ length: T.size }, () => zero(T.of))
    case STRUCT: {
      const out = {}
      for (const [name, of] of T.fields) out[name] = zero(of)
      return out
    }
    default: return null
  }
}

const vadd = (a, b) => ({ x: a.x + b.x, y: a.y + b.y, z: a.z + b.z })
const vsub = (a, b) => ({ x: a.x - b.x, y: a.y - b.y, z: a.z - b.z })
const vneg = (a) => ({ x: -a.x, y: -a.y, z: -a.z })
const vmul = (a, s) => ({ x: a.x * s, y: a.y * s, z: a.z * s })
const smul = (s, a) => ({ x: s * a.x, y: s * a.y, z: s * a.z })
const vdiv = (a, s) => ({ x: a.x / s, y: a.y / s, z: a.z / s })
const length = (a) => Math.sqrt(a.x * a.x + a.y * a.y + a.z * a.z)
const unit = (a) => { const l = length(a); return { x: a.x / l, y: a.y / l, z: a.z / l } }

const i = (x) => BigInt.asIntN(64, x)
const u = (x) => BigInt.asUintN(64, x)

// A real number to a 64-bit integer: drop the fraction, then wrap. NaN and infinity give 0.
const big = (x) => (Math.abs(x) < Infinity ? BigInt(Math.trunc(x)) : 0n)
const to_i64 = (x) => i(big(x))
const to_u64 = (x) => u(big(x))

// A 64-bit integer to f32 in one rounding, as float(x) is. Number(x) would round to a double first, and a double near a tie
// of two floats rounds the wrong way. So keep 53 bits with the rest folded into the lowest, which leaves a tie as a tie or not.
function f32_of(x) {
  const negative = x < 0n, whole = negative ? -x : x, spare = whole.toString(2).length - 53
  if (spare <= 0) return Math.fround(Number(x))
  const by = BigInt(spare), top = whole >> by, kept = whole === top << by ? top : top | 1n
  const out = Math.fround(Number(kept) * 2 ** spare)
  return negative ? -out : out
}

// Rounds halves up, as molten.hpp does. Math.round gives -0 where this gives 0.
function round(x) {
  const down = Math.floor(x)
  return x - down >= 0.5 ? down + 1 : down
}

function pow(base, n) {
  const invert = n < 0
  let left = invert ? -n >>> 0 : n >>> 0, out = 1, square = base
  while (left !== 0) {
    if (left & 1) out *= square
    left = Math.floor(left / 2)
    if (left !== 0) square *= square
  }
  return invert ? 1 / out : out
}
function powf(base, n) {
  const invert = n < 0
  let left = invert ? -n >>> 0 : n >>> 0, out = 1, square = base
  while (left !== 0) {
    if (left & 1) out = Math.fround(out * square)
    left = Math.floor(left / 2)
    if (left !== 0) square = Math.fround(square * square)
  }
  return invert ? Math.fround(1 / out) : out
}
// Integers wrap, through the type's own multiply. A negative power is 0.
function ipow(base, n, one, times) {
  if (n < 0) return one - one
  let left = n >>> 0, out = one, square = base
  while (left !== 0) {
    if (left & 1) out = times(out, square)
    left = Math.floor(left / 2)
    if (left !== 0) square = times(square, square)
  }
  return out
}

const mix = (a, b, t) => a + t * (b - a)
const mixf = (a, b, t) => Math.fround(a + Math.fround(t * Math.fround(b - a)))
// A count of 0 gives 0. Generated code puts each answer through its type, which turns NaN and -0 into 0.
function wrap(value, count) {
  if (count === 0n) return 0n
  const left = value % count
  return left < 0 ? left + count : left
}
// Toward zero. As BigInt there's no double on the way, and a number under 2^32 divides exactly enough for trunc.
const div = (a, b) => (typeof a === 'bigint' ? (b === 0n ? 0n : a / b) : b === 0 ? 0 : Math.trunc(a / b))
const rem = (a, b) => (typeof a === 'bigint' ? (b === 0n ? 0n : a % b) : b === 0 ? 0 : a % b)
function clz(x, width) {
  if (typeof x !== 'bigint') return Math.clz32(width === 32 ? x : x & ((1 << width) - 1)) - (32 - width)
  const high = Number(BigInt.asUintN(32, x >> 32n)), low = Number(BigInt.asUintN(32, x))
  return high !== 0 ? Math.clz32(high) : 32 + Math.clz32(low)
}
function rotl(x, count, width) {
  const n = Number(BigInt.asUintN(8, BigInt(count))) & (width - 1)
  if (typeof x === 'bigint') {
    const u = BigInt.asUintN(64, x), by = BigInt(n)
    return (u << by) | (u >> (64n - by))
  }
  const u = width === 32 ? x >>> 0 : x & ((1 << width) - 1)
  return n === 0 ? u : (u << n) | (u >>> (width - n))
}
const word_view = new DataView(new ArrayBuffer(8))
const f64_bits = (x) => (word_view.setFloat64(0, x), word_view.getBigUint64(0))
const f32_bits = (x) => (word_view.setFloat32(0, x), word_view.getUint32(0))
const bits_f64 = (x) => (word_view.setBigUint64(0, BigInt.asUintN(64, x)), word_view.getFloat64(0))
const bits_f32 = (x) => (word_view.setUint32(0, x >>> 0), word_view.getFloat32(0))
/*DMATH*//*UI*/
const bmin = (a, b) => (b < a ? b : a)
const bmax = (a, b) => (b > a ? b : a)
const in_range = (x, low, high) => x >= low && x <= high

// Fixed point: q8 and q4, raw 16-bit integers.
const w16 = (x) => (x << 16) >> 16
const rmul = (a, b, frac) => i((a * b) >> BigInt(frac))
const rdiv = (a, b, frac) => (b === 0n ? 0n : i((a * (1n << BigInt(frac))) / b))
const wrap_range = (x, low, high) => {
  const span = high - low + 1n, left = (x - low) % span
  return left < 0n ? left + span + low : left + low
}
const qmul = (a, b, frac) => w16((a * b) >> frac)
const qdiv = (a, b, frac) => (b === 0 ? 0 : w16(Math.trunc((a * (1 << frac)) / b)))
// By value, as in molten.hpp: the nearest step, with halves away from zero.
// A word on a conversion. Clamp stops at the type's ends where wrapping would come back round. NaN gives 0.
const clamp_int = (x, lo, hi) => (x < lo ? lo : x > hi ? hi : x)
function clamp_real(x, lo, hi) {
  if (x !== x) return 0
  const whole = Math.trunc(x) + 0
  return whole <= lo ? lo : whole >= hi ? hi : whole
}
function clamp_real64(x, lo, hi) {
  if (x !== x) return 0n
  const whole = Math.trunc(x)
  return whole <= Number(lo) ? lo : whole >= Number(hi) ? hi : BigInt(whole)
}
function clamp_fixed(x, frac) {
  if (x !== x) return 0
  const scaled = x * 2 ** frac
  return scaled >= 32767 ? 32767 : scaled <= -32768 ? -32768 : to_fixed(x, frac)
}
// Raw fixed point down by `by` bits. how: 1 ceil, 2 trunc, 3 round, 4 near. floor is a plain shift, so it's not here.
function bstep_down(raw, by, how) {
  const n = BigInt(by), down = raw >> n, rest = raw - (down << n), half = 1n << (n - 1n)
  if (how === 1) return down + (rest !== 0n ? 1n : 0n)
  if (how === 2) return down + (raw < 0n && rest !== 0n ? 1n : 0n)
  if (how === 3) return down + (rest >= half ? 1n : 0n)
  return down + (raw < 0n ? (rest > half ? 1n : 0n) : (rest >= half ? 1n : 0n))
}
function step_down(raw, by, how) {
  const down = raw >> by, rest = raw - down * 2 ** by, half = 2 ** (by - 1)
  if (how === 1) return down + (rest !== 0 ? 1 : 0)
  if (how === 2) return down + (raw < 0 && rest !== 0 ? 1 : 0)
  if (how === 3) return down + (rest >= half ? 1 : 0)
  return down + (raw < 0 ? (rest > half ? 1 : 0) : (rest >= half ? 1 : 0))
}
// `known` in a run: the value has to survive the conversion. A shipped build doesn't come here.
let known_table = '', known_row = 0
const known_missed = []
const known_at = (table, row) => { known_table = table; known_row = row }
function known(out, from, from_frac, to_frac, where) {
  let held
  if (typeof out === 'number' && typeof from === 'number') held = from * 2 ** to_frac === out * 2 ** from_frac
  else if (typeof from === 'number' && !Number.isInteger(from)) held = false
  else held = BigInt(from) * (1n << BigInt(to_frac)) === BigInt(out) * (1n << BigInt(from_frac))
  if (!held && known_missed.length < 64) known_missed.push({ table: known_table, what: 'a `known` broke at ' + where, row: known_row })
  return out
}

function to_fixed(x, frac) {
  const scaled = x * (1 << frac)
  if (!(Math.abs(scaled) < Infinity)) return 0
  const whole = Math.trunc(scaled)
  return w16(Math.abs(scaled - whole) >= 0.5 ? whole + (scaled < 0 ? -1 : 1) : whole)
}
const QUARTER_SINE = [0,6,13,19,25,31,38,44,50,56,62,68,74,80,86,92,98,104,109,115,121,126,132,137,142,147,152,157,162,167,172,177,181,185,190,194,198,202,206,209,213,216,220,223,226,229,231,234,237,239,241,243,245,247,248,250,251,252,253,254,255,255,256,256,256]
function sin8(a) {
  const q = a & 63, v = a & 64 ? QUARTER_SINE[64 - q] : QUARTER_SINE[q]
  return a & 128 ? 0 - v : v
}
const cos8 = (a) => sin8((a + 64) & 255)

// Text is bytes everywhere, so a code and a size are UTF-8's.
const encoder = new TextEncoder()
const plain = (s) => { for (let n = 0; n < s.length; n += 1) if (s.charCodeAt(n) > 127) return false; return true }
function code_at(s, n) {
  if (plain(s)) return n >= 0 && n < s.length ? s.charCodeAt(n) : 0
  const bytes = encoder.encode(s)
  return n >= 0 && n < bytes.length ? bytes[n] : 0
}
const utf16_at = (s, n) => (n >= 0 && n < s.length ? s.charCodeAt(n) : 0)
const text_size = (s) => (plain(s) ? s.length : encoder.encode(s).length)

// A hole in a text. A whole number prints with no point, a real one to two places, as printf's %.2f does: the exact
// value, nearest, with a true tie going to the even digit. toFixed sends a tie up, so ties are settled here.
function two_places(v) {
  if (v !== v) return v < 0 ? '-nan' : 'nan'
  if (v === Infinity) return 'inf'
  if (v === -Infinity) return '-inf'
  const sign = v < 0 || Object.is(v, -0) ? '-' : '', a = Math.abs(v)
  if (a >= 1e21) return sign + BigInt(a).toString() + '.00'
  const eighths = a * 8
  if (eighths === Math.floor(eighths) && eighths % 2 === 1) {
    const whole = BigInt(eighths) * 25n, up = whole / 2n  // Hundredths are eighths * 12.5, always a tie here.
    const n = up % 2n === 0n ? up : up + 1n
    const s = n.toString().padStart(3, '0')
    return sign + s.slice(0, -2) + '.' + s.slice(-2)
  }
  return sign + a.toFixed(2)
}
function shown(v) {
  if (typeof v === 'string') return v
  if (typeof v === 'boolean') return v ? 'true' : 'false'
  if (typeof v === 'bigint') return v.toString()
  if (Math.abs(v) < 9e15 && v === Math.trunc(v)) return (v === 0 ? 0 : v).toFixed(0)
  return two_places(v)
}

// %.17g.
function text_of_real(v) {
  if (v !== v) return 'nan'
  if (v === Infinity) return 'inf'
  if (v === -Infinity) return '-inf'
  if (v === 0) return Object.is(v, -0) ? '-0' : '0'
  const e = v.toExponential(16), at = e.indexOf('e'), power = Number(e.slice(at + 1))
  if (power < -4 || power >= 17) {
    let digits = e.slice(0, at)
    if (digits.includes('.')) digits = digits.replace(/\.?0+$/, '')
    const size = Math.abs(power)
    return digits + 'e' + (power < 0 ? '-' : '+') + (size < 10 ? '0' : '') + size
  }
  let out = v.toPrecision(17)
  if (out.includes('.')) out = out.replace(/\.?0+$/, '')
  return out
}

// The engine's exact sine and cosine: packages/core/src/dmath.ts, fdlibm's s_sin.c and s_cos.c, for |x| up to 2^19 * pi/2.
function k_sin(x, y, iy) {
  const ix = hi_word(x) & 0x7fffffff
  if (ix < 0x3e400000) return x
  const z = x * x, v = z * x
  const r = 8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)))
  if (iy === 0) return x + v * (-1.66666666666666324348e-01 + z * r)
  return x - ((z * (0.5 * y - v * r) - y) - v * -1.66666666666666324348e-01)
}
function k_cos(x, y) {
  const ix = hi_word(x) & 0x7fffffff
  if (ix < 0x3e400000) return 1
  const z = x * x
  const r = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * (2.48015872894767294178e-05 + z * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11)))))
  if (ix < 0x3fd33333) return 1 - (0.5 * z - (z * r - x * y))
  const qx = ix > 0x3fe90000 ? 0.28125 : from_hi(ix - 0x00200000)
  const hz = 0.5 * z - qx, a = 1 - qx
  return a - (hz - (z * r - x * y))
}
const HW = [0x3ff921fb, 0x400921fb, 0x4012d97c, 0x401921fb, 0x401f6a7a, 0x4022d97c, 0x4025fdbb, 0x402921fb, 0x402c463a, 0x402f6a7a, 0x4031475c, 0x4032d97c,
  0x40346b9c, 0x4035fdbb, 0x40378fdb, 0x403921fb, 0x403ab41b, 0x403c463a, 0x403dd85a, 0x403f6a7a, 0x40407e4c, 0x4041475c, 0x4042106c, 0x4042d97c,
  0x4043a28c, 0x40446b9c, 0x404534ac, 0x4045fdbb, 0x4046c6cb, 0x40478fdb, 0x404858eb, 0x404921fb]
const Y = [0, 0]
function rem_pio2(x) {
  const p1 = 1.57079632673412561417e+00, p1t = 6.07710050650619224932e-11, p2 = 6.07710050630396597660e-11, p2t = 2.02226624879595063154e-21
  const p3 = 2.02226624871116645580e-21, p3t = 8.47842766036889956997e-32
  const hx = hi_word(x), ix = hx & 0x7fffffff
  if (ix <= 0x3fe921fb) { Y[0] = x; Y[1] = 0; return 0 }
  if (ix < 0x4002d97c) {
    if (hx > 0) {
      let z = x - p1
      if (ix !== 0x3ff921fb) { Y[0] = z - p1t; Y[1] = (z - Y[0]) - p1t }
      else { z -= p2; Y[0] = z - p2t; Y[1] = (z - Y[0]) - p2t }
      return 1
    }
    let z = x + p1
    if (ix !== 0x3ff921fb) { Y[0] = z + p1t; Y[1] = (z - Y[0]) + p1t }
    else { z += p2; Y[0] = z + p2t; Y[1] = (z - Y[0]) + p2t }
    return -1
  }
  if (ix > 0x413921fb) throw new Error('this angle is past what the exact sine holds')
  let t = Math.abs(x)
  const n = (t * 6.36619772367581382433e-01 + 0.5) | 0
  const fn = n
  let r = t - fn * p1, w = fn * p1t
  if (n < 32 && ix !== HW[n - 1]) {
    Y[0] = r - w
  } else {
    const j = ix >> 20
    Y[0] = r - w
    let k = j - ((hi_word(Y[0]) >> 20) & 0x7ff)
    if (k > 16) {
      t = r; w = fn * p2; r = t - w; w = fn * p2t - ((t - r) - w); Y[0] = r - w
      k = j - ((hi_word(Y[0]) >> 20) & 0x7ff)
      if (k > 49) { t = r; w = fn * p3; r = t - w; w = fn * p3t - ((t - r) - w); Y[0] = r - w }
    }
  }
  Y[1] = (r - Y[0]) - w
  if (hx < 0) { Y[0] = -Y[0]; Y[1] = -Y[1]; return -n }
  return n
}
function dcos(x) {
  const ix = hi_word(x) & 0x7fffffff
  if (ix <= 0x3fe921fb) return k_cos(x, 0)
  if (ix >= 0x7ff00000) return x - x
  const n = rem_pio2(x)
  switch (n & 3) {
    case 0: return k_cos(Y[0], Y[1])
    case 1: return -k_sin(Y[0], Y[1], 1)
    case 2: return -k_cos(Y[0], Y[1])
    default: return k_sin(Y[0], Y[1], 1)
  }
}
function dsin(x) {
  const ix = hi_word(x) & 0x7fffffff
  if (ix <= 0x3fe921fb) return k_sin(x, 0, 0)
  if (ix >= 0x7ff00000) return x - x
  const n = rem_pio2(x)
  switch (n & 3) {
    case 0: return k_sin(Y[0], Y[1], 1)
    case 1: return k_cos(Y[0], Y[1])
    case 2: return -k_sin(Y[0], Y[1], 1)
    default: return -k_cos(Y[0], Y[1])
  }
}

// Queries: the row numbers they hold, in row order.
function near(count, place, at, radius) {
  const out = [], limit = radius * radius
  for (let n = 0; n < count; n += 1) {
    const p = place(n), x = p.x - at.x, y = p.y - at.y, z = p.z - at.z
    if (x * x + y * y + z * z < limit) out.push(n)
  }
  return out
}
const where = (rows, test) => rows.filter((n) => test(n))
const every = (count) => Array.from({ length: count }, (_, n) => n)
function get_row(face, key) {
  if (key === null) return null
  for (let n = 0; n < face.count; n += 1) {
    if (face.key[n] === key) return { face, i: n }
  }
  return null
}
function first_row(face, rows, test) {
  for (const n of rows) {
    const one = { face, i: n }
    if (test(one)) return one
  }
  return null
}
// The row with the smallest number. A tie goes to the first.
function closest_row(face, rows, score) {
  let best = null, least = 0
  for (const n of rows) {
    const one = { face, i: n }, s = score(one)
    if (best === null || s < least) { best = one; least = s }
  }
  return best
}

// What was sent last tick lands now: in key order, and in sent order within a key. A send to a row that has ended lands nowhere.
function deliver(queue, keys, land) {
  const by = (a, b) => (a < b ? -1 : a > b ? 1 : 0)
  const sorted = queue.map((sent, n) => [sent, n]).sort((a, b) => by(a[0][0], b[0][0]) || a[1] - b[1])
  const rows = keys.map((_, n) => n).sort((a, b) => by(keys[a], keys[b]) || a - b)
  let at = 0
  for (const [sent] of sorted) {
    while (at < rows.length && keys[rows[at]] < sent[0]) at += 1
    if (at < rows.length && keys[rows[at]] === sent[0]) land(rows[at], sent[1])
  }
}
function settle_ends(ends) {
  ends.sort((a, b) => a - b)
  let kept = 0
  for (let n = 0; n < ends.length; n += 1) {
    if (n === 0 || ends[n] !== ends[n - 1]) ends[kept++] = ends[n]
  }
  ends.length = kept
}
function erase_rows(column, ends) {
  let kept = 0, next = 0
  for (let n = 0; n < column.length; n += 1) {
    if (next < ends.length && ends[next] === n) { next += 1; continue }
    column[kept++] = column[n]
  }
  column.length = kept
}

// A write to one place of a list makes a new list.
function with_item(list_, n, value) {
  const out = list_.slice()
  out[n] = value
  return out
}

// Exact bits, for golden vectors.
function bits(hex) {
  cell.setBigUint64(0, BigInt(hex))
  return cell.getFloat64(0)
}
function bits_of(x) {
  cell.setFloat64(0, x)
  return cell.getBigUint64(0)
}
function same(a, b) {
  if (typeof a === 'number') return bits_of(a) === bits_of(b)
  if (typeof a === 'object') return same(a.x, b.x) && same(a.y, b.y) && same(a.z, b.z)
  return a === b
}

// One part of one thing: what a manifest lists, and the bytes once it's built.
const part = () => ({ path: '', base: '', kind: 'generated', parent_path: '', index: -1, number: -1, parent: -1, tags: [], values: [], make: null, art: [], size: 0, digest: 0n })
const select = () => ({ path: '', value_name: '', value: '', tag: false, index: -1 })
function wants(s, p) {
  if (s.path !== '') {
    if (s.tag) {
      if (!p.tags.includes(s.path)) return false
    } else if (p.base !== s.path && !p.base.startsWith(s.path + '.')) {
      return false
    }
  }
  if (s.index >= 0 && p.index !== s.index) return false
  if (s.value_name !== '') return p.values.some((v) => v[0] === s.value_name && v[1] === s.value)
  return true
}
function fnv(bytes) {
  const d = new Digest()
  for (let n = 0; n < bytes.length; n += 1) d.byte(bytes[n])
  return d.big()
}
function finish(rows, s, art) {
  const out = []
  for (const p of rows) {
    if (!wants(s, p)) continue
    if (art && p.make) {
      p.art = p.make()
      const held = Float32Array.from(p.art)
      p.size = held.length * 4
      p.digest = fnv(new Uint8Array(held.buffer))
    }
    p.make = null
    out.push(p)
  }
  return out.sort((a, b) => a.number - b.number)
}
function number_of(rows, path) {
  for (const p of rows) if (p.path === path) return p.number
  return -1
}
function path_of(rows, number) {
  for (const p of rows) if (p.number === number) return p.path
  return ''
}

// FNV-1a over 64 bits, in two 32-bit halves, because a game's digest is a lot of bytes.
export class Digest {
  lo = 0x84222325
  hi = 0xcbf29ce4
  bytes = new Uint8Array(8)
  view = new DataView(this.bytes.buffer)
  byte(b) {
    const low = (this.lo ^ b) >>> 0
    const a = low * 0x1b3, next = a >>> 0
    this.hi = (Math.imul(this.hi, 0x1b3) + (a - next) / 4294967296 + Math.imul(low, 256)) >>> 0
    this.lo = next
  }
  num(x) {
    const lo = x >>> 0, hi = Math.floor(x / 4294967296) >>> 0
    this.pair(lo, hi)
  }
  pair(lo, hi) {
    for (let n = 0; n < 4; n += 1) { this.byte(lo & 255); lo >>>= 8 }
    for (let n = 0; n < 4; n += 1) { this.byte(hi & 255); hi >>>= 8 }
  }
  word(w) {
    const v = BigInt.asUintN(64, w)
    this.pair(Number(v & 0xffffffffn), Number(v >> 32n))
  }
  real(x) {
    this.view.setFloat64(0, x, true)
    this.pair(this.view.getUint32(0, true), this.view.getUint32(4, true))
  }
  text(s) {
    const bytes = encoder.encode(s)
    this.num(bytes.length)
    for (let n = 0; n < bytes.length; n += 1) this.byte(bytes[n])
  }
  big() { return (BigInt(this.hi) << 32n) | BigInt(this.lo) }
  hex() { return this.hi.toString(16).padStart(8, '0') + this.lo.toString(16).padStart(8, '0') }
}

function digest(d, T, x) {
  switch (T.k) {
    case BOOL: d.byte(x ? 1 : 0); return
    case INT:
      if (T.bits === 64) d.word(x)
      else d.num(x)
      return
    case REAL: d.real(x); return
    case TEXT: d.text(x); return
    case VEC: d.real(x.x); d.real(x.y); d.real(x.z); return
    case ENUM: d.num(x); return
    case ROW: d.num(x.i); return
    case HANDLE: d.word(x); return
    case OPT:
      d.byte(x !== null ? 1 : 0)
      if (x !== null) digest(d, T.of, x)
      return
    case LIST: case ARR:
      d.num(x.length)
      for (let n = 0; n < x.length; n += 1) digest(d, T.of, x[n])
      return
    default:
      for (let n = 0; n < T.fields.length; n += 1) digest(d, T.fields[n][1], x[T.fields[n][0]])
  }
}

// A real number as JavaScript prints it. A number JSON can't hold is a string.
function real_text(x) {
  if (x !== x) return '"nan"'
  if (x === Infinity) return '"inf"'
  if (x === -Infinity) return '"-inf"'
  return x === 0 ? '0' : String(x)
}
const LIMIT = 9007199254740992n
function whole_text(v) {
  const b = BigInt(v)
  return b > LIMIT || b < -LIMIT ? '"' + b + '"' : b.toString()
}
function text_json(s) {
  let out = '"'
  for (const c of s) {
    const n = c.codePointAt(0)
    if (c === '"' || c === '\\') out += '\\' + c
    else if (c === '\n') out += '\\n'
    else if (c === '\t') out += '\\t'
    else if (n < 0x20) out += '\\u' + n.toString(16).padStart(4, '0')
    else out += c
  }
  return out + '"'
}
function to_json(T, x) {
  switch (T.k) {
    case BOOL: return x ? 'true' : 'false'
    case INT: return whole_text(x)
    case REAL: return real_text(x)
    case TEXT: return text_json(x)
    case VEC: return '[' + real_text(x.x) + ',' + real_text(x.y) + ',' + real_text(x.z) + ']'
    case ENUM: return text_json(T.names[x])
    case ROW: return String(x.i)
    case HANDLE: return x.toString()
    case OPT: return x === null ? 'null' : to_json(T.of, x)
    case LIST: case ARR: {
      let out = '['
      for (let n = 0; n < x.length; n += 1) out += (n > 0 ? ',' : '') + to_json(T.of, x[n])
      return out + ']'
    }
    default: {
      if (T.fields.length === 0) return '{}'
      let out = '{'
      for (let n = 0; n < T.fields.length; n += 1) out += (n > 0 ? ',' : '') + text_json(T.fields[n][0]) + ':' + to_json(T.fields[n][1], x[T.fields[n][0]])
      return out + '}'
    }
  }
}

// An input, in over what's there. A name that's missing or null leaves its field as it was.
function real_of(j) {
  if (typeof j === 'number') return j
  if (typeof j !== 'string') return 0
  if (j === 'inf') return Infinity
  if (j === '-inf') return -Infinity
  if (j === 'nan') return NaN
  return Number(j) || 0
}
function int_of(T, j) {
  const whole = typeof j === 'number' ? BigInt(Math.trunc(j)) : typeof j === 'string' && /^[+-]?\d+$/.test(j) ? BigInt(j) : 0n
  if (T.bits === 64) return T.signed ? BigInt.asIntN(64, whole) : BigInt.asUintN(64, whole)
  return Number(T.signed ? BigInt.asIntN(T.bits, whole) : BigInt.asUintN(T.bits, whole))
}
function from_json(T, j, x) {
  if (j === undefined) j = null
  switch (T.k) {
    case BOOL: return j === true
    case INT: return int_of(T, j)
    case REAL: return real_of(j)
    case TEXT: return typeof j === 'string' ? j : ''
    case VEC: return Array.isArray(j) && j.length === 3 ? { x: real_of(j[0]), y: real_of(j[1]), z: real_of(j[2]) } : x
    case ENUM: {
      const n = T.names.indexOf(j)
      return n >= 0 ? n : x
    }
    case ROW: return x
    case HANDLE: return typeof j === 'number' || typeof j === 'string' ? u(BigInt(j)) : 0n
    case OPT: return j === null ? null : from_json(T.of, j, zero(T.of))
    case LIST: return Array.isArray(j) ? j.map((item) => from_json(T.of, item, zero(T.of))) : []
    case ARR: {
      const out = x.slice()
      if (Array.isArray(j)) for (let n = 0; n < out.length && n < j.length; n += 1) out[n] = from_json(T.of, j[n], out[n])
      return out
    }
    default: {
      const out = { ...x }
      if (j === null || typeof j !== 'object') return out
      for (const [name, of] of T.fields) {
        if (j[name] !== undefined && j[name] !== null) out[name] = from_json(of, j[name], out[name])
      }
      return out
    }
  }
}
function set_seed(T, event, seed) {
  const out = { ...event }
  for (const [name, of] of T.fields) {
    if (name === 'seed' && of.k === INT) out[name] = int_of(of, seed)
  }
  return out
}

// What the vectors and always lines found.
class Report {
  checks = 0
  failures = 0
  text = ''
  table = ''
  on_fail = null
  check(ok, what, which) {
    this.checks += 1
    if (ok) return
    this.failures += 1
    if (this.on_fail !== null) this.on_fail(this, what, which)
    this.text = (this.text + what + ' failed at ' + BigInt.asUintN(64, BigInt(which)).toString(16).padStart(16, '0') + '\n').slice(0, 2047)
  }
}

// Seeded stand-ins for `any` and `unit` in an always line.
class Sample {
  constructor(state) { this.state = BigInt(state) }
  next() {
    this.state = u(this.state + 0x9e3779b97f4a7c15n)
    let z = this.state
    z = u((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n)
    z = u((z ^ (z >> 27n)) * 0x94d049bb133111ebn)
    return z ^ (z >> 31n)
  }
  real() {
    const whole = Number(this.next() >> 11n) / 9007199254740992
    const size = Number(this.next() % 40n) - 8
    const sized = size >= 0 ? whole * Number(1n << BigInt(size)) : whole / Number(1n << BigInt(-size))
    return this.next() & 1n ? -sized : sized
  }
  int(bits_, signed) {
    const v = this.next()
    if (bits_ === 64) return signed ? i(v) : v
    return Number(signed ? BigInt.asIntN(bits_, v) : BigInt.asUintN(bits_, v))
  }
  direction() {
    const x = Number(this.next() >> 11n) / 4503599627370496 - 1
    const y = Number(this.next() >> 11n) / 4503599627370496 - 1
    const z = Number(this.next() >> 11n) / 4503599627370496 - 1
    return unit({ x, y, z })
  }
}

// --- A run: the same two calls the C++ engine answers. ---

export function new_game(G, seed) {
  const g = { G, seed, frame: 0, failed: [], bad: '', failures: 0, w: G.world(), report: new Report() }
  g.report.on_fail = (report, what, which) => {
    g.failures += 1
    if (g.failed.length < 64) g.failed.push({ table: report.table, what, row: which })
  }
/*UI-GAME*/  G.start(g.w)
  G.begin(g.w, seed)
  G.settle(g.w)
  return g
}

export function digest_of(g) {
  const d = new Digest()
  d.word(g.w.tick)
  for (const [name, , member, columns] of g.G.tables) {
    const t = g.w[member]
    d.text(name)
    d.num(t.count)
    for (const [shown_, key, T] of columns) {
      d.text(shown_)
      digest(d, T, t[key])
    }
  }
  return d.hex()
}

function lets_json(g) {
  let out = '{', first_table = true, open = false, first_let = true
  const v = {
    lets_of(name) {
      if (open) out += '}'
      open = false
      if (!first_table) out += '],'
      first_table = false
      out += text_json(name) + ':['
    },
    row() {
      if (open) out += '},'
      open = true
      first_let = true
      out += '{'
    },
    let(name, value, T) {
      out += (first_let ? '' : ',') + text_json(name) + ':' + to_json(T, value)
      first_let = false
    },
  }
  g.G.lets(g.w, v)
  return out + (open ? '}' : '') + (first_table ? '}' : ']}')
}

export function game_snapshot(g, with_lets = true) {
  let tables = '['
  g.G.tables.forEach(([name, module, member, columns], n) => {
    const t = g.w[member]
    tables += (n > 0 ? ',' : '') + '{"name":' + text_json(name) + ',"module":' + text_json(module) + ',"count":' + t.count + ',"columns":{'
    columns.forEach(([shown_, key, T], c) => { tables += (c > 0 ? ',' : '') + text_json(shown_) + ':' + to_json(T, t[key]) })
    tables += '}}'
  })
  let out = '{"schema":"molten-snapshot@1","engine":"ts","frame":' + g.frame + ',"tick":' + g.w.tick + ',"seed":' + g.seed + ',"digest":"' + digest_of(g) + '","tables":' + tables + ']'
  if (with_lets) out += ',"lets":' + lets_json(g)
  return out + '}'
}

/*UI-FNS*/function apply_input(g, j) {
  const { G, w } = g
  const has = (name) => j[name] !== undefined && j[name] !== null
  let known = false
  if (has('set')) known = G.set_input(j.set, j.value)
  else if (has('send')) { known = G.do_send(w, j.send, j); G.settle(w) }
  else if (has('spawn')) { known = G.do_spawn(w, j.spawn, j.value); G.settle(w) }
  else if (has('action')) { known = G.do_action(w, j.action, j.value); G.settle(w) }/*UI-INPUT*/
  if (!known && g.bad === '') g.bad = 'input at frame ' + g.frame + ' names nothing this build has: ' + (j.set ?? '') + (j.send ?? '') + (j.spawn ?? '') + (j.action ?? '')/*UI-NAME*/
}

export function one_frame(g, inputs) {
/*UI-FRAME*/  for (const j of inputs) apply_input(g, j)
  g.G.step(g.w)
  g.frame += 1
  for (const k of known_missed) {
    g.failures += 1
    if (g.failed.length < 64) g.failed.push(k)
  }
  known_missed.length = 0
  const r = g.report
  r.checks = 0
  r.failures = 0
  r.text = ''
  g.G.check_always(g.w, r)
}

export function game_step(g, request) {
  for (let k = 0; k < request.ticks; k += 1) one_frame(g, (request.inputs ?? []).filter((j) => j.frame === g.frame))
  return game_snapshot(g)
}

// Plays a replay a frame at a time, and prints what the C++ main prints, so a page can stop between frames.
export class Player {
  constructor(G, run, at, print) {
    this.g = new_game(G, Number(run.seed) >>> 0)
    this.frames = run.frames
    this.at = at
    this.print = print
    this.inputs = new Map()
    this.told = 0
    this.checkpoints = ''
    for (const j of run.inputs ?? []) {
      if (!this.inputs.has(j.frame)) this.inputs.set(j.frame, [])
      this.inputs.get(j.frame).push(j)
    }
    this.stops(0)
  }
  stops(frame) {
    if (this.at.includes(frame)) this.print(game_snapshot(this.g))
    if (frame % 60 === 0 && frame !== 0) this.checkpoints += (this.checkpoints === '' ? '"' : ',"') + frame + '":"' + digest_of(this.g) + '"'
  }
  get done() { return this.g.frame >= this.frames }
  step() {
    const g = this.g, f = g.frame
    one_frame(g, this.inputs.get(f) ?? [])
    for (; this.told < g.failed.length; this.told += 1) {
      const x = g.failed[this.told]
      this.print('{"type":"always","frame":' + g.frame + ',"tick":' + g.w.tick + ',"table":' + text_json(x.table) + ',"row":' + x.row + ',"what":' + text_json(x.what) + '}')
    }
    this.stops(g.frame)
  }
  finish() {
    const g = this.g
    let out = '{"type":"done","frames":' + g.frame + ',"tick":' + g.w.tick + ',"digest":"' + digest_of(g) + '","failures":' + g.failures + ',"checkpoints":{' + this.checkpoints + '}'
    if (g.bad !== '') out += ',"bad":' + text_json(g.bad)
    this.print(out + '}')
  }
}

// --- Saves: molten-save@1 text, as molten_run.hpp writes it, kept in keel-save@1 in two slots, as MOLTEN_SAVE_STORE does. ---

// The store's name. A build has one: the compiler refuses a second.
export function save_name(g) {
  return g.G.saves?.length ? g.G.saves[0][0] : ''
}
function save_sum(text) {
  const d = new Digest()
  d.text(text)
  return d.hex()
}
// One file's text: what `save` keeps, and a sum over it so a damaged file is refused and not half read.
export function save_text(g) {
  let vars = '{'
  g.G.saves.forEach(([, name, member, T], n) => { vars += (n > 0 ? ',' : '') + text_json(name) + ':' + to_json(T, g.w[member][name][0]) })
  vars += '}'
  return '{"schema":"molten-save@1","store":' + text_json(save_name(g)) + ',"sum":"' + save_sum(vars) + '","vars":' + vars + '}'
}
// True if the text was a good save of this game, and is now in it. False leaves the game alone.
export function load_text(g, text) {
  let j
  try { j = JSON.parse(text) } catch { return false }
  if (j === null || typeof j !== 'object' || !('schema' in j) || !('vars' in j) || !('sum' in j) || !('store' in j)) return false
  if (j.schema !== 'molten-save@1' || j.store !== save_name(g)) return false
  const from = text.indexOf('"vars":')
  if (from < 0 || text.length === 0 || text[text.length - 1] !== '}') return false
  if (save_sum(text.slice(from + 7, text.length - 1)) !== j.sum) return false
  const vars = j.vars
  if (vars === null || typeof vars !== 'object') return false
  const sets = []
  for (const [, name, member, T] of g.G.saves) {
    if (!(name in vars)) return false
    sets.push([member, name, from_json(T, vars[name], g.w[member][name][0])])
  }
  for (const [member, name, value] of sets) g.w[member][name][0] = value
  return true
}

// keel-save@1, docs/SAVES.md: the bytes native/platform/src/save.cpp and packages/keel/src/save.ts write.
export function save_digest(bytes) {
  let crc = 0xffffffff
  for (let n = 0; n < bytes.length; n += 1) {
    crc ^= bytes[n]
    for (let bit = 0; bit < 8; bit += 1) crc = (crc >>> 1) ^ (0xedb88320 & -(crc & 1))
  }
  return ~crc >>> 0
}
// A save: { name, version, sequence, fields: [{ name, type: 0 integer | 1 boolean | 2 bytes | 3 text, value }] }. An
// integer or boolean is a BigInt, bytes and text are Uint8Array. Null when it can't be written.
export function encode_save(save) {
  const out = [0x4b, 0x53, 0x56, 0x31]
  const u16 = (v) => out.push(v & 255, (v >>> 8) & 255)
  const u32 = (v) => { u16(v & 0xffff); u16(v >>> 16) }
  const name = encoder.encode(save.name)
  if (name.length > 255 || save.fields.length > 65535) return null
  u32(0); u32(save.sequence >>> 0); u32(save.version >>> 0)
  out.push(name.length, ...name)
  u16(save.fields.length)
  for (const f of save.fields) {
    const field = encoder.encode(f.name)
    if (field.length < 1 || field.length > 255) return null
    out.push(field.length, ...field, f.type)
    if (f.type <= 1) {
      const whole = BigInt.asUintN(64, BigInt(f.value))
      u16(8); u32(Number(whole & 0xffffffffn)); u32(Number(whole >> 32n))
    } else {
      if (f.value.length > 65535) return null
      u16(f.value.length)
      for (let n = 0; n < f.value.length; n += 1) out.push(f.value[n])
    }
  }
  const whole = out.length + 4
  for (let n = 0; n < 4; n += 1) out[4 + n] = (whole >>> (8 * n)) & 255
  u32(save_digest(Uint8Array.from(out)))
  return Uint8Array.from(out)
}
// Null if the bytes are short, torn, or fail their digest.
export function decode_save(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.length < 24 || bytes[0] !== 0x4b || bytes[1] !== 0x53 || bytes[2] !== 0x56 || bytes[3] !== 0x31) return null
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  if (view.getUint32(4, true) !== bytes.length) return null
  const end = bytes.length - 4
  if (view.getUint32(end, true) !== save_digest(bytes.subarray(0, end))) return null
  let at = 16
  const sized = (n) => { if (at + n > end) throw 0; at += n; return bytes.subarray(at - n, at) }
  try {
    const sequence = view.getUint32(8, true), version = view.getUint32(12, true)
    const name = words.decode(sized(sized(1)[0]))
    const count = sized(2) && view.getUint16(at - 2, true)
    const fields = []
    for (let n = 0; n < count; n += 1) {
      const field = words.decode(sized(sized(1)[0]))
      const type = sized(1)[0]
      if (type > 3) return null
      const size = sized(2) && view.getUint16(at - 2, true)
      if (type <= 1 && size !== 8) return null
      const value = sized(size).slice()
      fields.push({ name: field, type, value: type <= 1 ? new DataView(value.buffer).getBigInt64(0, true) : value })
    }
    return at === end ? { name, version, sequence, fields } : null
  } catch { return null }
}
const words = new TextDecoder()

// One save's two slots in a store, NAME.0 and NAME.1. A store is { read(name) -> Uint8Array or null, write(name, bytes) -> bool,
// remove(name) }, any of them async. A write goes to the slot not holding the newest good save, and is read back.
export class SaveSlots {
  constructor(store, name) { this.store = store; this.name = name }
  async slots() {
    const raw = [await this.store.read(this.name + '.0'), await this.store.read(this.name + '.1')]
    return { raw, good: raw.map((b) => (b === null ? null : decode_save(b))) }
  }
  async load() {
    const { raw, good } = await this.slots()
    const damaged = raw.some((b, n) => b !== null && b.length > 0 && good[n] === null)
    const save = good[0] && good[1] ? (good[0].sequence >= good[1].sequence ? good[0] : good[1]) : good[0] ?? good[1]
    return { save, fell_back: damaged && save !== null }
  }
  async write(save) {
    const { good } = await this.slots()
    let spare = 0, top = 0
    if (good[0] && good[1]) { spare = good[0].sequence >= good[1].sequence ? 1 : 0; top = Math.max(good[0].sequence, good[1].sequence) }
    else if (good[0]) { spare = 1; top = good[0].sequence }
    else if (good[1]) top = good[1].sequence
    const bytes = encode_save({ ...save, sequence: (top + 1) >>> 0 })
    const name = this.name + '.' + spare
    if (bytes === null || !(await this.store.write(name, bytes))) return false
    const back = await this.store.read(name)
    return back !== null && back.length === bytes.length && back.every((b, n) => b === bytes[n])
  }
}

// The text in keel-save@1 fields molten.0 up, in pieces that fit a field, as run_header.cpp's platform store does.
const PIECE = 60000
export function save_of_text(name, text) {
  const bytes = encoder.encode(text), fields = []
  for (let at = 0; at < bytes.length; at += PIECE) fields.push({ name: 'molten.' + at / PIECE, type: 3, value: bytes.subarray(at, at + PIECE) })
  return { name, version: 1, sequence: 0, fields }
}
export function text_of_save(save) {
  const parts = []
  for (let n = 0; ; n += 1) {
    const f = save.fields.find((x) => x.name === 'molten.' + n)
    if (f === undefined) break
    parts.push(f.value)
  }
  const all = new Uint8Array(parts.reduce((k, p) => k + p.length, 0))
  let at = 0
  for (const p of parts) { all.set(p, at); at += p.length }
  return words.decode(all)
}

// Browser stores. Any throw reads as nothing kept: a sandboxed page can't keep, and the game still plays.
export class IdbStore {
  static async open(db = 'keel') {
    try {
      const open = indexedDB.open(db, 1)
      open.onupgradeneeded = () => open.result.createObjectStore('saves')
      const base = await new Promise((done, fail) => { open.onsuccess = () => done(open.result); open.onerror = () => fail(open.error) })
      return new IdbStore(base)
    } catch { return new IdbStore(null) }
  }
  constructor(base) { this.base = base; this.kind = 'indexeddb' }
  run(mode, act) {
    if (this.base === null) return Promise.resolve(null)
    return new Promise((done) => {
      try {
        const t = this.base.transaction('saves', mode)
        const r = act(t.objectStore('saves'))
        t.oncomplete = () => done(r.result === undefined ? true : r.result)
        t.onerror = t.onabort = () => done(null)
      } catch { done(null) }
    })
  }
  async read(name) { const v = await this.run('readonly', (s) => s.get(name)); return v instanceof Uint8Array ? v : v instanceof ArrayBuffer ? new Uint8Array(v) : null }
  async write(name, bytes) { return (await this.run('readwrite', (s) => s.put(bytes.slice(), name))) !== null }
  async remove(name) { return (await this.run('readwrite', (s) => s.delete(name))) !== null }
}
export class LocalStore {
  constructor(prefix = 'keel/') { this.prefix = prefix; this.kind = 'localstorage' }
  read(name) {
    try {
      const v = localStorage.getItem(this.prefix + name)
      if (v === null) return null
      const s = atob(v), out = new Uint8Array(s.length)
      for (let n = 0; n < s.length; n += 1) out[n] = s.charCodeAt(n)
      return out
    } catch { return null }
  }
  write(name, bytes) {
    try {
      let s = ''
      for (let n = 0; n < bytes.length; n += 1) s += String.fromCharCode(bytes[n])
      localStorage.setItem(this.prefix + name, btoa(s))
      return true
    } catch { return false }
  }
  remove(name) { try { localStorage.removeItem(this.prefix + name); return true } catch { return false } }
}

// A host's keeper: restores at start, and writes only what changed. One write at a time.
export class Keeper {
  constructor(store) { this.store = store; this.last = ''; this.queue = Promise.resolve() }
  slots(g) { return new SaveSlots(this.store, save_name(g)) }
  async restore(g) {
    if (save_name(g) === '') return false
    const { save } = await this.slots(g).load()
    if (save === null) return false
    const text = text_of_save(save)
    if (!load_text(g, text)) return false
    this.last = text
    return true
  }
  keep(g) {
    if (save_name(g) === '') return Promise.resolve(false)
    const now = save_text(g)
    if (now === this.last) return this.queue.then(() => false)
    this.last = now
    this.queue = this.queue.then(() => this.slots(g).write(save_of_text(save_name(g), now)))
    return this.queue
  }
  async forget(g) {
    if (save_name(g) === '') return
    await this.store.remove(save_name(g) + '.0')
    await this.store.remove(save_name(g) + '.1')
    this.last = ''
  }
  // The newest good slot's bytes: a keel-save@1 file any target with these fields can load.
  async export_file(g) {
    const { raw, good } = await this.slots(g).slots()
    const n = good[0] && good[1] ? (good[0].sequence >= good[1].sequence ? 0 : 1) : good[0] ? 0 : good[1] ? 1 : -1
    return n < 0 ? null : raw[n]
  }
  // A file from another target becomes the newest save here. False if it isn't a good keel-save@1 of this game.
  async import_file(g, bytes) {
    const save = decode_save(bytes)
    if (save === null || save.name !== save_name(g)) return false
    const text = text_of_save(save)
    const probe = { ...g, w: { ...g.w } }
    for (const [, , member] of g.G.saves) probe.w[member] = { ...g.w[member] }
    for (const [, name, member] of g.G.saves) probe.w[member][name] = g.w[member][name].slice()
    if (!load_text(probe, text)) return false
    return this.slots(g).write(save)
  }
}

export default {
  TICK, bool, text, vec3, row, handle, real, i8, i16, i32, i64, u8, u16, u32, u64, opt, list, arr, struct, enumeration, zero,
  vadd, vsub, vneg, vmul, smul, vdiv, length, unit, i, u, to_i64, to_u64, f32_of, round, pow, powf, ipow, mix, mixf, wrap, bmin, bmax, in_range,
  rmul, rdiv, wrap_range, qmul, qdiv, to_fixed, clamp_int, clamp_real, clamp_real64, clamp_fixed, step_down, bstep_down, known, known_at, sin8, cos8, code_at, text_size, shown, text_of_real, dcos, dsin,
  utf16_at, div, rem, clz, rotl, f64_bits, f32_bits, bits_f64, bits_f32, /*DMATH-NAMES*//*UI-NAMES*/
  near, where, every, get_row, first_row, closest_row, deliver, settle_ends, erase_rows, with_item,
  bits, bits_of, same, part, select, finish, number_of, path_of, fnv, from_json, set_seed, Report, Sample, Digest,
  drawn_at: { x: 0, y: 0, z: 0 },
}
)RUNTIME";

const char* const kTsRuntimeTypes = R"RUNTIME(// molten.d.ts: the runtime's calls are checked by the compiler that wrote them, so they stay open here.
declare const runtime: { [name: string]: any }
export default runtime
export function new_game(game: any, seed: number): any
export function digest_of(g: any): string
export function game_snapshot(g: any, withLets?: boolean): string
export function game_step(g: any, request: any): string
export function one_frame(g: any, inputs: any[]): void
export class Player { constructor(game: any, run: any, at: number[], print: (line: string) => void); done: boolean; step(): void; finish(): void; g: any }
export class Digest { byte(b: number): void; hex(): string }
export function save_name(g: any): string
export function save_text(g: any): string
export function load_text(g: any, text: string): boolean
export function save_digest(bytes: Uint8Array): number
export function encode_save(save: any): Uint8Array | null
export function decode_save(bytes: Uint8Array): any
export function save_of_text(name: string, text: string): any
export function text_of_save(save: any): string
export class SaveSlots { constructor(store: any, name: string); load(): Promise<any>; write(save: any): Promise<boolean> }
export class IdbStore { static open(db?: string): Promise<IdbStore>; kind: string; read(name: string): Promise<Uint8Array | null>; write(name: string, bytes: Uint8Array): Promise<boolean>; remove(name: string): Promise<boolean> }
export class LocalStore { constructor(prefix?: string); kind: string; read(name: string): Uint8Array | null; write(name: string, bytes: Uint8Array): boolean; remove(name: string): boolean }
export class Keeper { constructor(store: any); restore(g: any): Promise<boolean>; keep(g: any): Promise<boolean>; forget(g: any): Promise<void>; export_file(g: any): Promise<Uint8Array | null>; import_file(g: any, bytes: Uint8Array): Promise<boolean> }
)RUNTIME";

// Takes the C++ run's arguments: a replay file, then the frames to print a snapshot at.
const char* const kTsRunMain = R"RUNTIME(// run.mjs: plays a replay file on the TS engine and prints what the C++ program prints. Written by the molten tools. Do not edit.
import { readFileSync, writeSync } from 'node:fs'
import { Player } from './molten.js'
import { game } from './GAME_FILE'

let run
try {
  run = JSON.parse(readFileSync(process.argv[2], 'utf8'))
} catch {
  console.log('{"type":"done","bad":"the replay file doesn\'t parse"}')
  process.exit(3)
}
const at = process.argv.slice(3).map(Number)
const write = (text) => { let n = 0; const b = Buffer.from(text); while (n < b.length) n += writeSync(1, b, n) }
let out = ''
const print = (line) => { out += line + '\n'; if (out.length > 65536) { write(out); out = '' } }
const player = new Player(game, run, at, print)
while (!player.done) player.step()
player.finish()
write(out)
)RUNTIME";

// A page with no WASM: it plays a replay and shows the frame. window.molten_done tells a tester it finished.
const char* const kTsPage = R"RUNTIME(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Molten</title>
<style>
  :root { color-scheme: dark; }
  html, body { margin: 0; height: 100%; background: #05070c; color: #cfd8e3; font: 13px/1.4 ui-monospace, Menlo, monospace; }
  canvas { position: fixed; inset: 0; width: 100%; height: 100%; display: block; }
  #tell { position: fixed; left: 8px; bottom: 6px; white-space: pre; pointer-events: none; }
</style>
</head>
<body>
<canvas id="view"></canvas>
<div id="tell"></div>
<script type="module">
import { Player, game_snapshot, new_game, one_frame, save_name, save_text, save_of_text, Keeper, SaveSlots, IdbStore, LocalStore } from './molten.js'
import { game, host } from './game.js'
import * as hosted from './host.js'
/*UI-IMPORT*/
const params = new URLSearchParams(location.search)
let view = document.getElementById('view')
const tell = document.getElementById('tell')
const paint = hosted.attach(host, view, game)
/*UI-SETUP*/const stops = (params.get('stops') ?? '').split(',').filter(Boolean).map(Number)
const post = (path, body) => (params.has('report') ? fetch(path, { method: 'POST', body }) : Promise.resolve())
const wasm_count = () => performance.getEntriesByType('resource').filter((r) => r.name.endsWith('.wasm')).length
// A host with a GPU says when it's ready and what it got; the plain view is ready at once.
const ready = async () => {
  const got = (await paint.ready) ?? { gpu: 'none' }
  view = document.getElementById('view') ?? view
  return got
}

// A picture a tester keeps: the host's own (settled, fixed size), or the canvas.
async function shot(g) {
  if (!paint.shot) return view.toDataURL('image/png')
  const rgba = await paint.shot(g)
  const c = document.createElement('canvas')
  c.width = 1280, c.height = 720
  c.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(rgba.buffer, rgba.byteOffset, rgba.byteLength), 1280, 720), 0, 0)
  return c.toDataURL('image/png')
}

// A tester's whole run as fast as it goes, drawing now and then. Pictures at the stops.
async function play_fast(run, got) {
  const lines = []
  const start = performance.now()
  const player = new Player(game, run, stops, (line) => lines.push(line))
  const seen = new Set(stops)
  let draws = 0
  while (!player.done) {
    const until = performance.now() + (params.has('fast') ? 40 : 12)
    while (!player.done && performance.now() < until) {
      player.step()
      if (seen.has(player.g.frame)) break
    }
    game.draw(player.g.w)
    paint(player.g)/*UI-PAINT-FAST*/
    draws += 1
    tell.textContent = `frame ${player.g.frame} of ${run.frames}\ntick ${player.g.w.tick}`
    if (seen.has(player.g.frame)) {
      seen.delete(player.g.frame)
      if (params.has('report')) await post(`/shot/${player.g.frame}`, await shot(player.g))
    }
    await new Promise((r) => setTimeout(r, 0))
  }
  player.finish()
  const ms = performance.now() - start
  tell.textContent += `\ndone in ${(ms / 1000).toFixed(1)} s`
  // ?capture=1: every GPU program the run compiled, for the tools that make shaders ahead (WGSL for WebGPU).
  if (params.has('capture') && paint.captured) await post('/capture', JSON.stringify(paint.captured()))
  await post('/done', JSON.stringify({ ms, draws, gpu: got, agent: navigator.userAgent, wasm: wasm_count(), lines }))
  window.molten_done = lines[lines.length - 1]
}

const sorted_stats = (a) => {
  const s = [...a].sort((x, y) => x - y)
  const at = (q) => s.length ? s[Math.min(s.length - 1, Math.floor(q * s.length))] : 0
  return { n: s.length, p50: at(0.5), p95: at(0.95), p99: at(0.99), worst: s.length ? s[s.length - 1] : 0, mean: s.length ? s.reduce((x, y) => x + y, 0) / s.length : 0 }
}

// Play at the game's own pace, 60 ticks a second, drawing every display frame: what a player gets. The replay plays first, and a
// game key takes over from it (as the WASM page does); with ?play=1, or with no replay, the player has it from the start and the
// save is restored and kept. ?seconds=N stops a tester's run after N seconds of play; the replay's own end stops it otherwise.
async function play_live(run, got) {
  const TICKS = 60
  const by_hand = params.has('play') || run === null
  const lines = []
  const player = run !== null ? new Player(game, run, stops, (line) => lines.push(line)) : null
  const g = player ? player.g : new_game(game, 7)
  // What a tester or a player's console can read: the game being played and its snapshot.
  window.molten_play = { g, snapshot: () => game_snapshot(g), button_at: (x, y) => paint.button_at?.(x, y) ?? null }
  const keys = hosted.new_keys ? hosted.new_keys() : null
  const pilot = hosted.Pilot ? new hosted.Pilot() : null
  let taken = by_hand
  if (by_hand) {
    await saves.restore(g)
    saves.watch(g)
  }
  addEventListener('keydown', (e) => { if (keys && hosted.key_event(keys, e.code, true)) { taken = true; e.preventDefault() } })
  addEventListener('keyup', (e) => { if (keys && hosted.key_event(keys, e.code, false)) e.preventDefault() })
  let click = null
  view.addEventListener('click', (e) => {
    const r = view.getBoundingClientRect()
    click = [Math.floor((e.clientX - r.left) * view.width / r.width), Math.floor((e.clientY - r.top) * view.height / r.height)]
  })
  const seconds = Number(params.get('seconds') ?? 0)
  const gaps = [], cpu = [], ticks_drawn = []
  let then = performance.now(), debt = 0, first = null, began = then, frames = 0
  const step_once = () => {
/*UI-TAKEN*/    if (!taken && player && !player.done) return player.step()
    if (pilot) pilot.apply(host, keys)
    one_frame(g, [/*UI-TAKE*/])
    if (by_hand || taken) saves.tick(g)
  }
  // ?clock=timer paces by a 60 Hz timer instead of the display, for a browser that stops drawing a page nobody can see (Safari
  // opened by a tester on a screen that's asleep). Its frame gaps then measure the timer, not the display.
  let due = 0
  const next = params.get('clock') === 'timer' ? (fn) => { due += 1000 / 60; setTimeout(() => fn(performance.now()), Math.max(0, due - performance.now())) } : (fn) => requestAnimationFrame(fn)
  return new Promise((resolve) => {
    const frame = (now) => {
      const t0 = performance.now()
      debt = Math.min(debt + (now - then) / 1000 * TICKS, 12)
      if (frames > 0) gaps.push(now - then)
      then = now
      let n = 0
      for (; debt >= 1; debt -= 1, n += 1) step_once()
      if (click && paint.button_at) {
        const b = paint.button_at(click[0], click[1])
        if (b && hosted.press_input) {
          const p = hosted.press_input(b)
          game.do_action(g.w, p.action, p.value)
          game.settle(g.w)
          saves.keep(g)
        }
        click = null
      }
      game.draw(g.w)
      paint(g)/*UI-PAINT*/
      cpu.push(performance.now() - t0)
      ticks_drawn.push(n)
      frames += 1
      if (first === null) first = performance.now()
      if (frames % 30 === 0) tell.textContent = `frame ${g.frame}${player && !taken ? ' of ' + run.frames : ''}\ntick ${g.w.tick}\n${got.gpu ?? ''}`
      const over = (seconds > 0 && now - began >= seconds * 1000) || (!by_hand && !taken && player && player.done && params.has('report'))
      if (!over) return next(frame)
      if (player && player.done) player.finish()
      resolve({ first, frames, gaps, cpu, ticks_drawn, lines, frame: g.frame })
    }
    due = performance.now()
    next((now) => { then = began = due = now; next(frame) })
  })
}

// What one frame costs with the GPU's work included: draw, then wait for the GPU, at frames spread over the replay.
async function bench_frames(run) {
  const player = new Player(game, run, [], () => {})
  const every = Number(params.get('every') ?? 60)
  const costs = [], cpu = []
  while (!player.done) {
    for (let k = 0; k < every && !player.done; k += 1) player.step()
    const t0 = performance.now()
    game.draw(player.g.w)
    paint(player.g)
    const t1 = performance.now()
    await paint.gfx?.finish?.()
    costs.push(performance.now() - t0)
    cpu.push(t1 - t0)
  }
  return { every, gpu_frame: sorted_stats(costs), cpu_frame: sorted_stats(cpu) }
}

async function play() {
  const got_ready = ready()
  const run = await fetch('./replay.json').then((r) => (r.ok ? r.json() : null), () => null)
  const got = await got_ready
  const start_ms = performance.now()
  const pace = params.get('pace')
  if (pace === null && params.has('report')) return play_fast(run, got)
  if (pace === 'bench') {
    const out = await bench_frames(run)
    await post('/perf', JSON.stringify({ mode: 'bench', gpu: got, agent: navigator.userAgent, ready_ms: start_ms, ...out }))
    window.molten_done = 'bench'
    return
  }
  const live = await play_live(run, got)
  const perf = { mode: 'live', gpu: got, agent: navigator.userAgent, wasm: wasm_count(), ready_ms: start_ms, first_frame_ms: live.first, frames: live.frames, game_frame: live.frame,
    frame_gap: sorted_stats(live.gaps), cpu_frame: sorted_stats(live.cpu), ticks_a_frame: sorted_stats(live.ticks_drawn), stats: paint.stats?.() ?? null }
  await post('/perf', JSON.stringify(perf))
  if (live.lines.length) await post('/done', JSON.stringify({ ms: performance.now() - start_ms, gpu: got, agent: navigator.userAgent, wasm: wasm_count(), lines: live.lines }))
  window.molten_done = live.lines[live.lines.length - 1] ?? 'live'
}

// --- Saves: keel-save@1 in two slots, in IndexedDB, or localStorage with ?store=local. Kept apart from the play loop. ---
// A host that plays by hand calls saves.restore(g) at start, saves.tick(g) each frame (a keep every 600), saves.keep(g) after
// a dock action, and saves.watch(g) once for pagehide. A replay doesn't restore or keep, as on C++.
// ?save=trip: a tester's round trip. GET /save/in (a keel-save@1 file) is imported, a new game restores it, plays the replay's
// first `until` frames (1342 by default, through the first buy), keeps, and POSTs both texts and the file to /save/out.
// ?save=bench: write and read times of both stores, POSTed to /save/out.
const saves = {
  keeper: null,
  async open() {
    this.keeper ??= new Keeper(params.get('store') === 'local' ? new LocalStore() : await IdbStore.open())
    return this.keeper
  },
  async restore(g) { return (await this.open()).restore(g) },
  async keep(g) { return (await this.open()).keep(g) },
  async forget(g) { return (await this.open()).forget(g) },
  tick(g) { if (g.frame % 600 === 0) this.keep(g) },
  watch(g) {
    addEventListener('pagehide', () => this.keep(g))
    addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden') this.keep(g) })
  },
  // The newest save as a file a player keeps, and a file from another target back in.
  async download(g) {
    const bytes = await (await this.open()).export_file(g)
    if (bytes === null) return false
    const a = Object.assign(document.createElement('a'), { href: URL.createObjectURL(new Blob([bytes])), download: save_name(g) + '.0' })
    a.click()
    return true
  },
  async upload(g, file) { return (await this.open()).import_file(g, new Uint8Array(await file.arrayBuffer())) },
}
window.molten_saves = saves
const base64 = (bytes) => { let s = ''; for (const b of bytes) s += String.fromCharCode(b); return btoa(s) }

async function save_trip() {
  const run = await (await fetch('./replay.json')).json()
  const keeper = await saves.open()
  const until = Number(params.get('until') ?? 1342)
  let g = new_game(game, Number(run.seed) >>> 0)
  await keeper.forget(g)
  const got = await fetch('/save/in')
  const imported = got.ok ? await keeper.import_file(g, new Uint8Array(await got.arrayBuffer())) : false
  g = new_game(game, Number(run.seed) >>> 0)
  const fresh = new Keeper(keeper.store)
  const restored = await fresh.restore(g)
  const start = save_text(g)
  const by = new Map()
  for (const j of run.inputs ?? []) { if (!by.has(j.frame)) by.set(j.frame, []); by.get(j.frame).push(j) }
  while (g.frame < until) {
    one_frame(g, by.get(g.frame) ?? [])
    if (g.frame % 600 === 0) await fresh.keep(g)
  }
  await fresh.keep(g)
  const file = await fresh.export_file(g)
  await fetch('/save/out', { method: 'POST', body: JSON.stringify({ agent: navigator.userAgent, store: keeper.store.kind, imported, restored, start, end: save_text(g), frame: g.frame, file: file && base64(file) }) })
  tell.textContent = 'save trip done'
}

async function save_bench() {
  const out = { agent: navigator.userAgent }
  for (const store of [await IdbStore.open('keel-bench'), new LocalStore('keel-bench/')]) {
    for (const size of [400, 60000]) {
      const save = save_of_text('bench', 'x'.repeat(size))
      const slots = new SaveSlots(store, 'bench')
      const writes = [], reads = []
      for (let n = 0; n < 40; n += 1) {
        let t = performance.now()
        if (!(await slots.write(save))) throw new Error(store.kind + ' write failed')
        writes.push(performance.now() - t)
        t = performance.now()
        if ((await slots.load()).save === null) throw new Error(store.kind + ' read failed')
        reads.push(performance.now() - t)
      }
      const mid = (a) => a.sort((x, y) => x - y)[a.length >> 1]
      out[store.kind + '-' + size] = { write_ms: mid(writes), read_ms: mid(reads), worst_write_ms: Math.max(...writes) }
      await store.remove('bench.0')
      await store.remove('bench.1')
    }
  }
  await fetch('/save/out', { method: 'POST', body: JSON.stringify(out) })
  tell.textContent = 'save bench done'
}

const saving = params.get('save')
;(saving === 'trip' ? save_trip() : saving === 'bench' ? save_bench() : play()).catch(async (e) => {
  tell.textContent = String(e?.stack ?? e)
  await post('/fail', String(e?.stack ?? e))
  if (saving) await fetch('/save/out', { method: 'POST', body: JSON.stringify({ fail: String(e?.stack ?? e) }) })
})
</script>
</body>
</html>
)RUNTIME";

// What a page shows with no ENTRY.host.js beside the entry: a plan of every table's rows around the first one. A view to read a run by, not a renderer.
const char* const kTsHost = R"RUNTIME(// host.js: the plain view. Written by the molten tools. Put ENTRY.host.js beside the entry to replace it.
const place = (table, r) => table.at?.[r] ?? table.flight?.[r]?.at ?? null
export function attach(host, canvas, game) {
  const c = canvas.getContext('2d')
  canvas.width = 1280
  canvas.height = 720
  const inks = ['#7fd4ff', '#ffb45c', '#8cf0a0', '#f58fb5', '#c9a6ff', '#e8e27a']
  return (g) => {
    c.fillStyle = '#05070c'
    c.fillRect(0, 0, 1280, 720)
    c.font = '14px monospace'
    let centre = null, line = 0
    game.tables.forEach(([name, , member], n) => {
      const t = g.w[member]
      centre ??= t.count > 0 ? place(t, 0) : null
      c.fillStyle = inks[n % inks.length]
      c.fillText(`${name} ${t.count}`, 12, 22 + line * 18)
      line += 1
      for (let r = 0; r < t.count; r += 1) {
        const at = place(t, r)
        if (at === null || centre === null) continue
        const x = 640 + (at.x - centre.x) / 60, y = 360 + (at.z - centre.z) / 60
        c.fillRect(x - 3, y - 3, 6, 6)
      }
    })
  }
}
)RUNTIME";

// shape_view.js, beside a browser build whose level has the editor's shapes: each shape meshed with @keel-engine/shapes (the
// shapes/ folder beside it), once per key and node, and drawn at its place from a camera, into a picture's pixels. Any host
// can use it: `const shapes = new ShapeView(); host.draw_shape = (k, at, n) => shapes.add(k, at, n)`, then after the game's
// draw `shapes.draw(rgba, w, h, camera); shapes.begin()`.
const char* const kTsShapeView = R"RUNTIME(// shape_view.js: the level's shapes in the page. Written by the molten tools.
import { meshOf } from './shapes/index.js'

const HUES = 8
// One colour a hue round the wheel, as the desktop's eight looks: a shape wears the one its key picks.
function hue_of(key) {
  let h = 2166136261
  for (let i = 0; i < key.length; i += 1) h = Math.imul(h ^ key.charCodeAt(i), 16777619) >>> 0
  const a = (((h ^ (h >>> 16)) >>> 0) % HUES) / HUES * Math.PI * 2
  return [0.62 + 0.22 * Math.cos(a), 0.62 + 0.22 * Math.cos(a - 2.094), 0.62 + 0.22 * Math.cos(a + 2.094)]
}

export class ShapeView {
  constructor() {
    this.cache = new Map()  // key -> { node, mesh, colour, why }
    this.frame = []
    this.meshes = 0         // How many times a node was meshed: a move doesn't mesh again.
  }
  begin() { this.frame = [] }
  // One shape this frame: its level key, where it stands ({x, y, z}), and its packages/shapes node.
  add(key, at, node) {
    const text = JSON.stringify(node)
    let m = this.cache.get(key)
    if (m === undefined || m.node !== text) {
      m = { node: text, mesh: null, colour: hue_of(String(key)), why: '' }
      try { m.mesh = meshOf(node) } catch (e) { m.why = String(e?.message ?? e) }
      this.cache.set(key, m)
      this.meshes += 1
    }
    this.frame.push({ key: String(key), at: [at.x, at.y, at.z], m })
  }
  // A camera over a level w by h (x on x, y on z): its middle, from the south and above, all of it in view. As the desktop's.
  static overview(w, h, fov = 60) {
    const span = Math.max(w, h, 1), dist = span * 0.75 / Math.tan(fov * Math.PI / 360), pitch = 50 * Math.PI / 180
    const target = [w / 2, 0, h / 2]
    return { eye: [target[0], dist * Math.sin(pitch), target[2] + dist * Math.cos(pitch)], target, fov }
  }
  // Draws this frame's shapes into rgba (w * h * 4 bytes, the top row first) over what's there, lit from above, with a depth
  // buffer. Gives how many pixels it painted.
  draw(rgba, w, h, cam) {
    const f = sub(cam.target, cam.eye), fl = Math.hypot(...f)
    const fw = fl > 0 ? f.map((v) => v / fl) : [0, 0, -1]
    let r = [-fw[2], 0, fw[0]]
    const rl = Math.hypot(r[0], r[2])
    r = rl > 1e-9 ? [r[0] / rl, 0, r[2] / rl] : [1, 0, 0]
    const u = [r[1] * fw[2] - r[2] * fw[1], r[2] * fw[0] - r[0] * fw[2], r[0] * fw[1] - r[1] * fw[0]]
    const t = Math.tan(cam.fov * Math.PI / 360), aspect = w / h
    const depth = new Float32Array(w * h).fill(Infinity)
    const sun = norm([-0.4, 1, 0.55])
    let painted = 0
    for (const { at, m } of this.frame) {
      if (m.mesh === null) continue
      const p = m.mesh.positions, n = m.mesh.normals, idx = m.mesh.indices
      const sx = [], sy = [], sz = []
      for (let i = 0; i < p.length; i += 3) {
        const d = [p[i] + at[0] - cam.eye[0], p[i + 1] + at[1] - cam.eye[1], p[i + 2] + at[2] - cam.eye[2]]
        const z = dot(d, fw)
        sz.push(z)
        sx.push(w / 2 + dot(d, r) / (Math.max(z, 1e-4) * t * aspect) * (w / 2))
        sy.push(h / 2 - dot(d, u) / (Math.max(z, 1e-4) * t) * (h / 2))
      }
      for (let k = 0; k + 2 < idx.length; k += 3) {
        const a = idx[k], b = idx[k + 1], c = idx[k + 2]
        if (sz[a] < 0.05 || sz[b] < 0.05 || sz[c] < 0.05) continue
        const area = (sx[b] - sx[a]) * (sy[c] - sy[a]) - (sx[c] - sx[a]) * (sy[b] - sy[a])
        if (area === 0) continue
        const nn = norm([n[a * 3] + n[b * 3] + n[c * 3], n[a * 3 + 1] + n[b * 3 + 1] + n[c * 3 + 1], n[a * 3 + 2] + n[b * 3 + 2] + n[c * 3 + 2]])
        if (dot(nn, fw) > 0.2) continue  // Its back, seen from here.
        const light = 0.45 + 0.55 * Math.max(0, dot(nn, sun))
        const cr = Math.round(255 * Math.min(1, m.colour[0] * light)), cg = Math.round(255 * Math.min(1, m.colour[1] * light)), cb = Math.round(255 * Math.min(1, m.colour[2] * light))
        const x0 = Math.max(0, Math.floor(Math.min(sx[a], sx[b], sx[c]))), x1 = Math.min(w - 1, Math.ceil(Math.max(sx[a], sx[b], sx[c])))
        const y0 = Math.max(0, Math.floor(Math.min(sy[a], sy[b], sy[c]))), y1 = Math.min(h - 1, Math.ceil(Math.max(sy[a], sy[b], sy[c])))
        for (let y = y0; y <= y1; y += 1) {
          const py = y + 0.5
          for (let x = x0; x <= x1; x += 1) {
            const px = x + 0.5
            const w0 = ((sx[b] - px) * (sy[c] - py) - (sx[c] - px) * (sy[b] - py)) / area
            const w1 = ((sx[c] - px) * (sy[a] - py) - (sx[a] - px) * (sy[c] - py)) / area
            const w2 = 1 - w0 - w1
            if (w0 < 0 || w1 < 0 || w2 < 0) continue
            const z = w0 * sz[a] + w1 * sz[b] + w2 * sz[c], i = y * w + x
            if (z >= depth[i]) continue
            depth[i] = z
            rgba[i * 4] = cr, rgba[i * 4 + 1] = cg, rgba[i * 4 + 2] = cb, rgba[i * 4 + 3] = 255
            painted += 1
          }
        }
      }
    }
    return painted
  }
  // The box around this frame's triangles in world units: { min, max }, or null with none.
  box() {
    let lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity], any = false
    for (const { at, m } of this.frame) {
      const p = m.mesh?.positions ?? []
      for (let i = 0; i < p.length; i += 3) {
        for (let k = 0; k < 3; k += 1) lo[k] = Math.min(lo[k], p[i + k] + at[k]), hi[k] = Math.max(hi[k], p[i + k] + at[k])
        any = true
      }
    }
    return any ? { min: lo, max: hi } : null
  }
}

const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
const norm = (a) => { const l = Math.hypot(a[0], a[1], a[2]); return l > 0 ? [a[0] / l, a[1] / l, a[2] / l] : [0, 1, 0] }
)RUNTIME";

// host.js for a browser build with the editor's shapes and no ENTRY.host.js: the plain view, then the level's shapes over it,
// from a camera over the level (shape_view.js).
const char* const kTsShapesHost = R"RUNTIME(// host.js: the plain view, and the level's shapes. Written by the molten tools. Put ENTRY.host.js beside the entry to replace it.
import { ShapeView } from './shape_view.js'
import { level_size } from './game.js'

const place = (table, r) => table.at?.[r] ?? table.flight?.[r]?.at ?? null
export function attach(host, canvas, game) {
  const c = canvas.getContext('2d')
  canvas.width = 1280
  canvas.height = 720
  const inks = ['#7fd4ff', '#ffb45c', '#8cf0a0', '#f58fb5', '#c9a6ff', '#e8e27a']
  const shapes = new ShapeView()
  host.draw_shape = (key, at, node) => shapes.add(key, at, node)
  const size = level_size()
  const paint = (g) => {
    c.fillStyle = '#05070c'
    c.fillRect(0, 0, 1280, 720)
    if (shapes.frame.length > 0) {
      const picture = c.getImageData(0, 0, 1280, 720)
      shapes.draw(picture.data, 1280, 720, paint.camera ?? ShapeView.overview(size[0], size[1]))
      c.putImageData(picture, 0, 0)
    }
    shapes.begin()
    c.font = '14px monospace'
    let centre = null, line = 0
    game.tables.forEach(([name, , member], n) => {
      const t = g.w[member]
      centre ??= t.count > 0 ? place(t, 0) : null
      c.fillStyle = inks[n % inks.length]
      c.fillText(`${name} ${t.count}`, 12, 22 + line * 18)
      line += 1
      for (let r = 0; r < t.count; r += 1) {
        const at = place(t, r)
        if (at === null || centre === null) continue
        const x = 640 + (at.x - centre.x) / 60, y = 360 + (at.z - centre.z) / 60
        c.fillRect(x - 3, y - 3, 6, 6)
      }
    })
  }
  paint.shapes = shapes  // An editor's camera goes in paint.camera ({eye, target, fov}); null is the one over the level.
  paint.camera = null
  return paint
}
)RUNTIME";

}  // namespace molten
