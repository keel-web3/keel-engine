// Gate 1: cold start to a drawn, interactive shell, viewport excluded from the wait. Median of 20. [private]
//   node gates/start-gate.mjs electron|qt out.json
import { execFileSync, spawnSync } from 'node:child_process'
import { readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = fileURLToPath(new URL('..', import.meta.url))
const [arm, out] = process.argv.slice(2)
const log = join(tmpdir(), `keel-e0-start-${arm}.log`)
rmSync(log, { force: true })
const win = process.platform === 'win32'
const electron = join(root, 'electron/node_modules/.bin', win ? 'electron.cmd' : 'electron')
const qt = join(root, 'build/qt', win ? 'Release/keel-e0-qt.exe' : 'keel-e0-qt')
for (let i = 0; i < 20; i++) {
  const env = { ...process.env, KEEL_E0_STARTLOG: log, KEEL_E0_T0: String(Date.now()), KEEL_E0_QUIT_AFTER_READY: '1', KEEL_E0_NOFOCUS: '1' }
  const r = arm === 'electron' ? spawnSync(electron, ['.'], { cwd: join(root, 'electron'), env, shell: win }) : spawnSync(qt, [], { env })
  if (r.status !== 0) console.error('run', i, 'status', r.status, String(r.stderr).slice(0, 200))
}
const ms = readFileSync(log, 'utf8').trim().split('\n').map((l) => JSON.parse(l).ms).sort((a, b) => a - b)
writeFileSync(out, JSON.stringify({ runs: ms.length, median: ms[ms.length >> 1], min: ms[0], max: ms.at(-1), ms }))
console.log(arm, 'median', ms[ms.length >> 1], 'ms over', ms.length)
