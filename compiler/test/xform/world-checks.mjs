// World placements use the real CLI, generated C++/TS and the native editor-link reader.
import { spawnSync } from 'node:child_process'
import { copyFileSync, cpSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

export default async function world({ bin, scratch, check, compiler, here }) {
  const dir = join(scratch, 'world-xform')
  mkdirSync(dir, { recursive: true })
  cpSync(join(here, 'xform/world'), dir, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '', KEEL_ACTIVITY_DIR: join(dir, 'activity') }
  const run = (...args) => spawnSync(bin, args, { cwd: dir, env, encoding: 'utf8' })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const level = join(dir, 'world.level.json')
  const text = () => readFileSync(level, 'utf8')
  const edit = (op) => json(run('level', 'edit', level, JSON.stringify(op), '--entry', 'world.mol', '--json'))
  let tsBuilt, tsRuntime
  const snapshot = (engine = 'cpp') => {
    if (engine === 'cpp') return json(run('snapshot', 'world.mol', '--json'))
    if (!tsBuilt || tsBuilt.level_set(text()) !== '') return null
    return JSON.parse(tsRuntime.game_snapshot(tsRuntime.new_game(tsBuilt.game, 0)))
  }
  const rows = (snap) => {
    const c = snap?.tables?.find((t) => t.name === 'Vessel')?.columns
    return c ? Object.fromEntries(c.id.map((id, i) => [id, { at: c.at[i], turn: c.turn[i], scale: c.scale[i], seed: c.seed[i] }])) : {}
  }
  edit({ op: 'seed', seed: 7 }) // Establish the canonical spelling before testing exact inverses.
  const canon = text(), document = JSON.parse(canon)
  const tsDir = join(dir, 'ts-snapshot')
  const tsBuild = run('build', '--target', 'browser', '--play', 'world.mol', '-o', tsDir, '--json')
  check('world: generated TS engine builds for snapshot parity', tsBuild.status === 0, tsBuild.stdout + tsBuild.stderr)
  if (tsBuild.status === 0) {
    try {
      tsBuilt = await import(pathToFileURL(join(tsDir, 'game.js')).href)
      tsRuntime = await import(pathToFileURL(join(tsDir, 'molten.js')).href)
    } catch (e) { check('world: generated TS snapshot runtime loads', false, e.stack) }
  }
  const typedDir = join(dir, 'typed')
  const typedBuild = run('build', '--target', 'ts', '--play', 'world.mol', '-o', typedDir, '--json')
  check('world: typed TS code builds through the CLI', typedBuild.status === 0, typedBuild.stdout + typedBuild.stderr)
  if (typedBuild.status === 0) {
    try {
      const typed = await import(pathToFileURL(join(typedDir, 'game.ts')).href)
      const runtime = await import(pathToFileURL(join(typedDir, 'molten.js')).href)
      check('world: typed TS snapshot has the native digest and full values', JSON.stringify(JSON.parse(runtime.game_snapshot(runtime.new_game(typed.game, 0))).tables) === JSON.stringify(snapshot()?.tables))
    } catch (e) { check('world: typed TS runtime loads', false, e.stack) }
  }
  const checked = json(run('level', 'check', level, '--entry', 'world.mol', '--json'))
  check('world: signed Vec3 placements, structural Quat, generator and spawn rules check without notices', checked?.ok === true && checked.diagnostics.length === 0, JSON.stringify(checked))
  const cpp = snapshot(), ts = snapshot('ts'), initial = rows(cpp)
  check('world: C++ and TS snapshots contain the same seven full rows and digest', Object.keys(initial).length === 7 && cpp?.digest === ts?.digest && JSON.stringify(cpp?.tables) === JSON.stringify(ts?.tables), JSON.stringify([cpp, ts]).slice(0, 3500))
  check('world: Earth and far-gate positions retain all three signed fractional components', JSON.stringify(initial[1]?.at) === JSON.stringify(document.things[0].at) && JSON.stringify(initial[2]?.at) === JSON.stringify(document.things[1].at), JSON.stringify(initial))
  check('world: untouched quaternion and scalar scale stay as supplied', JSON.stringify(initial[1]?.turn) === JSON.stringify(document.things[0].fields.turn) && initial[1]?.scale === 1, JSON.stringify(initial[1]))
  const source = readFileSync(join(dir, 'world.mol'), 'utf8')
  writeFileSync(join(dir, 'world.mol'), source.replaceAll('Quat', 'Orientation'))
  check('world: quaternion mapping depends on structure, not the type name', snapshot()?.digest === cpp?.digest)
  writeFileSync(join(dir, 'world.mol'), source)
  // An independent floating reference checks order, signs and frame, not just backend agreement.
  const reference = ([yaw, pitch, roll]) => {
    const [sy, cy, sx, cx, sz, cz] = [yaw, pitch, roll].flatMap((v) => [Math.sin(v * Math.PI / 360), Math.cos(v * Math.PI / 360)])
    return { x: cy * sx * cz + sy * cx * sz, y: sy * cx * cz - cy * sx * sz, z: cy * cx * sz - sy * sx * cz, w: cy * cx * cz + sy * sx * sz }
  }
  const close = (a, b) => a && Object.keys(b).every((k) => Math.abs(a[k] - b[k]) < 1e-8)
  check('world: mixed yaw/pitch/roll maps to Hamilton Y X Z quaternion', close(initial[2]?.turn, reference([90, 30, -20])) && initial[2]?.scale === 1.5, JSON.stringify(initial[2]))
  check('world: anchor offsets preserve the full signed world frame', JSON.stringify(initial[4]?.at) === '[-600000000000.125,7270750,0]', JSON.stringify(initial[4]))
  const roundTrip = (name, op, verify) => {
    writeFileSync(level, canon)
    const result = edit(op), changed = text(), fresh = snapshot(), current = rows(fresh)
    const sameTs = snapshot('ts')
    const undone = result?.ok ? edit(result.inverse) : null
    check(`world: ${name} saves, reloads in C++/TS and its inverse restores exact bytes`, result?.ok === true && changed !== canon && fresh?.digest === sameTs?.digest && verify(current) && undone?.ok === true && text() === canon && snapshot()?.digest === cpp?.digest, JSON.stringify({ result, current, undone }).slice(0, 2000))
    writeFileSync(level, canon)
    return { result, changed, current }
  }
  roundTrip('move beyond map and Earth bounds', { op: 'move', kind: 'Vessel', key: 1, at: [600000000123.125, -7271000.5, 42.25] }, (r) => JSON.stringify(r[1]?.at) === '[600000000123.125,-7271000.5,42.25]')
  roundTrip('rotate an existing fields.turn input', { op: 'set-field', kind: 'Vessel', key: 1, field: 'rot', value: [90, 0, 0] }, (r) => close(r[1]?.turn, reference([90, 0, 0])) && r[1]?.scale === 1)
  roundTrip('identity rotation remains an explicit override', { op: 'set-field', kind: 'Vessel', key: 1, field: 'rot', value: 0 }, (r) => JSON.stringify(r[1]?.turn) === '{"x":0,"y":0,"z":0,"w":1}')
  roundTrip('scale preserves the untouched quaternion', { op: 'set-field', kind: 'Vessel', key: 1, field: 'scale', value: 2.25 }, (r) => r[1]?.scale === 2.25 && JSON.stringify(r[1]?.turn) === JSON.stringify(initial[1].turn))
  roundTrip('unit scale remains an explicit override', { op: 'set-field', kind: 'Vessel', key: 2, field: 'scale', value: 1 }, (r) => r[2]?.scale === 1 && JSON.stringify(r[2]?.turn) === JSON.stringify(initial[2].turn))
  roundTrip('odd thousandth degree rotation', { op: 'set-field', kind: 'Vessel', key: 1, field: 'rot', value: [12.345, -67.891, 0.001] }, (r) => close(r[1]?.turn, reference([12.345, -67.891, 0.001])))
  roundTrip('a point spawn with rotation', { op: 'set-field', kind: 'Vessel', key: 3, field: 'rot', value: [-90, 10, 20] }, (r) => close(r[3]?.turn, reference([-90, 10, 20])))
  roundTrip('zero-radius generator preserves fractional world coordinates', { op: 'set-spawn', id: 'fleet', spawn: { point: [-600000000000.125, 7271000.25, -300.5], radius: 0, apart: 0 } }, (r) => [10, 11, 12].every((id) => JSON.stringify(r[id]?.at) === JSON.stringify(initial[1].at)))
  roundTrip('scalar scale generator range', { op: 'set-field', id: 'fleet', field: 'params.scale', value: { range: [1, 3] } }, (r) => [10, 11, 12].every((id) => Number.isInteger(r[id]?.scale) && r[id].scale >= 1 && r[id].scale <= 3))
  roundTrip('lock a generated row', { op: 'lock', id: 'fleet', key: 10 }, (r) => JSON.stringify(r[10]) === JSON.stringify(initial[10]))
  roundTrip('static Bake of a generated row', { op: 'bake', id: 'fleet', key: 10, mode: 'static' }, (r) => JSON.stringify(r[10]) === JSON.stringify(initial[10]))
  roundTrip('dynamic Bake of a generated row', { op: 'bake', id: 'fleet', key: 10, mode: 'dynamic' }, (r) => r[10]?.seed === initial[10].seed && r[10]?.scale === initial[10].scale && JSON.stringify(r[10]?.turn) === JSON.stringify(initial[10].turn) && r[10]?.at?.length === 3)
  roundTrip('static Bake of a spawned row', { op: 'bake', kind: 'Vessel', key: 3, mode: 'static' }, (r) => JSON.stringify(r[3]) === JSON.stringify(initial[3]))
  const dynamic = edit({ op: 'bake', id: 'fleet', key: 10, mode: 'dynamic' })
  const seed = edit({ op: 'seed', seed: 91 }), rerolled = rows(snapshot())
  check('world: baked spawn rules reroll positions while preserving editable fields', dynamic?.ok && seed?.ok && JSON.stringify(rerolled[10]?.at) !== JSON.stringify(initial[10]?.at) && rerolled[10]?.seed === initial[10]?.seed && JSON.stringify(rerolled[10]?.turn) === JSON.stringify(initial[10]?.turn), JSON.stringify(rerolled[10]))
  writeFileSync(level, canon)
  const negatives = [
    ['two-component Vec3', (d) => { d.things[0].at = [1, 2] }],
    ['four-component Vec3', (d) => { d.things[0].at = [1, 2, 3, 4] }],
    ['nonnumeric world coordinate', (d) => { d.things[0].at[2] = 'bad' }],
    ['out-of-range world coordinate', (d) => { d.things[0].at[0] = 1e13 }],
    ['missing quaternion field', (d) => { delete d.things[0].fields.turn.w }],
    ['extra quaternion field', (d) => { d.things[0].fields.turn.extra = 0 }],
    ['nonnumeric quaternion field', (d) => { d.things[0].fields.turn.x = 'bad' }],
    ['nonnumeric scalar input', (d) => { d.things[0].fields.scale = 'bad' }],
    ['nonuniform scalar scale', (d) => { d.things[0].scale = [1, 2, 3] }],
    ['world parenting', (d) => { d.things[0].parent = { kind: 'Vessel', key: 2 } }],
    ['map spawn for world input', (d) => { d.things[2].spawn = {} }],
    ['two-component world spawn', (d) => { d.things[2].spawn.point = [1, 2] }],
    ['two-component world offset', (d) => { d.things[3].spawn.offset = [1, 2] }],
    ['unbounded radius', (d) => { d.gens[0].radius = 1e12 }],
    ['two-component world generator', (d) => { d.gens[0].at = [1, 2] }],
    ['malformed generator quaternion', (d) => { d.gens[0].params.turn = { x: 0 } }],
    ['overflowing world offset', (d) => { d.things[3].spawn.offset = [1e12, 1e12, 1e12] }],
  ]
  for (const [kind, marker] of [['thing', 'molten-spawn'], ['generator', 'molten-gen']]) {
    for (const version of [marker + '@1', undefined, marker + '@99']) {
      negatives.push([`${kind} provenance ${version ?? 'missing'}`, (d) => {
        const row = kind === 'thing' ? d.things[0] : d.gens[0]
        row.from = version === undefined ? {} : { version }
      }])
    }
  }
  for (const [name, mutate] of negatives) {
    const d = structuredClone(document); mutate(d)
    const bad = join(dir, `bad-${negatives.findIndex((n) => n[0] === name)}.level.json`)
    writeFileSync(bad, JSON.stringify(d))
    const result = json(run('level', 'check', bad, '--entry', 'world.mol', '--json'))
    check(`world: CLI rejects ${name}`, result?.ok === false && result.diagnostics.some((d) => d.severity === 'error') && (!name.includes('provenance') || (JSON.stringify(result).includes('re-Bake from source') && JSON.stringify(result).includes(name.startsWith('thing') ? 'molten-spawn@1' : 'molten-gen@1'))), JSON.stringify(result))
  }
  for (const [kind, marker] of [['thing', 'molten-spawn'], ['generator', 'molten-gen']]) {
    for (const version of [marker + '@1', undefined, marker + '@99']) {
      const bad = structuredClone(document)
      const row = kind === 'thing' ? bad.things[0] : bad.gens[0]
      row.from = version === undefined ? {} : { version }
      writeFileSync(level, JSON.stringify(bad))
      const checked = run('check', 'world.mol', '--json')
      const built = run('build', '--target', 'cpp', 'world.mol', '-o', join(dir, 'refused-build'), '--json')
      check(`world: compiler check and build reject ${kind} ${version ?? 'missing'}`, checked.status !== 0 && built.status !== 0 && checked.stdout.includes('re-Bake from source') && built.stdout.includes('re-Bake from source'), checked.stdout + built.stdout)
    }
  }
  writeFileSync(level, canon)
  for (const [field, value] of [['at', [1, 2]], ['rot', [0, 1000, 0]], ['scale', [1, 2, 3]], ['fields.turn', { x: 0 }]]) {
    const before = text(), result = edit({ op: 'set-field', kind: 'Vessel', key: 1, field, value })
    check(`world: malformed ${field} edit leaves saved bytes intact`, result?.ok === false && text() === before, JSON.stringify(result))
  }
  for (const version of ['molten-spawn@1', 'molten-spawn@99', null]) {
    const before = text(), result = edit({ op: 'set-field', kind: 'Vessel', key: 1, field: 'from', value: version === null ? {} : { version } })
    check(`world: rejected provenance edit ${version ?? 'missing'} preserves bytes`, result?.ok === false && text() === before && JSON.stringify(result).includes('re-Bake from source'), JSON.stringify(result))
  }
  const playDir = join(dir, 'play')
  const build = run('build', '--target', 'cpp', '--play', 'world.mol', '-o', playDir, '--json')
  check('world: native play code builds through the CLI', build.status === 0, build.stdout + build.stderr)
  if (build.status === 0) {
    copyFileSync(join(here, 'tunables/link_host.cpp'), join(playDir, 'link_host.cpp'))
    const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + resolve(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { cwd: playDir, encoding: 'utf8', env })
    check('world: native editor-link host compiles', host.status === 0, host.stderr.slice(0, 3000))
    if (host.status === 0) {
      const drive = (lines) => spawnSync(join(playDir, 'host'), [], { cwd: playDir, env, encoding: 'utf8', input: lines.join('\n') + '\n' }).stdout.trim().split('\n')
      const objects = (lines) => lines.filter((l) => l.startsWith('objects ')).map((l) => JSON.parse(l.slice(8)).objects)
      const base = objects(drive(['objects']))[0]
      check('world: objects exposes all generated and placed rows at full 3D coordinates', base?.length === 7 && base.find((o) => o.id === 'Vessel#10')?.values?.at?.set === 'at' && JSON.stringify(base.find((o) => o.id === 'Vessel#1')?.transform?.world?.at) === JSON.stringify(initial[1].at), JSON.stringify(base).slice(0, 2400))
      for (const [field, value] of [['at', [600000000123.125, -20, 99]], ['rot', [90, -30, 15]], ['scale', 2.25]]) {
        const e = edit({ op: 'set-field', kind: 'Vessel', key: 1, field, value })
        const changed = join(dir, `changed-${field}.level.json`); writeFileSync(changed, text())
        const expected = rows(snapshot())[1]
        edit(e.inverse)
        const live = drive(['n 3', `level ${changed}`, 'g 0', 'objects', `level ${level}`, 'g 0', 'objects'])
        const states = objects(live)
        if (field === 'scale') check('world: native scaling retains fields.turn origin', states[0]?.find((o) => o.id === 'Vessel#1')?.values?.turn?.set === 'fields.turn', JSON.stringify(states[0]).slice(0, 1600))
        const row = (state) => { const o = state?.find((o) => o.id === 'Vessel#1'); return o ? { at: o.values.at.value, turn: o.values.turn.value, scale: o.values.scale.value, seed: o.values.seed.value } : null }
        check(`world: native level reload consumes ${field} and exact inverse content`, e?.ok && live.filter((l) => l === 'Took the level: it plays from tick 0 at the next g').length === 2 && JSON.stringify(row(states[0])) === JSON.stringify(expected) && JSON.stringify(row(states[1])) === JSON.stringify(initial[1]), live.join('\n').slice(0, 1600))
      }
      for (let i = 0; i < negatives.length; i++) {
        const lines = drive(['n 3', 'd', `level ${join(dir, `bad-${i}.level.json`)}`, 'd'])
        const ticks = lines.filter((l) => l.startsWith('tick '))
        check(`world: native reload rejects ${negatives[i][0]} without changing the running state`, lines.some((l) => l.startsWith('Refused the level:') && (!negatives[i][0].includes('provenance') || (l.includes('re-Bake from source') && l.includes(negatives[i][0].startsWith('thing') ? 'molten-spawn@1' : 'molten-gen@1')))) && ticks.length === 2 && ticks[0] === ticks[1], lines.join('\n').slice(0, 1800))
      }
    }
  }
  const webDir = join(dir, 'web')
  const web = run('build', '--target', 'browser', '--play', 'world.mol', '-o', webDir, '--json')
  check('world: browser code builds through the CLI', web.status === 0, web.stdout + web.stderr)
  if (web.status === 0) {
    try {
      const built = await import(pathToFileURL(join(webDir, 'game.js')).href)
      const runtime = await import(pathToFileURL(join(webDir, 'molten.js')).href)
      const before = runtime.game_snapshot(runtime.new_game(built.game, 0))
      for (let i = 0; i < negatives.length; i++) {
        const why = built.level_set(readFileSync(join(dir, `bad-${i}.level.json`), 'utf8'))
        check(`world: TS loader rejects ${negatives[i][0]}`, typeof why === 'string' && why.length > 0 && (!negatives[i][0].includes('provenance') || (why.includes('re-Bake from source') && why.includes(negatives[i][0].startsWith('thing') ? 'molten-spawn@1' : 'molten-gen@1'))) && runtime.game_snapshot(runtime.new_game(built.game, 0)) === before, why)
      }
      check('world: TS loader retains and accepts the valid document after rejections', built.level_set(canon) === '')
    } catch (e) { check('world: generated browser loader runs', false, e.stack) }
  }
  writeFileSync(level, canon)
  await (await import('./metadata-checks.mjs')).default({ bin, scratch, check, compiler, here })
}
