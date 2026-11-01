// Same slice, same inputs, both engines: every 10 frames the snapshots must be equal to the byte, past the engine's name.
// Usage: node compare.ts MOLTEN_BINARY [--plant]
import { spawnSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { SliceEngine } from './slice-engine.ts'

const here = dirname(fileURLToPath(import.meta.url))
const file = join(here, 'slice.run.json')
const run = JSON.parse(readFileSync(file, 'utf8'))
const plant = process.argv.includes('--plant')
const engine = new SliceEngine(run.seed)
if (plant) engine.rows[1]!.rate = 0.30000000000000004
let compared = 0
for (let frame = 0; frame <= run.frames; frame += 10) {
  const r = spawnSync(process.argv[2]!, ['snapshot', '--replay', file, '--frame', String(frame), '--json'], { encoding: 'utf8' })
  const cpp = r.stdout.trim()
  const ts = JSON.stringify(engine.game_snapshot()).replace('"engine":"ts"', '"engine":"cpp"')
  if (cpp !== ts) {
    console.log(`split at frame ${frame}\ncpp ${cpp}\nts  ${ts}`)
    process.exit(1)
  }
  compared += 1
  engine.game_step({ ticks: frame < run.frames ? 10 : 0, inputs: run.inputs })
}
console.log(`${compared} snapshots equal, last digest ${engine.game_snapshot().digest}`)
