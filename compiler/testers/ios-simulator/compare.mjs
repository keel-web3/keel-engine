// Holds the app's replay to the same Molten source run natively: every checkpoint's digest, the last digest, and each snapshot taken,
// byte for byte, with its fields counted. Usage: node compare.mjs CUT_DIR REPORT REPLAY MOLTEN
import { execFileSync, spawnSync } from 'node:child_process'
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

const [dir, reportFile, replay] = process.argv.slice(2)
const app = JSON.parse(readFileSync(reportFile, 'utf8'))
if (app.type !== 'done' || app.frames === undefined) {
  console.error(`the app didn't finish its replay: ${JSON.stringify(app)}`)
  process.exit(1)
}
const tree = process.env.KEEL_IOS_BUILD ?? join(dir, 'build')
const exe = join(tree, 'native-run')
execFileSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', join(tree, 'source', 'game.cpp'), '-o', exe])
const snaps = join(reportFile.replace(/\.sav$/, ''))
const taken = existsSync(snaps) ? readdirSync(snaps).map((f) => /^snap-(\d+)\.json$/.exec(f)?.[1]).filter(Boolean) : []
const ran = spawnSync(exe, [replay, ...taken], { encoding: 'utf8', maxBuffer: 1 << 30 })
const lines = ran.stdout.split('\n').filter(Boolean)
const done = lines.find((l) => l.startsWith('{"type":"done"'))
if (!done) {
  console.error(`no native run: ${ran.stderr}`)
  process.exit(1)
}
const native = JSON.parse(done)
const different = []
const count = (v) => (Array.isArray(v) ? v.reduce((n, x) => n + count(x), 0) : v !== null && typeof v === 'object' ? Object.values(v).reduce((n, x) => n + count(x), 0) : 1)
let checkpoints = 0
for (const [frame, digest] of Object.entries(app.checkpoints)) {
  checkpoints += 1
  if (native.checkpoints[frame] !== digest) different.push(`frame ${frame}: ${digest}, native ${native.checkpoints[frame]}`)
}
if (app.frames === native.frames && app.digest !== native.digest) different.push(`last digest ${app.digest}, native ${native.digest}`)
if (app.frames !== native.frames && native.checkpoints[String(app.frames)] !== undefined && native.checkpoints[String(app.frames)] !== app.digest) different.push(`last digest ${app.digest}`)
const nativeSnaps = lines.filter((l) => !l.startsWith('{"type"'))
let fields = 0
taken.sort((a, b) => a - b).forEach((frame, i) => {
  const mine = readFileSync(join(snaps, `snap-${frame}.json`), 'utf8').trim()
  fields += count(JSON.parse(mine))
  if (mine !== nativeSnaps[i]) different.push(`snapshot ${frame} differs from native`)
})
const stats = existsSync(reportFile.replace(/\.sav$/, '.stats.json')) ? JSON.parse(readFileSync(reportFile.replace(/\.sav$/, '.stats.json'), 'utf8')) : {}
const result = { frames: app.frames, tick: app.tick, digest: app.digest, nativeDigest: native.digest, checkpoints, snapshots: taken.length, fields, different: different.length, failures: app.failures, stats }
writeFileSync(join(dir, 'report.json'), `${JSON.stringify(result, null, 2)}\n`)
for (const d of different.slice(0, 12)) console.error(d)
console.log(JSON.stringify(result))
process.exit(different.length === 0 && app.failures === 0 && checkpoints > 0 ? 0 : 1)
