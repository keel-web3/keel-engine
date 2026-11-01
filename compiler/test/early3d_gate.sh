#!/bin/sh
# The early 3D gate: the shared replay gate, and then the class's own: every level drew, and the report is inside budget.
# Usage: compiler/test/early3d_gate.sh TARGET ENTRY REPLAY OUT_DIR [SCREENSHOT_FRAMES...]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
target=$1; out=$4
sh "$here/replay_gate.sh" "$@"
"$here/../build/molten" targets --json | node -e "
const fs = require('fs')
const t = JSON.parse(fs.readFileSync(0, 'utf8')).targets.find((x) => x.id === process.argv[1])
const profile = JSON.parse(fs.readFileSync(process.argv[3] + '/../recipes/targets/' + t.id + '.json', 'utf8'))
const r = JSON.parse(fs.readFileSync(process.argv[2] + '/full/report.json', 'utf8'))
const bad = []
if (r.mostLines > profile.budgets.lines) bad.push('lines ' + r.mostLines + ' of ' + profile.budgets.lines)
if (r.tris > profile.budgets.tris) bad.push('tris ' + r.tris + ' of ' + profile.budgets.tris)
if (r.overruns !== 0) bad.push(r.overruns + ' frames ran over')
if (r.overflow !== 0) bad.push('a table overflowed')
if (r.different !== 0 || r.compared === 0) bad.push('state: ' + r.different + ' of ' + r.compared)
if (r.nearDraws === 0) bad.push('no near level drew')
if (r.farDraws === 0) bad.push('no far level drew')
if (r.sheetDraws === 0) bad.push('no eight-view sheet drew')
console.log(JSON.stringify({ target: t.id, compared: r.compared, different: r.different, lines: r.mostLines, tris: r.tris, near: r.nearDraws, far: r.farDraws, sheet: r.sheetDraws }))
if (bad.length) { console.error(bad.join('\n')); process.exit(1) }
" "$target" "$out" "$here/.."
