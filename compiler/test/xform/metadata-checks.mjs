// Native objects must describe the resolved inputs, including authoring fallbacks and non-placed rows.
import { spawnSync } from 'node:child_process'
import { copyFileSync, cpSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

export default async function metadata({ bin, scratch, check, compiler, here }) {
  const dir = join(scratch, 'xform-metadata')
  mkdirSync(dir, { recursive: true })
  cpSync(join(here, 'xform/metadata'), dir, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' }
  const run = (...args) => spawnSync(bin, args, { cwd: dir, env, encoding: 'utf8' })
  const json = (result) => { try { return JSON.parse(result.stdout) } catch { return null } }
  const level = join(dir, 'metadata.level.json')
  const edit = (op) => json(run('level', 'edit', level, JSON.stringify(op), '--entry', 'metadata.mol', '--json'))
  const snapshot = () => json(run('snapshot', 'metadata.mol', '--json'))
  const rows = (snap) => Object.fromEntries((snap?.tables ?? []).flatMap((table) => table.columns.id.map((id, i) => [table.name + '#' + id, Object.fromEntries(Object.entries(table.columns).map(([name, values]) => [name, values[i]]))])))
  const same = (a, b) => JSON.stringify(a) === JSON.stringify(b)
  const quat = ([yaw, pitch, roll]) => {
    const [sy, cy, sx, cx, sz, cz] = [yaw, pitch, roll].flatMap((v) => [Math.sin(v * Math.PI / 360), Math.cos(v * Math.PI / 360)])
    return [cy * sx * cz + sy * cx * sz, sy * cx * cz - cy * sx * sz, cy * cx * sz - sy * sx * cz, cy * cx * cz + sy * sx * sz]
  }
  const orientation = (rot, q) => {
    if (!Array.isArray(rot) || !q) return false
    const a = quat(rot), b = [q.x, q.y, q.z, q.w], length = Math.hypot(...b)
    return length > 0 && Math.abs(Math.abs(a.reduce((sum, n, i) => sum + n * b[i] / length, 0)) - 1) < 1e-12
  }
  edit({ op: 'seed', seed: 7 })
  const canon = readFileSync(level, 'utf8')
  const cpp = snapshot(), expected = rows(cpp)
  check('metadata: fixture loads scalar, vector, fixed and unsupported scale inputs', cpp?.tables?.reduce((n, t) => n + t.count, 0) === 12, JSON.stringify(cpp))
  const webDir = join(dir, 'web')
  const web = run('build', '--target', 'browser', '--play', 'metadata.mol', '-o', webDir, '--json')
  check('metadata: generated TS builds for the same resolved-input fixture', web.status === 0, web.stdout + web.stderr)
  let ts, runtime
  if (web.status === 0) {
    ts = await import(pathToFileURL(join(webDir, 'game.js')).href)
    runtime = await import(pathToFileURL(join(webDir, 'molten.js')).href)
    const snap = JSON.parse(runtime.game_snapshot(runtime.new_game(ts.game, 0)))
    check('metadata: native and TS snapshot values and digests agree', cpp?.digest === snap.digest && same(cpp?.tables, snap.tables), JSON.stringify(snap))
  }
  const playDir = join(dir, 'play')
  const build = run('build', '--target', 'cpp', '--play', 'metadata.mol', '-o', playDir, '--json')
  check('metadata: native play code builds', build.status === 0, build.stdout + build.stderr)
  if (build.status !== 0) return
  copyFileSync(join(here, 'tunables/link_host.cpp'), join(playDir, 'link_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + resolve(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { cwd: playDir, env, encoding: 'utf8' })
  check('metadata: actual native objects reader compiles', host.status === 0, host.stderr.slice(0, 3000))
  if (host.status !== 0) return
  const drive = (lines) => spawnSync(join(playDir, 'host'), [], { cwd: playDir, env, encoding: 'utf8', input: lines.join('\n') + '\n' }).stdout.trim().split('\n')
  const objects = (lines) => lines.filter((line) => line.startsWith('objects ')).map((line) => JSON.parse(line.slice(8)).objects)
  const first = drive(['d', 'objects', 'd']), all = objects(first)[0] ?? []
  writeFileSync(join(dir, 'native-objects.json'), JSON.stringify(all, null, 2) + '\n')
  check('metadata: reading objects preserves the native game digest', first.filter((line) => line.startsWith('tick ')).length === 2 && first.filter((line) => line.startsWith('tick '))[0] === first.filter((line) => line.startsWith('tick '))[1])
  const shape = (object) => object.kind === 'VectorVessel' ? 'vector' : object.kind === 'BareVessel' ? 'unsupported' : 'scalar'
  for (const object of all) {
    const row = expected[object.id], transform = object.transform, world = transform?.world
    const scale = shape(object) === 'unsupported' ? null : shape(object) === 'vector' ? row?.scale : Array(3).fill(object.kind === 'FixedVessel' ? row?.scale / 256 : row?.scale)
    check(`metadata: ${object.id} reports its declared scale shape and actual resolved scale`, transform?.scaleInput === shape(object) && same(world?.scale, scale), JSON.stringify(transform))
    check(`metadata: ${object.id} reports the actual full position and original resolved quaternion`, same(world?.at, row?.at) && same(world?.turn, row?.turn ?? null), JSON.stringify(transform))
    if (row?.turn && Object.values(row.turn).some((v) => v !== 0)) check(`metadata: ${object.id} Euler display preserves the normalized YXZ orientation`, orientation(world?.rot, row.turn), JSON.stringify(world))
    else check(`metadata: ${object.id} has no invented Euler orientation`, world?.rot === null, JSON.stringify(world))
  }
  check('metadata: every placed, generated, locked and spawned row has resolved transform metadata', all.length === 12 && all.every((o) => o.transform?.world), JSON.stringify(all.map((o) => o.id)))
  const byId = Object.fromEntries(all.map((o) => [o.id, o]))
  check('metadata: fallback quaternion remains exact and its Euler display is not quantized', same(byId['Vessel#1']?.transform?.world?.turn, { x: 0.1, y: -0.2, z: 0.3, w: 0.9 }) && byId['Vessel#1']?.transform?.world?.rot?.some((v) => Math.abs(v * 1000 - Math.round(v * 1000)) > 1e-5))
  check('metadata: top-level overrides retain their descriptors and beat fallback inputs', same(byId['Vessel#2']?.transform?.rot?.value, [42.125, -17.25, 8.75]) && byId['Vessel#2']?.transform?.scale?.value === 1.5 && same(byId['Vessel#2']?.transform?.world?.scale, [1.5, 1.5, 1.5]) && orientation(byId['Vessel#2']?.transform?.world?.rot, Object.fromEntries(['x', 'y', 'z', 'w'].map((key, i) => [key, quat([42.125, -17.25, 8.75])[i]]))))
  check('metadata: vector fallback and nonuniform vector override keep every axis', same(byId['VectorVessel#1']?.transform?.world?.scale, [2, 3, 4]) && same(byId['VectorVessel#2']?.transform?.world?.scale, [0.5, 1.25, 2.5]))
  check('metadata: generated, locked and spawned rows retain genuine origins', byId['Vessel#10']?.values?.turn?.origin === 'generator' && byId['Vessel#11']?.values?.turn?.origin === 'locked' && byId['Vessel#3']?.values?.turn?.origin === 'level' && byId['Vessel#4']?.values?.turn?.origin === 'locked')
  check('metadata: generated rows do not invent editable top-level transform paths', byId['Vessel#10']?.transform?.rot?.set === null && byId['Vessel#11']?.transform?.scale?.set === null)
  check('metadata: the pitch pole uses canonical roll zero', Math.abs(byId['Vessel#6']?.transform?.world?.rot?.[1] - 90) < 1e-10 && byId['Vessel#6']?.transform?.world?.rot?.[2] === 0)
  const changes = []
  for (const [field, value] of [['rot', [70.123, -9.5, 15.75]], ['scale', 1.75]]) {
    const edited = edit({ op: 'set-field', kind: 'Vessel', key: 1, field, value })
    const content = readFileSync(level, 'utf8'), path = join(dir, `${field}.level.json`)
    writeFileSync(path, content)
    const snap = snapshot(), resolved = rows(snap)['Vessel#1']
    if (ts) {
      const why = ts.level_set(content), tsSnap = JSON.parse(runtime.game_snapshot(runtime.new_game(ts.game, 0)))
      check(`metadata: ${field} edit resolves to the same native/TS inputs`, why === '' && snap?.digest === tsSnap.digest && same(snap?.tables, tsSnap.tables))
    }
    const inverse = edited?.ok ? edit(edited.inverse) : null
    check(`metadata: ${field} edit and inverse preserve the original saved inputs`, edited?.ok && inverse?.ok && readFileSync(level, 'utf8') === canon, JSON.stringify(edited))
    changes.push({ field, path, resolved })
  }
  const lines = ['objects', ...changes.flatMap((c) => [`level ${c.path}`, 'g 0', 'objects']), `level ${level}`, 'g 0', 'objects']
  const live = objects(drive(lines))
  for (let i = 0; i < changes.length; i++) {
    const change = changes[i], current = live[i + 1]?.find((o) => o.id === 'Vessel#1')
    check(`metadata: native ${change.field} reload reports the genuine newly resolved transform`, same(current?.transform?.world?.turn, change.resolved.turn) && same(current?.transform?.world?.scale, Array(3).fill(change.resolved.scale)) && orientation(current?.transform?.world?.rot, change.resolved.turn), JSON.stringify(current?.transform))
  }
  const restored = live.at(-1)?.find((o) => o.id === 'Vessel#1')
  check('metadata: native inverse reload restores exact quaternion, actual fallback scale and shape', same(restored?.transform, byId['Vessel#1']?.transform))
  check('metadata: reporting never rewrites the level file', readFileSync(level, 'utf8') === canon)
}
