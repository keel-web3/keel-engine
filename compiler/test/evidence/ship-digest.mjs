// The real ship generator's bits, per part and whole, for a run of seeds and every role. One line per ship.
import { generateShip } from './game/packages/ships/src/index.ts'
export const seeds = Array.from({ length: 200 }, (_, i) => Math.imul(i + 1, 0x9e3779b1) >>> 0)
export const roles = ['fighter', 'gunship', 'freighter']
const fnv = (h, bytes) => { for (const b of bytes) { h ^= BigInt(b); h = (h * 0x100000001b3n) & 0xffffffffffffffffn } return h }
const START = 0xcbf29ce484222325n
const hex = (h) => h.toString(16).padStart(16, '0')
const floats = (v) => new Uint8Array(new Float32Array(v).buffer)
const doubles = (v) => new Uint8Array(new Float64Array(v).buffer)
export function shipLine(seed, role) {
  const d = generateShip(seed, role), { positions, normals, part, paint } = d.mesh, n = part.length
  const each = d.parts.map(() => []), whole = []
  for (let v = 0; v < n; v += 1) {
    const row = [positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2], normals[v * 3], normals[v * 3 + 1], normals[v * 3 + 2], part[v], paint[v]]
    each[part[v]].push(...row); whole.push(...row)
  }
  const out = [seed, role, d.parts.length, hex(fnv(START, floats(whole)))]
  for (const r of each) out.push(`${r.length / 8}:${hex(fnv(START, floats(r)))}`)
  const facts = []
  for (const p of d.parts) facts.push(...p.lo, ...p.hi, p.tough, p.parent, p.hangs ? 1 : 0, p.vital ? 1 : 0, p.weight)
  for (const s of d.spheres) facts.push(s.part, s.x, s.y, s.z, s.r)
  for (const h of d.hardpoints) facts.push(h.part, ...h.at, h.weapon === 'pulse' ? 0 : h.weapon === 'slug' ? 1 : 2)
  for (const t of d.thrusters) facts.push(t.part, ...t.at, t.radius)
  const c = d.spec
  facts.push(c.forward, c.reverse, c.lateral, c.vertical, ...c.rate, ...c.spin, c.groundSpeed, c.topSpeed, c.clearance, d.mass, d.shield.capacity, d.shield.regen, d.shield.delay, ...d.colours.hull, ...d.colours.trim, ...d.colours.glow, d.bound)
  out.push(hex(fnv(START, doubles(facts))))
  return out.join(' ')
}
if (process.argv[1].endsWith('ship-digest.mjs')) for (const s of seeds) for (const r of roles) console.log(shipLine(s, r))
