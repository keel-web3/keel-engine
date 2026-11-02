// Holds a page's replay to the same source run natively, line for line: every snapshot it took (each field counted), the end state,
// the tick and every checkpoint. NATIVE is what the native run printed for the same stops (`<run> REPLAY STOPS...`).
// Usage: node compare.mjs PAGE_REPORT.json NATIVE_LINES.txt      exit 0 only when nothing differs
import { readFileSync } from 'node:fs'

const report = JSON.parse(readFileSync(process.argv[2], 'utf8'))
const native = readFileSync(process.argv[3], 'utf8').split('\n').filter((l) => l.startsWith('{'))
const page = report.lines
const count = (v) => (Array.isArray(v) ? v.reduce((n, x) => n + count(x), 0) : v !== null && typeof v === 'object' ? Object.values(v).reduce((n, x) => n + count(x), 0) : 1)
const bad = []
let fields = 0, snapshots = 0, checkpoints = 0
if (page.length !== native.length) bad.push(`${page.length} lines, native ${native.length}`)
for (let i = 0; i < Math.min(page.length, native.length); i += 1) {
  const a = JSON.parse(page[i]), b = JSON.parse(native[i])
  if (b.type === 'done') {
    checkpoints = Object.keys(b.checkpoints).length
    for (const [f, d] of Object.entries(b.checkpoints)) if (a.checkpoints?.[f] !== d) bad.push(`checkpoint ${f}: ${a.checkpoints?.[f]}, native ${d}`)
    for (const k of ['frames', 'tick', 'digest', 'failures']) if (a[k] !== b[k]) bad.push(`${k}: ${a[k]}, native ${b[k]}`)
  } else {
    snapshots += 1
    fields += count(b.tables ?? b)
    // A snapshot names its engine; everything else must be the same bytes.
    const same = (x) => JSON.stringify({ ...x, engine: undefined })
    if (same(a) !== same(b)) bad.push(`snapshot at frame ${b.frame} differs`)
  }
}
if (report.wasm) bad.push('the page loaded WASM')
const done = JSON.parse(page[page.length - 1] ?? '{}')
console.log(`${bad.length ? 'FAIL' : 'pass'}  ${done.frames} frames, tick ${done.tick}, digest ${done.digest}, ${checkpoints} checkpoints, ${snapshots} snapshots (${fields} fields), ${bad.length} different; ${report.gpu?.gpu ?? ''} ${report.gpu?.renderer ?? ''}; ${report.agent}`)
for (const b of bad.slice(0, 20)) console.log('      ' + b)
process.exit(bad.length ? 1 : 0)
