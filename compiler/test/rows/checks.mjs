// Reading a face's rows (sprint/check-fixes): check and build agree on every query. run.mjs calls this with its check().
// rows.mol holds one small use of each way to read rows that check takes, `get` by a plain key, an optional and none, on a
// u32 and a u64 key, first, closest, count, near, where, a let of each and `for` over each. It's stepped on C++ and TS and
// built for cpp, ts and browser, shipping and --play. What check refuses (MOL0431 to MOL0433) every build refuses the same.
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function rows({ bin, scratch, check, here }) {
  const dir = join(scratch, 'rows')
  mkdirSync(dir, { recursive: true })
  for (const f of ['rows.mol', 'rows.run.json']) copyFileSync(join(here, 'rows', f), join(dir, f))
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const said = (r) => (r.stdout + r.stderr).slice(0, 800)

  check('rows: every query in rows.mol checks', run('check', 'rows.mol').status === 0)

  // Played on both engines from the same spawns, the rows read the same and the sends land the same.
  const step = (name, engine) => json(run('step', '--replay', 'rows.run.json', '--ticks', '3', ...engine, '--save', name, '--json'))
  const cpp = step('cpp.run.json', []), ts = step('ts.run.json', ['--engine', 'ts'])
  check('rows: C++ and TS step it to the same digest', cpp?.digest && cpp.digest === ts?.digest, JSON.stringify([cpp, ts]).slice(0, 800))
  const table = (name) => json(run('snapshot', '--replay', 'cpp.run.json', name, '--json'))?.value?.columns ?? {}
  const watch = table('Watch')
  const got = Object.fromEntries(['by_key', 'by_want', 'by_none', 'rock', 'first', 'closest', 'counts', 'keys'].map((k) => [k, Number(watch[k]?.[0])]))
  check('rows: get, first, closest, count, near and where read the rows they name', JSON.stringify(got) === JSON.stringify({ by_key: 7, by_want: 8, by_none: 0, rock: 3, first: 8, closest: 8, counts: 2011, keys: 1 }), JSON.stringify(got))
  check('rows: `for` over a face, a near and where, and a let sends to each row', JSON.stringify(table('Crate').hp) === '[4,6]', JSON.stringify(table('Crate')))

  // Each build of it builds: cpp compiled here, ts and browser parsed by node.
  for (const play of [[], ['--play']]) {
    const tag = play.length ? ' --play' : ''
    const out = join(dir, 'cpp' + play.join(''))
    const built = run('build', '--target', 'cpp', 'rows.mol', '-o', out, ...play)
    mkdirSync(out, { recursive: true })
    writeFileSync(join(out, 'use.cpp'), '#include "molten_world.hpp"\nint main() { return 0; }\n')
    const compiled = spawnSync('clang++', ['-std=c++20', '-fsyntax-only', '-w', '-DMOLTEN_STUBS', `-I${out}`, join(out, 'use.cpp')], { encoding: 'utf8' })
    check(`rows: the cpp${tag} build compiles`, built.status === 0 && compiled.status === 0, said(built) + compiled.stderr.slice(0, 1200))
    for (const target of ['ts', 'browser']) {
      const at = join(dir, target + play.join(''))
      const b = run('build', '--target', target, 'rows.mol', '-o', at, ...play)
      const file = join(at, target === 'ts' ? 'molten.js' : 'game.js')
      const parsed = spawnSync(process.execPath, ['--check', file], { encoding: 'utf8' })
      check(`rows: the ${target}${tag} build builds and parses`, b.status === 0 && parsed.status === 0, said(b) + parsed.stderr.slice(0, 600))
    }
  }

  // What check refuses, each build refuses with the same code.
  const fixtures = join(here, 'fixtures')
  for (const name of ['MOL0431.fail', 'MOL0431.key.fail', 'MOL0433.fail', 'MOL0433.near.fail']) {
    const code = name.split('.')[0]
    const text = readFileSync(join(fixtures, name + '.mol'), 'utf8')
    writeFileSync(join(dir, name + '.mol'), text)
    const checked = json(run('check', name + '.mol', '--json'))?.diagnostics ?? []
    const builds = ['cpp', 'ts', 'browser'].map((t) => json(run('build', '--target', t, name + '.mol', '-o', join(dir, name + '-' + t), '--json'))?.diagnostics ?? [])
    const codes = [checked, ...builds].map((d) => d.map((x) => x.code).join(','))
    check(`rows: check and the cpp, ts and browser builds all refuse ${name} with ${code}`, codes.every((c) => c === code), JSON.stringify(codes))
  }
}
