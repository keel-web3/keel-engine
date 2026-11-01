// Drives the `--target wasm` build of flight.mol from JS over the recorded sticks. This is the artifact a game loads,
// so unlike flight_compare it crosses the wire every tick. Prints the same digest as flight-replay.mjs.
// Usage: node flight-wasm.mjs FOLDER_OF_flight.wasm
import { readFileSync } from 'node:fs'
import { gunzipSync } from 'node:zlib'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const folder = resolve(process.argv[2])
const { load } = await import(pathToFileURL(join(folder, 'flight.mjs')).href)
const flight = await load(readFileSync(join(folder, 'flight.wasm')))
const world = JSON.parse(readFileSync(join(here, 'flight-replay.json'), 'utf8'))
const raw = gunzipSync(readFileSync(join(here, 'flight-replay.bin.gz')))
const data = new Float64Array(raw.buffer.slice(raw.byteOffset, raw.byteOffset + raw.length))

let hash = 0xcbf29ce484222325n
const cell = new DataView(new ArrayBuffer(8))
const mix = (word) => { for (let i = 0n; i < 64n; i += 8n) { hash ^= (word >> i) & 255n; hash = (hash * 0x100000001b3n) & 0xffffffffffffffffn } }
const real = (x) => { cell.setFloat64(0, x); mix(cell.getBigUint64(0)) }
const int = (x) => mix(BigInt.asUintN(64, BigInt(x)))

const bodies = world.bodies.map((b) => ({ at: b.at, radius: b.radius }))
while (bodies.length < 16) bodies.push({ at: [0, 0, 0], radius: 0 })
const home = { gm: world.gm, radius: world.radius, land: world.land, count: world.bodies.length, bodies }
const rows = world.rows.map((row) => {
  const s = row.spec
  const spec = { forward: s.forward, reverse: s.reverse, lateral: s.lateral, vertical: s.vertical, rate: s.rate, spin: s.spin, ground_speed: s.groundSpeed, top_speed: s.topSpeed, clearance: s.clearance }
  const q = row.attitude, at = flight.position_at(row.at)
  return { team: row.team, spec, f: flight.placed(at, row.velocity, { x: q[0], y: q[1], z: q[2], w: q[3] }, row.threshold, row.speed, spec, home, Infinity) }
})
const every = Number(process.argv[3] ?? 0)
for (let t = 0; t < world.ticks; t += 1) {
  const worlds = rows.map((r) => r.f.at)
  const next = rows.map((row, n) => {
    const base = (t * rows.length + n) * world.columns
    const hands = { pitch: data[base], yaw: data[base + 1], roll: data[base + 2], surge: data[base + 3], sway: data[base + 4], heave: data[base + 5], throttle: data[base + 6], assist: data[base + 7] !== 0, cruise: data[base + 8] !== 0 }
    const lock = rows.some((other, k) => {
      if (other.team === row.team) return false
      const x = worlds[k][0] - worlds[n][0], y = worlds[k][1] - worlds[n][1], z = worlds[k][2] - worlds[n][2]
      return x * x + y * y + z * z < 15000 * 15000
    })
    return flight.step(row.f, hands, row.spec, home, 0.25 + 0.75 * data[base + 9], 0.4 + 0.6 * data[base + 10], lock ? 600 : Infinity, true)
  })
  rows.forEach((row, n) => {
    const f = next[n], o = f.origin, sectors = [o.at.sx, o.at.sy, o.at.sz]
    for (const i of [0, 1, 2]) { int(sectors[i]); real(o.at.l[i]); real(o.velocity[i]); real(f.offset[i]); real(f.drift[i]); real(f.spin[i]) }
    for (const k of 'xyzw') real(f.attitude[k])
    real(f.altitude); real(f.limit); real(f.impact); int(f.cruising ? 1 : 0); int(f.grounded ? 1 : 0)
    f.impact = 0
    const v = flight.view(f, 0.25), s = [v.at.sx, v.at.sy, v.at.sz]
    for (const i of [0, 1, 2]) { int(s[i]); real(v.at.l[i]); real(v.velocity[i]) }
    for (const k of 'xyzw') real(v.attitude[k])
    row.f = f
  })
  if (every && (t + 1) % every === 0) console.log(t + 1, hash.toString(16).padStart(16, '0'))
}
console.log(hash.toString(16).padStart(16, '0'))
