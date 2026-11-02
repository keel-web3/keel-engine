// native/keel/src/core/colour.cpp: palette.ts's oklch and look.ts's rampColours as the C++ has them, with dcos, dsin and dpow
// (fdlibm) where the TypeScript used Math, so the bytes are the native ones on every browser.
import { dcos, dsin, dpow } from './dmath.js'

const kPi = 3.141592653589793

export const LookFinish = Object.freeze({ matte: 'matte', cloth: 'cloth', leather: 'leather', metal: 'metal', glow: 'glow' })
/** The finishes in order: what `static_cast<int>(finish)` gives. */
export const LOOK_FINISHES = Object.freeze(['matte', 'cloth', 'leather', 'metal', 'glow'])
export const finish_ordinal = (f) => LOOK_FINISHES.indexOf(f)

/** JavaScript's Math.round is the C++'s js_round. */
export const js_round = (x) => Math.round(x)

const clamp = (v, a, b) => (v < a ? a : v > b ? b : v)

export function oklab_to_linear(L, a, b) {
  const l_ = L + 0.3963377774 * a + 0.2158037573 * b
  const m_ = L - 0.1055613458 * a - 0.0638541728 * b
  const s_ = L - 0.0894841775 * a - 1.291485548 * b
  const l = dpow(l_, 3)
  const m = dpow(m_, 3)
  const s = dpow(s_, 3)
  return [
    4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
    -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
    -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s,
  ]
}

export function in_gamut(rgb) {
  for (const c of rgb) if (!(c >= -0.0005 && c <= 1.0005)) return false
  return true
}

export function encode_srgb(c) {
  const v = clamp(c, 0, 1)
  // static_cast<int> of an integral double.
  return Math.trunc(js_round(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * dpow(v, 1 / 2.4) - 0.055)))
}

export function oklch(L, C, hue_deg) {
  const h = (hue_deg * kPi) / 180
  const ch = dcos(h), sh = dsin(h)
  let rgb = oklab_to_linear(L, C * ch, C * sh)
  if (!in_gamut(rgb)) {
    let lo = 0, hi = C
    for (let step = 0; step < 18; ++step) {
      const mid = (lo + hi) / 2
      if (in_gamut(oklab_to_linear(L, mid * ch, mid * sh))) lo = mid
      else hi = mid
    }
    rgb = oklab_to_linear(L, lo * ch, lo * sh)
  }
  return [encode_srgb(rgb[0]), encode_srgb(rgb[1]), encode_srgb(rgb[2])]
}

/** C++'s std::max / std::min on doubles: the first argument unless the second is strictly greater (smaller). */
const std_max = (a, b) => (a < b ? b : a)
const std_min = (a, b) => (b < a ? b : a)

/** r: a RoleRamp { hue, chroma, light, span, finish }. */
export function ramp_colours(r, len) {
  const n = Math.trunc(std_max(1.0, js_round(len)))
  const H = r.hue, C = r.chroma, L = r.light, span = r.span
  const finish = r.finish ?? LookFinish.matte
  let L0 = L - span * 0.55, L1 = L + span * 0.45
  if (finish === LookFinish.metal) {
    L0 = L - span * 0.7
    L1 = std_max(L1, 0.93)
  }
  if (finish === LookFinish.glow) {
    L0 = L - span * 0.35
    L1 = 0.97
  }
  L0 = clamp(L0, 0.06, 0.9)
  L1 = clamp(L1, L0 + 0.08, 0.98)
  const turn = finish === LookFinish.metal ? 18 : finish === LookFinish.leather ? 12 : 9
  const toward = (h, anchor) => {
    const d = (((anchor - h) % 360) + 540) % 360 - 180
    const sign = d > 0 ? 1 : d < 0 ? -1 : d
    return sign * std_min(Math.abs(d), turn)
  }
  const out = []
  for (let i = 0; i < n; ++i) {
    const t = n === 1 ? 0.55 : i / (n - 1)
    const Lt = L0 + (L1 - L0) * t
    let Ct = C * dsin(kPi * (0.12 + 0.76 * t))
    if (finish === LookFinish.metal) Ct = C * (1 - t * t * 0.8) + 0.004
    if (finish === LookFinish.glow) Ct = C * (t < 0.85 ? 1 : 1 - (t - 0.85) * 4)
    if (finish === LookFinish.cloth) Ct *= 0.92
    const Ht = H + (t < 0.5 ? toward(H, 285) * (0.5 - t) * 2 : toward(H, 85) * (t - 0.5) * 2)
    out.push(oklch(Lt, std_max(0.0, Ct), Ht))
  }
  return out
}
