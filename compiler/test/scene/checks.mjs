// The scene (EU): recording off by default, `molten assets`, the scene seed, lock and burn. run.mjs calls this with its
// check(); each part says what it proves.
import { spawnSync } from 'node:child_process'
import { copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'

export default async function scene({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'scene')
  mkdirSync(root, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const desk = resolve(compiler, '../native/platform/desktop/src')
  const standIn = (at) => {
    copyFileSync(join(here, 'tunables/link_host.cpp'), join(at, 'link_host.cpp'))
    return spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: at })
  }
  const drive = (at, lines, flags = [], denv = env) => spawnSync(join(at, 'host'), flags, { encoding: 'utf8', cwd: at, input: lines.join('\n') + '\n', env: denv }).stdout.trim().split('\n')
  const digests = (said) => said.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ').slice(1).join(' '))
  const replayDigest = (folder, entry, ticks, seed = 1) => {
    const file = join(folder, `run-${ticks}-${seed}.replay.json`)
    writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry, seed, frames: ticks, inputs: [] }))
    return json(run('replay', file, '--json'))?.digest ?? null
  }

  // --- Recording off by default: a play build keeps no tape, no held states and no moments unless asked. ---
  {
    const dir = join(root, 'record')
    mkdirSync(dir, { recursive: true })
    copyFileSync(join(here, 'states/game.mol'), join(dir, 'game.mol'))
    const cpp = run('build', '--target', 'cpp', '--play', join(dir, 'game.mol'), '-o', join(dir, 'off'), '--json')
    check('record: a play build with no molten.json has no molten_record.hpp', cpp.status === 0 && !existsSync(join(dir, 'off/molten_record.hpp')) && !readFileSync(join(dir, 'off/game.cpp'), 'utf8').includes('molten_record'), cpp.stdout + cpp.stderr)
    const built = standIn(join(dir, 'off'))
    check('record: the stand-in host compiles', built.status === 0, built.stderr.slice(0, 600))
    const off = drive(join(dir, 'off'), ['n 600', 'h', 'g 300', 'd', 'w', 'g 0', 'd'])
    check('record: off, nothing is held', off[0] === 'held 0 every 300 bytes 0 at ', off.join('\n'))
    check('record: off, g back is refused with a line, and it stays where it is', off[1] === 'Couldn\'t go to tick 300: recording is off, so there\'s no tape to play to it, and it\'s at tick 600: `record on` keeps one from here' && digests(off)[0]?.startsWith('600 '), off.join('\n'))
    check('record: off, a tape can\'t be saved', off.includes('Couldn\'t save the tape: recording is off, so there\'s no tape: `record on` keeps one'), off.join('\n'))
    check('record: off, g 0 is a fresh start', digests(off)[1] === `0 ${digests(drive(join(dir, 'off'), ['d']))[0]?.split(' ')[1]}`, off.join('\n'))
    // On live: from tick 0 the whole play; mid-play, a tape from there, and nothing before it.
    const live = drive(join(dir, 'off'), ['record on', 'n 900', 'h', 'g 450', 'd', 'record off', 'record off', 'n 100', 'record on', 'n 200', 'g 1000', 'd', 'g 1100', 'd', 'g 600', 'd', 'g 500', 'record on'])
    const ref = replayDigest(dir, 'game.mol', 450), ref1000 = replayDigest(dir, 'game.mol', 1000), ref1100 = replayDigest(dir, 'game.mol', 1100), ref600 = replayDigest(dir, 'game.mol', 600)
    check('record: `record on` at tick 0 keeps the whole play', live[0] === 'Recording on: the tape starts at tick 0' && live[1].startsWith('held 4 every 300 bytes ') && digests(live)[0] === `450 ${ref}`, JSON.stringify([live, ref]))
    check('record: `record off` lets it go, once', live[3] === 'Recording off: the tape of 900 ticks is let go, and nothing is kept until record on' && live[4] === 'Recording off already: nothing is kept', live.join('\n'))
    check('record: on mid-play, the tape starts there and g goes back to it', live[5] === 'Recording on: the tape starts at tick 550' && digests(live)[1] === `1000 ${ref1000}` && digests(live)[2] === `1100 ${ref1100}` && digests(live)[3] === `600 ${ref600}`, JSON.stringify([live, ref1000, ref1100, ref600]))
    check('record: and not before it', live.includes('Couldn\'t go to tick 500: the tape starts at tick 550, where recording came on: nothing before it was kept') && live.at(-1) === 'Recording on already: the tape holds ticks 550 to 1100', live.join('\n'))
    // molten.json's "record", set the way the editor sets it.
    writeFileSync(join(dir, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'motes', title: 'Motes', entry: 'game.mol' }, null, 2) + '\n')
    const before = readFileSync(join(dir, 'molten.json'), 'utf8')
    const set = json(run('project', 'set', dir, 'record', 'true', '--json'))
    check('record: molten project set record true', set?.ok === true && set.changed === true && set.field === 'record' && set.old === null && set.new === true && JSON.parse(readFileSync(join(dir, 'molten.json'), 'utf8')).record === true, JSON.stringify(set))
    const bad = json(run('project', 'set', dir, 'record', 'yes', '--json'))
    check('record: record takes true or false', bad?.ok === false && bad.diagnostics?.[0]?.code === 'MOL0730', JSON.stringify(bad))
    const on = run('build', '--target', 'cpp', '--play', join(dir, 'game.mol'), '-o', join(dir, 'on'), '--json')
    check('record: with "record": true the play build says so in molten_record.hpp', on.status === 0 && readFileSync(join(dir, 'on/molten_record.hpp'), 'utf8').includes('keel_record() { return 1; }') && readFileSync(join(dir, 'on/game.cpp'), 'utf8').includes('#include "molten_record.hpp"'), on.stdout + on.stderr)
    standIn(join(dir, 'on'))
    const kept = drive(join(dir, 'on'), ['n 600', 'h', 'g 300', 'd'])
    check('record: and keeps a tape from the start', kept[0].startsWith('held 3 every 300 bytes ') && digests(kept)[0] === `300 ${replayDigest(dir, 'game.mol', 300)}`, kept.join('\n'))
    const shipping = run('build', '--target', 'cpp', join(dir, 'game.mol'), '-o', join(dir, 'ship'), '--json')
    check('record: a shipping build has no molten_record.hpp', shipping.status === 0 && !existsSync(join(dir, 'ship/molten_record.hpp')))
    const unset = json(run('project', 'unset', dir, 'record', '--json'))
    check('record: unset gives back the bytes', unset?.ok === true && readFileSync(join(dir, 'molten.json'), 'utf8') === before, JSON.stringify(unset))

    // S and L with recording off: the state holds the game itself, and plays on from it as play from tick 0 does.
    const file = join(dir, 'off-1234.state')
    const saved = drive(join(dir, 'off'), ['n 1234', 'd', `S ${file}`, 'n 500', 'd'])
    const loaded = drive(join(dir, 'off'), [`L ${file}`, 'd', 'n 500', 'd', 'n 1300', 'd'])
    const state = (() => { try { return JSON.parse(readFileSync(file, 'utf8')) } catch { return null } })()
    check('record: S with recording off writes the held game and no tape', saved.includes(`Saved the state at tick 1234 to ${file}`) && state?.tape === null && /^[0-9a-f]+$/.test(state?.held ?? '') && state.digest === digests(saved)[0].split(' ')[1], JSON.stringify(state)?.slice(0, 300))
    check('record: L puts it back with its digest', loaded[0] === `Loaded the state ${file} at tick 1234, paused: a starting point, not a proof` && digests(loaded)[0] === digests(saved)[0], loaded.join('\n'))
    check('record: and from there plays as from tick 0 did, sends in flight and all', digests(loaded)[1] === digests(saved)[1] && digests(loaded)[1] === `1734 ${replayDigest(dir, 'game.mol', 1734)}` && digests(loaded)[2] === `3034 ${replayDigest(dir, 'game.mol', 3034)}`, JSON.stringify([loaded, saved]))
    const withTape = drive(join(dir, 'off'), [`L ${file}`, 'record on', 'n 66', 'g 1250', 'd', 'g 1234', 'd'], ['--record'])
    check('record: a state with no tape, loaded with recording on, starts the tape at its tick', withTape[0].startsWith('Loaded the state') && withTape[1] === 'Recording on already: the tape holds ticks 1234 to 1234' && digests(withTape)[0] === `1250 ${replayDigest(dir, 'game.mol', 1250)}` && digests(withTape)[1] === digests(saved)[0], withTape.join('\n'))
    const taped = join(dir, 'taped-900.state')
    drive(join(dir, 'off'), ['g 900', `S ${taped}`], ['--record'])
    const offLoad = drive(join(dir, 'off'), ['n 5', `L ${taped}`, 'd', 'h'])
    check('record: a state with a tape loads with recording off too, and keeps no tape', offLoad[0].startsWith(`Loaded the state ${taped} at tick 900`) && digests(offLoad)[0] === `900 ${replayDigest(dir, 'game.mol', 900)}` && offLoad[2]?.startsWith('held 0 every 300 bytes 0 at'), offLoad.join('\n'))
    writeFileSync(join(dir, 'bent.state'), readFileSync(file, 'utf8').replace(/"digest":"[0-9a-f]{16}"/, '"digest":"0000000000000000"'))
    writeFileSync(join(dir, 'cut.state'), readFileSync(file, 'utf8').replace(/"held":"([0-9a-f]+)"/, (m, h) => `"held":"${h.slice(0, -2)}"`))
    const refused = drive(join(dir, 'off'), ['n 7', `L ${join(dir, 'bent.state')}`, `L ${join(dir, 'cut.state')}`, 'd'])
    check('record: a held game that isn\'t what its file says is refused', /^Refused the state .*bent\.state: its held game isn't what it says: the file says digest 0000000000000000, and its game gives [0-9a-f]{16}$/.test(refused[0] ?? ''), refused.join('\n'))
    check('record: a held game cut short is refused, and what was playing stays', /cut\.state: its held game isn't one this build reads$/.test(refused[1] ?? '') && digests(refused)[0] === `7 ${replayDigest(dir, 'game.mol', 7)}`, refused.join('\n'))
  }

  // --- molten assets: recipes, parts, files and level things, each with an id, kind, file:line and a lazy thumbnail. ---
  {
    const dir = join(root, 'assets')
    mkdirSync(join(dir, 'art'), { recursive: true })
    writeFileSync(join(dir, 'main.mol'), [
      'module crates',
      'level "main.level.json"',
      'fn art(seed: u32) -> [f32] {',
      '  return list(i in 0..24, f32(seed + u32(i, wrap), near))',
      '}',
      'recipe crate(seed: u32) {',
      '  identity = seed',
      '  part body = art(identity)',
      '  part sound = file "art/hit.wav"',
      '  level full = art(seed)',
      '}',
      'kind Crate {',
      '  key id: u32',
      '  in x: i32',
      '  in y: i32',
      '  in seed: u32',
      '  art look = crate(seed)',
      '}',
      ''].join('\n'))
    writeFileSync(join(dir, 'main.level.json'), '{\n  "schema": "molten-level@1",\n  "size": [16, 16],\n  "things": [\n    {"kind": "Crate", "key": 1, "at": [2, 3], "fields": {"seed": 4}}\n  ],\n  "regions": [\n    {"name": "dock", "rect": [0, 0, 4, 4]}\n  ]\n}\n')
    writeFileSync(join(dir, 'art/hit.wav'), 'RIFF')
    writeFileSync(join(dir, 'art/icon.png'), Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAAAAAA6fptVAAAACklEQVR4nGNgAAAAAgABSK+kcQAAAABJRU5ErkJggg==', 'base64'))
    writeFileSync(join(dir, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'crates', title: 'Crates', entry: 'main.mol', assets: 'art' }, null, 2) + '\n')
    const thumbs = join(dir, 'thumbs')
    rmSync(thumbs, { recursive: true, force: true })
    const aenv = { ...env, KEEL_THUMBS_DIR: thumbs, KEEL_CATALOG: '' }
    const arun = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env: aenv })
    const listed = json(arun('assets', 'main.mol', '--json'))
    const by = Object.fromEntries((listed?.assets ?? []).map((x) => [x.id, x]))
    check('assets: molten-assets@1 lists the recipe, its parts, the files and the level\'s things', listed?.schema === 'molten-assets@1' &&
      ['recipe:crate', 'part:crate.body', 'part:crate.sound', 'file:art/hit.wav', 'file:art/icon.png', 'file:main.level.json', 'thing:Crate:1', 'region:dock'].every((id) => by[id]), JSON.stringify(listed)?.slice(0, 1500))
    check('assets: each says where it\'s written', by['recipe:crate']?.span === 'main.mol:6' && by['part:crate.body']?.span === 'main.mol:8' && by['thing:Crate:1']?.span === 'main.level.json:5' && by['region:dock']?.span === 'main.level.json:8', JSON.stringify(by))
    check('assets: a list draws nothing: each thumbnail is a path, not ready yet', by['recipe:crate']?.ready === false && by['part:crate.body']?.ready === false && !existsSync(thumbs) && by['thing:Crate:1']?.thumbnail === by['recipe:crate']?.thumbnail && by['thing:Crate:1']?.thumbnailOf === 'recipe:crate', JSON.stringify(by))
    check('assets: a .png is its own thumbnail, other files and file parts have none and say why', by['file:art/icon.png']?.thumbnail === join(dir, 'art/icon.png') && by['file:art/hit.wav']?.thumbnail === null && by['part:crate.sound']?.thumbnail === null && by['part:crate.sound']?.file === 'art/hit.wav', JSON.stringify(by))
    const drawn = json(arun('assets', 'main.mol', '--thumbnail', 'part:crate.body', '--json'))
    const again = json(arun('assets', 'main.mol', '--thumbnail', 'part:crate.body', '--json'))
    const see = json(spawnSync(bin, ['see', 'crate(seed: 1).body', 'main.mol', '--json', '-o', join(dir, 'see.png')], { encoding: 'utf8', cwd: dir, env: aenv }))
    check('assets: --thumbnail draws one, once', drawn?.made === true && existsSync(drawn.thumbnail) && readFileSync(drawn.thumbnail).subarray(1, 4).toString() === 'PNG' && again?.made === false && again.thumbnail === drawn.thumbnail && see?.parts === 1, JSON.stringify([drawn, again, see]))
    const relisted = json(arun('assets', 'main.mol', '--json'))
    check('assets: and the list says it\'s ready, while the others still aren\'t', relisted?.assets?.find((x) => x.id === 'part:crate.body')?.ready === true && relisted.assets.find((x) => x.id === 'recipe:crate')?.ready === false, JSON.stringify(relisted)?.slice(0, 600))
    const thing = json(arun('assets', 'main.mol', '--thumbnail', 'thing:Crate:1', '--json'))
    check('assets: a thing\'s thumbnail is its kind\'s art recipe\'s', thing?.made === true && thing.thumbnail === by['recipe:crate'].thumbnail && existsSync(thing.thumbnail), JSON.stringify(thing))
    writeFileSync(join(dir, 'main.mol'), readFileSync(join(dir, 'main.mol'), 'utf8').replace('0..24', '0..48'))
    const edited = json(arun('assets', 'main.mol', '--json'))
    check('assets: an edit to the source names new thumbnails, never the stale ones', edited?.assets?.find((x) => x.id === 'part:crate.body')?.ready === false && edited.assets.find((x) => x.id === 'part:crate.body').thumbnail !== drawn.thumbnail && edited.assets.map((x) => x.id).join() === listed.assets.map((x) => x.id).join(), JSON.stringify(edited)?.slice(0, 600))
    const none = json(arun('assets', 'main.mol', '--thumbnail', 'region:dock', '--json'))
    const missing = json(arun('assets', 'main.mol', '--thumbnail', 'recipe:nope', '--json'))
    check('assets: an asset with no thumbnail, or no such id, is refused with why', none?.ok === false && /has no thumbnail: a region is drawn by the editor's map/.test(none.diagnostics?.[0]?.message ?? '') && missing?.ok === false && /no asset has the id `recipe:nope`/.test(missing.diagnostics?.[0]?.message ?? ''), JSON.stringify([none, missing]))
    const plain = arun('assets', '--json')
    check('assets: with no entry it takes molten.json\'s', json(plain)?.assets?.length === listed.assets.length, plain.stdout.slice(0, 300) + plain.stderr)
  }

  // --- The scene: a seed, kind generators, lock, burn and spawn rules; and the editor's shapes. ---
  {
    const dir = join(root, 'field')
    rmSync(dir, { recursive: true, force: true })
    mkdirSync(dir, { recursive: true })
    writeFileSync(join(dir, 'field.mol'), ['module field', '', 'level "field.level.json"', '', 'kind Crate {', '  key id: u32', '  in x: i32', '  in y: i32', '  in hp: u8', '  var age: u32 = 0', '', '  rule grow {', '    age = age + 1', '  }', '}', ''].join('\n'))
    const level = join(dir, 'field.level.json')
    const start = {
      schema: 'molten-level@1', size: [32, 32], seed: 7,
      players: [{ id: 1, name: 'one', start: [28, 4] }],
      things: [
        { kind: 'Crate', key: 1, at: [2, 2], fields: { hp: 3 } },
        { kind: 'Crate', key: 50, fields: { hp: 1 }, spawn: { anchor: { kind: 'Crate', key: 1 }, radius: 4 } },
        { kind: 'Crate', key: 60, fields: { hp: 2 }, spawn: { player: 1, radius: 3 } },
        { kind: 'shape', key: 'tower', at: [5, 5], fields: { node: { shape: 'box', params: { x: 1 } } } },
      ],
      gens: [{ id: 'crates', gen: 'Crate', seed: 3, count: 5, key: 10, region: 'yard', apart: 2, params: { hp: { range: [1, 9] } } }],
      regions: [{ name: 'yard', rect: [8, 8, 24, 24] }],
    }
    writeFileSync(level, JSON.stringify(start, null, 2) + '\n')
    const senv = { ...env, KEEL_CATALOG: '' }
    const srun = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env: senv })
    const edit = (op) => json(srun('level', 'edit', 'field.level.json', ...(typeof op === 'string' ? [op] : Array.isArray(op) ? op : [JSON.stringify(op)]), '--entry', 'field.mol', '--json'))
    const text = () => readFileSync(level, 'utf8')
    const rows = () => {
      const snap = json(srun('snapshot', 'field.mol', '--json'))
      const c = snap?.tables?.find((t) => t.name === 'Crate')?.columns
      return c ? Object.fromEntries(c.id.map((id, i) => [id, [c.x[i], c.y[i], c.hp[i]]])) : null
    }
    const digestOf = (engine, seed = 1) => {
      writeFileSync(join(dir, 'r.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'field.mol', seed, frames: 30, inputs: [] }))
      return json(srun('replay', 'r.replay.json', '--json', ...(engine === 'ts' ? ['--engine', 'ts'] : [])))?.digest ?? null
    }
    const checked = json(srun('level', 'check', 'field.level.json', '--entry', 'field.mol', '--json'))
    check('scene: a level with a seed, a kind generator, spawn rules and a shape checks', checked?.ok === true, JSON.stringify(checked))
    const first = edit({ op: 'seed', seed: 7 })
    check('scene: an edit writes it canonical, the seed after the size', first?.ok === true && /"size": \[32, 32\],\n  "seed": 7,\n/.test(text()), JSON.stringify(first) + text().slice(0, 200))
    const canon = text()
    // The same seed, the same digest in both engines; another seed, another digest.
    const bySeed = {}
    for (const seed of [7, 8, 9]) {
      edit({ op: 'seed', seed })
      bySeed[seed] = { cpp: digestOf('cpp', seed), ts: digestOf('ts', seed), rows: rows() }
    }
    edit({ op: 'seed', seed: 7 })
    check('scene: each seed gives one digest in C++ and TS', [7, 8, 9].every((k) => bySeed[k].cpp && bySeed[k].cpp === bySeed[k].ts), JSON.stringify(bySeed))
    check('scene: and each seed its own', new Set([7, 8, 9].map((k) => bySeed[k].cpp)).size === 3, JSON.stringify(bySeed))
    check('scene: the seed op goes back to the same bytes', text() === canon)
    const inside = (p, r) => p[0] >= r[0] && p[1] >= r[1] && p[0] < r[2] && p[1] < r[3]
    const valid = (rs) => [10, 11, 12, 13, 14].every((k) => rs[k] && inside(rs[k], [8, 8, 24, 24]) && rs[k][2] >= 1 && rs[k][2] <= 9) &&
      [10, 11, 12, 13, 14].every((a) => [10, 11, 12, 13, 14].every((b) => a === b || (rs[a][0] - rs[b][0]) ** 2 + (rs[a][1] - rs[b][1]) ** 2 >= 4)) &&
      (rs[50][0] - 2) ** 2 + (rs[50][1] - 2) ** 2 <= 16 && (rs[60][0] - 28) ** 2 + (rs[60][1] - 4) ** 2 <= 9 && JSON.stringify(rs[1]) === '[2,2,3]'
    check('scene: every seed\'s rows are inside their region, apart, in range, and spawned ones within their radius', [7, 8, 9].every((k) => bySeed[k].rows && valid(bySeed[k].rows)), JSON.stringify(bySeed))
    const unseeded = edit({ op: 'seed', seed: null })
    check('scene: a level without a seed still makes its rows, the same in both engines', unseeded?.ok === true && !text().includes('"seed": 7,\n  "biomes"') && digestOf('cpp') === digestOf('ts') && valid(rows()), JSON.stringify(unseeded))
    edit(unseeded.inverse)
    check('scene: and seed null goes back', text() === canon)
    // Every op and its inverse, byte for byte.
    const ops = [
      { op: 'seed', seed: 9 },
      { op: 'lock', id: 'crates', key: 11 },
      { op: 'lock', kind: 'Crate', key: 50 },
      { op: 'lock', kind: 'Crate', key: 1 },
      { op: 'burn', mode: 'static', id: 'crates' },
      { op: 'burn', mode: 'static', id: 'crates', key: 12 },
      { op: 'burn', mode: 'dynamic', id: 'crates' },
      { op: 'burn', mode: 'dynamic', id: 'crates', key: 13 },
      { op: 'burn', mode: 'dynamic', kind: 'Crate', key: 1, spawn: { region: 'yard', apart: 2 } },
      { op: 'burn', mode: 'static', kind: 'Crate', key: 50 },
      { op: 'batch', ops: [{ op: 'seed', seed: 3 }, { op: 'lock', id: 'crates', key: 10 }, { op: 'burn', mode: 'static', id: 'crates', key: 14 }] },
      { op: 'place', kind: 'shape', key: 'gate', at: [20, 3], fields: { node: { op: 'union', parts: [{ shape: 'box' }, { shape: 'sphere', at: [0, 1, 0] }] } } },
      { op: 'move', kind: 'shape', key: 'tower', at: [6, 7] },
      { op: 'delete', kind: 'shape', key: 'tower' },
      { op: 'set-field', kind: 'shape', key: 'tower', field: 'node', value: { shape: 'sphere' } },
      ['lock', 'thing:Crate:60'],
      ['lock', 'gen:crates:13'],
      ['burn', 'gen:crates', 'static'],
      ['burn', 'gen:crates:10', 'dynamic'],
      ['burn', 'thing:Crate:1', 'dynamic', 'region:yard~2'],
      ['burn', 'Crate:1', 'dynamic', 'anchor:Crate:60@3'],
      ['burn', 'Crate:1', 'dynamic', 'map~3'],
      ['burn', 'thing:Crate:1', 'dynamic', 'anchor:Crate:60+1,0'],
      ['burn', 'thing:Crate:1', 'dynamic', 'point:4,20@2~1'],
      ['seed', '12'],
      { op: 'set-spawn', kind: 'Crate', key: 50, spawn: { anchor: { kind: 'Crate', key: 1 }, radius: 6 } },
      { op: 'set-spawn', kind: 'Crate', key: 60, spawn: { region: 'yard', apart: 1 } },
      { op: 'set-spawn', id: 'crates', spawn: { point: [16, 16], radius: 6, apart: 1 } },
      { op: 'set-spawn', id: 'crates', spawn: {} },
      ['spawn', 'thing:Crate:60', 'point:4,20@2~1'],
      ['spawn', 'gen:crates', 'region:yard~3'],
    ]
    const trips = []
    for (const op of ops) {
      const done = edit(op)
      const after = text()
      const undone = done?.ok ? edit(done.inverse) : null
      trips.push({ op, ok: done?.ok === true && after !== canon && undone?.ok === true && text() === canon, why: done?.diagnostics?.[0]?.message ?? undone?.diagnostics?.[0]?.message })
      if (text() !== canon) writeFileSync(level, canon)
    }
    check('scene: every edit op and its inverse go back to the same bytes (' + ops.length + ' ops)', trips.every((t) => t.ok), JSON.stringify(trips.filter((t) => !t.ok)))
    const short = edit(['burn', 'thing:Crate:1', 'dynamic', 'anchor:Crate:60+1,0'])
    check('scene: a short form is the op it stands for', short?.op?.op === 'burn' && JSON.stringify(short.op.spawn) === '{"anchor":{"kind":"Crate","key":60},"offset":[1,0]}', JSON.stringify(short?.op))
    writeFileSync(level, canon)
    const loop = edit(['burn', 'Crate:1', 'dynamic', 'anchor:Crate:50@3'])
    check('scene: two spawn rules anchored on each other are refused: neither is ever placed', loop?.ok === false && loop.diagnostics?.[0]?.code === 'MOL0809' && /its anchor Crate 50 is never placed/.test(loop.diagnostics[0].message) && text() === canon, JSON.stringify(loop))
    // set-spawn: a spawn rule changed after the burn, a thing's or a kind generator's; its inverse is the rule it had.
    const respawn = edit(['spawn', 'Crate:60', 'anchor:Crate:1@2'])
    check('scene: spawn ID RULE is set-spawn, with the rule it had as its inverse', respawn?.ok === true && JSON.stringify(respawn.op) === '{"op":"set-spawn","kind":"Crate","key":60,"spawn":{"anchor":{"kind":"Crate","key":1},"radius":2}}' &&
      JSON.stringify(respawn.inverse) === '{"op":"set-spawn","kind":"Crate","key":60,"spawn":{"player":1,"radius":3}}' && JSON.parse(text()).things.find((t) => t.key === 60)?.spawn?.anchor?.key === 1, JSON.stringify(respawn))
    writeFileSync(level, canon)
    const genSpawn = edit({ op: 'set-spawn', id: 'crates', spawn: { point: [16, 16], radius: 5 } })
    const g0 = JSON.parse(text()).gens[0]
    const genRows = rows()
    check('scene: set-spawn on a kind generator moves its rows: about the point now, none in the old region\'s rule', genSpawn?.ok === true && JSON.stringify(genSpawn.inverse) === '{"op":"set-spawn","id":"crates","spawn":{"apart":2,"region":"yard"}}' && JSON.stringify(g0.at) === '[16,16]' && g0.radius === 5 && g0.region === undefined && g0.apart === undefined &&
      [10, 11, 12, 13, 14].every((k) => genRows?.[k] && Math.hypot(genRows[k][0] - 16, genRows[k][1] - 16) <= 5.0001), JSON.stringify([genSpawn, g0, genRows]))
    writeFileSync(level, canon)
    const viaEdit = json(srun('edit', 'field.mol', JSON.stringify({ op: 'set-spawn', kind: 'Crate', key: 60, spawn: { region: 'yard' } }), '--json'))
    check('scene: molten edit sends set-spawn to the game\'s level, as the other level ops', viaEdit?.ok === true && JSON.parse(text()).things.find((t) => t.key === 60)?.spawn?.region === 'yard' && JSON.stringify(viaEdit.inverse?.spawn) === '{"player":1,"radius":3}', JSON.stringify(viaEdit))
    writeFileSync(level, canon)
    const spawnRefused = [
      [edit({ op: 'set-spawn', kind: 'Crate', key: 1, spawn: { region: 'yard' } }), /placed at \[2, ?2\], with no spawn rule: burn it dynamic to give it one \(burn thing:Crate:1 dynamic RULE\)/],
      [edit({ op: 'set-spawn', id: 'crates', key: 11, spawn: { region: 'yard' } }), /set-spawn the generator, with no "key", or burn the row dynamic/],
      [edit({ op: 'set-spawn', id: 'crates', spawn: { anchor: { kind: 'Crate', key: 1 }, radius: 2 } }), /an anchor or a player's start is a placed thing's rule/],
      [edit({ op: 'set-spawn', kind: 'Crate', key: 60, spawn: { around: 1 } }), /a spawn rule takes no "around"/],
      [edit({ op: 'set-spawn', kind: 'Crate', key: 99, spawn: {} }), /there's no Crate 99 placed/],
      [edit(['spawn', 'gen:crates:11', 'map']), /set-spawn the generator/],
    ]
    check('scene: set-spawn refuses a thing with no rule, a generator\'s row, an anchor for a generator, an unknown field and no thing, and leaves the level', spawnRefused.every(([r, why]) => r?.ok === false && why.test(r.diagnostics?.[0]?.message ?? '')) && text() === canon,
      JSON.stringify(spawnRefused.map(([r]) => r?.diagnostics?.[0]?.message)))
    const spawnLoop = edit({ op: 'set-spawn', kind: 'Crate', key: 50, spawn: { anchor: { kind: 'Crate', key: 60 }, radius: 2 } })
    const spawnLoop2 = edit({ op: 'batch', ops: [{ op: 'set-spawn', kind: 'Crate', key: 60, spawn: { anchor: { kind: 'Crate', key: 50 }, radius: 2 } }, { op: 'set-spawn', kind: 'Crate', key: 50, spawn: { anchor: { kind: 'Crate', key: 60 }, radius: 2 } }] })
    check('scene: set-spawn that anchors two things on each other is refused as MOL0809, the level as it was', spawnLoop?.ok === true && spawnLoop2?.ok === false && spawnLoop2.diagnostics?.[0]?.code === 'MOL0809' && /is never placed/.test(spawnLoop2.diagnostics[0].message), JSON.stringify([spawnLoop?.diagnostics, spawnLoop2]))
    writeFileSync(level, canon)
    const badShort = edit(['burn', 'thing:Crate:1', 'dynamic', 'around:here'])
    check('scene: a short form that isn\'t one is refused, with the forms', badShort?.ok === false && /isn't a spawn rule: map, region:NAME/.test(badShort.diagnostics?.[0]?.message ?? ''), JSON.stringify(badShort))
    // Locked and static-burned things keep their spot and values across seeds; dynamic-burned ones move and stay valid.
    edit({ op: 'batch', ops: [{ op: 'lock', id: 'crates', key: 11 }, { op: 'lock', kind: 'Crate', key: 50 }, { op: 'burn', mode: 'static', id: 'crates', key: 12 }, { op: 'burn', mode: 'dynamic', id: 'crates', key: 13 }] })
    const held = {}
    for (const seed of [7, 8, 9]) {
      edit({ op: 'seed', seed })
      held[seed] = rows()
    }
    const same = (k) => JSON.stringify(held[7][k]) === JSON.stringify(held[8][k]) && JSON.stringify(held[8][k]) === JSON.stringify(held[9][k])
    check('scene: locked and static-burned things don\'t move across 3 seeds', same(11) && same(12) && same(50) && same(1), JSON.stringify(held))
    check('scene: dynamic-burned and generated ones move, and stay valid', !same(13) && !(same(10) && same(14)) && [7, 8, 9].every((k) => valid(held[k])), JSON.stringify(held))
    const burned = JSON.parse(text()).things.find((t) => t.key === 12)
    check('scene: a burn keeps where it came from: generator, id, key, seed and version', JSON.stringify(burned?.from) === '{"gen":"Crate","id":"crates","key":12,"seed":7,"version":"molten-spawn@1"}' && Array.isArray(burned.at), JSON.stringify(burned))
    writeFileSync(level, canon)
    // A walk layer: spots are only on its painted cells. A live level with another walk layer takes a rebuild.
    const cells = [...Array.from({ length: 16 }, (_, i) => [8 + i, 8, 1]), [3, 3, 1], [28, 5, 1]]
    const walked = edit({ op: 'batch', ops: [{ op: 'layer', name: 'walk', fill: 0 }, { op: 'paint', layer: 'walk', cells }] })
    const onWalk = rows()
    check('scene: with a walk layer every spot is on walkable ground', walked?.ok === true && [10, 11, 12, 13, 14].every((k) => onWalk?.[k]?.[1] === 8) && JSON.stringify(onWalk?.[50]?.slice(0, 2)) === '[3,3]' && JSON.stringify(onWalk?.[60]?.slice(0, 2)) === '[28,5]' && digestOf('cpp') === digestOf('ts'), JSON.stringify([walked?.diagnostics, onWalk]))
    const walkBuild = run('build', '--target', 'cpp', '--play', join(dir, 'field.mol'), '-o', join(dir, 'walk'), '--json')
    standIn(join(dir, 'walk'))
    edit({ op: 'paint', layer: 'walk', cells: [[9, 9, 1]] })
    const relevel = drive(join(dir, 'walk'), [`level ${level}`], [], senv)
    check('scene: a live level whose walk layer changed is refused: it takes a rebuild', walkBuild.status === 0 && relevel[0] === 'Refused the level: its walk layer isn\'t the one this build was made with: a walk change takes a rebuild', relevel.join('\n'))
    edit(walked.inverse.ops ? { op: 'batch', ops: [{ op: 'paint', layer: 'walk', cells: [[9, 9, 0]] }, ...walked.inverse.ops] } : walked.inverse)
    check('scene: and the walk layer\'s batch goes back to the same bytes', text() === canon, text().slice(0, 300))
    writeFileSync(level, canon)
    // Nothing fits: a check says so, and an edit that makes it so is refused.
    const crowd = edit({ op: 'set-field', id: 'crates', field: 'count', value: 300 })
    check('scene: an edit that leaves rows with nowhere to go is refused with MOL0809, and writes nothing', crowd?.ok === false && crowd.diagnostics?.[0]?.code === 'MOL0809' && /nothing fits \d+ rows, Crate \d+ to Crate 309: Crate \d+: of the 256 cells of region yard, /.test(crowd.diagnostics[0].message) && text() === canon, JSON.stringify(crowd))
    const lockGone = edit({ op: 'lock', kind: 'Crate', key: 99 })
    check('scene: lock names what\'s there', lockGone?.ok === false && /there's no Crate 99 placed/.test(lockGone.diagnostics?.[0]?.message ?? ''), JSON.stringify(lockGone))
    const badShape = edit({ op: 'place', kind: 'shape', key: 'blob', at: [1, 1], fields: { node: { op: 'melt', parts: [] } } })
    check('scene: a shape\'s node is a packages/shapes node', badShape?.ok === false && badShape.diagnostics?.[0]?.code === 'MOL0803' && /its "op" is union, smooth, cut or intersect/.test(badShape.diagnostics[0].message), JSON.stringify(badShape))
    // The play build: `seed N` starts again from tick 0 as a build of the level with that seed does; the shapes are drawn.
    const play = run('build', '--target', 'cpp', '--play', join(dir, 'field.mol'), '-o', join(dir, 'play'), '--json')
    check('scene: the play build has the seed link and the shapes', play.status === 0 && readFileSync(join(dir, 'play/molten_level_link.hpp'), 'utf8').includes('#define MOLTEN_SCENE_SEED 1') && readFileSync(join(dir, 'play/molten_world.hpp'), 'utf8').includes('level_draw_shape'), play.stdout.slice(0, 600) + play.stderr.slice(0, 600))
    const host = standIn(join(dir, 'play'))
    check('scene: the stand-in host compiles with it', host.status === 0, host.stderr.slice(0, 1200))
    const said = drive(join(dir, 'play'), ['d', 'seed 8', 'n 30', 'd', 'seed 7', 'n 30', 'd', 'seed random', 'seed reroll', 'seed x', 'draw'], [], senv)
    const tick30 = (seed) => {
      const t = JSON.parse(canon)
      t.seed = seed
      writeFileSync(level, JSON.stringify(t, null, 2) + '\n')
      const d = digestOf('cpp', seed)
      writeFileSync(level, canon)
      return d
    }
    check('scene: `seed N` replies and starts again from tick 0', said[1] === 'Seeded 8: the world starts again from tick 0' && said[3] === 'Seeded 7: the world starts again from tick 0', said.join('\n'))
    check('scene: and plays as a fresh build of the level with that seed', digests(said)[1] === `30 ${tick30(8)}` && digests(said)[2] === `30 ${tick30(7)}`, JSON.stringify([said, tick30(8), tick30(7)]))
    const random = /^Seeded (\d+): the world starts again from tick 0$/.exec(said[5] ?? ''), reroll = /^Seeded (\d+): the world starts again from tick 0$/.exec(said[6] ?? '')
    check('scene: `seed random` says the N it chose, and `seed reroll` picks another', random && reroll && random[1] !== reroll[1], said.join('\n'))
    check('scene: a seed that isn\'t one is refused', said[7] === 'Refused seed x: a seed is a whole number from 0 to 4294967295, random or reroll', said.join('\n'))
    // Edit mode (editor_scene.hpp) holds tick 0: a seed starts again from tick 0 and stays in it; recording comes on with a tape
    // from tick 0 that holds nothing until edit off plays on.
    const fresh8 = drive(join(dir, 'play'), ['seed 8', 'd'], [], senv)[1]
    const edited = drive(join(dir, 'play'), ['edit on', 'n 30', 'seed 8', 'd', 'g 10', 'n 5', 'd', 'record on', 'd', 'record on', 'edit off', 'n 30', 'd', 'g 0', 'd', 'g 30', 'd'], [], senv)
    check('scene: in edit mode, `seed N` starts again from tick 0 and stays held there', edited[0] === 'edit {"on": true, "tick": 0}' && edited[1] === 'Seeded 8: the world starts again from tick 0' && edited[2] === fresh8 && edited[3] === 'Refused g 10: edit mode holds tick 0: edit off first' && edited[4] === fresh8, JSON.stringify([edited, fresh8]))
    check('scene: and `record on` in it keeps a tape from tick 0, empty until edit off', edited[5] === 'Recording on: the tape starts at tick 0' && edited[6] === fresh8 && edited[7] === 'Recording on already: the tape holds ticks 0 to 0' && edited[8] === 'edit {"on": false, "tick": 0}', edited.join('\n'))
    check('scene: which then plays the seed as a fresh build of it, and goes back and on along the tape', edited[9] === `tick 30 ${tick30(8)}` && edited[10] === fresh8 && edited[11] === edited[9], edited.join('\n'))
    check('scene: each frame hands the app each shape, its node and spot', said.includes('shape tower at 5 0 5 {"shape":"box","params":{"x":1}}') && said.includes('drawn 1'), said.join('\n'))
    // A play build carries the level's transforms (EU1), so each shape goes to the host with its turn.
    const ts = run('build', '--target', 'ts', '--play', join(dir, 'field.mol'), '-o', join(dir, 'ts'), '--json')
    const tsText = (() => { try { return readFileSync(join(dir, 'ts/game.ts'), 'utf8') } catch { try { return readFileSync(join(dir, 'ts/game.js'), 'utf8') } catch { return '' } } })()
    check('scene: the TS build solves the scene, takes a seed and hands its host the shapes', ts.status === 0 && tsText.includes('function scene_things$(') && tsText.includes('export function level_seed_set(') && tsText.includes('host.draw_shape?.(s.key, s.at, s.node, s.turn)'), ts.stdout.slice(0, 400) + ts.stderr.slice(0, 400))
  }

  // --- Origins: `objects` says which values the level set (level, generator, locked, burned), after a seed and a live level;
  // and `P NAME` goes to a level beside the entry, as `level FILE` does. ---
  {
    const dir = join(root, 'origins')
    rmSync(dir, { recursive: true, force: true })
    mkdirSync(dir, { recursive: true })
    const kind = ['kind Crate {', '  key id: u32', '  in x: i32', '  in y: i32', '  in hp: u8', '  var age: u32 = 0', '', '  rule grow {', '    age = age + 1', '  }', '}', '']
    writeFileSync(join(dir, 'field.mol'), ['module field', '', 'level "field.level.json"', '', ...kind].join('\n'))
    const level = join(dir, 'field.level.json')
    writeFileSync(level, JSON.stringify({
      schema: 'molten-level@1', size: [32, 32], seed: 7,
      players: [{ id: 1, name: 'one', start: [28, 4] }],
      things: [
        { kind: 'Crate', key: 1, at: [2, 2], fields: { hp: 3 } },
        { kind: 'Crate', key: 50, fields: { hp: 1 }, spawn: { anchor: { kind: 'Crate', key: 1 }, radius: 4 } },
        { kind: 'Crate', key: 60, fields: { hp: 2 }, spawn: { player: 1, radius: 3 } },
      ],
      gens: [{ id: 'crates', gen: 'Crate', seed: 3, count: 5, key: 10, region: 'yard', apart: 2, params: { hp: { range: [1, 9] } } }],
      regions: [{ name: 'yard', rect: [8, 8, 24, 24] }],
    }, null, 2) + '\n')
    const oenv = { ...env, KEEL_CATALOG: '' }
    const orun = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env: oenv })
    const edited = json(orun('level', 'edit', 'field.level.json', JSON.stringify({ op: 'batch', ops: [{ op: 'lock', id: 'crates', key: 11 }, { op: 'lock', kind: 'Crate', key: 50 }, { op: 'burn', mode: 'static', id: 'crates', key: 12 }, { op: 'burn', mode: 'dynamic', id: 'crates', key: 13 }] }), '--entry', 'field.mol', '--json'))
    check('origins: the level locks a row and a thing, and burns two rows', edited?.ok === true, JSON.stringify(edited))
    // Another level beside it, with no seed and no generator: the scene still solves it, as level FILE plays it.
    const other = join(dir, 'other.level.json')
    writeFileSync(other, JSON.stringify({ schema: 'molten-level@1', size: [32, 32], things: [{ kind: 'Crate', key: 2, at: [5, 6], fields: { hp: 8 } }, { kind: 'Crate', key: 3, at: [7, 8], locked: true, fields: { hp: 4 } }] }, null, 2) + '\n')
    writeFileSync(join(dir, 'bad.level.json'), JSON.stringify({ schema: 'molten-level@1', size: [8, 8], things: [{ kind: 'Ghost', key: 1, at: [1, 1] }] }) + '\n')
    const play = run('build', '--target', 'cpp', '--play', join(dir, 'field.mol'), '-o', join(dir, 'play'), '--json')
    const built = standIn(join(dir, 'play'))
    check('origins: the play build and the stand-in host build', play.status === 0 && built.status === 0, (play.stderr + built.stderr).slice(0, 1200))
    // The same level with its spawn rules changed (set-spawn), taken live: objects says the new rules, and the rows are there.
    const moved = join(dir, 'moved.level.json')
    copyFileSync(level, moved)
    const movedEdits = [['spawn', 'gen:crates', 'point:16,16@4'], ['spawn', 'thing:Crate:60', 'region:yard~1']].map((o) => json(orun('level', 'edit', 'moved.level.json', ...o, '--entry', 'field.mol', '--json')))
    const said = drive(join(dir, 'play'), ['objects', 'seed 8', 'objects', 'seed reroll', 'objects', `level ${other}`, 'objects', 'g 0', 'objects', `level ${moved}`, 'g 0', 'objects', 'd'], [], oenv)
    const objects = (i) => { const l = said.filter((x) => x.startsWith('objects '))[i]; try { return Object.fromEntries(JSON.parse(l.slice(8)).objects.map((o) => [o.id, o])) } catch { return null } }
    const at7 = objects(0)
    const v = (o, id, col) => o?.[id]?.values?.[col]
    const fields = (x) => x && Object.fromEntries(Object.entries(x).filter(([k]) => k !== 'value'))
    check('origins: a placed thing\'s values are level, with its file, kind, key and where in the level', JSON.stringify(fields(v(at7, 'Crate#1', 'hp'))) === '{"origin":"level","level":"field.level.json","kind":"Crate","key":1,"set":"fields.hp"}' &&
      v(at7, 'Crate#1', 'x')?.set === 'at[0]' && v(at7, 'Crate#1', 'y')?.set === 'at[1]' && v(at7, 'Crate#1', 'id')?.origin === 'level' && v(at7, 'Crate#1', 'id')?.set === 'key' && v(at7, 'Crate#1', 'age')?.origin === 'source', JSON.stringify(at7?.['Crate#1']))
    check('origins: a generator\'s row is generator, with its id, version, the scene seed, its own seed, the key and a param\'s range', JSON.stringify(fields(v(at7, 'Crate#10', 'hp'))) === '{"origin":"generator","level":"field.level.json","kind":"Crate","key":10,"gen":"crates","version":"molten-spawn@1","seed":7,"genSeed":3,"spawn":{"apart":2,"region":"yard"},"set":"params.hp","range":[1,9]}' &&
      v(at7, 'Crate#14', 'x')?.origin === 'generator' && v(at7, 'Crate#14', 'x')?.set === 'at[0]', JSON.stringify(at7?.['Crate#10']))
    check('origins: a locked row and a locked thing are locked', v(at7, 'Crate#11', 'hp')?.origin === 'locked' && v(at7, 'Crate#11', 'hp')?.gen === 'crates' && v(at7, 'Crate#11', 'hp')?.set === 'fields.hp' &&
      v(at7, 'Crate#50', 'x')?.origin === 'locked' && v(at7, 'Crate#50', 'hp')?.set === 'fields.hp', JSON.stringify([at7?.['Crate#11'], at7?.['Crate#50']]))
    check('origins: a burned thing is burned, with its from record', v(at7, 'Crate#12', 'hp')?.origin === 'burned' && JSON.stringify(v(at7, 'Crate#12', 'hp')?.from) === '{"gen":"Crate","id":"crates","key":12,"seed":7,"version":"molten-spawn@1"}' &&
      v(at7, 'Crate#13', 'x')?.origin === 'burned' && v(at7, 'Crate#13', 'x')?.from?.key === 13 && v(at7, 'Crate#13', 'x')?.spawn !== undefined, JSON.stringify([at7?.['Crate#12'], at7?.['Crate#13']]))
    check('origins: a spawned thing is level, with its rule and the seed', v(at7, 'Crate#60', 'x')?.origin === 'level' && v(at7, 'Crate#60', 'x')?.seed === 7 && v(at7, 'Crate#60', 'x')?.spawn?.player === 1, JSON.stringify(at7?.['Crate#60']))
    const at8 = objects(1), rerolled = objects(2)
    const reroll = Number(/^Seeded (\d+):/.exec(said.find((l, i) => i > 1 && l.startsWith('Seeded ')) ?? '')?.[1])
    check('origins: after `seed 8` the rows say seed 8, and their values are the new world\'s', v(at8, 'Crate#10', 'x')?.seed === 8 && v(at8, 'Crate#60', 'x')?.seed === 8 && v(at8, 'Crate#12', 'hp')?.origin === 'burned' &&
      [10, 14, 60].some((k) => v(at8, `Crate#${k}`, 'x')?.value !== v(at7, `Crate#${k}`, 'x')?.value || v(at8, `Crate#${k}`, 'y')?.value !== v(at7, `Crate#${k}`, 'y')?.value), JSON.stringify([at8?.['Crate#10'], at7?.['Crate#10']]))
    check('origins: and after `seed reroll`, the seed it chose', Number.isInteger(reroll) && v(rerolled, 'Crate#10', 'hp')?.seed === reroll, JSON.stringify([reroll, rerolled?.['Crate#10']]))
    const waiting = objects(3), taken = objects(4)
    check('origins: a live level taken waits for the next start: until then objects is the world that plays', said.includes('Took the level: it plays from tick 0 at the next g') && v(waiting, 'Crate#1', 'hp')?.level === 'field.level.json' && !waiting?.['Crate#2'], JSON.stringify(Object.keys(waiting ?? {})))
    check('origins: after g 0 its things are level, named by the file the host read; locked is locked, and nothing is a generator\'s', v(taken, 'Crate#2', 'hp')?.origin === 'level' && v(taken, 'Crate#2', 'hp')?.level === other && v(taken, 'Crate#3', 'x')?.origin === 'locked' && !taken?.['Crate#1'] && !taken?.['Crate#10'], JSON.stringify(taken))
    const respawned = objects(5)
    check('origins: a level whose spawn rules set-spawn changed, taken live, says the new rules, and its rows keep to them', movedEdits.every((r) => r?.ok === true) && JSON.stringify(v(respawned, 'Crate#10', 'hp')?.spawn) === '{"point":[16,16],"radius":4}' && JSON.stringify(v(respawned, 'Crate#60', 'x')?.spawn) === '{"apart":1,"region":"yard"}' &&
      [10, 14].every((k) => Math.hypot(v(respawned, `Crate#${k}`, 'x')?.value - 16, v(respawned, `Crate#${k}`, 'y')?.value - 16) <= 4.0001) && v(respawned, 'Crate#60', 'x')?.value >= 8 && v(respawned, 'Crate#60', 'x')?.value <= 24,
      JSON.stringify([movedEdits.map((r) => r?.diagnostics), respawned?.['Crate#10'], respawned?.['Crate#60']]))
    // P NAME for a level beside the entry: the same world as `level FILE` then g 0, said at once.
    const byLevel = drive(join(dir, 'play'), [`level ${other}`, 'g 0', 'n 10', 'd'], [], oenv)
    const fenv = { ...oenv, KEEL_LEVEL_FOLDER: dir }
    const byPlace = drive(join(dir, 'play'), ['n 5', 'P other', 'n 10', 'd', 'objects', 'P nope', 'P bad', 'd', 'edit on', 'P field', 'd', 'objects'], [], fenv)
    const noFolder = drive(join(dir, 'play'), ['P other'], [], oenv)
    check('origins: P NAME for a level place goes to its tick 0, as level FILE and g 0 do', byPlace[0] === 'Went to the place other at tick 0, paused' && digests(byPlace)[0] === digests(byLevel)[0] && digests(byPlace)[0]?.startsWith('10 '), JSON.stringify([byPlace, byLevel]))
    const placed = (() => { try { return Object.fromEntries(JSON.parse(byPlace[2].slice(8)).objects.map((o) => [o.id, o])) } catch { return null } })()
    check('origins: and objects names the file P took', v(placed, 'Crate#2', 'hp')?.level === other, byPlace[2])
    check('origins: P for no place, or a level the build refuses, says why and stays', byPlace[3] === 'Couldn\'t go to the place nope: no place called nope is in this build: its places are start' &&
      byPlace[4] === 'Couldn\'t go to the place bad: its level was refused: this build has no kind Ghost with a key to place' && digests(byPlace)[1] === digests(byPlace)[0], byPlace.join('\n'))
    check('origins: with no folder known, a level place is no place', noFolder[0] === 'Couldn\'t go to the place other: no place called other is in this build: its places are start', noFolder.join('\n'))
    check('origins: in edit mode P goes to a level too, held at its tick 0', byPlace[7] === 'Went to the place field at tick 0, paused' && digests(byPlace)[2]?.startsWith('0 ') && (() => { try { return JSON.parse(byPlace[9].slice(8)).objects.some((o) => o.id === 'Crate#10' && o.values.hp.origin === 'generator' && o.values.hp.level === join(dir, 'field.level.json')) } catch { return false } })(), byPlace.join('\n'))
    // molten places: each level, the game's own marked, with P NAME; the line for the level is there too.
    const places = json(orun('places', 'field.mol', '--json'))
    const lv = Object.fromEntries((places?.places ?? []).filter((p) => p.kind === 'level').map((p) => [p.name, p]))
    check('origins: molten places links each level as P NAME, the game\'s own marked', lv.field?.link === 'P field' && lv.field.own === true && lv.other?.link === 'P other' && lv.other.own === false && lv.other.level === `level ${other}` && lv.bad?.link === 'P bad', JSON.stringify(places))
    // A game with no level line lists levels with no link; a shipping build and a play build with no level are as they were.
    writeFileSync(join(dir, 'bare.mol'), ['module bare', '', ...kind].join('\n'))
    const bare = json(orun('places', 'bare.mol', '--json'))
    const bareLevel = bare?.places?.find((p) => p.name === 'other')
    check('origins: a game with no level line lists them with no link, and says why', bareLevel?.link === null && /has no `level` line/.test(bareLevel.why), JSON.stringify(bareLevel))
    const ship = run('build', '--target', 'cpp', join(dir, 'field.mol'), '-o', join(dir, 'ship'), '--json')
    const barePlay = run('build', '--target', 'cpp', '--play', join(dir, 'bare.mol'), '-o', join(dir, 'bare'), '--json')
    const text = (f) => { try { return readFileSync(f, 'utf8') } catch { return '' } }
    check('origins: only a play build of a game with a level keeps level_started and the origins, and no path of this machine', !text(join(dir, 'play/molten_level_link.hpp')).includes(dir) && ship.status === 0 && barePlay.status === 0 && !text(join(dir, 'ship/molten_game.hpp')).includes('level_started') && text(join(dir, 'play/molten_game.hpp')).includes('level_started() = level_text();') &&
      text(join(dir, 'play/molten_view_link.hpp')).includes('#define MOLTEN_LEVEL_ORIGINS 1') && !text(join(dir, 'bare/molten_view_link.hpp')).includes('MOLTEN_LEVEL_ORIGINS'), (ship.stderr + barePlay.stderr).slice(0, 600))
    // A level that doesn't use the scene: its own things, as level_start spawns them.
    const plainDir = join(dir, 'plain')
    mkdirSync(plainDir, { recursive: true })
    writeFileSync(join(plainDir, 'plain.mol'), ['module plain', '', 'level "plain.level.json"', '', ...kind].join('\n'))
    writeFileSync(join(plainDir, 'plain.level.json'), JSON.stringify({ schema: 'molten-level@1', size: [16, 16], things: [{ kind: 'Crate', key: 2, at: [5, 6], fields: { hp: 8 } }, { kind: 'Crate', key: 3, at: [7, 8], locked: true, fields: { hp: 4 } }, { kind: 'Crate', key: 4, at: [9, 9], fields: { hp: 5 }, from: { gen: 'Crate', id: 'old', key: 4, seed: 2, version: 'molten-spawn@1' } }] }) + '\n')
    const plain = run('build', '--target', 'cpp', '--play', join(plainDir, 'plain.mol'), '-o', join(plainDir, 'play'), '--json')
    standIn(join(plainDir, 'play'))
    const plainSaid = drive(join(plainDir, 'play'), ['objects'], [], oenv)
    const po = (() => { try { return Object.fromEntries(JSON.parse(plainSaid[0].slice(8)).objects.map((o) => [o.id, o])) } catch { return null } })()
    check('origins: a level with no scene says level, locked and burned from its own things', plain.status === 0 && !text(join(plainDir, 'play/molten_game.hpp')).includes('scene_things') && v(po, 'Crate#2', 'hp')?.origin === 'level' && v(po, 'Crate#2', 'hp')?.level === 'plain.level.json' &&
      v(po, 'Crate#3', 'y')?.origin === 'locked' && v(po, 'Crate#4', 'hp')?.origin === 'burned' && v(po, 'Crate#4', 'hp')?.from?.id === 'old' && v(po, 'Crate#4', 'age')?.origin === 'source', plainSaid.join('\n').slice(0, 1500) + plain.stderr.slice(0, 600))
  }
}
