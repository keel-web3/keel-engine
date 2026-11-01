// What parts_compare must print, from the real generator. Usage: node parts-expected.mjs [gun]
import { generateShip } from './game/packages/ships/src/index.ts'
const fnv = (bytes) => { let h = 0xcbf29ce484222325n; for (const b of bytes) { h ^= BigInt(b); h = (h * 0x100000001b3n) & 0xffffffffffffffffn } return h.toString(16).padStart(16, '0') }
const bytes = (v) => new Uint8Array(new Float32Array(v).buffer)
function rowsOf(d) {
  const { positions: p, normals: n, part, paint } = d.mesh, each = d.parts.map(() => [])
  for (let v = 0; v < part.length; v += 1) each[part[v]].push(p[v * 3], p[v * 3 + 1], p[v * 3 + 2], n[v * 3], n[v * 3 + 1], n[v * 3 + 2], part[v], paint[v])
  const seen = {}
  const path = (id, i) => {
    const role = d.parts[i].role, h = d.hardpoints.findIndex((x) => x.part === i), t = d.thrusters.findIndex((x) => x.part === i)
    if (h >= 0) return `gun[${h}]`
    if (t >= 0) return `engine[${t}]`
    if (id.startsWith('hull.') || id === 'bridge' || id === 'reactor' || id === 'shield') return id
    const base = id.split('.')[0], k = base === 'cargo' ? 'cargo' : base
    seen[k] = (seen[k] ?? -1) + 1
    return `${k}[${seen[k]}]`
  }
  return d.parts.map((q, i) => ({ path: path(q.id, i), number: i, parent: q.parent, art: each[i] }))
}
const line = (what, rows) => {
  const whole = rows.flatMap((r) => r.art)
  console.log(`${what} ${rows.length} ${fnv(bytes(whole))}${rows.map((r) => ` ${r.path}:${r.number}:${r.parent}:${r.art.length * 4}:${fnv(bytes(r.art))}`).join('')}`)
}
if (process.argv[2] === 'gun') {
  line('gun', rowsOf(generateShip(7, 'fighter')).filter((r) => r.path === 'gun[0]'))
} else {
  for (let i = 0; i < 20; i += 1) {
    const seed = Math.imul(i + 1, 0x9e3779b1) >>> 0
    for (const role of ['fighter', 'gunship', 'freighter']) line('every', rowsOf(generateShip(seed, role)))
    line('one-role', rowsOf(generateShip(seed, 'fighter')))
  }
  line('one-seed', rowsOf(generateShip(7, 'gunship')))
  for (const role of ['fighter', 'gunship', 'freighter']) line('each', rowsOf(generateShip(7, role)))
  console.log('arg 1 1 1')
  line('where', rowsOf(generateShip(7, 'gunship')).filter((r) => /^gun/.test(r.path) && generateShip(7, 'gunship').hardpoints[Number(r.path.slice(4, -1))].weapon === 'turret'))
}
