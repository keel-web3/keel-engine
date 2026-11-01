// Records real flight inputs from the game: the sticks its own tour pilot and steering pilot gave, tick by tick.
// A run of the game's flight is closed-loop, so this runs once, and every backend then replays the same file.
// Usage: node --experimental-strip-types compiler/test/evidence/record-flight.mjs GAME_FOLDER [ticks]
// GAME_FOLDER is a keel-space copy. It sets nothing in the game: everything is read, and only flight-replay.* is written.
import { writeFileSync } from 'node:fs'
import { gzipSync } from 'node:zlib'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const game = resolve(process.argv[2])
const ticks = Number(process.argv[3] ?? 24000)
const from = (path) => import(pathToFileURL(join(game, path)).href)
const { COURIER, createShip, facing, steerTo, stick } = await from('packages/flight/src/index.ts')
const { createFloatingOrigin, createFrame, position } = await from('packages/frames/src/index.ts')
const { surfaceAt } = await from('packages/planet/src/height.ts')
const { generateSystem, placeAt } = await from('packages/universe/src/index.ts')
const { settlementOf } = await from('packages/settlement/src/site.ts')
const { generateShip } = await from('packages/ships/src/index.ts')
const { createTour } = await from('game/tour.ts')

// The game's first system and world, as game/system.ts picks them, with the frames held at time 0.
const system = generateSystem({ cell: [0n, 0n, 0n], galaxy: 0, sector: [0, 0, 0], system: 5 })
const worlds = system.bodies.filter((b) => b.kind === 'earthlike' && b.path.length === 1)
const home = worlds.find((b) => b.moons.length) ?? worlds[0]
const places = new Map(system.bodies.map((b) => [b, placeAt(b, 0, [0, 0, 0])]))
const h = places.get(home)
const unit = (v) => { const l = Math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); return [v[0] / l, v[1] / l, v[2] / l] }
const town = settlementOf(home.surface, home.key, unit([-h[0], -h[1], -h[2]]))
const land = { ...home.surface, flat: town.flat }
const others = system.bodies.map((b) => ({ at: [places.get(b)[0] - h[0], places.get(b)[1] - h[1], places.get(b)[2] - h[2]], radius: b.radius }))

const gravity = (at, out) => {
  const r2 = at[0] * at[0] + at[1] * at[1] + at[2] * at[2], k = -home.gm / (r2 * Math.sqrt(r2))
  out[0] = at[0] * k; out[1] = at[1] * k; out[2] = at[2] * k
}
const ground = (at, up) => {
  const r = Math.sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2])
  up[0] = at[0] / r; up[1] = at[1] / r; up[2] = at[2] / r
  return r - home.radius - surfaceAt(up[0], up[1], up[2], land)
}
const clearance = (at) => {
  let best = Infinity
  for (const b of others) {
    const x = b.at[0] - at[0], y = b.at[1] - at[1], z = b.at[2] - at[2], d = Math.sqrt(x * x + y * y + z * z) - b.radius
    if (d < best) best = d
  }
  return best
}

// Four ships over one site. A hull's spec comes from the real ship generator.
const site = unit([0.31, 0.62, 0.72])
const r = home.radius + surfaceAt(site[0], site[1], site[2], land)
const east = unit([site[2], 0, -site[0]])
const at = (height, along) => [site[0] * (r + height) + east[0] * along, site[1] * (r + height) + east[1] * along, site[2] * (r + height) + east[2] * along]
const over = (up, height) => { const h = home.radius + surfaceAt(up[0], up[1], up[2], land) + height; return [up[0] * h, up[1] * h, up[2] * h] }
const hull = (seed) => ({ ...generateShip(seed, 'fighter').spec, topSpeed: COURIER.topSpeed, clearance: COURIER.clearance })
const high = unit([site[0] + east[0] * 0.3, site[1] + east[1] * 0.3, site[2] + east[2] * 0.3])
const rows = [
  { player: true, team: 0, spec: COURIER, threshold: 4096, speed: 1024, at: at(900, 0), velocity: [0, 0, 0], forward: east },
  { player: false, team: 1, spec: hull(11), threshold: 4096, speed: 256, at: at(6000, 200000), velocity: [-200, 0, 0], forward: [-east[0], -east[1], -east[2]] },
  { player: false, team: 0, spec: hull(12), threshold: 4096, speed: 256, at: at(6000, 190000), velocity: [200, 0, 0], forward: east },
  { player: false, team: 2, spec: hull(13), threshold: 256, speed: 32, at: over(unit([site[0] - east[0] * 0.1, site[1] - east[1] * 0.1, site[2] - east[2] * 0.1]), 400), velocity: [0, 0, 0], forward: east },
  // High over the ground, side by side on opposing teams: the first asks for cruise while it's mass locked, then dives on it.
  { player: false, team: 3, spec: hull(14), threshold: 4096, speed: 1024, at: over(high, 400000), velocity: [0, 0, 0], forward: [-high[0], -high[1], -high[2]], heading: east },
  { player: false, team: 4, spec: hull(15), threshold: 4096, speed: 256, at: [over(high, 400000)[0] + east[0] * 14000, over(high, 400000)[1] + east[1] * 14000, over(high, 400000)[2] + east[2] * 14000], velocity: [east[0] * 300, east[1] * 300, east[2] * 300], forward: east },
]
for (const row of rows) {
  const origin = createFloatingOrigin({ frame: createFrame('home'), threshold: row.threshold, speed: row.speed })
  row.ship = createShip({ origin, spec: row.spec, gravity, ground, clearance })
  row.ship.place(position(row.at[0], row.at[1], row.at[2]), row.velocity, facing(row.forward, row.heading ?? unit(row.at)))
  row.stick = stick()
}

const surface = (x, y, z) => surfaceAt(x, y, z, land)
const stops = others.length > 3 ? system.bodies.filter((b) => b !== home && b.radius > 1e5).slice(0, 2) : []
const tour = createTour(rows[0].ship, { home, surface, from: (b, out = [0, 0, 0]) => { const p = places.get(b); out[0] = p[0] - h[0]; out[1] = p[1] - h[1]; out[2] = p[2] - h[2]; return out } }, stops)

const stages = new Set()
const columns = 11
const data = new Float64Array(ticks * rows.length * columns)
let was = false, starts = 0, drops = 0, diving = false, hits = 0, cruising = 0, locked = 0, grounded = 0

for (let i = 0; i < ticks; i += 1) {
  const worlds = rows.map((row) => row.ship.world())
  const seconds = i / 120

  tour.fly(rows[0].stick)
  stages.add(tour.stage)

  // Two fighters turn round each other, each aiming at the other: the steering pilot from the flight package.
  for (const [me, them] of [[1, 2], [2, 1]]) {
    const s = rows[me].stick, a = worlds[me], b = worlds[them], to = unit([b[0] - a[0], b[1] - a[1], b[2] - a[2]])
    s.throttle = 0.4 + 0.5 * ((i >> 9) & 1)
    s.sway = Math.floor(seconds / 3) % 3 === 0 ? 0.5 : 0
    steerTo(rows[me].ship, to, site, s)
  }

  // A hull with a hand on the stick: down onto the ground, slide, lift off, supercruise out, and drop out again.
  {
    const s = rows[3].stick, t = seconds % 60
    s.assist = t > 12 && t < 20 || t >= 30
    s.throttle = t >= 20 ? 1 : 0
    s.cruise = t > 30 && t < 50
    s.surge = t < 2 ? 0.5 : 0
    s.heave = t < 12 ? -1 : t >= 20 && t < 30 ? 1 : 0
    s.pitch = t > 24 && t < 25 ? -0.3 : t > 2 && t < 3 ? 0.3 : 0
    s.yaw = t > 4 && t < 5 ? 0.6 : 0
    s.roll = t > 6 && t < 7 ? -1 : 0
  }

  // Cruise nose down until the drive lets go at its floor, then turn and climb, still asking, so it starts again at the gate.
  {
    const s = rows[4].stick, ship = rows[4].ship
    if (ship.cruising) diving = true
    const out = diving && !ship.cruising
    s.cruise = true
    s.assist = true
    s.throttle = out ? 1 : 0.4
    if (out) steerTo(ship, unit(worlds[4]), east, s)
  }

  // What's left of the drives. A real fight sets this from damage. Here it runs down and comes back, on one hull.
  const wear = [1, 1, 1 - ((i >> 6) & 7) / 8, 0.5 + 0.5 * ((i >> 11) & 1), 1, 1]

  rows.forEach((row, n) => {
    const s = row.stick, base = (i * rows.length + n) * columns
    data.set([s.pitch, s.yaw, s.roll, s.surge, s.sway, s.heave, s.throttle, s.assist ? 1 : 0, s.cruise ? 1 : 0, wear[n], 1 - (1 - wear[n]) / 2], base)
  })

  // The game's mass lock: any live ship of another team within 15 km at the end of last tick.
  rows.forEach((row, n) => {
    const lock = rows.some((other, k) => {
      if (other.team === row.team) return false
      const x = worlds[k][0] - worlds[n][0], y = worlds[k][1] - worlds[n][1], z = worlds[k][2] - worlds[n][2]
      return x * x + y * y + z * z < 15000 * 15000
    })
    if (lock) locked += 1
    row.ship.cap = lock ? 600 : Infinity
    row.ship.condition.thrust = 0.25 + 0.75 * wear[n]
    row.ship.condition.turn = 0.4 + 0.6 * (1 - (1 - wear[n]) / 2)
    row.ship.tick(row.stick)
    if (row.ship.cruising) { cruising += 1; if (n === 4) { if (!was) starts += 1; was = true } } else if (n === 4) { if (was) drops += 1; was = false }
    if (row.ship.impact > 0) hits += 1
    if (row.ship.grounded) grounded += 1
  })
}

const land2 = { seed: land.seed, radius: land.radius, dry: land.dry === true, flat: land.flat }
const world = { source: 'game/system.ts HOME_ADDRESS, first world', ticks, columns, gm: home.gm, radius: home.radius, land: land2, bodies: others, rows: rows.map(({ player, team, spec, threshold, speed, at, velocity, forward, heading }) => ({ player, team, spec, threshold, speed, at, velocity, attitude: facing(forward, heading ?? unit(at)) })) }
const bytes = gzipSync(Buffer.from(data.buffer), { level: 9 })
writeFileSync(join(here, 'flight-replay.json'), JSON.stringify(world, null, 1) + '\n')
writeFileSync(join(here, 'flight-replay.bin.gz'), bytes)
console.log(JSON.stringify({ ticks, rows: rows.length, gz: bytes.length, bodies: others.length, stages: [...stages], cruisingTicks: cruising, diverStarts: starts, diverDrops: drops, impactTicks: hits, groundedTicks: grounded, lockedTicks: locked, tourLoops: tour.loops, arrivals: tour.arrivals, rebases: rows.map((r) => r.ship.origin.rebases) }))
