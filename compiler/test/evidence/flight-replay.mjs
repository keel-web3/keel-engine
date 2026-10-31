// Replays the recorded sticks through the real TS flight, and prints one digest over every tick of every ship.
// The world's ground uses the pinned height.ts. Usage: node flight-replay.mjs [every]: `every` traces the digest.
import { readFileSync } from 'node:fs'
import { gunzipSync } from 'node:zlib'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { createShip, shipView, stick } from './game/packages/flight/src/index.ts'
import { createFloatingOrigin, createFrame, position } from './game/packages/frames/src/index.ts'
import { surfaceAt } from './height.ts'

const here = dirname(fileURLToPath(import.meta.url))
const every = Number(process.argv[2] ?? 0)
const world = JSON.parse(readFileSync(join(here, 'flight-replay.json'), 'utf8'))
const raw = gunzipSync(readFileSync(join(here, 'flight-replay.bin.gz')))
const data = new Float64Array(raw.buffer.slice(raw.byteOffset, raw.byteOffset + raw.length))
const { gm, radius, land } = world

const gravity = (at, out) => {
  const r2 = at[0] * at[0] + at[1] * at[1] + at[2] * at[2], k = -gm / (r2 * Math.sqrt(r2))
  out[0] = at[0] * k; out[1] = at[1] * k; out[2] = at[2] * k
}
const ground = (at, up) => {
  const r = Math.sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2])
  up[0] = at[0] / r; up[1] = at[1] / r; up[2] = at[2] / r
  return r - radius - surfaceAt(up[0], up[1], up[2], land)
}
const clearance = (at) => {
  let best = Infinity
  for (const b of world.bodies) {
    const x = b.at[0] - at[0], y = b.at[1] - at[1], z = b.at[2] - at[2], d = Math.sqrt(x * x + y * y + z * z) - b.radius
    if (d < best) best = d
  }
  return best
}

let hash = 0xcbf29ce484222325n
const cell = new DataView(new ArrayBuffer(8))
const mix = (word) => { for (let i = 0n; i < 64n; i += 8n) { hash ^= (word >> i) & 255n; hash = (hash * 0x100000001b3n) & 0xffffffffffffffffn } }
const real = (x) => { cell.setFloat64(0, x); mix(cell.getBigUint64(0)) }
const int = (x) => mix(BigInt.asUintN(64, BigInt(x)))

const rows = world.rows.map((row) => {
  const origin = createFloatingOrigin({ frame: createFrame('home'), threshold: row.threshold, speed: row.speed })
  const ship = createShip({ origin, spec: row.spec, gravity, ground, clearance })
  ship.place(position(row.at[0], row.at[1], row.at[2]), row.velocity, row.attitude)
  return { ship, origin, team: row.team, stick: stick() }
})
const view = shipView()
for (let t = 0; t < world.ticks; t += 1) {
  const worlds = rows.map((r) => r.ship.world())
  rows.forEach((row, n) => {
    const base = (t * rows.length + n) * world.columns, s = row.stick
    s.pitch = data[base]; s.yaw = data[base + 1]; s.roll = data[base + 2]; s.surge = data[base + 3]; s.sway = data[base + 4]; s.heave = data[base + 5]
    s.throttle = data[base + 6]; s.assist = data[base + 7] !== 0; s.cruise = data[base + 8] !== 0
    const lock = rows.some((other, k) => {
      if (other.team === row.team) return false
      const x = worlds[k][0] - worlds[n][0], y = worlds[k][1] - worlds[n][1], z = worlds[k][2] - worlds[n][2]
      return x * x + y * y + z * z < 15000 * 15000
    })
    row.ship.cap = lock ? 600 : Infinity
    row.ship.condition.thrust = 0.25 + 0.75 * data[base + 9]
    row.ship.condition.turn = 0.4 + 0.6 * data[base + 10]
  })
  rows.forEach((row) => {
    const { ship, origin } = row
    ship.tick(row.stick)
    for (const i of [0, 1, 2]) { int(origin.at.s[i]); real(origin.at.l[i]); real(origin.velocity[i]); real(ship.body.p[i]); real(ship.body.v[i]); real(ship.spin[i]) }
    for (const q of ship.attitude) real(q)
    real(ship.altitude); real(ship.limit); real(ship.impact); int(ship.cruising ? 1 : 0); int(ship.grounded ? 1 : 0)
    ship.carry(0.25)
    ship.view(view)
    for (const i of [0, 1, 2]) { int(view.at.s[i]); real(view.at.l[i]); real(view.velocity[i]) }
    for (const q of view.attitude) real(q)
  })
  if (every && (t + 1) % every === 0) console.log(t + 1, hash.toString(16).padStart(16, '0'))
}
console.log(hash.toString(16).padStart(16, '0'))
