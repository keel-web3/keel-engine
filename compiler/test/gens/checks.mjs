// A level's catalog generators in the running game (sprint/gen-draw). run.mjs calls this with its check(); each part says what
// it proves. field.mol's level, 32 x 24 at scene seed 5, has a Crate and one of each generator: terrain's keel/biome:relief
// (marsh, with its water), keel/flora:scatter of holly over "wood", and keel/terrain:bridges over "creek". A stand-in host
// (gen_host.cpp) runs each one's real C++ port through keel/platform/gen_mesh.hpp, as the desktop app's LevelGens does, and
// draws it from above; the desktop app's own pixels are desktop.mjs's, on a Mac with a GPU.
import { spawn, spawnSync } from 'node:child_process'
import { copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { basename, dirname, join, resolve } from 'node:path'

export default async function gens({ bin, scratch, check, compiler, here }) {
  const dir = join(scratch, 'gens')
  mkdirSync(dir, { recursive: true })
  for (const f of ['field.mol', 'field.level.json']) copyFileSync(join(here, 'gens', f), join(dir, f))
  const engine = resolve(compiler, '..')
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: join(engine, 'catalog/catalog.json') }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const level = join(dir, 'field.level.json')
  const canon = readFileSync(level, 'utf8')
  const edit = (op, file = 'field.level.json') => json(run('level', 'edit', file, ...(typeof op === 'string' ? op.split(' ') : [JSON.stringify(op)]), '--entry', 'field.mol', '--json'))

  const kindLevel = JSON.parse(canon)
  kindLevel.gens.push({ id: 'crates', gen: 'Crate', seed: 3, count: 2, key: 10, region: 'wood', params: {} })
  for (const [target, mode] of [['catalog', 'static'], ['row', 'static'], ['row', 'dynamic']]) {
    for (const form of ['json', 'short']) {
      const original = target === 'catalog' ? canon : JSON.stringify(kindLevel, null, 2) + '\n'
      const id = target === 'catalog' ? 'creek_bridges' : 'crates'
      const key = target === 'row' ? 10 : undefined
      const command = (op) => form === 'json' ? { op, id, mode, ...(key === undefined ? {} : { key }) } : `${op} gen:${id}${key === undefined ? '' : ':' + key} ${mode}`
      writeFileSync(level, original)
      const rejected = edit(command('burn'))
      check(`gens: ${target} ${mode} ${form} rejects burn`, rejected?.ok === false && readFileSync(level, 'utf8') === original, JSON.stringify(rejected))
      const result = edit(command('bake'))
      check(`gens: ${target} ${mode} ${form} accepts bake`, result?.ok === true && result.op?.op === 'bake' && readFileSync(level, 'utf8') !== original, JSON.stringify(result))
    }
  }
  writeFileSync(level, canon)

  // The engine's sources the ports need, compiled once for every stand-in here, six at a time.
  const keel = join(engine, 'native/keel')
  const objs = join(dir, 'objs')
  mkdirSync(objs, { recursive: true })
  const sources = [
    ...['core', 'lit', 'flora'].flatMap((m) => readdirSync(join(keel, 'src', m)).filter((f) => /\.(c|cpp)$/.test(f)).map((f) => join(keel, 'src', m, f))),
    ...['biome/relief.cpp', 'biome/biomes.cpp', 'terrain/grid.cpp', 'terrain/cliffs.cpp', 'terrain/bridges.cpp', 'codec/json.cpp'].map((f) => join(keel, 'src', f)),
  ]
  const compileOne = (f) => new Promise((done) => {
    const mod = basename(dirname(f)), out = join(objs, `${mod}-${basename(f)}.o`)
    if (existsSync(out)) return done(0)
    const c = f.endsWith('.c')
    const p = spawn(c ? 'clang' : 'clang++', [...(c ? [] : ['-std=c++20', '-ffp-contract=off']), '-O1', '-w', '-c', '-I' + join(keel, 'include'), '-I' + join(keel, 'src', mod), f, '-o', out], { stdio: 'ignore' })
    p.on('close', done)
  })
  const queue = [...sources]
  const codes = []
  await Promise.all(Array.from({ length: 6 }, async () => { while (queue.length) codes.push(await compileOne(queue.shift())) }))
  check('gens: the ports\' sources compile for the stand-in', codes.every((c) => c === 0), `${codes.filter((c) => c !== 0).length} failed`)
  const objects = readdirSync(objs).filter((f) => f.endsWith('.o')).map((f) => join(objs, f))
  const standIn = (at) => {
    copyFileSync(join(here, 'gens/gen_host.cpp'), join(at, 'gen_host.cpp'))
    return spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + join(engine, 'native/platform/desktop/src'), '-I' + join(engine, 'native/platform/ios/include'), '-I' + join(keel, 'include'), 'gen_host.cpp', ...objects, '-lz', '-o', 'host'], { encoding: 'utf8', cwd: at })
  }
  const drive = (at, lines) => spawnSync(join(at, 'host'), [], { encoding: 'utf8', cwd: at, input: lines.join('\n') + '\n', env }).stdout.trim().split('\n')
  const replayDigest = (entry, engineArgs = []) => {
    const file = join(dir, `run-${entry}.replay.json`)
    writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry, seed: 1, frames: 120, inputs: [] }))
    return json(run('replay', file, ...engineArgs, '--json'))?.digest ?? null
  }
  const pick = (line) => JSON.parse((line ?? '').replace(/^at \d+ \d+ /, '') || '{}')

  check('gens: the level with one of each generator checks', json(run('level', 'check', 'field.level.json', '--entry', 'field.mol', '--json'))?.ok === true)

  // --- The play build: each generator a views line's row, a Scene object `gen:ID` with origin generator. ---
  const play = run('build', '--target', 'cpp', '--play', 'field.mol', '-o', join(dir, 'play'), '--json')
  const world = (() => { try { return readFileSync(join(dir, 'play/molten_world.hpp'), 'utf8') } catch { return '' } })()
  check('gens: the play build hands each generator over in draw_gens, its pieces gated on the views line', play.status === 0 && world.includes('#define MOLTEN_LEVEL_GENS 1') && /level_draw_gen\(level_gens\(\)\[i\], i, \[\]\(size_t row\) \{ return mol_view::on\(\d+, row\); \}\)/.test(world), play.stdout.slice(0, 600) + play.stderr.slice(0, 600))
  const views = (() => { try { return JSON.parse(readFileSync(join(dir, 'play/views.json'), 'utf8')) } catch { return null } })()
  check('gens: views.json lists the generators\' line, table gen', views?.lines?.some((l) => l.table === 'gen' && l.what === 'draw' && l.file === 'field.mol'), JSON.stringify(views?.lines))
  const host = standIn(join(dir, 'play'))
  check('gens: the stand-in host compiles with the play build and the ports', host.status === 0, host.stderr.slice(0, 1500))
  const P = join(dir, 'play')
  const said = drive(P, ['draw', 'why', 'makes', 'draw', 'makes', 'pixels', 'objects', 'find gen:holly_wood', 'find gen:nope', 'd', 'png ' + join(dir, 'start.png')])
  const handed = said.slice(0, 4)
  const pieces = (id, lines = handed) => Number(lines.find((l) => l.startsWith(`gen ${id} `))?.match(/pieces (\d+)/)?.[1] ?? -1)
  check('gens: each frame hands the app terrain\'s, then each generator by id, at its row', /^gen terrain row 0 pieces 2 seed \d+ origin generator$/.test(handed[0]) && /^gen creek_bridges row 1 /.test(handed[1]) && /^gen holly_wood row 2 /.test(handed[2]) && handed[3] === 'drawn 3', handed.join('\n'))
  check('gens: the ports make each: ground and water, at least one span, holly plants', pieces('terrain') === 2 && pieces('creek_bridges') >= 1 && pieces('holly_wood') >= 5 && said[4] === 'whys 0', said.slice(0, 5).join('\n'))
  check('gens: each is made once, and a frame after makes none again', said[5] === 'makes 3' && said[10] === 'makes 3', JSON.stringify([said[5], said[10]]))
  const startPixels = said[11]
  check('gens: and the stand-in draws them over the whole level', /^pixels [0-9a-f]{8} drawn 49152$/.test(startPixels), startPixels)
  const listed = JSON.parse(said[12]?.slice(8) ?? '{}')
  const holly = listed.objects?.find((o) => o.id === 'gen:holly_wood')
  check('gens: objects lists gen:terrain, gen:creek_bridges and gen:holly_wood after the Crate', JSON.stringify(listed.objects?.map((o) => o.id)) === '["Crate#1","gen:terrain","gen:creek_bridges","gen:holly_wood"]' && listed.count === 4, said[12]?.slice(0, 400))
  check('gens: a generator\'s entry: kind gen, its row, pos at its middle, and each value origin generator with gen, version, seed, its own and the drawn seed, and set',
    holly?.kind === 'gen' && holly.what === 'generator' && holly.row === 2 && JSON.stringify(holly.pos) === '[7.5,0,6.5]' &&
    Object.entries({ gen: 'gen', version: 'version', seed: 'seed', region: 'region', density: 'density', 'params.plant': 'params.plant', 'params.spacing': 'params.spacing' }).every(([k, set]) => holly.values?.[k]?.origin === 'generator' && holly.values[k].set === set && holly.values[k].gen === 'keel/flora:scatter' && holly.values[k].version === '0.1.0' && holly.values[k].seed === 5 && holly.values[k].genSeed === 7 && holly.values[k].level === 'field.level.json' && typeof holly.values[k].drawn === 'number') &&
    holly.values.seed.value === 7 && holly.values['params.plant'].value === 'holly', JSON.stringify(holly))
  // Terrain isn't one of the level's "gens": the level holds it as its own top-level "terrain" object. So its origin is its
  // own, terrain, and `in` says where it is in the file; a catalog generator's is an entry of "gens".
  const ground = listed.objects?.find((o) => o.id === 'gen:terrain')
  check('gens: gen:terrain\'s values say origin terrain, in the level\'s "terrain", with its gen, version, seeds and set', ground?.kind === 'gen' && ground.row === 0 &&
    Object.entries({ gen: 'gen', version: 'version', seed: 'seed', 'params.biome': 'params.biome', 'params.cell': 'params.cell' }).every(([k, set]) => ground.values?.[k]?.origin === 'terrain' && ground.values[k].in === 'terrain' && ground.values[k].level === 'field.level.json' &&
      ground.values[k].set === set && ground.values[k].gen === 'keel/biome:relief' && ground.values[k].version === '0.1.0' && ground.values[k].id === 'terrain' && ground.values[k].seed === 5 && ground.values[k].genSeed === 3) &&
    ground.values['params.biome'].value === 'marsh' && Object.keys(ground.values).length === 5, JSON.stringify(ground))
  check('gens: and a catalog generator\'s say in "gens"', Object.values(holly?.values ?? {}).every((v) => v.in === 'gens') && Object.values(listed.objects?.find((o) => o.id === 'gen:creek_bridges')?.values ?? {}).every((v) => v.in === 'gens'), JSON.stringify(holly?.values?.gen))
  check('gens: keel_object_find finds gen:holly_wood, and says why for one that isn\'t', /^found \d+ 2 \{"id": "gen:holly_wood"/.test(said[13] ?? '') && said[14] === 'missing no object gen:nope is in the game at this tick: `objects` lists them', said.slice(13, 15).join('\n'))

  // --- Pick, sel and frame on generated geometry. ---
  const spots = drive(P, ['spot holly_wood 0', 'spot holly_wood 3', 'spot creek_bridges 0'])
  const spot = (i) => spots[i]?.split(' ').slice(3).map(Number)
  const picks = drive(P, [`? ${spot(0).join(' ')}`, `? ${spot(1).join(' ')}`, `? ${spot(2).join(' ')}`, '? 250 4', 'sel gen:holly_wood', 'sel gen:creek_bridges', 'frame gen:creek_bridges', 'frame gen:holly_wood'])
  check('gens: ? X Y on a plant says gen:holly_wood, its row and which plant', pick(picks[0]).object === 'gen:holly_wood' && pick(picks[0]).table === 'gen' && pick(picks[0]).row === 2 && pick(picks[0]).instance === 0 && pick(picks[1]).object === 'gen:holly_wood' && pick(picks[1]).instance === 3, picks.slice(0, 2).join('\n') + spots.join('\n'))
  check('gens: on a span, gen:creek_bridges and its span', pick(picks[2]).object === 'gen:creek_bridges' && pick(picks[2]).row === 1 && pick(picks[2]).instance === 0, picks[2])
  check('gens: on bare ground, gen:terrain, piece 0 its ground', pick(picks[3]).object === 'gen:terrain' && pick(picks[3]).row === 0 && [0, 1].includes(pick(picks[3]).instance), picks[3])
  check('gens: a pick says where in the level a generator is: terrain from the level\'s "terrain", a plant from "gens"', pick(picks[3]).origin === 'terrain' && pick(picks[3]).in === 'terrain' && pick(picks[3]).level === 'field.level.json' &&
    pick(picks[0]).origin === 'generator' && pick(picks[0]).in === 'gens' && pick(picks[0]).level === 'field.level.json', [picks[3], picks[0]].join('\n'))
  check('gens: sel gen:holly_wood outlines its plants, inside the wood', /^sel gen:holly_wood outlined \d+ box/.test(picks[4] ?? '') && Number(picks[4].split(' ')[3]) > 50 && picks[4].split(' ').slice(5).map(Number).every((v, i) => i % 2 === 0 ? v >= 0 && v <= 120 : v >= 0 && v <= 104), picks[4])
  check('gens: sel gen:creek_bridges outlines its spans', /^sel gen:creek_bridges outlined \d+ box/.test(picks[5] ?? '') && Number(picks[5].split(' ')[3]) > 5 && Number(picks[5].split(' ')[5]) >= 128, picks[5])
  const fb = (line) => line?.split(' ').slice(3).map(Number) ?? []
  check('gens: cam frame gen:ID boxes its triangles alone (keel_view_only): the spans in the creek, the plants in the wood', picks[6]?.startsWith('frame gen:creek_bridges box') && fb(picks[6])[0] >= 16 && fb(picks[6])[3] <= 32 && picks[7]?.startsWith('frame gen:holly_wood box') && fb(picks[7])[0] >= 0 && fb(picks[7])[3] <= 15 && fb(picks[7])[4] > 0.5, picks.slice(6, 8).join('\n'))

  // --- Digests: generators are drawn, never played. With them and without, C++ and TS, and the stand-in's. ---
  const withGens = [replayDigest('field.mol'), replayDigest('field.mol', ['--engine', 'ts'])]
  writeFileSync(join(dir, 'bare.mol'), readFileSync(join(dir, 'field.mol'), 'utf8').replace('field.level.json', 'bare.level.json'))
  const bare = JSON.parse(canon)
  delete bare.gens
  delete bare.terrain
  writeFileSync(join(dir, 'bare.level.json'), JSON.stringify(bare, null, 2) + '\n')
  const without = [replayDigest('bare.mol'), replayDigest('bare.mol', ['--engine', 'ts'])]
  check('gens: a level with generators plays to the same digest as without them, in C++ and in TS', withGens[0] !== null && withGens[0] === without[0] && withGens[1] === without[1] && withGens[0] === withGens[1], JSON.stringify([withGens, without]))
  check('gens: and the play build\'s digest is that one, at tick 0 and 120', said[15] === `tick 0 ${drive(P, ['d'])[0]?.split(' ')[2]}` && drive(P, ['n 120', 'd'])[0] === `tick 120 ${withGens[0]}`, JSON.stringify([said[15], withGens[0]]))

  // --- Re-roll: a new scene seed draws each again; a lock and a static bake keep theirs. ---
  const rolled = drive(P, ['seed 9', 'pixels', 'draw', 'seed 5', 'pixels', 'n 120', 'd'])
  check('gens: seed 9 draws every generator from a new seed: other pixels', rolled[0] === 'seeded 9' && rolled[1] !== startPixels && !rolled.slice(2, 5).some((l) => handed.includes(l)), rolled.slice(0, 5).join('\n'))
  check('gens: seed 5 again draws the same pixels as at the start, and the digest is still the game\'s', rolled[7] === startPixels && rolled[8] === `tick 120 ${withGens[0]}`, JSON.stringify(rolled.slice(6)))
  edit({ op: 'seed', seed: 5 })  // The level in its canonical form, as every edit writes it.
  const beforeLocks = readFileSync(level, 'utf8')
  const locks = [edit('lock gen:holly_wood'), edit('lock gen:terrain'), edit('bake gen:creek_bridges static')]
  const lockedLevel = JSON.parse(readFileSync(level, 'utf8'))
  check('gens: lock gen:ID keeps its scene seed, a static bake fixes the seed it draws from, each with its inverse', locks.every((l) => l?.ok === true) && locks[0].inverse.op === 'unlock' && locks[2].inverse.op === 'put' &&
    JSON.stringify(lockedLevel.gens.find((g) => g.id === 'holly_wood').locked) === '{"seed":5}' && JSON.stringify(lockedLevel.terrain.locked) === '{"seed":5}' && lockedLevel.gens.find((g) => g.id === 'creek_bridges').from?.genSeed === 1 && lockedLevel.gens.find((g) => g.id === 'creek_bridges').from?.version === 'molten-gen@2', JSON.stringify(locks))
  check('gens: and the level still checks', json(run('level', 'check', 'field.level.json', '--entry', 'field.mol', '--json'))?.ok === true)
  const kept = drive(P, [`level ${level}`, 'pixels', 'draw', 'seed 9', 'pixels', 'draw', 'objects'])
  check('gens: live, locked and baked draw what they drew at seed 5, at seed 9 too: the same pixels', kept[0] === 'Took the level: it plays from tick 0 at the next g' && kept[1] === startPixels && kept[7] === startPixels, JSON.stringify([kept[1], kept[7], startPixels]))
  check('gens: and their seeds don\'t move: what each draws from is the one it drew at seed 5', ['terrain', 'creek_bridges', 'holly_wood'].every((id) => {
    const a = kept.slice(2, 6).find((l) => l.startsWith(`gen ${id} `)), b = kept.slice(8, 12).find((l) => l.startsWith(`gen ${id} `))
    return a?.replace(/origin \w+/, '') === handed.find((l) => l.startsWith(`gen ${id} `))?.replace(/origin \w+/, '') && a === b
  }), kept.join('\n'))
  const after = JSON.parse(kept[12]?.slice(8) ?? '{}').objects ?? []
  check('gens: objects says origin locked for a lock and baked for a bake, with its from', after.find((o) => o.id === 'gen:holly_wood')?.values?.gen?.origin === 'locked' && after.find((o) => o.id === 'gen:terrain')?.values?.seed?.origin === 'locked' && after.find((o) => o.id === 'gen:terrain')?.values?.seed?.in === 'terrain' &&
    after.find((o) => o.id === 'gen:creek_bridges')?.values?.seed?.origin === 'baked' && after.find((o) => o.id === 'gen:creek_bridges')?.values?.seed?.from?.genSeed === 1, JSON.stringify(after.slice(1).map((o) => o.values?.seed)))
  const undo = [edit(locks[2].inverse), edit(locks[1].inverse), edit(locks[0].inverse)]
  check('gens: and the inverses put the level back byte for byte', undo.every((u) => u?.ok) && readFileSync(level, 'utf8') === beforeLocks, JSON.stringify(undo))

  for (const target of ['generator', 'terrain']) {
    for (const version of ['molten-gen@1', undefined, 'molten-gen@99']) {
      const bad = structuredClone(lockedLevel)
      const row = target === 'terrain' ? bad.terrain : bad.gens.find((g) => g.id === 'creek_bridges')
      delete row.locked
      row.from = { genSeed: 1, seed: 5, ...(version === undefined ? {} : { version }) }
      const file = join(dir, `bad-${target}-${version ?? 'missing'}.level.json`)
      writeFileSync(file, JSON.stringify(bad))
      const checked = run('level', 'check', file, '--entry', 'field.mol', '--json')
      const said = drive(P, ['n 3', 'd', `level ${file}`, 'd'])
      const ticks = said.filter((line) => line.startsWith('tick '))
      check(`gens: ${target} rejects ${version ?? 'missing'} provenance in CLI and live without changing state`, checked.status !== 0 && checked.stdout.includes('molten-gen@1') && checked.stdout.includes('re-Bake from source') && said.some((line) => line.startsWith('Refused the level:') && line.includes('molten-gen@1') && line.includes('re-Bake from source')) && ticks.length === 2 && ticks[0] === ticks[1], checked.stdout + said.join('\n'))
    }
  }

  // --- Live: a changed seed, a moved region and a new generator reach the running game with `level FILE`. ---
  const before = drive(P, ['draw'])
  edit({ op: 'set-field', id: 'holly_wood', field: 'seed', value: 8 })
  edit({ op: 'place', id: 'reed_bed', gen: 'keel/flora:scatter', version: '0.1.0', seed: 2, region: 'creek', density: 300, params: { plant: 'reed' } })
  const live = drive(P, [`level ${level}`, 'draw', 'makes', 'objects'])
  check('gens: a changed seed and a placed generator are taken live: the holly is drawn again, and the reeds are there', live[0] === 'Took the level: it plays from tick 0 at the next g' && live.some((l) => /^gen reed_bed row 3 pieces [1-9]/.test(l)) &&
    live.find((l) => l.startsWith('gen holly_wood ')) !== before.find((l) => l.startsWith('gen holly_wood ')) && /"id": "gen:reed_bed"/.test(live.at(-1) ?? ''), live.slice(0, 7).join('\n'))
  writeFileSync(level, canon)

  // --- Versions: a kept version builds and runs its kept entry; one nothing keeps is refused live, as MOL0807 in check. ---
  const vdir = join(dir, 'engine')
  mkdirSync(join(vdir, 'catalog'), { recursive: true })
  copyFileSync(join(engine, 'catalog/catalog.json'), join(vdir, 'catalog/catalog.json'))
  for (const m of ['biome', 'flora', 'terrain']) {
    mkdirSync(join(vdir, 'packages', m, 'src'), { recursive: true })
    const g = JSON.parse(readFileSync(join(engine, 'packages', m, 'generators.json'), 'utf8'))
    if (m === 'terrain') g.generators[0].kept = [{ version: '0.0.9' }]
    writeFileSync(join(vdir, 'packages', m, 'generators.json'), JSON.stringify(g, null, 2))
  }
  copyFileSync(join(engine, 'packages/biome/src/biomes.ts'), join(vdir, 'packages/biome/src/biomes.ts'))
  const venv = { ...env, KEEL_CATALOG: join(vdir, 'catalog/catalog.json') }
  // The game sits in the fake engine, so the catalog found above it is that one (one above the level wins over KEEL_CATALOG).
  const vgamedir = join(vdir, 'game')
  mkdirSync(vgamedir, { recursive: true })
  const vrun = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: vgamedir, env: venv })
  const old = JSON.parse(canon)
  old.gens.find((g) => g.id === 'creek_bridges').version = '0.0.9'
  writeFileSync(join(vgamedir, 'old.level.json'), JSON.stringify(old, null, 2) + '\n')
  writeFileSync(join(vgamedir, 'old.mol'), readFileSync(join(dir, 'field.mol'), 'utf8').replace('field.level.json', 'old.level.json'))
  const oldCheck = (() => { try { return JSON.parse(vrun('level', 'check', 'old.level.json', '--entry', 'old.mol', '--json').stdout) } catch { return null } })()
  check('gens: a version generators.json keeps checks, with MOL0807 as a notice', oldCheck?.ok === true && oldCheck.diagnostics?.some((d) => d.code === 'MOL0807' && d.severity === 'notice'), JSON.stringify(oldCheck))
  const vplay = vrun('build', '--target', 'cpp', '--play', 'old.mol', '-o', join(dir, 'vplay'), '--json')
  const vgame = (() => { try { return readFileSync(join(dir, 'vplay/molten_game.hpp'), 'utf8') } catch { return '' } })()
  check('gens: its build knows the kept version and the entry that makes it', vplay.status === 0 && vgame.includes('{"keel/terrain:bridges", "0.0.9", "bridgeSpans", true}'), vplay.stdout.slice(0, 300) + vgame.slice(0, 0))
  standIn(join(dir, 'vplay'))
  const gone = JSON.parse(canon)
  gone.gens.find((g) => g.id === 'creek_bridges').version = '0.0.1'
  writeFileSync(join(vgamedir, 'gone.level.json'), JSON.stringify(gone, null, 2) + '\n')
  const vsaid = drive(join(dir, 'vplay'), ['draw', `level ${join(vgamedir, 'gone.level.json')}`, 'draw'])
  check('gens: and it runs: the 0.0.9 bridges are made by bridgeSpans, as 0.1.0\'s are', vsaid.some((l) => /^gen creek_bridges row 1 pieces [1-9]/.test(l)), vsaid.join('\n'))
  check('gens: a version nothing keeps is refused live, as it\'s MOL0807 in check', /^Refused the level: generator creek_bridges is keel\/terrain:bridges version 0\.0\.1, and this build makes it only at 0\.0\.9, the version its level pinned when it was built \(MOL0807\)/.test(vsaid.find((l) => l.startsWith('Refused')) ?? '') &&
    vrun('level', 'check', 'gone.level.json', '--entry', 'old.mol', '--json').status !== 0, vsaid.join('\n'))

  // --- A shipping build of a level with none has no generator code; one with some draws them too. ---
  const ship = run('build', '--target', 'cpp', 'bare.mol', '-o', join(dir, 'ship'), '--json')
  const shipWorld = (() => { try { return readFileSync(join(dir, 'ship/molten_world.hpp'), 'utf8') } catch { return '' } })()
  check('gens: a shipping build of a level with no generators has no generator code', ship.status === 0 && shipWorld.length > 0 && !shipWorld.includes('MOLTEN_LEVEL_GENS') && !shipWorld.includes('draw_gens'), ship.stdout.slice(0, 300))
  const shipGens = run('build', '--target', 'cpp', 'field.mol', '-o', join(dir, 'shipgens'), '--json')
  const sgWorld = (() => { try { return readFileSync(join(dir, 'shipgens/molten_world.hpp'), 'utf8') } catch { return '' } })()
  check('gens: a shipping build of a level with them hands them over ungated', shipGens.status === 0 && sgWorld.includes('level_draw_gen(level_gens()[i], i, [](size_t) { return true; })'), shipGens.stdout.slice(0, 300))
}
