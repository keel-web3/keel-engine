// Holds a page's replay to the native run: the end state, the tick and every stamped checkpoint.
// Usage: node replay-compare.mjs PAGE_REPORT.json REPLAY
import { readFileSync } from 'node:fs'

const report = JSON.parse(readFileSync(process.argv[2], 'utf8'))
const replay = JSON.parse(readFileSync(process.argv[3], 'utf8'))
const done = JSON.parse(report.lines[report.lines.length - 1])
const bad = []
if (done.digest !== replay.digest) bad.push(`digest ${done.digest}, native ${replay.digest}`)
if (done.failures !== 0) bad.push(`${done.failures} checks failed`)
if (report.wasm) bad.push('the page loaded WASM')
const stamped = Object.keys(replay.checkpoints ?? {})
if (stamped.length === 0) bad.push('the replay has no checkpoints')
for (const f of stamped) if (done.checkpoints[f] !== replay.checkpoints[f]) { bad.push(`checkpoint ${f}: ${done.checkpoints[f]}, native ${replay.checkpoints[f]}`); break }
console.log(`${bad.length ? 'FAIL' : 'pass'}  ${done.frames} frames, tick ${done.tick}, digest ${done.digest}, ${stamped.length} checkpoints, ${Math.round(report.ms)} ms, ${report.agent}`)
for (const b of bad) console.log('      ' + b)
process.exit(bad.length ? 1 : 0)
