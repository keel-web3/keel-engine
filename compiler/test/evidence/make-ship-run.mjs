// The world_compare run as a molten-replay@1: six ships far out in empty space, two teams, each hunting the one across.
import { writeFileSync } from 'node:fs'
const flying = (x) => ({ at: [x, 0, 0], offset: [x, 0, 0], place: [x, 0, 0], up: [1, 0, 0], altitude: x - 1, attitude: { x: 0, y: 0, z: 0, w: 1 }, last: { x: 0, y: 0, z: 0, w: 1 }, origin: { threshold: 100000, speed: 100000 }, limit: 800, under: 800 })
const inputs = [{ frame: 0, set: 'input.fire', value: true }, { frame: 0, set: 'input.stick', value: { assist: true } }]
for (let id = 0; id < 6; id += 1) {
  inputs.push({ frame: 0, spawn: 'Ship', value: { id, seed: Math.imul(id, 0x9e3779b1) >>> 0, role: 'fighter', team: id & 1, player: id === 0, start: flying(500000 + id * 300), hunting: id ^ 1 } })
}
writeFileSync(process.argv[2], JSON.stringify({ schema: 'molten-replay@1', entry: 'ship.mol', seed: 7, frames: 0, inputs }, null, 2) + '\n')
