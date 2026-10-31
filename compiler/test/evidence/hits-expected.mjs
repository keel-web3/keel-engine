// What hits_compare must print, from the real damage model and ship generator.
import { generateShip } from './game/packages/ships/src/index.ts'
import { applyHit, createDamage, integrity, OFF } from './game/packages/damage/src/index.ts'
let all = 0xcbf29ce484222325n
const mix = (bytes) => { for (const b of bytes) { all ^= BigInt(b); all = (all * 0x100000001b3n) & 0xffffffffffffffffn } }
const text = (s) => mix(new TextEncoder().encode(s))
const pathsOf = (d) => {
  const seen = {}
  return d.parts.map((q, i) => {
    const h = d.hardpoints.findIndex((x) => x.part === i), t = d.thrusters.findIndex((x) => x.part === i)
    if (h >= 0) return `gun[${h}]`
    if (t >= 0) return `engine[${t}]`
    if (q.id.startsWith('hull.') || q.id === 'bridge' || q.id === 'reactor' || q.id === 'shield') return q.id
    const base = q.id.split('.')[0]
    seen[base] = (seen[base] ?? -1) + 1
    return `${base}[${seen[base]}]`
  })
}
const f8 = new Float64Array(1), f8b = new Uint8Array(f8.buffer)
const state = (s) => { for (let i = 0; i < s.health.length; i += 1) { f8[0] = s.health[i]; mix(f8b); mix([s.state[i]]) } mix([s.dead ? 1 : 0]) }
// The real detach is private to the model. A model where only this part can wear reaches it through applyHit.
const lose = (model, part) => {
  const parts = model.parts.map((p, i) => ({ ...p, tough: i === part ? 1e-30 : Infinity, lo: [0, 0, 0], hi: [0, 0, 0] }))
  const s = createDamage(model)
  applyHit({ ...model, parts, reach: 1e6, maxReach: 1e6, reference: 1 }, s, 1e6, 0, 0, 0)
  return s
}
const partAt = (d, x, y, z) => { for (const s of d.spheres) { const a = x - s.x, b = y - s.y, c = z - s.z; if (a * a + b * b + c * c < s.r * s.r) return s.part } return -1 }
let hits = 0, found = 0, kept = 0, full = 0
for (let i = 0; i < 30; i += 1) {
  const seed = Math.imul(i + 1, 0x9e3779b1) >>> 0
  for (const role of ['fighter', 'gunship', 'freighter']) {
    const d = generateShip(seed, role), paths = pathsOf(d), m = d.damage, s = createDamage(m)
    let dice = seed
    const next = () => { dice = (Math.imul(dice, 1664525) + 1013904223) >>> 0; return dice / 4294967296 }
    const r = d.bound
    for (let k = 0; k < 400; k += 1) {
      const x = (next() * 2 - 1) * r, y = (next() * 2 - 1) * r * 0.4, z = (next() * 2 - 1) * r
      const energy = 50 + next() * next() * 40000
      const n = partAt(d, x, y, z)
      if (n >= 0) found += 1
      text(n < 0 ? 'miss' : paths[n])
      applyHit(m, s, energy, x, y, z)
      state(s)
      mix(new Uint8Array(new Int32Array([s.blows]).buffer))
      f8[0] = integrity(m, s); mix(f8b)
      kept += s.health.reduce((n, h, p) => n + (h !== 1 || s.state[p] !== 0 ? 1 : 0), 0)
      full += m.parts.length
      hits += 1
    }
    const lost = (path) => { const p = paths.indexOf(path); state(p >= 0 ? lose(m, p) : createDamage(m)) }
    for (let g = 0; g < 4; g += 1) lost(`gun[${g}]`)
    lost('wing[0]')
    lost('hull.mid')
  }
}
console.log(`${all.toString(16).padStart(16, '0')} ${hits} ${found}`)
console.log(`sparse ${kept} of ${full}`)
