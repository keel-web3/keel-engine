// Data tables (M21): `from`, `molten table`, the object editor's edit ops and a derived kind's tunables. run.mjs calls
// this with its check(); each part says what it proves.
import { spawnSync } from 'node:child_process'
import { copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { compare } from './compare.mjs'

export default async function tables({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'tables')
  rmSync(root, { recursive: true, force: true })
  mkdirSync(root, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const dir = join(here, 'tables')

  // --- Stage 1: `from` is written out before anything is checked, so a derived kind builds as the hand copy does. ---
  {
    const from = join(dir, 'from/game.mol'), hand = join(dir, 'hand/game.mol')
    check('from: the game and its hand copy check clean, shared and on the GBC', [from, hand].every((f) => run('check', f, '--json').status === 0 && run('check', f, '--target', 'gbc', '--json').status === 0), run('check', from, '--json').stdout.slice(0, 400))
    check('from: fmt keeps `from` and the override lines as written', run('fmt', from, '--check').status === 0)
    const outline = run('outline', 'Medic', from).stdout
    check('from: outline shows the kind written out: inherited, overridden and replaced members', outline.startsWith('kind Medic from Marine\n') && outline.includes('var hp: u8 = 30 * 2') && outline.includes('var speed: f64 = UNIT_SPEED * (1.5 + UNIT_SPEED)') && outline.includes('let worth = f64(hp) * 2.0'), outline)
    const results = compare(bin, join(dir, 'from'), join(dir, 'hand'), join(root, 'identity'))
    for (const r of results) {
      check(`from: ${r.build} builds both copies`, r.built, r.why)
      check(`from: ${r.build} is the hand copy's bytes, but for where each line was written`, r.built && r.differ.length === 0 && r.files > 0, JSON.stringify(r))
    }
    check('from: the GBC cut\'s C is the hand copy\'s, byte for byte', results.find((r) => r.build === 'gbc --c-only')?.provenance.length === 0)
    const rec = join(dir, 'recipe.mol')
    const parts = (name) => json(run('parts', name, rec, '--seed', '3', '--json'))?.parts?.map((p) => [p.path, p.digest, p.parent, p.tags.join()].join(':')).join(' ')
    check('from: a recipe from another makes the hand copy\'s parts', run('check', rec, '--json').status === 0 && parts('big_box') && parts('big_box') === parts('hand_box') && parts('big_box') !== parts('box'), [parts('big_box'), parts('hand_box')].join(' | '))
    const mm = join(dir, 'mm/game.mol')
    check('from: a base in a used module, its names read where it was written, and a state from a state', run('check', mm, '--json').status === 0 && run('outline', 'Marine', mm).stdout.includes('var hp: u8 = BASE_HP + BONUS') && run('outline', 'replay', mm).stdout.includes('var turns: u32 = 5'), run('check', mm, '--json').stdout.slice(0, 300))
  }

  // --- Stage 2: `molten table` (molten-table@1), each value with where it comes from. ---
  {
    const units = join(compiler, 'examples/units/units.mol')
    const t = json(run('table', units, '--json'))
    const kind = (d, name) => d?.kinds?.find((k) => k.name === name)
    const field = (d, k, name) => kind(d, k)?.fields?.find((f) => f.name === name)
    check('table: the example lists its kinds, each with its base, chain and what derives from it', t?.schema === 'molten-table@1' && JSON.stringify(t.kinds.map((k) => k.name)) === '["Barracks","Academy","Soldier","Marine","Firebat","Stim","Plating"]' && kind(t, 'Firebat').from === 'Soldier' && JSON.stringify(kind(t, 'Soldier').derived) === '["Marine","Firebat"]' && kind(t, 'Soldier').from === null, JSON.stringify(t)?.slice(0, 400))
    const hp = field(t, 'Firebat', 'hp')
    check('table: an override says how, line by line, over what it inherits, and works out the value', hp?.origin === 'override' && hp.in === 'Firebat' && JSON.stringify(hp.ops.map((o) => [o.how, o.text])) === '[["mul","hp *= 2"],["clamp","hp in 1..90"]]' && hp.base === 'UNIT_HP' && hp.text === 'clamp(UNIT_HP * 2, 1, 90)' && hp.value === 80 && hp.type === 'u8', JSON.stringify(hp))
    check('table: and the const it reads, with its tunable key and proven range', JSON.stringify(hp?.reads) === '[{"name":"UNIT_HP","key":"units.UNIT_HP","tunable":true,"range":{"low":0,"high":127,"from":"proven"}}]', JSON.stringify(hp?.reads))
    const cost = field(t, 'Marine', 'cost')
    check('table: an inherited value names the kind that wrote it', cost?.origin === 'base' && cost.in === 'Soldier' && cost.value === 50 && JSON.stringify(cost.range) === '{"low":0,"high":65535,"from":"type"}' && field(t, 'Marine', 'hp')?.value === 45, JSON.stringify(cost))
    check('table: a tech link is a field that refers to a kind', field(t, 'Firebat', 'needs')?.refers === 'Academy' && field(t, 'Stim', 'unit')?.refers === 'Marine' && field(t, 'Plating', 'upgrades')?.refers === 'Firebat' && field(t, 'Barracks', 'needs')?.refers === null, JSON.stringify(field(t, 'Firebat', 'needs')))
    check('table: the tree runs from each root', JSON.stringify(t?.tree?.map((r) => [r.kind, r.derived.map((d) => d.kind)])) === '[["Barracks",["Academy"]],["Soldier",["Marine","Firebat"]],["Stim",[]],["Plating",[]]]', JSON.stringify(t?.tree))
    const from = join(dir, 'from/game.mol')
    const m = json(run('table', from, 'Medic', '--json'))
    check('table: KIND gives that kind alone, its chain nearest first', m?.kinds?.length === 1 && JSON.stringify(m.kinds[0].chain) === '["Marine","Unit"]' && field(m, 'Medic', 'hp')?.value === 60 && JSON.stringify(field(m, 'Medic', 'hp').ops.map((o) => o.how)) === '["set","mul"]', JSON.stringify(m)?.slice(0, 400))
    const row = kind(m, 'Medic')?.rows?.[0]
    check('table: rows are the level\'s things of the kind, each value it sets with origin level', kind(m, 'Medic')?.rows?.length === 1 && row.key === 3 && JSON.stringify(row.at) === '[7,2]' && row.values.start_x?.value === 7 && row.values.start_x.origin === 'level' && row.values.start_x.set === 'at[0]', JSON.stringify(row))
    const nope = run('table', from, 'Nope', '--json')
    check('table: an unknown kind is MOL0605', nope.status === 1 && json(nope)?.diagnostics?.[0]?.code === 'MOL0605', nope.stdout.slice(0, 300))
    const text = run('table', from).stdout
    check('table: the text form shows each kind written out, and what it changes', text.startsWith('kind Unit\n') && text.includes('kind Marine from Unit\n') && text.includes('  var hp: u8 = UNIT_HP + 5  (changed here)'), text.slice(0, 400))
  }

  // --- Stage 3: the object editor's edits, each undone byte for byte by its inverse, and the inverse's own inverse. ---
  {
    const game = join(root, 'edits')
    cpSync(join(dir, 'from'), game, { recursive: true })
    const entry = join(game, 'game.mol'), levelFile = join(game, 'tbl.level.json')
    const edit = (op) => json(run('edit', entry, JSON.stringify(op), '--json'))
    const files = () => readFileSync(entry, 'utf8') + '\0' + readFileSync(levelFile, 'utf8')
    const start = files()
    const trip = (label, op, after = () => true) => {
      const before = files()
      const r = edit(op)
      const changed = files()
      check(`edit: ${label}`, r?.ok === true && changed !== before && after(changed) && run('check', entry, '--json').status === 0 && run('fmt', entry, '--check').status === 0, JSON.stringify(r)?.slice(0, 400) + changed.slice(0, 0))
      const u = edit(r?.inverse ?? {})
      check(`edit: ${label}: its inverse gives back the bytes`, u?.ok === true && files() === before, JSON.stringify(u)?.slice(0, 300))
      const again = edit(u?.inverse ?? {})
      check(`edit: ${label}: and the inverse's inverse does it again`, again?.ok === true && files() === changed, JSON.stringify(again)?.slice(0, 300))
      edit(again?.inverse ?? {})
      return files() === before
    }
    const src = () => readFileSync(entry, 'utf8')
    trip('copy-as-custom makes a kind from its base, with nothing changed yet', { op: 'copy-as-custom', from: 'Marine', name: 'Ghost' }, (s) => s.includes('\ncore kind Marine from Unit {\n  hp += 5\n  speed *= 1.5 + UNIT_SPEED\n  worth = f64(hp) * 2.0\n}\n\nextra kind Ghost from Marine {\n}\n'))
    edit({ op: 'copy-as-custom', from: 'Marine', name: 'Ghost' })
    const ghost = json(run('table', entry, 'Ghost', '--json'))?.kinds?.[0]
    check('edit: the copy is its base\'s table, every value inherited', ghost?.from === 'Marine' && ghost.fields.find((f) => f.name === 'hp')?.value === 45 && ghost.fields.every((f) => f.origin === 'base'), JSON.stringify(ghost)?.slice(0, 300))
    trip('remove-kind takes a kind away', { op: 'remove-kind', kind: 'Ghost' }, (s) => !s.includes('Ghost'))
    trip('set-field on a field a kind writes itself changes its value', { op: 'set-field', kind: 'Unit', field: 'armor', value: '2' }, (s) => s.includes('  var armor: u8 = 2\n'))
    trip('set-field on an override line changes it', { op: 'set-field', kind: 'Marine', field: 'hp', how: 'add', value: 7 }, (s) => s.includes('  hp += 7\n'))
    trip('set-field on an inherited value adds the line', { op: 'set-field', kind: 'Ghost', field: 'armor', value: '3' }, (s) => s.includes('extra kind Ghost from Marine {\n  armor = 3\n}'))
    trip('set-field mul', { op: 'set-field', kind: 'Firebat', field: 'speed', how: 'mul', value: '2' }, (s) => s.includes('  needs = Marine\n  speed *= 2\n'))
    const half = files()
    const cut = edit({ op: 'set-field', kind: 'Firebat', field: 'speed', how: 'mul', value: '0.5' })
    check('edit: an op that breaks a target section\'s cut is refused: the GBC\'s speed is a u8', cut?.ok === false && cut.diagnostics?.[0]?.code === 'MOL0302' && files() === half, JSON.stringify(cut)?.slice(0, 300))
    trip('set-field clamp', { op: 'set-field', kind: 'Medic', field: 'hp', how: 'clamp', value: '10..50' }, (s) => s.includes('  hp *= 2\n  hp in 10..50\n'))
    trip('set-field on a tech link', { op: 'set-field', kind: 'Ghost', field: 'needs', value: 'Firebat' }, (s) => s.includes('  needs = Firebat\n'))
    trip('reset-field takes every change to a field back to its base', { op: 'reset-field', kind: 'Firebat', field: 'hp' }, (s) => s.includes('extra kind Firebat from Unit {\n  armor = 1\n'))
    trip('reset-field of one how', { op: 'reset-field', kind: 'Medic', field: 'hp', how: 'mul' }, (s) => s.includes('  hp = 30\n\n  rule walk'))
    const plain = src()
    writeFileSync(entry, plain.replace('  worth = f64(hp) * 2.0\n', '  let worth = f64(hp) * 2.0\n'))
    trip('reset-field of a whole redeclaration', { op: 'reset-field', kind: 'Marine', field: 'worth', how: 'whole' }, (s) => !s.includes('worth = f64(hp) * 2.0'))
    writeFileSync(entry, plain)
    trip('rename a kind, its bases, its tech link and the level\'s things', { op: 'rename', kind: 'Marine', name: 'Trooper' }, (s) => s.includes('core kind Trooper from Unit {') && s.includes('extra kind Medic from Trooper {') && s.includes('extra kind Ghost from Trooper {') && s.includes('type Tech = none | Barracks | Trooper | Firebat | Medic') && s.includes('needs = Trooper') && s.includes('kind Trooper whole from Unit') && s.includes('"kind": "Trooper", "key": 1') && !/(kind|from|needs =) Marine\b|"Marine"/.test(s))
    const before = files()
    const bad = edit({ op: 'set-field', kind: 'Ghost', field: 'needs', how: 'add', value: '1' })
    check('edit: an op that would break the game is refused, untouched', bad?.ok === false && bad.diagnostics?.some((d) => d.code === 'MOL1004') && files() === before, JSON.stringify(bad)?.slice(0, 300))
    const taken = edit({ op: 'rename', kind: 'Marine', name: 'Firebat' })
    check('edit: a rename to a name taken is refused', taken?.ok === false && files() === before, JSON.stringify(taken)?.slice(0, 300))
    const placed = edit({ op: 'set-field', kind: 'Marine', key: 1, field: 'owner', value: 2 })
    check('edit: a set-field with a key is still the level\'s', placed?.ok === true && readFileSync(entry, 'utf8') === before.split('\0')[0] && readFileSync(levelFile, 'utf8').includes('"owner": 2'), JSON.stringify(placed)?.slice(0, 300))
    const back = edit(placed?.inverse ?? {})
    check('edit: and its inverse too', files() === before, JSON.stringify(back)?.slice(0, 300) + readFileSync(levelFile, 'utf8').slice(0, 600))
    edit({ op: 'remove-kind', kind: 'Ghost' })
    check('edit: every edit undone gives the game back', files() === start)

    // The graph: from edges, tech links, and what a derived kind inherits unchanged.
    edit({ op: 'copy-as-custom', from: 'Marine', name: 'Ghost' })
    const g = json(run('graph', entry, '--json'))
    const edge = (from, to, type) => g?.edges?.find((e) => e.from === from && e.to === to && e.type === type)
    check('graph: a from edge from each derived kind to its base', g?.edgeTypes?.includes('from') && edge('Marine', 'Unit', 'from') && edge('Medic', 'Marine', 'from') && edge('Ghost', 'Marine', 'from'), JSON.stringify(g?.edges?.filter((e) => e.type === 'from')))
    check('graph: a refers edge for a tech link, naming its field', g?.edgeTypes?.includes('refers') && edge('Firebat', 'Marine', 'refers')?.field === 'needs' && edge('Unit', 'Barracks', 'refers') === undefined, JSON.stringify(g?.edges?.filter((e) => e.type === 'refers')))
    const walk = g?.nodes?.find((n) => n.id === 'Marine.rule.walk')
    check('graph: an inherited rule is a node of the derived kind, saying where it comes from', walk?.inherited === 'Unit.rule.walk' && g.nodes.find((n) => n.id === 'Medic.rule.walk')?.inherited === undefined, JSON.stringify(walk))
    edit({ op: 'remove-kind', kind: 'Ghost' })
  }

  // --- Stage 4: live. A derived kind's value is an expression on the const it reads, so a play build's `v` moves the
  // base and every kind made from it, as a rebuild with that value would. ---
  {
    const live = join(root, 'live')
    cpSync(join(dir, 'from'), live, { recursive: true })
    const entry = join(live, 'game.mol')
    const b = run('build', '--target', 'cpp', '--play', entry, '-o', join(live, 'cpp'))
    const ts = run('build', '--target', 'ts', '--play', entry, '-o', join(live, 'ts'))
    let list = null
    try { list = JSON.parse(readFileSync(join(live, 'cpp/tunables.json'), 'utf8')) } catch {}
    const hp = list?.tunables?.find((t) => t.name === 'UNIT_HP')
    check('live: the const the derived kinds read is tunable in a play build', b.status === 0 && ts.status === 0 && hp && JSON.stringify(hp.range) === '{"low":0,"high":127,"from":"proven"}', JSON.stringify(hp) + b.stdout.slice(0, 300))
    copyFileSync(join(here, 'tunables/link_host.cpp'), join(live, 'cpp/link_host.cpp'))
    const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + join(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(live, 'cpp') })
    check('live: the play build compiles in a host', host.status === 0, host.stderr.slice(0, 400))
    const ticks = 120
    const rebuilt = (edit) => {
      const at = join(live, `rebuilt-${edit ? 'tuned' : 'source'}`)
      cpSync(join(dir, 'from'), at, { recursive: true })
      if (edit) writeFileSync(join(at, 'game.mol'), readFileSync(join(at, 'game.mol'), 'utf8').replace(...edit))
      writeFileSync(join(at, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'game.mol', seed: 1, frames: ticks, inputs: [] }))
      try { return JSON.parse(spawnSync(bin, ['replay', join(at, 'run.replay.json'), '--json'], { encoding: 'utf8', env }).stdout).digest } catch { return null }
    }
    const source = rebuilt(null), tuned = rebuilt(['const UNIT_HP: u8 = 40', 'const UNIT_HP: u8 = 60'])
    const lines = [`g ${ticks}`, 'd', 'v UNIT_HP 60', `g ${ticks}`, 'd'].join('\n') + '\n'
    const said = spawnSync(join(live, 'cpp/host'), ['--record'], { encoding: 'utf8', cwd: join(live, 'cpp'), input: lines }).stdout.trim().split('\n')
    const digests = said.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ')[2])
    check('live: the rebuilds differ', source && tuned && source !== tuned, JSON.stringify([source, tuned]))
    check('live: untuned, the play build plays as the source', digests[0] === source, JSON.stringify([digests, source]))
    check('live: v UNIT_HP gives a rebuild\'s digest: Unit, Marine and Firebat (an add, and a mul and clamp) all move', digests[1] === tuned, said.join('\n') + ' ' + tuned)
    const web = spawnSync(process.execPath, ['--no-warnings', join(here, 'tunables/drive.mjs'), join(live, 'ts')], { encoding: 'utf8', cwd: live, input: lines }).stdout.trim().split('\n')
    check('live: and TS the same', JSON.stringify(web.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ')[2])) === JSON.stringify(digests), web.join('\n'))
    // A literal in an override isn't a const: `hp += 5`'s 5 takes an edit and a rebuild.
    const t = json(run('table', entry, 'Marine', '--json'))
    const mhp = t?.kinds?.[0]?.fields?.find((f) => f.name === 'hp')
    check('live: the table says what a play build tunes: the const, not the override\'s literal', mhp?.reads?.length === 1 && mhp.reads[0].key === 'tbl.UNIT_HP' && mhp.reads[0].tunable === true, JSON.stringify(mhp))
  }

  // --- A field named after a C++ or C keyword (`var requires: Tech`, a tech link's natural name): the C++ build and the
  // GBC's C name it with a trailing `_`, so each compiles and plays; TS and every tool keep the Molten name. ---
  {
    const words = join(root, 'words')
    cpSync(join(dir, 'words'), words, { recursive: true })
    const entry = join(words, 'game.mol')
    check('words: a game with fields named after C++ and C keywords checks clean, shared and on the GBC', run('check', entry, '--json').status === 0 && run('check', entry, '--target', 'gbc', '--json').status === 0, run('check', entry, '--json').stdout.slice(0, 300))
    const cpp = run('build', '--target', 'cpp', entry, '-o', join(words, 'cpp'))
    const header = existsSync(join(words, 'cpp/words.hpp')) ? readFileSync(join(words, 'cpp/words.hpp'), 'utf8') : ''
    check('words: the C++ build names them with a trailing _', cpp.status === 0 && header.includes('std::vector<Tech> requires_;') && header.includes('uint8_t delete_{};') && header.includes('std::vector<uint16_t> concept_;') && header.includes('inline constexpr uint8_t alignas_ ='), header.slice(0, 600))
    writeFileSync(join(words, 'cpp/one.cpp'), '#include "molten_world.hpp"\n')
    const compiled = spawnSync('clang++', ['-std=c++20', '-fsyntax-only', '-w', '-I.', 'one.cpp'], { encoding: 'utf8', cwd: join(words, 'cpp') })
    check('words: and it compiles', compiled.status === 0, compiled.stderr.slice(0, 600))
    const play = run('build', '--target', 'cpp', '--play', entry, '-o', join(words, 'play'))
    copyFileSync(join(here, 'tunables/link_host.cpp'), join(words, 'play/link_host.cpp'))
    const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + join(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(words, 'play') })
    check('words: the play build compiles in a host, its tunable keeping the Molten name', play.status === 0 && host.status === 0 && /"key": *"words\.alignas"/.test(readFileSync(join(words, 'play/tunables.json'), 'utf8')), (play.stdout + host.stderr).slice(0, 600))
    writeFileSync(join(words, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'game.mol', seed: 1, frames: 60, inputs: [] }))
    const digest = (...engine) => { try { return JSON.parse(spawnSync(bin, ['replay', join(words, 'run.replay.json'), '--json', ...engine], { encoding: 'utf8', env }).stdout).digest } catch { return null } }
    const said = host.status === 0 ? spawnSync(join(words, 'play/host'), ['--record'], { encoding: 'utf8', cwd: join(words, 'play'), input: 'g 60\nd\n' }).stdout.trim().split('\n') : []
    const native = digest(), web = digest('--engine', 'ts')
    check('words: it plays, the same on C++ and TS', native && native === web && said.at(-1)?.split(' ')[2] === native, JSON.stringify([native, web, said.at(-1)]))
    const gbc = run('build', '--target', 'gbc', entry, '-o', join(words, 'gbc'), '--c-only')
    const c = existsSync(join(words, 'gbc/game.c')) ? readFileSync(join(words, 'gbc/game.c'), 'utf8') : ''
    check('words: the GBC\'s C names them with a trailing _ too', gbc.status === 0 && c.includes('uint8_t register_;') && c.includes('uint8_t volatile_;') && c.includes('uint8_t signed_;') && c.includes('r->volatile_ =') && !/\bregister;|\bvolatile;/.test(c), c.slice(0, 600))
    const lcc = join(process.env.GBDK_HOME ?? join(process.env.HOME ?? '', '.cache/gbdk-4.5.0'), 'bin/lcc')
    if (existsSync(lcc)) {
      const rom = run('build', '--target', 'gbc', entry, '-o', join(words, 'rom'))
      check('words: and GBDK builds the ROM', rom.status === 0, (rom.stdout + rom.stderr).slice(0, 600))
    }
  }

  // --- A level with the catalog's generators (sprint/gen-draw): the table, the table ops and the generators' own ops
  // (lock, unlock, bake) all go through `molten edit`, each undone by its inverse, and none disturbs the others. ---
  {
    const field = join(root, 'gens')
    mkdirSync(field, { recursive: true })
    for (const f of ['field.mol', 'field.level.json']) copyFileSync(join(here, 'gens', f), join(field, f))
    const entry = join(field, 'field.mol'), levelFile = join(field, 'field.level.json')
    writeFileSync(entry, readFileSync(entry, 'utf8') + '\nkind Barrel from Crate {\n  age = 5\n}\n')
    const genv = { ...env, KEEL_CATALOG: join(compiler, '../catalog/catalog.json') }
    const grun = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env: genv })
    const edit = (op) => json(grun('edit', entry, JSON.stringify(op), '--json'))
    const files = () => readFileSync(entry, 'utf8') + '\0' + readFileSync(levelFile, 'utf8')
    edit({ op: 'seed', seed: 5 })  // The level in its canonical form, as every edit writes it.
    const t = json(grun('table', entry, '--json'))
    const crate = t?.kinds?.find((k) => k.name === 'Crate')
    check('gens: the table of a game whose level places generators: its kinds, the from tree and the level\'s rows', JSON.stringify(t?.kinds?.map((k) => k.name)) === '["Crate","Barrel"]' && crate.rows.length === 1 && crate.rows[0].values.x?.value === 2 && JSON.stringify(t.tree) === '[{"kind":"Crate","module":"field","derived":[{"kind":"Barrel","module":"field","derived":[]}]}]', JSON.stringify(t)?.slice(0, 400))
    const trip = (label, op, after = () => true) => {
      const before = files()
      const r = edit(op)
      const changed = files()
      const u = edit(r?.inverse ?? {})
      const back = files() === before
      const again = edit(u?.inverse ?? {})
      const redo = files() === changed
      edit(again?.inverse ?? {})
      check(`gens: ${label}, and its inverse, and the inverse's inverse`, r?.ok === true && changed !== before && after(changed) && u?.ok === true && back && again?.ok === true && redo && files() === before, JSON.stringify([r, u])?.slice(0, 400))
    }
    trip('molten edit locks a generator', { op: 'lock', id: 'holly_wood' }, (s) => JSON.parse(s.split('\0')[1]).gens.find((g) => g.id === 'holly_wood').locked?.seed === 5)
    trip('a static bake', { op: 'bake', id: 'creek_bridges', mode: 'static' }, (s) => JSON.parse(s.split('\0')[1]).gens.find((g) => g.id === 'creek_bridges').from?.genSeed === 1)
    edit({ op: 'lock', id: 'holly_wood' })
    const locked = readFileSync(levelFile, 'utf8')
    const gens = (s) => JSON.stringify([JSON.parse(s).gens, JSON.parse(s).terrain, JSON.parse(s).regions])
    trip('copy-as-custom beside them', { op: 'copy-as-custom', from: 'Crate', name: 'Box' }, (s) => s.includes('kind Box from Crate {\n}') && gens(s.split('\0')[1]) === gens(locked))
    trip('set-field on a derived kind', { op: 'set-field', kind: 'Barrel', field: 'age', how: 'add', value: '2' }, (s) => s.includes('  age = 5\n  age += 2\n'))
    trip('rename renames the level\'s things and keeps its generators and their locks', { op: 'rename', kind: 'Crate', name: 'Chest' }, (s) => s.includes('kind Barrel from Chest {') && s.includes('"kind": "Chest", "key": 1') && gens(s.split('\0')[1]) === gens(locked))
    const g = json(grun('graph', entry, '--json'))
    check('gens: the graph of that game has the from edge and every kind, rule and inherited rule', g?.edges?.some((e) => e.from === 'Barrel' && e.to === 'Crate' && e.type === 'from') && g.nodes.some((n) => n.id === 'Crate.rule.grow') && g.nodes.find((n) => n.id === 'Barrel.rule.grow')?.inherited === 'Crate.rule.grow', JSON.stringify(g)?.slice(0, 400))
    check('gens: and the level still checks', json(grun('level', 'check', levelFile, '--entry', entry, '--json'))?.ok === true)
  }
}
