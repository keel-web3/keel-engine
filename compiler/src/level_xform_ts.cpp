// level_xform.hpp's TS twin (EU1): a placed thing's world transform, line for line, over JSON.parse's values. A TS build
// that carries transforms has it beside level_start. Every number is a BigInt, and BigInt's / truncates as C++'s does, so
// both engines make the same bits. A number JSON.parse gave is read as String(n) spells it: a level's transform values have
// at most 15 digits (MOL1401), so that is the very value the level spells.
#include "level.hpp"

namespace molten {

namespace {

// Typed or not: `$T` is ": any" in a typed build and empty in a plain one, `$S` ": string".
const char* const kLevelXformTs = R"TS(const xf_spot$ = 10000n
const xf_turn$ = 1000n
const xf_q$ = 1073741824n
const xf_pi$ = 3373259426n
const xf_far$ = 2147483647n
const xf_most_turn$ = 360000n
const xf_least_scale$ = 10n
const xf_most_scale$ = 10000000n
function xf_rdiv$(a$T, b$T)$T { return a >= 0n ? (a + b / 2n) / b : -((-a + b / 2n) / b) }
function xf_mag$(a$T)$T { return a < 0n ? -a : a }
function xf_new$()$T { return { x: 0n, y: 0n, yaw: 0n, pitch: 0n, roll: 0n, sx: xf_spot$, sy: xf_spot$, sz: xf_spot$ } }
function xf_has$(v$T)$T { return v !== undefined && v !== null }
function xf_str$(v$T)$S { return typeof v === 'string' || typeof v === 'number' ? String(v) : '' }
function xf_units$(v$T, unit$T)$T {
  const t = xf_str$(v)
  const places = unit === xf_spot$ ? 4 : 3
  let i = 0
  let neg = false
  if (i < t.length && (t[i] === '-' || t[i] === '+')) { neg = t[i] === '-'; i += 1 }
  let digits = ''
  let exp = 0
  let dot = false
  for (; i < t.length; i += 1) {
    const c = t[i]
    if (c >= '0' && c <= '9') { digits += c; if (dot) exp -= 1 } else if (c === '.' && !dot) { dot = true } else { break }
  }
  if (digits === '') return null
  if (i < t.length) {
    if (t[i] !== 'e' && t[i] !== 'E') return null
    i += 1
    let eneg = false
    if (i < t.length && (t[i] === '-' || t[i] === '+')) { eneg = t[i] === '-'; i += 1 }
    let e = 0
    let any = false
    for (; i < t.length && t[i] >= '0' && t[i] <= '9'; i += 1) { if (e < 100000) e = e * 10 + (t.charCodeAt(i) - 48); any = true }
    if (!any || i !== t.length) return null
    exp += eneg ? -e : e
  }
  let lead = 0
  while (lead < digits.length && digits[lead] === '0') lead += 1
  digits = digits.slice(lead)
  if (digits === '') return 0n
  const shift = exp + places
  let u = 0n
  if (shift >= 0) {
    if (digits.length + shift > 15) return null
    u = BigInt(digits) * 10n ** BigInt(shift)
  } else {
    const keep = digits.length + shift
    if (keep > 15) return null
    if (keep > 0) u = BigInt(digits.slice(0, keep))
    if (keep >= 0 && digits[keep] >= '5') u += 1n
  }
  return neg ? -u : u
}
function xf_text$(u$T, unit$T)$S {
  const neg = u < 0n
  const a = xf_mag$(u)
  let out = String(a / unit)
  const f = a % unit
  if (f !== 0n) {
    let fs = String(f)
    while (fs.length < (unit === xf_spot$ ? 4 : 3)) fs = '0' + fs
    while (fs.endsWith('0')) fs = fs.slice(0, -1)
    out += '.' + fs
  }
  return neg ? '-' + out : out
}
function xf_fixed$(u$T, unit$T, frac$T)$T {
  const a = xf_mag$(u)
  const one = 1n << BigInt(frac)
  const raw = a / unit * one + xf_rdiv$(a % unit * one, unit)
  return u < 0n ? -raw : raw
}
function xf_value$(u$T, unit$T, kind$T)$S {
  if (kind < 0) return xf_text$(u, unit)
  if (kind === 0) return String(xf_rdiv$(u, unit))
  return String(xf_fixed$(u, unit, kind))
}
function xf_sincos$(m$T)$T {
  m %= 360000n
  if (m < 0n) m += 360000n
  const quad = m / 90000n
  const r = m % 90000n
  const flip = r > 45000n
  const x = (flip ? 90000n - r : r) * xf_pi$ / 180000n
  let sn = x
  let cs = xf_q$
  let ts = x
  let tc = xf_q$
  for (let n = 1n; n <= 12n; n += 1n) {
    ts = ts * x / xf_q$ * x / xf_q$ / ((2n * n) * (2n * n + 1n))
    tc = tc * x / xf_q$ * x / xf_q$ / ((2n * n - 1n) * (2n * n))
    if (n % 2n === 1n) { sn -= ts; cs -= tc } else { sn += ts; cs += tc }
  }
  const s0 = flip ? cs : sn
  const c0 = flip ? sn : cs
  if (quad === 0n) return [s0, c0]
  if (quad === 1n) return [c0, -s0]
  if (quad === 2n) return [-s0, -c0]
  return [-c0, s0]
}
function xf_compose$(p$T, l$T, w$T)$S {
  const lx = xf_rdiv$(l.x * p.sx, xf_spot$)
  const ly = xf_rdiv$(l.y * p.sz, xf_spot$)
  if (xf_mag$(lx) > xf_far$ || xf_mag$(ly) > xf_far$) return 'its spot from its parent, scaled, is too far'
  const [s, c] = xf_sincos$(p.yaw)
  w.x = p.x + xf_rdiv$(lx * c - ly * s, xf_q$)
  w.y = p.y + xf_rdiv$(lx * s + ly * c, xf_q$)
  if (xf_mag$(w.x) > xf_far$ || xf_mag$(w.y) > xf_far$) return 'its world spot is too far'
  w.yaw = p.yaw + l.yaw
  w.pitch = l.pitch
  w.roll = l.roll
  w.sx = xf_rdiv$(p.sx * l.sx, xf_spot$)
  w.sy = xf_rdiv$(p.sy * l.sy, xf_spot$)
  w.sz = xf_rdiv$(p.sz * l.sz, xf_spot$)
  if (w.sx < 1n || w.sy < 1n || w.sz < 1n || w.sx > xf_most_scale$ || w.sy > xf_most_scale$ || w.sz > xf_most_scale$) return 'its world scale is out of 0.0001 to 1000'
  if (xf_mag$(w.yaw) > 1000000000n) return 'its world yaw is too far round'
  return ''
}
function xf_take$(w$T, what$T, kind$T)$S {
  const k = kind === -2 ? -1 : kind
  switch (what) {
    case 0: return xf_value$(w.x, xf_spot$, k)
    case 1: return xf_value$(w.y, xf_spot$, k)
    case 2: return xf_value$(w.yaw, xf_turn$, k)
    case 3: return xf_value$(w.pitch, xf_turn$, k)
    case 4: return xf_value$(w.roll, xf_turn$, k)
    case 5: return xf_value$(w.sx, xf_spot$, k)
    case 6: return xf_value$(w.sx, xf_spot$, k)
    case 7: return xf_value$(w.sy, xf_spot$, k)
    case 8: return xf_value$(w.sz, xf_spot$, k)
    case 9: return '[' + xf_value$(w.yaw, xf_turn$, k) + ', ' + xf_value$(w.pitch, xf_turn$, k) + ', ' + xf_value$(w.roll, xf_turn$, k) + ']'
    case 10: return '[' + xf_value$(w.sx, xf_spot$, k) + ', ' + xf_value$(w.sy, xf_spot$, k) + ', ' + xf_value$(w.sz, xf_spot$, k) + ']'
  }
  return 'null'
}
function xf_name$(t$T)$S { return xf_str$(t.kind) + ' ' + xf_str$(t.key) }
function xf_parent$(t$T)$S {
  const p = t.parent
  if (p === null || typeof p !== 'object' || Array.isArray(p)) return ''
  return xf_name$(p)
}
function xf_moved$(t$T)$T { return xf_has$(t.rot) || xf_has$(t.scale) || xf_has$(t.parent) }
function xf_local$(t$T, out$T)$S {
  const at = t.at
  if (Array.isArray(at)) {
    const x = at.length === 2 ? xf_units$(at[0], xf_spot$) : null
    const y = at.length === 2 ? xf_units$(at[1], xf_spot$) : null
    if (x === null || y === null || xf_mag$(x) > xf_far$ || xf_mag$(y) > xf_far$) return "its at isn't [x, y] in reach"
    out.x = x
    out.y = y
  }
  const rot = t.rot
  if (typeof rot === 'number') {
    const yaw = xf_units$(rot, xf_turn$)
    if (yaw === null) return "its rot isn't degrees"
    out.yaw = yaw
  } else if (Array.isArray(rot)) {
    const yaw = rot.length === 3 ? xf_units$(rot[0], xf_turn$) : null
    const pitch = rot.length === 3 ? xf_units$(rot[1], xf_turn$) : null
    const roll = rot.length === 3 ? xf_units$(rot[2], xf_turn$) : null
    if (yaw === null || pitch === null || roll === null) return "its rot isn't [yaw, pitch, roll] in degrees"
    out.yaw = yaw
    out.pitch = pitch
    out.roll = roll
  } else if (xf_has$(rot)) {
    return "its rot isn't degrees"
  }
  if (xf_mag$(out.yaw) > xf_most_turn$ || xf_mag$(out.pitch) > xf_most_turn$ || xf_mag$(out.roll) > xf_most_turn$) return 'its rot is -360 to 360 degrees'
  const scale = t.scale
  if (typeof scale === 'number') {
    const s = xf_units$(scale, xf_spot$)
    if (s === null) return "its scale isn't a number"
    out.sx = s
    out.sy = s
    out.sz = s
  } else if (Array.isArray(scale)) {
    const sx = scale.length === 3 ? xf_units$(scale[0], xf_spot$) : null
    const sy = scale.length === 3 ? xf_units$(scale[1], xf_spot$) : null
    const sz = scale.length === 3 ? xf_units$(scale[2], xf_spot$) : null
    if (sx === null || sy === null || sz === null) return "its scale isn't [x, up, y]"
    out.sx = sx
    out.sy = sy
    out.sz = sz
  } else if (xf_has$(scale)) {
    return "its scale isn't a number"
  }
  if (out.sx < xf_least_scale$ || out.sy < xf_least_scale$ || out.sz < xf_least_scale$ || out.sx > xf_most_scale$ || out.sy > xf_most_scale$ || out.sz > xf_most_scale$) return 'its scale is 0.001 to 1000'
  return ''
}
function xf_rooted$(level$T, children$T)$T {
  const roots = []
  for (const t of level.things ?? []) (xf_has$(t.parent) ? children : roots).push(t)
  return { ...level, things: roots }
}
// [why, the things in spawn order]: each parented thing after its parent, with its world transform in `worlds`.
function xf_place$(things$T, worlds$T, notes$T)$T {
  const named = new Map()
  for (let i = 0; i < things.length; i += 1) named.set(xf_name$(things[i]), i)
  const done = things.map(() => false)
  const out = []
  for (let more = true; more;) {
    more = false
    for (let i = 0; i < things.length; i += 1) {
      if (done[i]) continue
      const name = xf_name$(things[i])
      const parent = xf_parent$(things[i])
      if (xf_has$(things[i].parent) && parent === '') return [name + "'s parent isn't {\"kind\", \"key\"}", things]
      if (parent !== '' && !worlds.has(parent)) continue
      const local = xf_new$()
      const why = xf_local$(things[i], local)
      if (why !== '') return [name + ': ' + why, things]
      let world = local
      if (parent !== '') {
        world = xf_new$()
        const far = xf_compose$(worlds.get(parent), local, world)
        if (far !== '') return [name + ': ' + far, things]
      }
      worlds.set(name, world)
      done[i] = true
      out.push(things[i])
      more = true
    }
  }
  for (let i = 0; i < things.length; i += 1) {
    if (done[i]) continue
    const name = xf_name$(things[i])
    const parent = xf_parent$(things[i])
    if (!named.has(parent) && notes !== null) { notes.push(name + ': its parent ' + parent + " isn't made"); continue }
    if (!named.has(parent)) return [name + "'s parent " + parent + " isn't placed", things]
    return [name + "'s parents go round in a loop", things]
  }
  return ['', out]
}

)TS";

}  // namespace

std::string level_xform_ts(bool typed) {
  std::string out = kLevelXformTs;
  auto swap = [&](const std::string& from, const std::string& to) {
    for (size_t at = out.find(from); at != std::string::npos; at = out.find(from, at + to.size())) out.replace(at, from.size(), to);
  };
  swap("$T", typed ? ": any" : "");
  swap("$S", typed ? ": string" : "");
  if (typed) swap("  const roots = []\n", "  const roots: any[] = []\n"), swap("  const out = []\n", "  const out: any[] = []\n");
  return out;
}

}  // namespace molten
