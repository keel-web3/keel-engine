// Unpacks the recorded flight for the C++ side: the world as bit-exact literals, and the sticks as one flat file.
// Usage: node flight-expand.mjs OUT_FOLDER
import { readFileSync, writeFileSync } from 'node:fs'
import { gunzipSync } from 'node:zlib'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const out = process.argv[2]
const world = JSON.parse(readFileSync(join(here, 'flight-replay.json'), 'utf8'))
writeFileSync(join(out, 'flight-replay.bin'), gunzipSync(readFileSync(join(here, 'flight-replay.bin.gz'))))
const cell = new DataView(new ArrayBuffer(8))
const bits = (x) => { cell.setFloat64(0, x); return `D(0x${cell.getBigUint64(0).toString(16).padStart(16, '0')}ull)` }
const list = (v) => v.map(bits).join(', ')
const lines = [
  `constexpr size_t TICKS = ${world.ticks}, COLUMNS = ${world.columns}, ROWS = ${world.rows.length}, BODIES = ${world.bodies.length};`,
  `static const double GM = ${bits(world.gm)}, RADIUS = ${bits(world.radius)};`,
  `static const uint32_t LAND_SEED = ${world.land.seed}u;`,
  `static const double LAND_RADIUS = ${bits(world.land.radius)};`,
  `static const bool LAND_DRY = ${world.land.dry};`,
  `static const double LAND_FLAT[6] = {${list([world.land.flat.x, world.land.flat.y, world.land.flat.z, world.land.flat.height, world.land.flat.inner, world.land.flat.outer])}};`,
  `static const double BODY[BODIES][4] = {${world.bodies.map((b) => `{${list([...b.at, b.radius])}}`).join(', ')}};`,
  'struct Row { bool player; int team; double spec[14]; double threshold, speed, at[3], velocity[3], attitude[4]; };',
  `static const Row ROW[ROWS] = {${world.rows.map((r) => {
    const s = r.spec, spec = [s.forward, s.reverse, s.lateral, s.vertical, ...s.rate, ...s.spin, s.groundSpeed, s.topSpeed, s.clearance]
    return `{${r.player}, ${r.team}, {${list(spec)}}, ${bits(r.threshold)}, ${bits(r.speed)}, {${list(r.at)}}, {${list(r.velocity)}}, {${list(r.attitude)}}}`
  }).join(',\n  ')}};`,
]
writeFileSync(join(out, 'flight-world.inc'), lines.join('\n') + '\n')
