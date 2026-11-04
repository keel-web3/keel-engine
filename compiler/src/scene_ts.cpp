// The scene solver's TS twin: scene_solve.hpp line for line, over JSON.parse's values. A TS build of a level that uses a
// seed, a kind generator or a spawn rule carries it beside level_start. Integer hashes with Math.imul and >>> 0, and the
// same comparisons on the same doubles, so both engines pick the same cells. [private]
#include "level.hpp"

namespace molten {

// Typed or not: `$T` is ": any" in a typed build and empty in a plain one.
const char* const kSceneSolveTs = R"TS(function scene_fmix$(h$T)$N {
  h = (h ^ (h >>> 16)) >>> 0
  h = Math.imul(h, 0x85ebca6b) >>> 0
  h = (h ^ (h >>> 13)) >>> 0
  h = Math.imul(h, 0xc2b2ae35) >>> 0
  return (h ^ (h >>> 16)) >>> 0
}
function scene_mix$(a$T, b$T)$N { return scene_fmix$((a ^ ((((b + 0x9e3779b9) >>> 0) + ((a << 6) >>> 0) + (a >>> 2)) >>> 0)) >>> 0) }
const scene_utf8$$T = new TextEncoder()
function scene_fnv$(s$T)$N {
  let h = 2166136261
  for (const c of scene_utf8$.encode(s)) h = Math.imul((h ^ c) >>> 0, 16777619) >>> 0
  return h
}
function scene_rng$(s$T)$T {
  const r = { s: s >>> 0, next: () => { r.s = (r.s + 0x9e3779b9) >>> 0; return scene_fmix$(r.s) } }
  return r
}
function scene_text$(v$T)$S { return typeof v === 'string' ? v : String(v) }
function scene_point$(p$T)$S { return Array.isArray(p) && p.length === 2 ? '[' + String(p[0]) + ', ' + String(p[1]) + ']' : '[]' }

function scene_placer$(w$T, h$T, walk$T)$T {
  const pl = { w, h, walk, taken: [] as any[] }
  return pl
}
function scene_walk_on$(walk$T, x$T, y$T)$B {
  if (walk === null || walk.fill < 0) return true
  let v = walk.fill
  const t = walk.chunks[String(Math.floor(y / 32) * 65536 + Math.floor(x / 32))]
  if (t !== undefined) {
    const at = (y % 32) * 65 + (x % 32) * 2
    if (at + 1 < t.length) v = parseInt(t.substr(at, 2), 16)
  }
  return v !== 0
}
function scene_in_area$(a$T, x$T, y$T)$B {
  if (a.shape === 1) return x >= a.n[0] && y >= a.n[1] && x < a.n[2] && y < a.n[3]
  if (a.shape === 3) {
    const dx = x - a.n[0]
    const dy = y - a.n[1]
    return dx * dx + dy * dy <= a.n[2] * a.n[2]
  }
  if (a.shape === 4) return x === Math.floor(a.n[0]) && y === Math.floor(a.n[1])
  if (a.shape === 2) {
    let inside = false
    const k = a.n.length >> 1
    for (let i = 0, j = k - 1; i < k; j = i, i += 1) {
      const xi = a.n[2 * i], yi = a.n[2 * i + 1], xj = a.n[2 * j], yj = a.n[2 * j + 1]
      if ((yi > y) !== (yj > y)) {
        const cross = ((xj - xi) * (y - yi)) / (yj - yi) + xi
        if (x < cross) inside = !inside
      }
    }
    return inside
  }
  return true
}
function scene_free_at$(pl$T, x$T, y$T, apart$T)$N {
  if (!scene_walk_on$(pl.walk, x, y)) return 1
  if (apart > 0) {
    const aa = apart * apart
    for (const [tx, ty] of pl.taken) {
      const dx = x - tx
      const dy = y - ty
      if (dx * dx + dy * dy < aa) return 2
    }
  }
  return 0
}
function scene_place$(pl$T, a$T, apart$T, apartText$T, rng$T)$T {
  let loX = 0, loY = 0, hiX = pl.w - 1, hiY = pl.h - 1
  if (a.shape === 1) { loX = a.n[0]; loY = a.n[1]; hiX = a.n[2]; hiY = a.n[3] }
  if (a.shape === 3) { loX = a.n[0] - a.n[2]; loY = a.n[1] - a.n[2]; hiX = a.n[0] + a.n[2]; hiY = a.n[1] + a.n[2] }
  if (a.shape === 4) { loX = hiX = a.n[0]; loY = hiY = a.n[1] }
  if (a.shape === 2) {
    loX = hiX = a.n[0]; loY = hiY = a.n[1]
    for (let i = 0; i + 1 < a.n.length; i += 2) {
      loX = Math.min(loX, a.n[i]); hiX = Math.max(hiX, a.n[i])
      loY = Math.min(loY, a.n[i + 1]); hiY = Math.max(hiY, a.n[i + 1])
    }
  }
  const lx = Math.max(0, Math.floor(loX)), ly = Math.max(0, Math.floor(loY))
  const hx = Math.min(pl.w - 1, Math.ceil(hiX)), hy = Math.min(pl.h - 1, Math.ceil(hiY))
  if (lx > hx || ly > hy) return { why: a.name + ' has no cell inside the level' }
  const sx = hx - lx + 1, sy = hy - ly + 1
  const take = (x$T, y$T) => { pl.taken.push([x, y]); return { why: '', x, y } }
  if (a.shape !== 4) {
    for (let t = 0; t < 64; t += 1) {
      const x = lx + (rng.next() % sx)
      const y = ly + (rng.next() % sy)
      if (scene_in_area$(a, x, y) && scene_free_at$(pl, x, y, apart) === 0) return take(x, y)
    }
  }
  if (sx * sy > 1048576) return { why: a.name + ' has too many cells to look at each, and 64 tries found none free' }
  let cells = 0, off = 0, close = 0
  for (let y = ly; y <= hy; y += 1) {
    for (let x = lx; x <= hx; x += 1) {
      if (!scene_in_area$(a, x, y)) continue
      cells += 1
      const why = scene_free_at$(pl, x, y, apart)
      if (why === 0) return take(x, y)
      if (why === 1) off += 1
      else close += 1
    }
  }
  if (cells === 0) return { why: a.name + ' has no cell inside the level' }
  let why = 'of the ' + String(cells) + (cells === 1 ? ' cell of ' : ' cells of ') + a.name + ', '
  if (off > 0) why += String(off) + ' ' + (off === 1 ? 'is' : 'are') + ' off walkable ground'
  if (off > 0 && close > 0) why += ' and '
  if (close > 0) why += String(close) + ' ' + (close === 1 ? 'is' : 'are') + ' closer than ' + apartText + ' to another thing'
  return { why }
}

// The things a level makes at tick 0, in order: placed ones, then each kind generator's rows by id and key, then the
// spawned ones. `seed` is the editor's, or -1 for the level's own. `notes` gets "KIND KEY: why" for each one that didn't fit.
function scene_things$(level$T, seed$T, walk$T, notes$T)$T {
  const own = level.seed
  const seeded = seed >= 0 || typeof own === 'number'
  const base = (seed >= 0 ? seed : typeof own === 'number' ? own : 0) >>> 0
  const size = level.size ?? []
  const pl = scene_placer$(size.length === 2 ? size[0] : 0, size.length === 2 ? size[1] : 0, walk)
  const out = []
  const where = new Map()
  const held = new Set()
  const nameOf = (kind$T, key$T) => scene_text$(kind) + ' ' + scene_text$(key)
  const things = level.things ?? []
  const gens = level.gens ?? []
  const region = (name$T) => {
    for (const r of level.regions ?? []) {
      if (r.name !== name) continue
      if (Array.isArray(r.rect)) return { shape: 1, n: r.rect.slice(), name: 'region ' + name }
      return { shape: 2, n: (r.polygon ?? []).flat(), name: 'region ' + name }
    }
    return null
  }
  const circle = (x$T, y$T, r$T, name$T) => ({ shape: 3, n: [x, y, r], name })
  for (const t of things) {
    const name = nameOf(t.kind, t.key)
    held.add(name)
    const at = t.at
    const spawned = t.spawn !== null && typeof t.spawn === 'object' && !Array.isArray(t.spawn)
    if (spawned && !(t.locked === true && Array.isArray(at))) continue
    out.push(t)
    if (Array.isArray(at) && at.length === 2) {
      where.set(name, [at[0], at[1]])
      pl.taken.push([at[0], at[1]])
    }
  }
  for (const g of gens) {
    for (const l of g.locked ?? []) if (Array.isArray(l.at) && l.at.length === 2) pl.taken.push([l.at[0], l.at[1]])
  }
  const order = gens.slice()
  for (let i = 1; i < order.length; i += 1)
    for (let j = i; j > 0 && String(order[j].id) < String(order[j - 1].id); j -= 1) { const s = order[j]; order[j] = order[j - 1]; order[j - 1] = s }
  for (const g of order) {
    const kind = g.gen
    if (typeof kind !== 'string' || kind.includes(':')) continue
    const id = String(g.id)
    const ownSeed = typeof g.seed === 'number' ? g.seed >>> 0 : 0
    const from = seeded ? scene_mix$(scene_mix$(base, scene_fnv$(id)), ownSeed) : scene_mix$(scene_fnv$(id), ownSeed)
    const count = typeof g.count === 'number' ? Math.min(10000, g.count) : 0
    const key0 = typeof g.key === 'number' ? g.key : 1
    const apart = typeof g.apart === 'number' ? g.apart : 1
    const apartText = typeof g.apart === 'number' ? String(g.apart) : '1'
    let area$T = { shape: 0, n: [], name: 'the map' }
    if (typeof g.region === 'string') {
      area = region(g.region)
      if (area === null) {
        for (let i = 0; i < count; i += 1) notes.push(kind + ' ' + String(key0 + i) + ': there\'s no region ' + g.region)
        continue
      }
    } else if (Array.isArray(g.at) && g.at.length === 2) {
      const radius = typeof g.radius === 'number' ? g.radius : 0
      area = circle(g.at[0], g.at[1], radius, (typeof g.radius === 'number' ? 'radius ' + String(g.radius) : 'radius 0') + ' around ' + scene_point$(g.at))
    }
    for (let i = 0; i < count; i += 1) {
      const key = key0 + i
      const name = kind + ' ' + String(key)
      if (held.has(name)) continue
      const lock = (g.locked ?? []).filter((l$T) => String(l.key) === String(key)).pop()
      if (lock !== undefined) {
        const t$T = { kind, key }
        if (Array.isArray(lock.at)) {
          t.at = lock.at
          if (lock.at.length === 2) where.set(name, [lock.at[0], lock.at[1]])
        }
        t.fields = lock.fields !== null && typeof lock.fields === 'object' ? lock.fields : {}
        out.push(t)
        continue
      }
      const rng = scene_rng$(scene_mix$(from, i >>> 0))
      const got = scene_place$(pl, area, apart, apartText, rng)
      if (got.why !== '') {
        notes.push(name + ': ' + got.why)
        continue
      }
      where.set(name, [got.x, got.y])
      const fields$T = {}
      for (const [field, value] of Object.entries(g.params ?? {}) as any[]) {
        const range = value !== null && typeof value === 'object' && !Array.isArray(value) ? value.range : undefined
        if (Array.isArray(range) && range.length === 2) {
          const lo = range[0], hi = range[1]
          const span = hi >= lo ? hi - lo + 1 : 1
          fields[field] = lo + (rng.next() % span)
        } else {
          fields[field] = value
        }
      }
      out.push({ kind, key, at: [got.x, got.y], fields })
    }
  }
  const spawns = (t$T) => t.spawn !== null && typeof t.spawn === 'object' && !Array.isArray(t.spawn) && !(t.locked === true && Array.isArray(t.at))
  const waiting = things.filter(spawns)
  for (let moved = true; moved && waiting.length > 0;) {
    moved = false
    for (let w = 0; w < waiting.length;) {
      const t = waiting[w]
      const name = nameOf(t.kind, t.key)
      const rule = t.spawn
      const anchor = rule.anchor
      const rtext = typeof rule.radius === 'number' ? String(rule.radius) : '0'
      const r = typeof rule.radius === 'number' ? rule.radius : 0
      let area$T = { shape: 0, n: [], name: 'the map' }
      let missing = ''
      if (anchor !== null && typeof anchor === 'object' && !Array.isArray(anchor)) {
        const of = nameOf(anchor.kind, anchor.key)
        const it = where.get(of)
        if (it === undefined) {
          w += 1
          continue
        }
        if (Array.isArray(rule.offset) && rule.offset.length === 2) area = { shape: 4, n: [it[0] + rule.offset[0], it[1] + rule.offset[1]], name: 'the spot ' + of + ' + ' + scene_point$(rule.offset) }
        else area = circle(it[0], it[1], r, 'radius ' + rtext + ' around ' + of)
      } else if (typeof rule.region === 'string') {
        area = region(rule.region)
        if (area === null) missing = 'there\'s no region ' + rule.region
      } else if (Array.isArray(rule.point) && rule.point.length === 2) {
        area = circle(rule.point[0], rule.point[1], r, 'radius ' + rtext + ' around ' + scene_point$(rule.point))
      } else if (typeof rule.player === 'number') {
        const id = String(rule.player)
        missing = 'player ' + id + ' has no start'
        for (const p of level.players ?? []) {
          if (String(p.id) === id && Array.isArray(p.start) && p.start.length === 2) {
            area = circle(p.start[0], p.start[1], r, 'radius ' + rtext + ' around player ' + id + '\'s start')
            missing = ''
          }
        }
      }
      waiting.splice(w, 1)
      moved = true
      if (missing !== '') {
        notes.push(name + ': ' + missing)
        continue
      }
      const rng = scene_rng$(seeded ? scene_mix$(base, scene_fnv$(name)) : scene_fnv$(name))
      const got = scene_place$(pl, area, typeof rule.apart === 'number' ? rule.apart : 1, typeof rule.apart === 'number' ? String(rule.apart) : '1', rng)
      if (got.why !== '') {
        notes.push(name + ': ' + got.why)
        continue
      }
      where.set(name, [got.x, got.y])
      out.push({ ...t, at: [got.x, got.y] })
    }
  }
  for (const t of waiting) notes.push(nameOf(t.kind, t.key) + ': its anchor ' + nameOf(t.spawn.anchor.kind, t.spawn.anchor.key) + ' is never placed')
  return out
}

)TS";

std::string scene_solve_ts(bool typed) {
  std::string out = kSceneSolveTs;
  auto swap = [&](const std::string& from, const std::string& to) {
    for (size_t at = out.find(from); at != std::string::npos; at = out.find(from, at + to.size())) out.replace(at, from.size(), to);
  };
  swap("$T", typed ? ": any" : "");
  swap("$N", typed ? ": number" : "");
  swap("$S", typed ? ": string" : "");
  swap("$B", typed ? ": boolean" : "");
  swap(" as any[]", typed ? " as any[]" : "");
  return out;
}

}  // namespace molten
