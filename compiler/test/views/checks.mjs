// EW: the editor's class views, its pick and its places, on the views game. run.mjs calls this; `node checks.mjs BIN` runs it
// alone, against a built molten.
import { spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

export function views({ bin, scratch, check }) {
  const here = dirname(fileURLToPath(import.meta.url))
  const compiler = resolve(here, '../..')
  const desk = resolve(compiler, '../native/platform/desktop/src')
  const dir = join(scratch, 'views')
  rmSync(dir, { recursive: true, force: true })
  mkdirSync(dir, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '' }
  const game = join(here, 'game.mol')
  const build = (...a) => spawnSync(bin, ['build', ...a, '--json'], { encoding: 'utf8', cwd: compiler, env })
  const json = (file) => { try { return JSON.parse(readFileSync(file, 'utf8')) } catch { return null } }

  // --- 1. Class views: one game, drawn by each class's rules, the same digest in each. ---
  const play = build('--target', 'cpp', '--play', game, '-o', join(dir, 'cpp'))
  const said = (() => { try { return JSON.parse(play.stdout) } catch { return null } })()
  check('views: a play build writes views.json beside tunables.json', play.status === 0 && said?.views === join(dir, 'cpp/views.json') && existsSync(join(dir, 'cpp/molten_view.hpp')) && existsSync(join(dir, 'cpp/molten_view_link.hpp')), (play.stdout + play.stderr).slice(0, 600))
  const list = json(join(dir, 'cpp/views.json'))
  check('views: views.json names each drawn line: what, table, module, file, line and path', list?.schema === 'molten-views@1' && list.entry === 'game.mol' &&
    JSON.stringify(list.lines.map((l) => [l.id, l.what, l.table, l.module, l.file, l.line])) === JSON.stringify([[0, 'draw', 'Ship', 'views_game', 'game.mol', 20], [1, 'draw', 'Ship', 'views_game', 'game.mol', 21], [2, 'screen', 'play', 'views_game', 'game.mol', 42]]) &&
    list.lines[1].path === 'Ship: draw box(x + 20, y + 20, 12, 0x20c0ff)', JSON.stringify(list?.lines))
  const view = (name) => list?.views.find((v) => v.names.includes(name))?.view
  check('views: each class has a view, by its class name, and the machines molten.json enables by theirs', ['tiles-8', 'tiles-16', 'early-3d', 'fixed-gpu', 'early-shaders', 'modern', 'gbc', 'steam-mac'].every((n) => view(n)) && view('gbc') === view('tiles-8') && view('steam-mac') === view('modern'), JSON.stringify(list?.views.map((v) => v.names)))
  const gbc = view('tiles-8')
  check('views: tiles-8 is the gbc molten.json enables: its screen, colours and group', gbc?.machine === 'gbc' && gbc.width === 160 && gbc.height === 144 && gbc.depth === 15 && gbc.colours === 56 && gbc.draws === 'tiles' &&
    JSON.stringify(gbc.group) === '{"name":"tiles8","label":"8-bit tiles","from":"target gbc"}', JSON.stringify(gbc)?.slice(0, 400))
  check('views: tiles-8 drops what support drops there, and says which lines are the section\'s own', gbc?.lines === 3 && gbc.drawn === 1 &&
    JSON.stringify(gbc.dropped.map((d) => d.path)) === JSON.stringify(['Ship: draw box(x + 20, y + 20, 12, 0x20c0ff)', 'Rest']) && JSON.stringify(gbc.shared.map((d) => [d.path, d.outcome])) === JSON.stringify([['Ship: draw box(x, y, 60, 0xff3020)', 'hybrid']]), JSON.stringify(gbc)?.slice(0, 800))
  check('views: and it says what isn\'t drawn faithfully', /^rules: the shared game's/.test(gbc?.differs[0]) && gbc.differs.some((d) => /^art: the shared game's, drawn at 160x144/.test(d)) && gbc.differs.some((d) => /^colour: 15-bit colour, 5 bits a channel, and each frame cut to its 56 most used colours/.test(d)) && gbc.differs.some((d) => /^tiles: /.test(d)), JSON.stringify(gbc?.differs))
  const modern = view('modern')
  check('views: modern drops nothing, draws at the editor\'s size, and differs in nothing', modern?.machine === 'steam-mac' && modern.width === 0 && modern.depth === 24 && modern.colours === 0 && modern.drawn === 3 && modern.dropped.length === 0 && modern.differs.length === 0, JSON.stringify(modern))
  check('views: a class molten.json doesn\'t enable is drawn as its stand-in machine', view('tiles-16')?.machine === 'snes' && view('early-3d')?.machine === 'n64' && view('fixed-gpu')?.machine === 'ps2' && view('early-shaders')?.machine === 'ps3' && view('early-3d').width === 320 && view('early-shaders').width === 854, JSON.stringify(list?.views.map((v) => [v.names, v.view.machine])))
  const ship = build('--target', 'cpp', game, '-o', join(dir, 'ship'))
  const shipped = existsSync(join(dir, 'ship')) ? readdirSync(join(dir, 'ship')) : []
  check('views: a shipping build has none of it', ship.status === 0 && shipped.includes('views_game.hpp') && !shipped.some((f) => /^molten_view|views\.json/.test(f) || /mol_view|molten_view/.test(readFileSync(join(dir, 'ship', f), 'utf8'))), shipped.join(' '))

  const partsDir = join(dir, 'parts')
  const partsBuild = build('--target', 'cpp', '--play', join(compiler, 'examples/ship.mol'), '-o', partsDir)
  check('views: public ship recipe builds for play', partsBuild.status === 0, (partsBuild.stdout + partsBuild.stderr).slice(0, 800))
  if (partsBuild.status === 0) {
    copyFileSync(join(here, 'parts_check.cpp'), join(partsDir, 'parts_check.cpp'))
    const compiled = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', 'parts_check.cpp', '-o', 'parts_check'], { encoding: 'utf8', cwd: partsDir })
    check('views: public ship parts host compiles', compiled.status === 0, compiled.stderr.slice(0, 800))
    if (compiled.status === 0) {
      const tested = spawnSync(join(partsDir, 'parts_check'), [], { encoding: 'utf8', cwd: partsDir })
      check('views: current indexed parts and owner selection', tested.status === 0 && tested.stdout.includes('runtime part checks passed'), (tested.stdout + tested.stderr).slice(0, 800))
    }
  }

  copyFileSync(join(here, 'view_host.cpp'), join(dir, 'cpp/view_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'view_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(dir, 'cpp') })
  check('views: the stand-in host compiles with the host\'s own editor_view.hpp', host.status === 0, host.stderr.slice(0, 600))
  const drive = (lines, more = {}, args = []) => spawnSync(join(dir, 'cpp/host'), args, { encoding: 'utf8', cwd: join(dir, 'cpp'), input: lines.join('\n') + '\n', env: { ...process.env, ...more } }).stdout.trim().split('\n')
  const frameOf = (file) => {
    if (!existsSync(file)) return null
    const b = readFileSync(file)
    const w = b.readUInt32LE(4), h = b.readUInt32LE(8)
    const px = (x, y) => { const i = 64 + (y * w + x) * 4; return (b[i + 2] << 16) | (b[i + 1] << 8) | b[i] }
    const colours = new Set()
    for (let i = 64; i < b.length; i += 4) colours.add((b[i + 2] << 16) | (b[i + 1] << 8) | b[i])
    return { w, h, tick: b.readUInt32LE(12), px, colours }
  }
  // Six runners side by side, each with its own frame file, on the same tape to the same tick.
  const names = ['tiles-8', 'tiles-16', 'early-3d', 'fixed-gpu', 'early-shaders', 'modern']
  const runs = Object.fromEntries(names.map((n) => {
    const frames = join(dir, `frames-${n}.bin`)
    const out = drive(['g 100', 'd', 'f', 'g 37', 'd', 'g 300', 'd'], { KEEL_EDITOR_CLASS: n, KEEL_EDITOR_FRAMES: frames })
    return [n, { out, frame: frameOf(frames) }]
  }))
  const digests = (out) => out.filter((l) => l.startsWith('tick ')).join('|')
  check('views: each runner says its class as it starts', names.every((n) => runs[n].out[0]?.startsWith('class {') && JSON.parse(runs[n].out[0].slice(6)).as === n), names.map((n) => runs[n].out[0]?.slice(0, 80)).join('\n'))
  check('views: six class runners on one tape give the same digest at every tick asked', digests(runs.modern.out).split('|').length === 3 && names.every((n) => digests(runs[n].out) === digests(runs.modern.out)), names.map((n) => digests(runs[n].out)).join('\n'))
  const replayed = (() => {
    writeFileSync(join(dir, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: game, seed: 1, frames: 300, inputs: [] }))
    try { return JSON.parse(spawnSync(bin, ['replay', join(dir, 'run.replay.json'), '--json'], { encoding: 'utf8', env }).stdout).digest } catch { return null }
  })()
  check('views: and it\'s molten replay\'s digest', replayed && digests(runs['tiles-8'].out).endsWith(`tick 300 ${replayed}`), JSON.stringify([replayed, digests(runs['tiles-8'].out)]))
  const sizes = Object.fromEntries(names.map((n) => [n, runs[n].frame && `${runs[n].frame.w}x${runs[n].frame.h}`]))
  check('views: each draws to its own frame file, at its machine\'s screen, modern at the editor\'s', JSON.stringify(sizes) === JSON.stringify({ 'tiles-8': '160x144', 'tiles-16': '256x224', 'early-3d': '320x240', 'fixed-gpu': '640x448', 'early-shaders': '854x480', modern: '1280x720' }) && runs.modern.frame.tick === 100, JSON.stringify(sizes))
  // A ship at tick 100: the stand-in paints its 60-wide box and the extra 12-wide one inside it, at 1000ths of the picture.
  const ships = (n) => runs[n].frame?.colours
  const level5 = (c) => [16, 8, 0].every((s) => { const v = (c >> s) & 255; return Math.round(Math.round(v * 31 / 255) * 255 / 31) === v })
  check('views: tiles-8 keeps 56 colours at most, each channel at 5 bits', ships('tiles-8') && ships('tiles-8').size <= 56 && [...ships('tiles-8')].every(level5), JSON.stringify([...(ships('tiles-8') ?? [])].map((c) => c.toString(16))))
  check('views: modern draws the extra spark and tiles-8 drops it, as support says', ships('modern')?.has(0x20c0ff) && !ships('tiles-8')?.has(0x20c0ff) && !ships('early-3d')?.has(0x20c0ff) && [...(ships('tiles-8') ?? [])].some((c) => c >> 16 > 0xf0), JSON.stringify([[...(ships('modern') ?? [])].map((c) => c.toString(16)), [...(ships('tiles-8') ?? [])].map((c) => c.toString(16))]))
  const switched = drive(['g 50', 'C gbc', 'g 120', 'd', 'C', 'C modern', 'C nope', 'g 300', 'd'])
  check('views: C switches class as it plays, by class or machine, and the digest doesn\'t move', JSON.parse(switched.find((l) => l.startsWith('class '))?.slice(6) ?? '{}').machine === 'gbc' && switched.filter((l) => l.startsWith('class ')).length === 3 && digests(switched).endsWith(digests(runs.modern.out).split('|')[2]), switched.join('\n'))
  check('views: a class the build can\'t draw as is refused, naming what it can', switched.some((l) => /^Refused the class nope: no class or machine called nope is in this build: it draws as tiles-8, tiles-16, early-3d, fixed-gpu, early-shaders, modern$/.test(l)), switched.join('\n'))
  const flagged = drive(['d'], {}, ['--class', 'early-3d'])
  check('views: --class C does what KEEL_EDITOR_CLASS does', JSON.parse(flagged[0]?.slice(6) ?? '{}').machine === 'n64', flagged.join('\n'))

  // --- 2. What's at a pixel: `? X Y`, in each view's own picture. ---
  const snap = (frames) => {
    writeFileSync(join(dir, `snap-${frames}.replay.json`), JSON.stringify({ schema: 'molten-replay@1', entry: game, seed: 1, frames, inputs: [] }))
    try { return JSON.parse(spawnSync(bin, ['snapshot', '--replay', join(dir, `snap-${frames}.replay.json`), '--json'], { encoding: 'utf8', env }).stdout) } catch { return null }
  }
  const at100 = snap(100)?.tables.find((t) => t.name === 'Ship')?.columns
  // What's on top at a pixel, as the stand-in paints it: rows in order, each its big box (line 0) then its spark (line 1).
  const topmost = (cls, w, h, px, py) => {
    let found = null
    for (let r = 0; r < (at100?.x.length ?? 0); r += 1) {
      const boxes = [[0, at100.x[r], at100.y[r], 60], [1, at100.x[r] + 20, at100.y[r] + 20, 12]]
      for (const [line, x, y, size] of boxes) {
        if (line === 1 && cls !== 'modern') continue
        if (px >= Math.trunc(x * w / 1000) && px < Math.trunc((x + size) * w / 1000) && py >= Math.trunc(y * h / 1000) && py < Math.trunc((y + size) * h / 1000)) found = { line, r }
      }
    }
    return found
  }
  const sized = { 'tiles-8': [160, 144], 'early-3d': [320, 240], modern: [1280, 720] }
  for (const [cls, [w, h]] of Object.entries(sized)) {
    // The middle of each ship's spark, and of its big box away from the spark, and a corner nothing covers.
    const spots = at100 ? at100.x.flatMap((x, r) => [[Math.trunc((x + 26) * w / 1000), Math.trunc((at100.y[r] + 26) * h / 1000)], [Math.trunc((x + 5) * w / 1000), Math.trunc((at100.y[r] + 50) * h / 1000)]]) : []
    spots.push([w - 1, h - 1], [w + 5, 3])
    const out = drive(['g 100', ...spots.map(([x, y]) => `? ${x} ${y}`), 'f', 'd'], { KEEL_EDITOR_CLASS: cls, KEEL_EDITOR_FRAMES: join(dir, `pick-${cls}.bin`) })
    const replies = out.filter((l) => l.startsWith('at ')).map((l) => JSON.parse(l.split(' ').slice(3).join(' ')))
    const want = spots.map(([x, y]) => (x < w && y < h ? topmost(cls, w, h, x, y) : null))
    const got = replies.map((r) => (r.table === null ? null : { line: r.line === 20 ? 0 : 1, r: r.row }))
    check(`views: on ${cls}, ? X Y names the ship and line on top there, in its own ${w}x${h} picture`, spots.length > 4 && JSON.stringify(got) === JSON.stringify(want) && want.filter(Boolean).length >= 3, JSON.stringify({ got, want }))
    const thing = replies.find((r) => r.table !== null)
    check(`views: on ${cls}, a reply has its frame, tick, size, table, row, module and source line`, thing?.frame === 1 && thing.tick === 100 && thing.width === w && thing.height === h && thing.table === 'Ship' && thing.module === 'views_game' && thing.file === 'game.mol' && thing.what === 'draw' && typeof thing.row === 'number', JSON.stringify(thing))
    check(`views: on ${cls}, nothing there and outside the picture say so`, replies.at(-2)?.table === null && replies.at(-2).why === 'nothing the game draws is there' && replies.at(-1)?.why === `it's outside the ${w}x${h} picture`, JSON.stringify(replies.slice(-2)))
    check(`views: on ${cls}, a pick leaves the frame and the digest as they were`, out.at(-1) === digests(runs.modern.out).split('|')[0] && readFileSync(join(dir, `pick-${cls}.bin`)).subarray(64).equals(readFileSync(join(dir, `frames-${cls}.bin`)).subarray(64)), out.at(-1))
  }
  const menu = drive(['g 150', '? 3 2', 'f'], { KEEL_EDITOR_FRAMES: join(dir, 'pick-menu.bin') })
  const onMenu = (() => { try { return JSON.parse(menu.find((l) => l.startsWith('at 3 2 '))?.slice(7)) } catch { return null } })()
  check('views: ? on a screen names the screen, its state and its line', onMenu?.what === 'screen' && onMenu.table === 'play' && onMenu.row === 0 && onMenu.path === 'Rest' && onMenu.line === 42, menu.join('\n'))
  const gbcMenu = drive(['g 150', '? 1 1', 'f'], { KEEL_EDITOR_CLASS: 'tiles-8', KEEL_EDITOR_FRAMES: join(dir, 'pick-menu-gbc.bin') })
  check('views: and tiles-8, which drops the screen, doesn\'t name it', gbcMenu.some((l) => l.startsWith('at 1 1 ') && !/"what": "screen"/.test(l)), gbcMenu.join('\n'))

  // --- 4. Places: `molten places`, and `P NAME` on the link. ---
  check('views: views.json lists start, each screen as a menu and each state enum value as a scene, with its P line', JSON.stringify(list?.places.map((p) => [p.name, p.kind, p.line ?? null, p.link])) === JSON.stringify([['start', 'start', null, 'P start'], ['play.mode == fly', 'scene', 28, 'P play.mode == fly'], ['play.mode == rest', 'scene', 28, 'P play.mode == rest'], ['Rest', 'menu', 42, 'P Rest']]) &&
    list.places.find((p) => p.name === 'Rest').when === 'play.mode == rest', JSON.stringify(list?.places))
  const went = drive(['g 200', 'd', 'P Rest', 'd', 'P play.mode == fly', 'd', 'P play.mode == rest', 'P start', 'd', 'g 50', 'P Rest', 'd', 'P Nowhere', 'g 300', 'd'])
  const tick = (n) => went.filter((l) => l.startsWith('tick '))[n]?.split(' ')[1]
  check('views: P goes to the first tick where a menu or a scene shows, and says so', went.includes('Went to the place Rest at tick 120, paused') && tick(1) === '120' && went.includes('Went to the place play.mode == fly at tick 0, paused') && tick(2) === '0' &&
    went.includes('Went to the place play.mode == rest at tick 120, paused') && went.includes('Went to the place start at tick 0, paused') && tick(3) === '0', went.join('\n'))
  check('views: a place the tape hasn\'t reached is still found on the tape played so far', went.filter((l) => l === 'Went to the place Rest at tick 120, paused').length === 2 && tick(4) === '120', went.join('\n'))
  check('views: a place that isn\'t there is refused, naming the ones that are', went.includes("Couldn't go to the place Nowhere: no place called Nowhere is in this build: its places are start, play.mode == fly, play.mode == rest, Rest"), went.join('\n'))
  const short = drive(['g 60', 'P Rest', 'd'])
  check('views: one that doesn\'t show on the tape is refused, and the game stays where it was', short[0] === "Couldn't go to the place Rest: it doesn't show in the tape's 60 ticks: play on to it, or open a tape that gets there" && short[1]?.startsWith('tick 60 '), short.join('\n'))
  check('views: going to places leaves the digest at each tick as it was', went.at(-1) === digests(runs.modern.out).split('|')[2] && went[0] === drive(['g 200', 'd'])[0] && went.filter((l) => l.startsWith('tick '))[1] === drive(['g 120', 'd'])[0], went.join('\n'))

  const own = join(dir, 'places')
  mkdirSync(join(own, 'tapes'), { recursive: true })
  for (const f of ['game.mol', 'stubs.mol', 'game.host.hpp', 'molten.json']) copyFileSync(join(here, f), join(own, f))
  const places = (...a) => spawnSync(bin, ['places', join(own, 'game.mol'), ...a], { encoding: 'utf8', cwd: compiler, env })
  const bare = (() => { try { return JSON.parse(places('--json').stdout) } catch { return null } })()
  check('views: molten places lists what the game declares, as molten-places@1', bare?.schema === 'molten-places@1' && bare.entry === 'game.mol' && /^[0-9a-f]{64}$/.test(bare.source) && JSON.stringify(bare.places.map((p) => p.name)) === JSON.stringify(['start', 'play.mode == fly', 'play.mode == rest', 'Rest']), places('--json').stdout.slice(0, 600))
  const state = (source) => JSON.stringify({ schema: 'molten-state@1', entry: 'game.mol', source, tick: 900, tape: '', tunings: '', tables: {} })
  writeFileSync(join(own, 'tapes/kept.state'), state(bare?.source))
  writeFileSync(join(own, 'old.state'), state('0'.repeat(64)))
  writeFileSync(join(own, 'other.state'), JSON.stringify({ schema: 'molten-state@1', entry: 'another.mol', source: bare?.source, tick: 3 }))
  writeFileSync(join(own, 'tapes/run.tape'), 'keel-tape 1 1\nr 300 0 0 0 0 0\n')
  writeFileSync(join(own, 'tapes/moments.json'), JSON.stringify([{ name: 'resting', tape: 'run', tick: 150 }, { name: 'lost', tape: 'gone', tick: 9 }]))
  writeFileSync(join(own, 'cave.level.json'), JSON.stringify({ schema: 'molten-level@1' }))
  writeFileSync(join(own, 'notes.level.json'), JSON.stringify({ schema: 'something-else@1' }))
  const full = (() => { try { return JSON.parse(places('--json').stdout) } catch { return null } })()
  const named = (n) => full?.places.find((p) => p.name === n)
  check('views: and the kept states beside it, each with the L line that loads it, and whether its sources fit', named('old')?.kind === 'state' && named('old').fits === false && /other sources/.test(named('old').why) && named('kept')?.fits === true && named('kept').file === 'tapes/kept.state' && named('kept').tick === 900 &&
    named('kept').link === 'L ' + join(own, 'tapes/kept.state') && !named('other'), JSON.stringify(full?.places))
  check('views: the editor\'s moments, as the l and g lines that go there', JSON.stringify(named('resting')?.link) === JSON.stringify(['l ' + join(own, 'tapes/run.tape'), 'g 150']) && named('resting').kind === 'moment' && named('lost')?.link === null, JSON.stringify([named('resting'), named('lost')]))
  check('views: and a molten-level@1 file as a level, with no link in a game with no level line, and why', named('cave')?.kind === 'level' && named('cave').link === null && /has no `level` line/.test(named('cave').why) && named('cave').own === false && !named('notes'), JSON.stringify(named('cave')))
  // --- EU. The Scene: edit, cam, objects, sel, on the views game held at tick 0. ---
  const reply = (out, word) => { const l = out.find((x) => x.startsWith(word + ' ')); try { return JSON.parse(l.slice(word.length + 1)) } catch { return null } }
  const at0 = drive(['d'])[0]
  const scene = drive(['g 50', 'edit on', 'd', 'g 30', 'd', 'objects', 'f'], { KEEL_EDITOR_FRAMES: join(dir, 'scene.bin') })
  const edit = reply(scene, 'edit')
  check('scene: edit on holds the game at tick 0, from the editor camera, and says so', edit?.on === true && edit.tick === 0 && edit.camera === 'editor' && Math.abs(edit.cam?.distance * Math.tan(Math.PI / 6) - 500) < 1e-6 && scene.filter((l) => l.startsWith('tick '))[0] === at0, scene.join('\n'))
  check('scene: while editing, g is refused and the tick stays 0', scene.includes('Refused g 30: edit mode holds tick 0: edit off first') && scene.filter((l) => l.startsWith('tick ')).every((l) => l === at0), scene.join('\n'))
  const objects = reply(scene, 'objects')
  const obj = (id) => objects?.objects.find((o) => o.id === id)
  check('scene: objects lists each row and state at tick 0, by the ids the graph and levels use', objects?.frame === 1 && objects.tick === 0 && JSON.stringify(objects.objects.map((o) => o.id)) === JSON.stringify(['Ship#9', 'play', 'stage']) && objects.count === 3, JSON.stringify(objects)?.slice(0, 600))
  check('scene: an object has its kind, row, parent, pos, rot and scale', obj('Ship#9')?.kind === 'Ship' && obj('Ship#9').what === 'kind' && obj('Ship#9').row === 0 && obj('Ship#9').parent === null && JSON.stringify(obj('Ship#9').pos) === '[100,100,0]' &&
    obj('Ship#9').rot === null && obj('play')?.what === 'state' && obj('play').pos === null, JSON.stringify(obj('Ship#9')))
  const v = (id, c) => obj(id)?.values?.[c]
  check('scene: each value says where it comes from: source, tunable or runtime, with its line', v('Ship#9', 'x')?.origin === 'source' && v('Ship#9', 'x').value === 100 && v('Ship#9', 'x').from === '100' && v('Ship#9', 'x').line === 12 &&
    v('Ship#9', 'lift')?.origin === 'tunable' && JSON.stringify(v('Ship#9', 'lift').keys) === '["views_game.LIFT"]' && v('Ship#9', 'id')?.origin === 'runtime' && v('Ship#9', 'id').why === 'set by the spawn that made it' && v('play', 'mode')?.origin === 'source' && v('play', 'mode').value === 'fly', JSON.stringify(obj('Ship#9')?.values) + JSON.stringify(obj('play')?.values))
  const sf = frameOf(join(dir, 'scene.bin'))
  // The editor camera's first view is the game's: the field, centred, half of it across half the height (1280x720).
  const sx = (x) => Math.floor((x - 500) / 1000 * 720 + 640), sy = (y) => Math.floor(360 - (y - 500) / 1000 * 720)
  check('scene: the edit view draws the begin-made ship where the editor camera puts it', sf?.w === 1280 && sf.px(sx(100) + 2, sy(100) - 2) === 0xff3020 && sf.px(sx(100) - 3, sy(100) + 3) === 0, JSON.stringify(sf && [sf.px(sx(100) + 2, sy(100) - 2).toString(16)]))
  const cams = drive(['edit on', 'cam', 'cam pan 0.1 0', 'cam orbit 30 10', 'cam zoom 0.5', 'cam fly 0 0 0', 'cam look 0 0 10 0 0 0', 'cam spin 3', 'cam orbit 1'])
  const camsSaid = cams.filter((l) => l.startsWith('cam ')).map((l) => JSON.parse(l.slice(4)))
  check('scene: cam pans, orbits, zooms and looks, and says the camera each time', camsSaid.length === 6 && Math.abs(camsSaid[1].target[0] - 500 - 0.1 * camsSaid[0].distance) < 1e-4 && camsSaid[2].yaw === 30 && camsSaid[2].pitch === 10 && Math.abs(camsSaid[3].distance - camsSaid[0].distance / 2) < 1e-4 &&
    camsSaid[5].eye.join() === '0,0,10' && camsSaid[5].target.join() === '0,0,0' && camsSaid[5].distance === 10, cams.join('\n'))
  check('scene: a cam line it can\'t take is refused, saying the forms', cams.some((l) => l.startsWith('Refused cam spin 3: cam takes orbit YAW PITCH, pan RIGHT UP, fly FORWARD RIGHT UP, zoom F, look EX EY EZ TX TY TZ or frame ID')) && cams.includes('Refused cam orbit 1: orbit takes 2 numbers'), cams.join('\n'))
  const sel = drive(['edit on', 'sel Ship#9', 'f', 'sel Ship#4', 'sel', '? ' + (sx(100) + 20) + ' ' + (sy(100) - 20), 'f'], { KEEL_EDITOR_FRAMES: join(dir, 'sel.bin') })
  const selSaid = reply(sel, 'sel')
  check('scene: sel outlines the object in the edit view, said in the frame that shows it', selSaid?.frame === 1 && selSaid.outlined > 100 && selSaid.object?.id === 'Ship#9', sel.join('\n'))
  check('scene: sel of an id that isn\'t there is refused, and sel alone clears it', sel.includes("Refused sel Ship#4: no object Ship#4 is in the game at this tick: `objects` lists them") && sel.includes('sel null'), sel.join('\n'))
  const pickAt = reply(sel, 'at ' + (sx(100) + 20) + ' ' + (sy(100) - 20))
  check('scene: ? X Y says the same object id', pickAt?.object === 'Ship#9' && pickAt.table === 'Ship' && pickAt.row === 0, sel.join('\n'))
  const ringed = drive(['edit on', 'sel Ship#9', 'f'], { KEEL_EDITOR_FRAMES: join(dir, 'ring.bin') })
  const rf = frameOf(join(dir, 'ring.bin'))
  check('scene: the outline is orange, around the ship and not on it', rf?.px(sx(100) - 1, sy(100) - 10) === 0xff9a1f && rf.px(sx(100) + 5, sy(100) - 5) === 0xff3020 && rf.px(sx(100) - 6, sy(100) - 10) === 0, ringed.join('\n'))
  const heldSel = drive(['g 100', 'sel Ship#2', 'f', 'd'], { KEEL_EDITOR_FRAMES: join(dir, 'held.bin') })
  check('scene: sel outlines in the game held paused too, not only in edit mode', reply(heldSel, 'sel')?.outlined > 50 && reply(heldSel, 'sel').object.id === 'Ship#2' && heldSel.at(-1) === drive(['g 100', 'd'])[0], heldSel.join('\n'))
  // At tick 130 Ship#2 is half under the Rest screen's title band (the top eighth): it's drawn alone for its outline, so the
  // part the band covers is ringed half orange and only the part that shows in full orange.
  const under = drive(['g 130', 'sel Ship#2', 'f'], { KEEL_EDITOR_FRAMES: join(dir, 'under.bin') })
  const uf = frameOf(join(dir, 'under.bin')), band = Math.floor(720 / 8)
  let fullAbove = 0, halfAbove = 0, fullBelow = 0
  for (let y = 0; uf && y < 160; y += 1) for (let x = 560; x < 740; x += 1) {
    const c = uf.px(x, y)
    if (c === 0xff9a1f) y < band - 3 ? fullAbove += 1 : fullBelow += 1
    if (c === 0x9f7d4f && y < band) halfAbove += 1
  }
  const underSaid = reply(under, 'sel')
  check('scene: sel rings what shows of the object in orange, and what something covers half orange', underSaid?.object?.id === 'Ship#2' && underSaid.outlined > 0 && underSaid.behind > 0 && fullAbove === 0 && halfAbove > 50 && fullBelow > 50, JSON.stringify({ underSaid: underSaid && { ...underSaid, object: underSaid.object?.id }, fullAbove, halfAbove, fullBelow }))
  const framed = drive(['edit on', 'cam frame Ship#9', 'f'], { KEEL_EDITOR_FRAMES: join(dir, 'framed.bin') })
  const ff = frameOf(join(dir, 'framed.bin'))
  let top = ff?.h ?? 0, bottom = -1, left = ff?.w ?? 0, right = -1
  for (let y = 0; ff && y < ff.h; y += 1) for (let x = 0; x < ff.w; x += 1) if (ff.px(x, y) === 0xff3020 || ff.px(x, y) === 0x20c0ff) top = Math.min(top, y), bottom = Math.max(bottom, y), left = Math.min(left, x), right = Math.max(right, x)
  const framedSaid = reply(framed, 'cam')
  check('scene: cam frame ID puts the object in the middle, about half the view high', framedSaid?.frame === 1 && Math.abs(framedSaid.target[0] - 130) < 2 && Math.abs(framedSaid.target[1] - 130) < 2 && Math.abs((bottom - top + 1) / 720 - 0.5) < 0.02 && Math.abs((left + right) / 2 - 640) < 3 && Math.abs((top + bottom) / 2 - 360) < 3, JSON.stringify({ framedSaid, top, bottom, left, right }))
  // Focus again and again: the camera stays exactly where the first put it, from the triangles the object draws, wherever it
  // started (zoomed out and panned away before the last).
  const again = drive(['edit on', ...Array(5).fill(['cam frame Ship#9', 'f']).flat(), 'cam zoom 7', 'cam pan 0.4 -0.2', 'cam frame Ship#9', 'f'], { KEEL_EDITOR_FRAMES: join(dir, 'again.bin') })
  const agains = again.filter((l) => l.startsWith('cam {"frame"')).map((l) => JSON.parse(l.slice(4)))
  const same = agains.map((c) => JSON.stringify([c.distance, c.eye, c.target, c.yaw, c.pitch]))
  check('scene: cam frame ID five times (and once more from far away) leaves the camera exactly where it is, from the triangles', agains.length === 6 && new Set(same).size === 1 && agains.every((c) => c.from === 'triangles' && c.framed === 'Ship#9') &&
    JSON.stringify(agains[0].box) === '{"min":[100,100,0],"max":[160,160,0]}' && Math.abs(agains[0].distance * Math.tan(Math.PI / 6) - 60) < 1e-5, JSON.stringify(agains.map((c) => ({ distance: c.distance, eye: c.eye, target: c.target, from: c.from }))))
  const back = drive(['edit on', 'edit off', 'g 100', 'd'])
  check('scene: edit off plays again, from tick 0, to the same digest', reply(back, 'edit')?.on === true && back.some((l) => l === 'edit {"on": false, "tick": 0}') && back.at(-1) === drive(['g 100', 'd'])[0], back.join('\n'))

  // --- E0. sel on a moving object: the ring is kept while the camera or the game moves: traced every frame from the object's
  // triangles when the app can say where they land (the chase game), else drawn again quick every 250 ms (this game). ---
  const outlines = (out) => out.filter((l) => l.startsWith('outlines ')).map((l) => JSON.parse(l.slice(9)))
  const panned = drive(['edit on', 'sel Ship#9', 'f', 'o', ...Array(30).fill(['cam pan 0.01 0', 'f', 'o']).flat(), ...Array(8).fill('f'), 'o'], { KEEL_EDITOR_FRAMES: join(dir, 'panned.bin') })
  const pans = outlines(panned)
  check('scene: sel keeps its ring while the edit camera pans every frame, drawn again quick at most every 250 ms', pans.length === 32 && pans.slice(0, 31).every((o) => o.ringed > 100) && pans[0].whole === 1 && pans[30].whole === 1 && pans[30].quick >= 1 && pans[30].quick <= 2 && reply(panned, 'sel')?.outlined > 100,
    JSON.stringify(pans))
  const pf = frameOf(join(dir, 'panned.bin'))
  let red = null
  for (let y = 0; pf && y < pf.h; y += 1) for (let x = 0; x < pf.w; x += 1) if (pf.px(x, y) === 0xff3020) red = red ?? [x, y]
  check('scene: and once it stays put for 100 ms, it\'s drawn whole again, round the object where it is now', pans[31]?.whole === 2 && pans[31].ringed > 100 && red && red[0] < sx(100) - 100 && pf.px(red[0] - 1, red[1] + 5) === 0xff9a1f && pf.px(red[0] - 6, red[1] + 5) === 0, JSON.stringify({ last: pans[31], red }))
  // A game whose camera is its player's own show line, as the space game's `show eye` is: in Play the outline's draws and a
  // pick hold the frame's camera, since keel_view_only and a pick leave that line out.
  const chaseGame = join(here, 'chase/game.mol')
  const chase = build('--target', 'cpp', '--play', chaseGame, '-o', join(dir, 'chase'))
  copyFileSync(join(here, 'view_host.cpp'), join(dir, 'chase/view_host.cpp'))
  const chaseHost = chase.status === 0 && spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'view_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(dir, 'chase') })
  check('scene: the chase game\'s play build and its stand-in host build', chaseHost?.status === 0, (chase.stdout + chase.stderr + (chaseHost?.stderr ?? '')).slice(0, 800))
  const chaseDrive = (lines, more = {}) => spawnSync(join(dir, 'chase/host'), [], { encoding: 'utf8', cwd: join(dir, 'chase'), input: lines.join('\n') + '\n', env: { ...process.env, ...more } }).stdout.trim().split('\n')
  const ticks = Array.from({ length: 30 }, (_, i) => [`g ${11 + i}`, 'f', 'o']).flat()
  const played = chaseDrive(['g 10', 'sel Ship#1', '? 640 360', 'f', 'o', ...ticks], { KEEL_EDITOR_FRAMES: join(dir, 'chase.bin') })
  const plays = outlines(played)
  check('scene: sel in Play rings the player under its chase camera, said with the frame', reply(played, 'sel')?.outlined > 100 && reply(played, 'sel').object?.id === 'Ship#1', played.slice(0, 6).join('\n'))
  check('scene: and keeps the ring on it as the game plays, every frame from its triangles (App::drawn_screen), with no draw', plays.length === 31 && plays.every((o) => o.ringed > 100) && plays[30].whole === 1 && plays[30].quick === 0 && plays[30].trace === 30, JSON.stringify(plays))
  // The player's box is the chase camera's middle, 60 of its 300 across: 144 pixels of 720, from x 568. Its ring is the two
  // pixels left of that on the last frame played, not where an older frame had it.
  const cf = frameOf(join(dir, 'chase.bin'))
  check('scene: the traced ring is round the box on the frame it was traced for', cf && cf.px(566, 360) === 0xff9a1f && cf.px(567, 360) === 0xff9a1f && cf.px(565, 360) !== 0xff9a1f && cf.px(568, 360) === 0xff3020, cf && JSON.stringify([564, 565, 566, 567, 568].map((x) => cf.px(x, 360).toString(16))))
  const chasePans = outlines(chaseDrive(['g 10', 'sel Ship#1', 'f', 'o', ...Array.from({ length: 20 }, (_, i) => [`g ${11 + i}`, 'f', 'o']).flat(), ...Array(8).fill('f'), 'o'], { KEEL_EDITOR_FRAMES: join(dir, 'chase-pan.bin') }))
  check('scene: playing, the ring is traced every frame; held still 100 ms, it\'s whole again (one draw, for behind)', chasePans.length === 22 && chasePans.every((o) => o.ringed > 100) && chasePans[20].trace === 20 && chasePans[20].quick === 0 && chasePans[20].whole === 1 && chasePans[21].whole === 2, JSON.stringify(chasePans.map((o) => [o.whole, o.quick, o.trace, o.ringed])))
  const chasePick = reply(played, 'at 640 360')
  check('scene: ? X Y in Play finds the ship\'s box under the chase camera, not the show line that puts the camera there', chasePick?.object === 'Ship#1' && chasePick.what === 'draw', JSON.stringify(chasePick))
  const other = chaseDrive(['g 8', 'sel Ship#2', 'f', 'o'], { KEEL_EDITOR_FRAMES: join(dir, 'other.bin') })
  check('scene: and rings another ship there too, from the player\'s camera', reply(other, 'sel')?.outlined > 100 && outlines(other)[0]?.ringed > 100, other.join('\n'))

  const oc = spawnSync('clang++', ['-std=c++20', '-O1', '-I' + desk, join(here, 'outline_check.cpp'), '-o', join(dir, 'outline_check')], { encoding: 'utf8' })
  const or = oc.status === 0 ? spawnSync(join(dir, 'outline_check'), [], { encoding: 'utf8' }) : null
  check('scene: the outline\'s pacing (traced every frame, else quick every 250 ms), its fast ring and the traced mask are exact', oc.status === 0 && or?.status === 0, (oc.stderr + (or?.stderr ?? '')).slice(0, 600))

  // --- E0. The frame file goes before the app stops: the writer stops writing and says why, never a bus error. ---
  const fc = spawnSync('clang++', ['-std=c++20', '-O1', '-I' + desk, join(here, 'frames_check.cpp'), '-o', join(dir, 'frames_check')], { encoding: 'utf8' })
  const fdir = join(dir, 'frames-gone')
  mkdirSync(fdir, { recursive: true })
  const fr = fc.status === 0 ? spawnSync(join(dir, 'frames_check'), [fdir], { encoding: 'utf8' }) : null
  const fj = (() => { try { return JSON.parse(fr.stdout) } catch { return null } })()
  check('frames: the frame file writer builds without SDL', fc.status === 0, fc.stderr.slice(0, 600))
  check('frames: deleted under the app, nothing more is written and it says so', fj?.deleted.first === true && fj.deleted.after === false && fj.deleted.frames === 1 && /^the frame file .*deleted\.bin was deleted$/.test(fj.deleted.lost), fr && (fr.stdout + fr.stderr + ' status ' + fr.status + ' ' + fr.signal))
  check('frames: cut back to 64 bytes (a new Play\'s file), it stops before writing past the end', fj?.cut.first === true && fj.cut.after === false && /was cut to 64 bytes, short of a frame's 230464$/.test(fj.cut.lost), JSON.stringify(fj?.cut))
  check('frames: cut as a frame is copied, the bus error is caught and the frame lost, not the app', fr?.status === 0 && fr.signal === null && fj?.raced.first === true && fj.raced.after === false && /cut short while a frame was written$/.test(fj.raced.lost), JSON.stringify([fj?.raced, fr?.status, fr?.signal]))
  check('frames: made again by another run, the file is left to it', fj?.remade.after === false && /made again by another run$/.test(fj.remade.lost), JSON.stringify(fj?.remade))
  check('frames: left alone, it writes every frame, and a new size remaps the same file', fj?.kept.first === true && fj.kept.after === true && fj.kept.frames === 4 && fj.kept.lost === '', JSON.stringify(fj?.kept))

  const text = places().stdout
  check('views: without --json it\'s a line a place', places().status === 0 && text.split('\n').filter(Boolean).length === full?.places.length && /^menu +Rest +P Rest$/m.test(text), text)
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  let passed = 0, failed = 0
  const check = (name, ok, why = '') => { if (ok) passed += 1; else { failed += 1; console.log(`FAIL  ${name}: ${why}`) } }
  views({ bin: resolve(process.argv[2]), scratch: resolve(process.argv[3] ?? 'build/test'), check })
  console.log(`${passed} passed, ${failed} failed`)
  process.exit(failed ? 1 : 0)
}
