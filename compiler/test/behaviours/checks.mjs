// Real CLI plus generated native/TS readers. This module is also the full compiler suite's behaviour gate.
import { spawnSync } from 'node:child_process'
import { cpSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function behaviours({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'behaviours')
  const game = join(root, 'game')
  mkdirSync(root, { recursive: true })
  cpSync(join(here, 'behaviours/game'), game, { recursive: true })
  const entry = join(game, 'game.mol')
  const level = join(game, 'game.level.json')
  const originalText = readFileSync(level, 'utf8')
  const original = JSON.parse(originalText)
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '', KEEL_PRIVATE_DIR: '' }
  const run = (...args) => spawnSync(bin, args, { cwd: compiler, env, encoding: 'utf8' })
  const parse = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const good = run('check', entry, '--json')
  check('behaviours: canonical base, enum, face and send check through the real CLI', good.status === 0, good.stdout + good.stderr)
  if (good.status !== 0) return
  const outline = parse(run('outline', 'Booster', entry, '--json'))
  check('behaviours: outline retains the declaration form and inheritance', outline?.kind === 'behaviour' && outline.from === 'Base' && outline.members.some((m) => m.name === 'mode'), JSON.stringify(outline))
  const discovery = parse(run('table', entry, '--json'))
  check('behaviours: ordinary table discovery sees the new table', discovery?.kinds?.some((k) => k.name === 'Booster'), JSON.stringify(discovery)?.slice(0, 500))
  const formatted = run('fmt', game, '--write')
  check('behaviours: formatter accepts all source files', formatted.status === 0, formatted.stdout + formatted.stderr)
  check('behaviours: formatter is idempotent and keeps behaviour/from', run('fmt', game, '--check').status === 0 && readFileSync(join(game, 'booster.mol'), 'utf8').includes('behaviour Booster from Base'))

  const builds = new Map()
  for (const target of ['cpp', 'ts']) {
    const out = join(root, target)
    const built = run('build', '--target', target, '--play', entry, '-o', out, '--json')
    check(`behaviours: ${target} Play build uses the real compiler`, built.status === 0, built.stdout + built.stderr)
    if (built.status === 0) builds.set(target, out)
  }
  if (builds.size !== 2) return
  const native = join(root, 'native')
  const compile = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-I', builds.get('cpp'), join(here, 'behaviours/native.cpp'), '-o', native], { env, encoding: 'utf8' })
  check('behaviours: generated native Play reader compiles', compile.status === 0, compile.stdout + compile.stderr)
  if (compile.status !== 0) return
  const drive = (target, input) => {
    const r = target === 'cpp'
      ? spawnSync(native, [], { input, env, encoding: 'utf8' })
      : spawnSync(process.execPath, ['--no-use-std-math-pow', '--no-warnings', join(here, 'behaviours/drive.mjs'), builds.get('ts')], { input, env, encoding: 'utf8' })
    check(`behaviours: ${target} reader exits cleanly`, r.status === 0, r.stdout + r.stderr)
    return r.stdout.trim().split('\n').filter(Boolean)
  }
  const normal = (line) => {
    try { const j = JSON.parse(line); if (j.engine) j.engine = 'checked'; return JSON.stringify(j) } catch { return line }
  }
  const compare = (name, input) => {
    const cpp = drive('cpp', input), ts = drive('ts', input)
    check(`behaviours: ${name} has identical native/TS state and diagnostics`, JSON.stringify(cpp.map(normal)) === JSON.stringify(ts.map(normal)), JSON.stringify({ cpp, ts }))
    return cpp
  }
  const states = compare('initial values and next-tick face/send', 'schema\nsnapshot\ntick\nsnapshot\ntick\nsnapshot\ntune\nsnapshot\n')
  const schema = JSON.parse(states[0])
  const meta = schema.behaviours.find((b) => b.name === 'behaviours.booster.Booster')
  const field = (name) => meta.fields.find((f) => f.name === name)
  check('behaviours: schema gives base, inherited and own fields and actual known defaults', meta.base === 'behaviours.base.Base' && field('power').inherited && field('power').defaultKnown && field('power').default === 2 && !field('mode').inherited && field('mode').default === 'boost', JSON.stringify(meta))
  check('behaviours: schema retains native text, Vec3, colour, object-reference and enum types', field('label').default === 'base' && JSON.stringify(field('offset').default) === '[-3,2,-7]' && field('colour').type.kind === 'colour' && field('target').type.element.kind === 'object' && JSON.stringify(field('mode').type.values) === '["idle","boost"]', JSON.stringify(meta))
  const [zero, one, two, tuned] = states.slice(1).map(JSON.parse)
  const table = (s, name) => s.tables.find((t) => t.name === name)
  const byKey = (s, name, key, column) => { const t = table(s, name); return t.columns[column][t.columns.id.indexOf(key)] }
  check('behaviours: only the two attachments run; base declaration adds zero rows; third owner is unattached', table(zero, 'Booster').count === 2 && table(zero, 'Base').count === 0 && table(zero, 'Ship').count === 3, JSON.stringify(zero))
  check('behaviours: persisted id sorts runtime rows independently of display order', JSON.stringify(table(zero, 'Booster').columns.id) === '[17,41]', JSON.stringify(table(zero, 'Booster')))
  check('behaviours: overrides are initial state, including negative Vec3, enum, colour and reference', byKey(zero, 'Booster', 17, 'power') === 3 && byKey(zero, 'Booster', 17, 'label') === 'override' && JSON.stringify(byKey(zero, 'Booster', 17, 'offset')) === '[-9,4,-12]' && byKey(zero, 'Booster', 17, 'mode') === 'idle' && byKey(zero, 'Booster', 17, 'colour').g === 20 && byKey(zero, 'Booster', 17, 'target').key === 1, JSON.stringify(table(zero, 'Booster')))
  check('behaviours: fixed-tick face/send takes effect on the following tick', byKey(one, 'Ship', 0, 'energy') === 0 && byKey(two, 'Ship', 0, 'energy') === 3 && byKey(two, 'Ship', 1, 'energy') === 2 && byKey(two, 'Ship', 2, 'energy') === 0, JSON.stringify([one, two]))
  check('behaviours: inherited on handler reaches an attached row by stable attachment id', byKey(tuned, 'Booster', 17, 'power') === 7 && byKey(tuned, 'Booster', 41, 'power') === 2, JSON.stringify(tuned))
  const repeated = compare('fresh deterministic repeat', 'snapshot\ntick\nsnapshot\ntick\nsnapshot\n')
  check('behaviours: fresh process repeats every state exactly', JSON.stringify(repeated.map(normal)) === JSON.stringify(states.slice(1, 4).map(normal)))

  const write = (name, change) => {
    const value = structuredClone(original)
    change(value)
    const file = join(game, `${name}.level.json`)
    writeFileSync(file, JSON.stringify(value, null, 2) + '\n')
    return file
  }
  const reordered = write('reordered', (v) => v.behaviours.reverse())
  const reset = write('reset', (v) => { delete v.behaviours[1].fields.power; delete v.behaviours[1].fields.target })
  const unattached = write('unattached', (v) => { v.behaviours = [] })
  const nullRef = write('null-ref', (v) => { v.behaviours[1].fields.target = null })
  for (const file of [reordered, reset, unattached, nullRef]) {
    const result = run('snapshot', entry, '--level', file, '--frame', '0', '--json')
    check(`behaviours: CLI checks and starts ${file.split('/').at(-1)}`, result.status === 0, result.stdout + result.stderr)
  }
  const orderStates = compare('attachment order independence', `reload ${reordered}\nsnapshot\ntick\nsnapshot\ntick\nsnapshot\n`)
  check('behaviours: reordered level preserves all state and queues at all checked ticks', JSON.stringify(orderStates.slice(1).map(normal)) === JSON.stringify(states.slice(1, 4).map(normal)))
  const resetStates = compare('reset and exact restore', `reload ${reset}\nsnapshot\nreload ${level}\nsnapshot\nreload ${nullRef}\nsnapshot\nreload ${unattached}\nsnapshot\n`)
  const resetState = JSON.parse(resetStates[1]), restored = JSON.parse(resetStates[3]), nullState = JSON.parse(resetStates[5]), empty = JSON.parse(resetStates[7])
  check('behaviours: reset uses inherited default; restoring source bytes restores the exact state', byKey(resetState, 'Booster', 17, 'power') === 2 && byKey(resetState, 'Booster', 17, 'target') === null && normal(resetStates[3]) === normal(states[1]) && readFileSync(level, 'utf8') === originalText, JSON.stringify(restored))
  check('behaviours: explicit null overrides survive reload; unattached declarations create no rows', byKey(nullState, 'Booster', 17, 'target') === null && table(empty, 'Booster').count === 0 && table(empty, 'Base').count === 0)

  const invalid = [
    ['version', (v) => { v.behaviours[0].schema = 'molten-behaviour@2' }, 'MOL1603'],
    ['missing', (v) => { v.behaviours[0].behaviour = 'behaviours.booster.Missing' }, 'MOL1602'],
    ['owner', (v) => { v.behaviours[0].owner.key = 999 }, 'MOL1603'],
    ['owner-kind', (v) => { v.behaviours[0].owner.kind = 'Missing' }, 'MOL1603'],
    ['reference', (v) => { v.behaviours[1].fields.target.key = 999 }, 'MOL1603'],
    ['enum', (v) => { v.behaviours[1].fields.mode = 'missing' }, 'MOL1603'],
    ['duplicate', (v) => { v.behaviours[0].id = v.behaviours[1].id }, 'MOL1603'],
    ['unknown-field', (v) => { v.behaviours[0].fields.unknown = 1 }, 'MOL1603'],
    ['number', (v) => { v.behaviours[0].fields.power = 'bad' }, 'MOL1603'],
    ['vec3', (v) => { v.behaviours[0].fields.offset = [-3, -2] }, 'MOL1603'],
    ['colour', (v) => { v.behaviours[1].fields.colour.r = 256 }, 'MOL1603'],
    ['zero-id', (v) => { v.behaviours[0].id = 0 }, 'MOL1603'],
    ['direct-thing', (v) => { v.things.push({ kind: 'Booster', key: 99, fields: { owner_kind: 'Ship', owner_key: 0 } }) }, 'MOL1603', 'Booster#99'],
    ['kind-generator', (v) => { v.gens.push({ id: 'rogue', gen: 'Booster', seed: 1, count: 1, key: 99, at: [2, 2], params: { owner_kind: 'Ship', owner_key: 0 } }) }, 'MOL1603', 'generator rogue'],
  ]
  for (const [name, mutate, code, who = 'Ship#'] of invalid) {
    const file = write(name, mutate)
    const refused = parse(run('snapshot', entry, '--level', file, '--frame', '0', '--json'))
    check(`behaviours: invalid ${name} has stable object-scoped diagnostic and real file/line`, refused?.ok === false && refused.diagnostics?.some((d) => d.code === code && d.file === file && d.span.line > 0 && (d.message.includes(who) || name === 'owner-kind')), JSON.stringify(refused))
    const lines = compare(`invalid ${name}`, `level ${file}\nsnapshot\n`)
    check(`behaviours: live readers reject ${name} without mutating the current world`, lines[0].startsWith(`level:${code}:`) && normal(lines[1]) === normal(states[1]), lines.join('\n'))
    // A build names the level in the actual source, rather than borrowing snapshot's --level override.
    writeFileSync(entry, readFileSync(entry, 'utf8').replace('level "game.level.json"', `level "${name}.level.json"`))
    const checked = parse(run('check', entry, '--json'))
    check(`behaviours: check refuses ${name} through the same contract`, checked?.ok === false && checked.diagnostics?.some((d) => d.code === code), JSON.stringify(checked))
    const build = parse(run('build', '--target', 'cpp', entry, '-o', join(root, 'refused-build'), '--json'))
    check(`behaviours: build refuses ${name} through the same contract`, build?.ok === false && build.diagnostics?.some((d) => d.code === code), JSON.stringify(build))
    writeFileSync(entry, readFileSync(entry, 'utf8').replace(`level "${name}.level.json"`, 'level "game.level.json"'))
  }
  const base = join(game, 'base.mol')
  const source = readFileSync(base, 'utf8')
  const powerAt = source.indexOf('var power: num = 1')
  check('behaviours: inherited error fixture names the original base field', powerAt >= 0)
  const sourceLine = source.slice(0, powerAt).split('\n').length
  for (const [name, broken, code] of [
    ['type', source.replace('var power: num = 1', 'var power: num = "bad"'), 'MOL0301'],
    ['parser', source.replace('var power: num = 1', 'var power num = 1'), 'MOL0110'],
  ]) {
    writeFileSync(base, broken)
    const result = parse(run('check', entry, '--json'))
    check(`behaviours: ordinary ${name} error retains its code and source span`, result?.diagnostics?.some((d) => d.code === code && d.file === base && d.span.line === sourceLine), JSON.stringify(result))
    check(`behaviours: broken inherited ${name} source also names the attached owner and original error`, result?.diagnostics?.some((d) => d.code === 'MOL1602' && d.message.includes('Ship#0') && d.message.includes(code) && d.file === base && d.span.line === sourceLine), JSON.stringify(result))
    writeFileSync(base, source)
  }
  check('behaviours: repaired source checks clean', run('check', entry, '--json').status === 0)
  await (await import('./edits.mjs')).default({ bin, root, game, entry, level, run, parse, check, compare, drive, normal })
  await (await import('./foreign.mjs')).default({ bin, scratch, check, compiler, here })
}
