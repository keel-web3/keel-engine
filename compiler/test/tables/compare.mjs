// Builds two copies of a game the same ways and says which files differ. M21's byte identity: from/ against hand/.
//   node compare.mjs MOLTEN FROM_DIR HAND_DIR OUT [ENTRY]
// Each build of each copy goes to OUT/<copy>/<build>. Two things say where the source is, not what it does, and differ
// by definition: a digest of the source text, and the line a piece was written on, as `FILE.mol:LINE` or a `"line": N`
// (an inherited rule was written on its base's line, and the hand copy on its own). `provenance` lists the files that differ only
// there; `differ`, any that differ anywhere else, must be empty.
import { spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, readdirSync, readFileSync, statSync } from 'node:fs'
import { join, relative } from 'node:path'

export function compare(bin, from, hand, out, entry = 'game.mol') {
  const builds = [['cpp'], ['ts'], ['browser'], ['cpp', '--play'], ['ts', '--play'], ['gbc', '--c-only']]
  const results = []
  const files = (dir) => {
    const all = []
    const walk = (d) => { for (const f of readdirSync(d)) { const p = join(d, f); statSync(p).isDirectory() ? walk(p) : all.push(relative(dir, p)) } }
    if (existsSync(dir)) walk(dir)
    return all.sort()
  }
  for (const b of builds) {
    const name = b.join('').replace(/-/g, '')
    const made = {}
    for (const [copy, dir] of [['from', from], ['hand', hand]]) {
      const to = join(out, copy, name)
      mkdirSync(to, { recursive: true })
      const r = spawnSync(bin, ['build', '--target', b[0], ...b.slice(1), join(dir, entry), '-o', to, '--json'], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' } })
      made[copy] = { status: r.status, out: (r.stdout + r.stderr).slice(0, 600), dir: to }
    }
    const level = (text) => text.replace(/\b[0-9a-f]{64}\b/g, '<digest>').replace(/\b([\w.-]+\.mol):\d+/g, '$1:<line>').replace(/(\\?"line\\?": *)\d+/g, '$1<line>')
    const fa = files(made.from.dir), fh = files(made.hand.dir)
    const differ = [], provenance = []
    for (const f of new Set([...fa, ...fh])) {
      if (!fa.includes(f) || !fh.includes(f)) { differ.push(f + ' (only in one)'); continue }
      const x = readFileSync(join(made.from.dir, f), 'latin1'), y = readFileSync(join(made.hand.dir, f), 'latin1')
      if (x === y) continue
      if (level(x) === level(y)) provenance.push(f)
      else differ.push(f)
    }
    results.push({ build: b.join(' '), built: made.from.status === 0 && made.hand.status === 0, files: fa.length, provenance, differ, why: made.from.status === 0 && made.hand.status === 0 ? '' : made.from.out + ' | ' + made.hand.out })
  }
  return results
}

if (process.argv[1]?.endsWith('compare.mjs') && process.argv.length >= 6) {
  const [bin, from, hand, out, entry] = process.argv.slice(2)
  console.log(JSON.stringify(compare(bin, from, hand, out, entry), null, 1))
}
