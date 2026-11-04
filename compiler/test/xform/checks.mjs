// Level transforms (EU1): a placed thing's rot, scale and parent. run.mjs calls this with its check(); each part says what it
// proves. yard.mol's level turns, scales and parents towers, flags, posts, lamps and shapes, each kind taking its transform
// its own way (reals, fixed point, whole numbers, vec3s). The desktop app's own pixels are desktop.mjs's, on a Mac with a GPU.
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

export default async function xform({ bin, scratch, check, compiler, here }) {
  const dir = join(scratch, 'xform')
  rmSync(dir, { recursive: true, force: true })
  mkdirSync(dir, { recursive: true })
  for (const f of ['yard.mol', 'yard.level.json']) copyFileSync(join(here, 'xform', f), join(dir, f))
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const desk = resolve(compiler, '../native/platform/desktop/src')
  const level = join(dir, 'yard.level.json')
  const canon = readFileSync(level, 'utf8')
  const text = () => readFileSync(level, 'utf8')
  const edit = (...op) => json(run('level', 'edit', 'yard.level.json', ...op.map((o) => typeof o === 'string' ? o : JSON.stringify(o)), '--entry', 'yard.mol', '--json'))
  const codes = (r) => (r?.diagnostics ?? []).map((d) => d.code)
  const messages = (r) => (r?.diagnostics ?? []).map((d) => d.message).join(' | ')

  // --- The check: the level is good, and what Post can't take is said as notices, never dropped. ---
  const checked = json(run('level', 'check', 'yard.level.json', '--entry', 'yard.mol', '--json'))
  const notices = (checked?.diagnostics ?? []).filter((d) => d.code === 'MOL1404')
  check('xform: the yard level checks, with a notice for each thing Post 1 can\'t take as given', checked?.ok === true && notices.length === 4 && notices.every((d) => d.severity === 'notice') &&
    /Post 1 doesn't take its scale 1\.25: Post has no `in scale`/.test(messages(checked)) && /Post 1's x is a whole number, so it takes 8\.6922 as 9/.test(messages(checked)) && /Post 1's yaw is a whole number, so it takes 60\.2 as 60/.test(messages(checked)), JSON.stringify(checked))
  check('xform: molten check says them too, and passes', run('check', 'yard.mol').status === 0 && (run('check', 'yard.mol').stdout.match(/MOL1404/g) ?? []).length === 4)

  // --- Edits: each op answers its inverse, and the inverse puts the level back byte for byte. ---
  const roundTrip = (name, ...op) => {
    const before = text()
    const done = edit(...op)
    const after = text()
    const undone = done?.ok === true ? edit(done.inverse) : null
    const back = text()
    writeFileSync(level, before)
    check(`xform: ${name}, and its inverse puts the level back`, done?.ok === true && after !== before && undone?.ok === true && back === before, JSON.stringify([done, undone?.diagnostics]).slice(0, 900))
    return { done, after }
  }
  const rot = roundTrip('set-field rot on a tower', { op: 'set-field', kind: 'Tower', key: 2, field: 'rot', value: [15, 0, 0] })
  check('xform: a rot of [y, 0, 0] is written y', /\{"kind": "Tower", "key": 2, "at": \[20\.5, 12\], "rot": 15\}/.test(rot.after) && JSON.stringify(rot.done?.inverse) === '{"op":"set-field","kind":"Tower","key":2,"field":"rot","value":-120}', JSON.stringify(rot.done?.inverse))
  roundTrip('the short form `rot ID Y,P,R`', 'rot', 'Tower:2', '10,20,30')
  roundTrip('rot none, with the fields it gave set in the same batch', { op: 'batch', ops: [{ op: 'set-field', kind: 'Tower', key: 2, field: 'rot', value: null }, { op: 'set-field', kind: 'Tower', key: 2, field: 'yaw', value: 0 }, { op: 'set-field', kind: 'Tower', key: 2, field: 'fields.scale', value: 1 }] })
  const own = roundTrip('fields.scale, the kind\'s own field named scale', { op: 'set-field', kind: 'Tower', key: 3, field: 'fields.scale', value: 2 })
  check('xform: which sets the field, not the transform', own.after.includes('{"kind": "Tower", "key": 3, "at": [4, 18], "fields": {"scale": 2, "yaw": 5}}'), own.after.split('\n').find((l) => l.includes('"key": 3')))
  const scale = roundTrip('the short form `scale ID X,UP,Y`', 'scale', 'thing:Tower:2', '2,2,2')
  check('xform: a scale of [s, s, s] is written s', /"key": 2, "at": \[20\.5, 12\], "rot": -120, "scale": 2\}/.test(scale.after), scale.after)
  roundTrip('scale none', 'scale', 'Tower:1', 'none')
  const kept = roundTrip('a reparent, keeping the world spot', { op: 'set-field', kind: 'Flag', key: 2, field: 'parent', value: { kind: 'Tower', key: 1 } })
  check('xform: which rewrites its at, rot and scale to the same world, and its inverse is a put', /\{"kind": "Flag", "key": 2, "at": \[[-\d.]+, [-\d.]+\], "rot": 30, "scale": \[1, 2, 0\.5\], "parent": \{"kind": "Tower", "key": 1\}\}/.test(kept.after) && kept.done?.inverse?.op === 'put' && kept.done.inverse.thing?.parent?.key === 1 && kept.done.inverse.thing.parent.kind === 'Flag', JSON.stringify([kept.after.split('\n').find((l) => l.includes('"Flag", "key": 2')), kept.done?.inverse]))
  const local = roundTrip('a reparent, keeping the local at', 'parent', 'Flag:2', 'Tower:2', 'local')
  check('xform: which keeps at [0, 1], and its inverse sets the parent back, local', /\{"kind": "Flag", "key": 2, "at": \[0, 1\], "parent": \{"kind": "Tower", "key": 2\}\}/.test(local.after) && local.done?.inverse?.op === 'set-field' && local.done.inverse.keep === 'local', JSON.stringify(local.done?.inverse))
  const unparent = roundTrip('parent none, keeping the world spot', 'parent', 'Lamp:1', 'none')
  check('xform: which puts its world spot, rot and scale in the level', unparent.after.includes('{"kind": "Lamp", "key": 1, "at": [18.634, 10.7679], "rot": [-110, 20, 30], "scale": 0.75}'), unparent.after.split('\n').find((l) => l.includes('"Lamp"')))
  const placed = roundTrip('a place with rot, scale and parent', { op: 'place', kind: 'Flag', key: 3, at: [0, 2], rot: [45, 0, 0], scale: [1.5, 1.5, 1.5], parent: { kind: 'Lamp', key: 1 } })
  check('xform: which is written in the one canonical form', placed.after.includes('{"kind": "Flag", "key": 3, "at": [0, 2], "rot": 45, "scale": 1.5, "parent": {"kind": "Lamp", "key": 1}}') && JSON.stringify(placed.done?.inverse) === '{"op":"delete","kind":"Flag","key":3}', JSON.stringify(placed.done?.inverse))

  // --- Refusals: a missing parent, a loop, a deleted parent, values out of range; nothing is written. ---
  const refused = (name, code, pattern, ...op) => {
    const r = edit(...op)
    check(`xform: ${name} is refused with ${code}, and writes nothing`, r?.ok === false && codes(r).includes(code) && pattern.test(messages(r)) && text() === canon, JSON.stringify(r?.diagnostics ?? r).slice(0, 600))
  }
  refused('a parent that isn\'t placed', 'MOL1402', /Tower 9/, 'parent', 'Post:1', 'Tower:9', 'local')
  refused('and kept in the world, a parent with no spot to keep it from', 'MOL0805', /Tower 9 isn't placed/, 'parent', 'Post:1', 'Tower:9')
  refused('rot none alone, where the kind\'s fields then go unset', 'MOL0803', /Tower 2 is missing `yaw`: every in field is set when it's placed \(with no rot, scale or parent its fields give it: set it in fields in the same batch\)/, 'rot', 'thing:Tower:2', 'none')
  refused('a rot on a thing whose fields give its yaw', 'MOL0803', /Tower 3: yaw is given by its transform/, 'rot', 'Tower:3', '15')
  refused('a parent none kept in the world that a whole-number at can\'t hold', 'MOL0803', /Post 1: at 8\.6922 doesn't fit x: it's a whole number/, 'parent', 'Post:1', 'none')
  refused('a thing its own parent', 'MOL1403', /Post 1/, 'parent', 'Post:1', 'Post:1', 'local')
  refused('a loop of parents', 'MOL1403', /loop/, 'parent', 'Tower:1', 'Flag:2', 'local')
  refused('deleting a parent with children', 'MOL1402', /Flag 1|Post 1/, { op: 'delete', kind: 'Tower', key: 1 })
  refused('a rot past 360', 'MOL1401', /rot/, 'rot', 'Tower:1', '400')
  refused('a rot finer than a thousandth', 'MOL1401', /rot/, { op: 'set-field', kind: 'Tower', key: 1, field: 'rot', value: 12.3456 })
  refused('a scale of 0', 'MOL1401', /scale/, 'scale', 'Tower:1', '0')
  refused('a parented thing with a spawn rule', 'MOL1401', /spawn/, { op: 'set-field', kind: 'Post', key: 1, field: 'spawn', value: { anchor: { kind: 'Tower', key: 3 }, radius: 2 } })
  refused('a child whose world spot leaves the level', 'MOL0801', /Post 1/, { op: 'move', kind: 'Post', key: 1, at: [100, 0] })

  // --- A level set-field (a key, or a generator's id) and the object editor's table set-field (a kind, no key) can't be
  // mixed up, through `molten edit` or `molten level edit`. ---
  const srcEdit = (op) => json(run('edit', 'yard.mol', JSON.stringify(op), '--json'))
  const source = () => readFileSync(join(dir, 'yard.mol'), 'utf8')
  const yardSource = source()
  const viaEdit = srcEdit({ op: 'set-field', kind: 'Tower', key: 2, field: 'rot', value: 15 })
  const viaEditBack = viaEdit?.ok ? srcEdit(viaEdit.inverse) : null
  check('xform: molten edit sends a set-field with a key to the level, rot and all, and its inverse puts it back', viaEdit?.ok === true && viaEditBack?.ok === true && text() === canon && source() === yardSource, JSON.stringify([viaEdit, viaEditBack?.diagnostics]).slice(0, 600))
  const noKey = srcEdit({ op: 'set-field', kind: 'Tower', field: 'rot', value: 45 })
  check('xform: molten edit refuses a set-field of rot with no key: a table op has no rot, and the level\'s needs its key', noKey?.ok === false && /Tower has no field rot: a placed thing's rot is a level set-field, with its "key"/.test(messages(noKey)) && text() === canon && source() === yardSource, JSON.stringify(noKey).slice(0, 600))
  const keepNoKey = srcEdit({ op: 'set-field', kind: 'Flag', field: 'parent', value: { kind: 'Tower', key: 2 }, keep: 'world' })
  check('xform: and one with keep and no key', keepNoKey?.ok === false && /"keep" is a level set-field's/.test(messages(keepNoKey)) && text() === canon && source() === yardSource, JSON.stringify(keepNoKey).slice(0, 600))
  const tableInLevel = edit({ op: 'set-field', kind: 'Tower', field: 'yaw', value: 3 })
  check('xform: molten level edit refuses a set-field with only a kind, and says it\'s a table op for molten edit', tableInLevel?.ok === false && /one with only a "kind" sets the kind's field in the source, the object editor's table op: send it with `molten edit`/.test(messages(tableInLevel)) && text() === canon, JSON.stringify(tableInLevel).slice(0, 600))
  const howInLevel = edit({ op: 'set-field', kind: 'Tower', key: 3, field: 'fields.yaw', value: 3, how: 'add' })
  check('xform: and one with a key and a table op\'s "how"', howInLevel?.ok === false && /"how" is the table op's/.test(messages(howInLevel)) && text() === canon, JSON.stringify(howInLevel).slice(0, 600))
  // A table rename of a kind renames it in the level, its things and every parent naming it, and back again.
  const renamed = srcEdit({ op: 'rename', kind: 'Tower', name: 'Keep' })
  const renamedLevel = text(), renamedSource = source()
  const renamedBack = renamed?.ok ? srcEdit(renamed.inverse) : null
  check('xform: a table rename renames the kind\'s things and every parent naming it in the level', renamed?.ok === true && !renamedLevel.includes('"Tower"') && renamedLevel.includes('"parent": {"kind": "Keep", "key": 1}') && renamedLevel.includes('{"kind": "Keep", "key": 1, "at": [8, 8], "rot": 37.5, "scale": 1.25}') && /kind Keep \{/.test(renamedSource), JSON.stringify(renamed).slice(0, 600) + renamedLevel)
  check('xform: and its inverse puts the level and the source back byte for byte', renamedBack?.ok === true && text() === canon && source() === yardSource, JSON.stringify(renamedBack).slice(0, 600))
  writeFileSync(level, canon)
  writeFileSync(join(dir, 'yard.mol'), yardSource)

  // --- The game: C++ and TS spawn each thing at the same world transform, to the bit. ---
  const replay = (ticks, engine = []) => {
    const file = join(dir, `run-${ticks}.replay.json`)
    writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry: 'yard.mol', seed: 1, frames: ticks, inputs: [] }))
    return json(run('replay', file, ...engine, '--json'))?.digest ?? null
  }
  const digests = [1, 30].map((n) => [replay(n), replay(n, ['--engine', 'ts'])])
  check('xform: the yard plays to one digest in C++ and TS', digests.every(([c, t]) => c !== null && c === t), JSON.stringify(digests))
  const snap = json(run('snapshot', 'yard.mol', '--json'))
  const col = (name) => snap?.tables?.find((t) => t.name === name)?.columns ?? {}
  check('xform: each kind takes its world transform: reals as they are, a whole number rounded, a vec3 whole', JSON.stringify(col('Tower').yaw) === '[37.5,-120,5]' && JSON.stringify(col('Tower').scale) === '[1.25,1,1]' &&
    JSON.stringify([col('Post').x, col('Post').y, col('Post').yaw]) === '[[9],[13],[60]]' && JSON.stringify(col('Lamp').x) === '[18.634]' && JSON.stringify(col('Lamp').rot) === '[[-110,20,30]]' && JSON.stringify(col('Lamp').scale) === '[[0.75,0.75,0.75]]', JSON.stringify(snap?.tables))
  check('xform: and fixed point its nearest step: Flag 1 at [9.2973, 9.3894], yaw 67.5, scale [1.25, 2.5, 0.625] in q8', JSON.stringify(col('Flag').x) === '[2380,2232]' && JSON.stringify(col('Flag').y) === '[2404,2465]' && JSON.stringify(col('Flag').yaw) === '[17280,17280]' && JSON.stringify([col('Flag').scale_x[0], col('Flag').scale_y[0], col('Flag').scale_z[0]]) === '[320,640,160]', JSON.stringify(col('Flag')))

  // A level with no transforms: its builds carry none of it, shipping C++ and TS.
  writeFileSync(join(dir, 'plain.mol'), readFileSync(join(dir, 'yard.mol'), 'utf8').replace('yard.level.json', 'plain.level.json'))
  writeFileSync(join(dir, 'plain.level.json'), JSON.stringify({ schema: 'molten-level@1', size: [32, 24], things: [{ kind: 'Tower', key: 1, at: [8, 8], fields: { yaw: 0, scale: 1 } }] }, null, 2) + '\n')
  const shipCpp = run('build', '--target', 'cpp', 'plain.mol', '-o', join(dir, 'ship-cpp'), '--json'), shipTs = run('build', '--target', 'ts', 'plain.mol', '-o', join(dir, 'ship-ts'), '--json')
  const read = (f) => { try { return readFileSync(f, 'utf8') } catch { return '' } }
  check('xform: a shipping build of a level with none has no transform code, C++ or TS', shipCpp.status === 0 && shipTs.status === 0 && !/mol_xform|level_take|LevelTurn/.test(read(join(dir, 'ship-cpp/molten_world.hpp')) + read(join(dir, 'ship-cpp/molten_game.hpp'))) && !/xf_|level_take\$/.test(read(join(dir, 'ship-ts/game.ts'))), (shipCpp.stderr + shipTs.stderr).slice(0, 400))

  // --- The play build: `objects` says each thing's rot, scale and parent, where each is set, and its world transform. ---
  const play = run('build', '--target', 'cpp', '--play', 'yard.mol', '-o', join(dir, 'play'), '--json')
  copyFileSync(join(here, 'tunables/link_host.cpp'), join(dir, 'play/link_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(dir, 'play') })
  check('xform: the play build and the stand-in host build', play.status === 0 && host.status === 0, (play.stderr + host.stderr).slice(0, 1200))
  const turned = join(dir, 'turned.level.json')
  writeFileSync(turned, canon.replace('"rot": 37.5', '"rot": 90'))
  const said = spawnSync(join(dir, 'play/host'), [], { encoding: 'utf8', cwd: join(dir, 'play'), input: ['objects', `level ${turned}`, 'g 0', 'objects'].join('\n') + '\n', env }).stdout.trim().split('\n')
  const objects = (i) => { try { return Object.fromEntries(JSON.parse(said.filter((l) => l.startsWith('objects '))[i].slice(8)).objects.map((o) => [o.id, o])) } catch { return {} } }
  const first = objects(0), live = objects(1)
  const flag = first['Flag#1'], mast = first['shape#mast'], base = first['shape#base']
  check('xform: a thing\'s transform: rot, scale and parent with their set paths, and its world', JSON.stringify(flag?.transform) === '{"rot":{"value":30,"set":"rot"},"scale":{"value":[1,2,0.5],"set":"scale"},"parent":{"value":"Tower#1","set":"parent"},"world":{"at":[9.2973,9.3894],"rot":[67.5,0,0],"scale":[1.25,2.5,0.625]}}', JSON.stringify(flag?.transform))
  check('xform: and each field its transform gives says where it\'s set: rot, scale[i] or parent', flag?.values?.yaw?.set === 'rot' && flag?.values?.scale_y?.set === 'scale[1]' && flag?.values?.x?.set === 'at[0]' && first['Flag#2']?.values?.yaw?.set === 'parent' && first['Tower#3']?.values?.yaw?.set === 'fields.yaw', JSON.stringify([flag?.values, first['Flag#2']?.values]))
  check('xform: a shape\'s pos, rot and scale are its world\'s, its at the level\'s own', JSON.stringify(base?.rot) === '[45,0,0]' && JSON.stringify(base?.scale) === '[2,1,1]' && JSON.stringify(mast?.pos) === '[15.6464,0,6.3536]' && JSON.stringify(mast?.values?.at?.value) === '[0,0.5]' && mast?.values?.parent?.set === 'parent', JSON.stringify([base, mast]))
  check('xform: a rot sent live with `level FILE` turns the tower, and its children with it', said.includes('Took the level: it plays from tick 0 at the next g') && JSON.stringify(live['Flag#1']?.transform?.world?.at) === '[7.6875,9.875]' && live['Tower#1']?.values?.yaw?.value === 90 && JSON.stringify(live['Post#1']?.transform?.world?.at) === '[4.25,11.75]', JSON.stringify([live['Flag#1']?.transform, live['Post#1']?.transform]))

  // --- The page: the TS game's world transforms are C++'s, bit for bit, and shape_view.js draws a shape turned. ---
  const web = run('build', '--target', 'browser', '--play', 'yard.mol', '-o', join(dir, 'web'), '--json')
  try {
    const built = await import(pathToFileURL(join(dir, 'web/game.js')).href)
    const { new_game } = await import(pathToFileURL(join(dir, 'web/molten.js')).href)
    const { ShapeView } = await import(pathToFileURL(join(dir, 'web/shape_view.js')).href)
    const view = new ShapeView()
    built.host.draw_shape = (key, at, node, turn) => view.add(key, at, node, turn)
    const g = new_game(built.game, 1)
    const worlds = built.level_worlds()
    const same = Object.values(first).filter((o) => o.transform?.world).every((o) => {
      const w = worlds.get(o.kind + ' ' + o.id.split('#')[1]), c = o.transform.world
      const n = (u, unit) => Number(u) / unit
      return w !== undefined && n(w.x, 1e4) === c.at[0] && n(w.y, 1e4) === c.at[1] && n(w.yaw, 1e3) === c.rot[0] && n(w.pitch, 1e3) === c.rot[1] && n(w.roll, 1e3) === c.rot[2] && n(w.sx, 1e4) === c.scale[0] && n(w.sy, 1e4) === c.scale[1] && n(w.sz, 1e4) === c.scale[2]
    })
    check('xform: the TS game\'s world transform of every thing is the C++ one\'s', web.status === 0 && worlds.size === 9 && same, JSON.stringify([...worlds.entries()].map(([k, w]) => [k, String(w.x), String(w.y), String(w.yaw)])))
    const W = 320, H = 240
    const cam = { eye: [16, 9, 12], target: [16, 0, 6], fov: 60 }
    const spot = (p) => {
      const f = [cam.target[0] - cam.eye[0], cam.target[1] - cam.eye[1], cam.target[2] - cam.eye[2]], fl = Math.hypot(...f), fw = f.map((v) => v / fl)
      const rl = Math.hypot(fw[2], fw[0]), r = [-fw[2] / rl, 0, fw[0] / rl], u = [r[1] * fw[2] - r[2] * fw[1], r[2] * fw[0] - r[0] * fw[2], r[0] * fw[1] - r[1] * fw[0]]
      const d = [p[0] - cam.eye[0], p[1] - cam.eye[1], p[2] - cam.eye[2]], z = d[0] * fw[0] + d[1] * fw[1] + d[2] * fw[2], t = Math.tan(cam.fov * Math.PI / 360)
      return [Math.floor(W / 2 + (d[0] * r[0] + d[2] * r[2]) / (z * t * W / H) * (W / 2)), Math.floor(H / 2 - (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / (z * t) * (H / 2))]
    }
    view.begin()
    built.game.draw(g.w)
    const rgba = new Uint8ClampedArray(W * H * 4)
    const painted = view.draw(rgba, W, H, cam)
    const at = ([x, y]) => rgba[(y * W + x) * 4 + 3] === 255
    // The base box, 2 wide scaled to 4 and turned 45: its end along the turn is drawn, and where its unturned end would be isn't.
    const end = spot([16 + 1.7 * Math.SQRT1_2, 0, 6 + 1.7 * Math.SQRT1_2]), unturned = spot([17.8, 0, 6])
    check('xform: shape_view.js draws the base turned 45 and stretched 2 along x, its end where the turn puts it', painted > 200 && view.frame.length === 2 && at(end) && !at(unturned), JSON.stringify({ painted, end, unturned, turn: view.frame[0]?.turn }))
  } catch (e) {
    check('xform: the page\'s game and shape_view.js run in node', false, e.stack)
  }
}
