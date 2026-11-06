// A behaviour-only module reads the real snapshots published by two normal modules.
import { spawnSync } from 'node:child_process'
import { cpSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function foreignFaces({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'foreign-faces'), game = join(root, 'game')
  mkdirSync(root, { recursive: true })
  cpSync(join(here, 'behaviours/foreign-game'), game, { recursive: true })
  const entry = join(game, 'game.mol'), level = join(game, 'game.level.json')
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '', KEEL_PRIVATE_DIR: '' }
  const run = (...args) => spawnSync(bin, args, { cwd: compiler, env, encoding: 'utf8' })
  const parse = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const good = run('check', entry, '--json')
  check('foreign faces: behaviour-only module imports owner face, base and enum', good.status === 0, good.stdout + good.stderr)
  if (good.status !== 0) return
  const formatted = run('fmt', game, '--write')
  check('foreign faces: formatter accepts the separated modules and is idempotent', formatted.status === 0 && run('fmt', game, '--check').status === 0, formatted.stdout + formatted.stderr)
  const outline = parse(run('outline', 'Booster', entry, '--json'))
  check('foreign faces: outline retains imported inheritance and its own enum field', outline?.kind === 'behaviour' && outline.from === 'Base' && outline.members.some((m) => m.name === 'mode'), JSON.stringify(outline))
  const builds = new Map()
  for (const target of ['cpp', 'ts']) {
    const plain = run('build', '--target', target, entry, '-o', join(root, `plain-${target}`), '--json')
    check(`foreign faces: ordinary ${target} build accepts imported face reads`, plain.status === 0, plain.stdout + plain.stderr)
    const out = join(root, target)
    const built = run('build', '--target', target, '--play', entry, '-o', out, '--json')
    check(`foreign faces: ${target} Play build accepts imported face reads`, built.status === 0, built.stdout + built.stderr)
    if (built.status === 0) builds.set(target, out)
  }
  if (builds.size !== 2) return
  const cppHeader = readFileSync(join(builds.get('cpp'), 'booster.hpp'), 'utf8')
  const cppWorld = readFileSync(join(builds.get('cpp'), 'molten_world.hpp'), 'utf8')
  const tsWorld = readFileSync(join(builds.get('ts'), 'game.ts'), 'utf8')
  check('foreign faces: C++ imports owning headers and qualified face types', cppHeader.includes('#include "model.hpp"') && cppHeader.includes('#include "collision.hpp"') && cppHeader.includes('behaviours::model::OwnersFace') && cppHeader.includes('behaviours::collision::OWNERSFace'), cppHeader)
  for (const [target, text] of [['cpp', cppWorld], ['ts', tsWorld]]) {
    check(`foreign faces: ${target} uses owning World snapshots without a behaviour copy`, text.includes('w.behaviours_model_OwnersFace') && text.includes('w.behaviours_collision_OWNERSFace') && !text.includes('behaviours_booster_OwnersFace') && !text.includes('behaviours_booster_OWNERSFace'), text)
  }
  const native = join(root, 'native')
  const compiled = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-I', builds.get('cpp'), join(here, 'behaviours/native.cpp'), '-o', native], { env, encoding: 'utf8' })
  check('foreign faces: generated native reader compiles with owning headers and distinct face parameters', compiled.status === 0, compiled.stdout + compiled.stderr)
  if (compiled.status !== 0) return
  const drive = (target, input) => {
    const r = target === 'cpp'
      ? spawnSync(native, [], { input, env, encoding: 'utf8' })
      : spawnSync(process.execPath, ['--no-use-std-math-pow', '--no-warnings', join(here, 'behaviours/drive.mjs'), builds.get('ts')], { input, env, encoding: 'utf8' })
    check(`foreign faces: ${target} reader exits cleanly`, r.status === 0, r.stdout + r.stderr)
    return r.stdout.trim().split('\n').filter(Boolean)
  }
  const normal = (line) => { const j = JSON.parse(line); if (j.engine) j.engine = 'checked'; return JSON.stringify(j) }
  const compare = (name, input) => {
    const cpp = drive('cpp', input), ts = drive('ts', input)
    const normalized = (lines) => lines.map((l) => l.startsWith('reload:') ? l : normal(l))
    check(`foreign faces: ${name} agrees in native and TS`, JSON.stringify(normalized(cpp)) === JSON.stringify(normalized(ts)), JSON.stringify({ cpp, ts }))
    return cpp
  }
  const input = 'snapshot\ntick\nsnapshot\ntick\nsnapshot\ntick\nsnapshot\n'
  const states = compare('previous-tick snapshots and next-tick sends', input)
  const snapshots = states.map(JSON.parse)
  writeFileSync(join(root, 'states.json'), JSON.stringify(snapshots, null, 2) + '\n')
  const table = (s, name) => s.tables.find((t) => t.name === name)
  const energies = snapshots.map((s) => { const c = table(s, 'Ship').columns; return [0, 1, 2].map((key) => c.energy[c.id.indexOf(key)]) })
  check('foreign faces: first send affects both attached owners only on tick two', JSON.stringify(energies.slice(0, 3)) === '[[0,0,0],[0,0,0],[13,12,0]]', JSON.stringify(energies))
  check('foreign faces: second send reads preceding owner snapshot, not just-delivered owner state', JSON.stringify(energies[3]) === '[26,24,0]', JSON.stringify(energies))
  check('foreign faces: only attachments run and imported base adds no rows', table(snapshots[0], 'Booster').count === 2 && table(snapshots[0], 'Base').count === 0 && table(snapshots[0], 'Other').count === 1 && table(snapshots[0], 'Booster').columns.power[0] === 3, JSON.stringify(snapshots[0]))
  const tuned = compare('inherited event handler reads an imported owner face', input + 'tune\nsnapshot\n')
  const tunedTable = table(JSON.parse(tuned.at(-1)), 'Booster')
  check('foreign faces: inherited handler reads the owning snapshot using the stable attachment id', tunedTable.columns.power[tunedTable.columns.id.indexOf(17)] === 33 && tunedTable.columns.power[tunedTable.columns.id.indexOf(41)] === 2, JSON.stringify(tunedTable))
  const repeated = compare('fresh deterministic repeat', input)
  check('foreign faces: fresh process repeats all ticks byte for byte', JSON.stringify(repeated.map(normal)) === JSON.stringify(states.map(normal)))
  const order = JSON.parse(readFileSync(level, 'utf8')); order.behaviours.reverse()
  const reordered = join(game, 'reordered.level.json'); writeFileSync(reordered, JSON.stringify(order, null, 2) + '\n')
  const orderedStates = compare('attachment display order independence', `reload ${reordered}\n` + input)
  check('foreign faces: display reorder preserves complete simulation at every checked tick', orderedStates[0] === 'reload:' && JSON.stringify(orderedStates.slice(1).map(normal)) === JSON.stringify(states.map(normal)))

  const booster = join(game, 'booster.mol'), base = join(game, 'base.mol')
  const boosterText = readFileSync(booster, 'utf8'), baseText = readFileSync(base, 'utf8')
  for (const [name, file, source, marker, replacement, code] of [
    ['foreign join', booster, boosterText, '  power += 1', '  join Owners { energy: power }\n  power += 1', 'MOL0432'],
    ['inherited foreign join', base, baseText, 'behaviour Base {', 'face BaseOwners {\n  power: num\n}\n\nbehaviour Base {\n  join BaseOwners { power }', 'MOL0432'],
    ['write through let', booster, boosterText, 'send owner.key pulse', 'owner.energy = power\n      send owner.key pulse', 'MOL0401'],
    ['cross-row write', booster, boosterText, '    let owner =', '    for published in Owners {\n      published.energy = power\n    }\n    let owner =', 'MOL0403'],
  ]) {
    writeFileSync(file, source.replace(marker, replacement))
    for (const [command, args] of [['check', ['check', entry, '--json']], ['build', ['build', '--target', 'cpp', entry, '-o', join(root, 'refused'), '--json']]]) {
      const r = run(...args), j = parse(r)
      check(`foreign faces: ${command} refuses ${name} with original source span`, r.status !== 0 && j?.diagnostics?.some((d) => d.code === code && d.file === file && d.span.line > 0), r.stdout + r.stderr)
    }
    writeFileSync(file, source)
  }
  check('foreign faces: repaired separated modules check clean', run('check', entry, '--json').status === 0)
}
