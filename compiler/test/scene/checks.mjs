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
}
