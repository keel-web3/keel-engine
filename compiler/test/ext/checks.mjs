// M19: the game side of editor extensions (keel-editor-ext@1). run.mjs calls this with its check(); each part says what it
// proves. The example is examples/ext/skirmish_debug, on examples/skirmish.
import { spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function ext({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'ext')
  rmSync(root, { recursive: true, force: true })
  mkdirSync(root, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const game = join(compiler, 'examples/skirmish/skirmish.mol')
  const example = join(compiler, 'examples/ext/skirmish_debug')
  const manifest = JSON.parse(readFileSync(join(example, 'keel-extension.json'), 'utf8'))
  const desktop = join(compiler, '../native/platform/desktop/src')

  // --- check and list: the example checks clean against its game, and list says what the game offers. ---
  const checked = json(run('ext', 'check', example, '--json'))
  check('ext: the example checks clean against examples/skirmish', checked?.ok === true && checked.extension === 'keel.skirmish-debug' && checked.plan?.extensions?.[0]?.feeds?.length === 3, JSON.stringify(checked)?.slice(0, 400))
  check('ext: check says it loads live, with no why', checked?.load === 'live' && checked.why === null && checked.plan?.extensions?.[0]?.load === 'live', JSON.stringify({ load: checked?.load, why: checked?.why }))
  const listed = json(run('ext', 'list', game, '--json'))
  const unit = listed?.kinds?.find((k) => k.name === 'Unit')
  check('ext: list gives each kind with its fields, what each is, its type and range', unit?.id === 'Unit#KEY' && unit.fields.map((f) => `${f.name}:${f.what}:${f.type}`).join(' ') === 'id:key:u32 owner:in:u8 start_x:in:f64 start_y:in:f64 hp_max:in:u8 x:var:f64 y:var:f64 hp:var:u8' && unit.fields.find((f) => f.name === 'hp').range?.high === 255, JSON.stringify(unit)?.slice(0, 400))
  check('ext: list gives the tunables with their ranges, the generators and the cameras', listed?.tunables?.map((t) => `${t.key}:${t.type}:${t.range?.from ?? null}`).join(' ') === 'skirmish.SPEED:f64:null skirmish.HEAL:u8:proven' && listed.generators?.length === 3 && Array.isArray(listed.cameras), JSON.stringify(listed?.tunables))
  check('ext: list says the sources, shapes, ops, arg types and link words', listed?.sources?.join() === 'value,column,count' && listed.shapes?.join() === 'box,line,label,grid' && listed.ops?.length === 10 && ['sel', 'v', 'feed', 'view', 'engine', 'ui', 'kit', 'seed'].every((w) => listed.linkWords?.includes(w)), JSON.stringify(listed?.linkWords))

  // --- Versioning: the golden lines, the README's block and list's lines are the same text. ---
  const golden = readFileSync(join(here, 'ext/keel-editor-ext@1.lines'), 'utf8')
  const readme = readFileSync(join(compiler, 'README.md'), 'utf8')
  const block = readme.split('\n## keel-editor-ext@1\n')[1]?.match(/```text\n([\s\S]*?)```/)?.[1]
  const fromList = (listed?.lines ?? []).map((l) => `${l.line}  =>  ${l.reply}  [${l.from}]`).join('\n') + '\n'
  check('ext: README has one keel-editor-ext@1 section', readme.split('\n## keel-editor-ext@1\n').length === 2)
  check('ext: the README block is the golden file, line for line', block === golden, block?.slice(0, 200))
  check('ext: molten ext list gives the golden lines', fromList === golden, fromList.slice(0, 200))
  check('ext: the golden file names only keel-editor-ext@1 (a new version is a new file)', readdirSync(join(here, 'ext')).filter((f) => f.endsWith('.lines')).join() === 'keel-editor-ext@1.lines')

  // --- Refusals: each manifest change below is refused with its code and the field it names. ---
  const variant = (name, change) => {
    const m = structuredClone(manifest)
    change(m.engine, m)
    const dir = join(root, 'm', name)
    mkdirSync(dir, { recursive: true })
    writeFileSync(join(dir, 'keel-extension.json'), JSON.stringify(m, null, 2))
    return dir
  }
  const refusals = []
  const refused = (name, change, code, field) => {
    const dir = variant(name, change)
    const r = run('ext', 'check', dir, '--entry', game, '--json')
    const d = json(r)?.diagnostics?.[0]
    if (d) refusals.push({ name, dir, code: d.code, field: d.field ?? '', line: d.span?.line })
    check(`ext: refused, ${name}: ${code} at ${field}`, r.status !== 0 && d?.code === code && d.field === field && d.span?.line > 0, `${r.status} ${JSON.stringify(json(r)?.diagnostics)?.slice(0, 300)}`)
  }
  refused('an unknown engine field', (e) => { e.colour = 1 }, 'MOL1101', 'engine.colour')
  refused('an unknown feed field', (e) => { e.feeds[0].evry = 2 }, 'MOL1101', 'engine.feeds[0].evry')
  refused('a feed with two sources', (e) => { e.feeds[0].count = { kind: 'Unit' } }, 'MOL1101', 'engine.feeds[0]')
  refused('a shape that is no shape', (e) => { e.views[0].shapes[0].shape = 'sphere' }, 'MOL1101', 'engine.views[0].shapes[0].shape')
  refused('an op that is no op', (e) => { e.commands[0].run[0].op = 'exec' }, 'MOL1101', 'engine.commands[0].run[0].op')
  refused('a string arg with no enum', (e) => { e.commands[0].args.speed = { type: 'string' } }, 'MOL1101', 'engine.commands[0].args.speed.enum')
  refused('an arg used that is not declared', (e) => { e.commands[0].run[0].value = { arg: 'fast' } }, 'MOL1101', 'engine.commands[0].run[0].value.arg')
  refused('another version', (e) => { e.api = 'keel-editor-ext@2' }, 'MOL1102', 'engine.api')
  refused('no version', (e) => { delete e.api }, 'MOL1101', 'engine.api')
  refused('a kind the game hasn\'t', (e) => { e.feeds[0].column.kind = 'Ship' }, 'MOL1103', 'engine.feeds[0].column.kind')
  refused('a field the kind hasn\'t', (e) => { e.views[0].shapes[2].field = 'mana' }, 'MOL1103', 'engine.views[0].shapes[2].field')
  refused('a tunable the game hasn\'t', (e) => { e.commands[0].run[0].tunable = 'skirmish.SPEEDY' }, 'MOL1103', 'engine.commands[0].run[0].tunable')
  refused('a view op naming a view it hasn\'t', (e) => { e.commands[2].run[0].name = 'nope' }, 'MOL1103', 'engine.commands[2].run[0].name')
  refused('a command outside engine.', (e) => { e.commands[0].id = 'skirmish.speed' }, 'MOL1104', 'engine.commands[0].id')
  refused('engine.v shadows v', (e) => { e.commands[0].id = 'engine.v' }, 'MOL1104', 'engine.commands[0].id')
  refused('engine.feed.x shadows feed', (e) => { e.commands[0].id = 'engine.feed.x' }, 'MOL1104', 'engine.commands[0].id')
  refused('engine.ui shadows M17\'s ui', (e) => { e.commands[0].id = 'engine.ui' }, 'MOL1104', 'engine.commands[0].id')
  refused('engine.kit shadows M18 UI kits', (e) => { e.commands[0].id = 'engine.kit' }, 'MOL1104', 'engine.commands[0].id')
  refused('a space that is no space', (e) => { e.views[0].shapes[0].space = 'moon' }, 'MOL1101', 'engine.views[0].shapes[0].space')
  refused('level space off the ground', (e) => { e.views[0].shapes[0].plane = 'xy'; e.views[0].shapes[0].space = 'level' }, 'MOL1101', 'engine.views[0].shapes[0].space')
  refused('engine.ext shadows the live load', (e) => { e.commands[0].id = 'engine.ext.load' }, 'MOL1104', 'engine.commands[0].id')
  refused('every 0 frames', (e) => { e.feeds[1].every = 0 }, 'MOL1105', 'engine.feeds[1].every')
  refused('a u8 tunable set to 300', (e) => { e.commands[0].run[0] = { op: 'tune', tunable: 'skirmish.HEAL', value: 300 } }, 'MOL1105', 'engine.commands[0].run[0].value')
  refused('an inspector range past its type', (e) => { e.inspectors[0].fields[1].range = [0, 300] }, 'MOL1105', 'engine.inspectors[0].fields[1].range')
  refused('an arg range past the tunable\'s', (e) => { e.commands[0].run[0] = { op: 'tune', tunable: 'skirmish.HEAL', value: { arg: 'speed' } }; e.commands[0].args.speed = { type: 'integer', min: 0, max: 900 } }, 'MOL1105', 'engine.commands[0].run[0].value')
  {
    const dir = variant('twice', () => {})
    const text = readFileSync(join(dir, 'keel-extension.json'), 'utf8').replace('"api": "keel-editor-ext@1",', '"api": "keel-editor-ext@1", "api": "keel-editor-ext@1",')
    writeFileSync(join(dir, 'keel-extension.json'), text)
    const d = json(run('ext', 'check', dir, '--entry', game, '--json'))?.diagnostics?.[0]
    check('ext: refused, a name given twice: MOL1101', d?.code === 'MOL1101' && /twice/.test(d.message), JSON.stringify(d)?.slice(0, 300))
  }

  // --- The build: every play build carries the facts and reader; --ext adds its plan and extensions.json, nothing else. ---
  const plain = join(root, 'play'), withExt = join(root, 'play-ext')
  const b0 = run('build', '--target', 'cpp', '--play', game, '-o', plain, '--json')
  const b1 = run('build', '--target', 'cpp', '--play', game, '-o', withExt, '--ext', example, '--json')
  check('ext: a play build with --ext says where extensions.json is', b0.status === 0 && b1.status === 0 && json(b1)?.extensions?.endsWith('extensions.json') && !('extensions' in (json(b0) ?? {})), b1.stdout.slice(0, 300) + b1.stderr)
  check('ext: build --json says how many seconds it took', typeof json(b0)?.seconds === 'number' && json(b0).seconds >= 0 && Object.keys(json(b0))[1] === 'seconds', b0.stdout.slice(0, 200))
  const files = (d) => readdirSync(d).sort().join(' ')
  check('ext: every play build has molten_ext_link.hpp; --ext adds extensions.json and nothing else', files(plain).includes('molten_ext_link.hpp') && files(withExt) === files(plain).split(' ').concat(['extensions.json']).sort().join(' '), files(withExt))
  const same = readdirSync(plain).filter((f) => f !== 'molten_ext_link.hpp').every((f) => readFileSync(join(plain, f)).equals(readFileSync(join(withExt, f))))
  const planLine = (d) => readFileSync(join(d, 'molten_ext_link.hpp'), 'utf8').split('\n').filter((l) => !l.startsWith('inline constexpr const char* kPlan = ')).join('\n')
  check('ext: every other file is byte for byte the same, and the header differs only in kPlan', same && planLine(plain) === planLine(withExt))
  const header = readFileSync(join(withExt, 'molten_ext_link.hpp'), 'utf8')
  check('ext: the header reads the tables through the walker and nothing else of the game', header.includes('molten_game::tables(') && !/\bone_frame\b|\bnew_game\b|\bw\.\w+\s*=[^=]/.test(header))
  check('ext: the header holds the manifest\'s text as escaped C strings, never raw', !/R"/.test(header) && header.includes('inline constexpr const char* kFacts = "'))
  {
    const dir = variant('closes', (e) => { e.views[0].title = ')MOLTENEXT" ; int x = (' })
    const r = run('build', '--target', 'cpp', '--play', game, '-o', join(root, 'closes'), '--ext', dir, '--json')
    copyFileSync(join(here, 'ext/ext_host.cpp'), join(root, 'closes', 'ext_host.cpp'))
    const c = spawnSync('clang++', ['-std=c++20', '-fsyntax-only', '-w', '-I.', `-I${desktop}`, 'ext_host.cpp'], { encoding: 'utf8', cwd: join(root, 'closes') })
    check('ext: a title that would close a raw string builds as text', r.status === 0 && c.status === 0, c.stderr.slice(0, 400))
  }
  for (const [why, args] of [['without --play', ['build', '--target', 'cpp', game, '-o', join(root, 'ship'), '--ext', example]], ['for wasm', ['build', '--target', 'wasm', '--play', game, '-o', join(root, 'w'), '--ext', example]], ['for ts', ['build', '--target', 'ts', '--play', game, '-o', join(root, 't'), '--ext', example]]]) {
    const r = run(...args, '--json')
    check(`ext: --ext is refused ${why}`, r.status !== 0 && !existsSync(join(root, 'ship', 'extensions.json')), r.stdout.slice(0, 200))
  }
  const twice = run('build', '--target', 'cpp', '--play', game, '-o', join(root, 'twice'), '--ext', example, '--ext', example, '--json')
  check('ext: the same extension twice in one build clashes (MOL1106)', twice.status !== 0 && json(twice)?.diagnostics?.[0]?.code === 'MOL1106', twice.stdout.slice(0, 300))

  // --- inspect: each field's type, range, live source and edit. ---
  const inspected = json(run('ext', 'inspect', game, 'Unit', '--ext', example, '--json'))
  const fields = inspected?.inspectors?.[0]?.fields ?? []
  const by = (n) => fields.find((f) => f.field === n || f.tunable === n)
  check('ext: inspect: a var shows live from the feed and takes no edit', by('hp')?.live?.from === 'feed' && by('hp').live.feed === 'units' && by('hp').edit === null && by('hp').range?.high === 255, JSON.stringify(by('hp')))
  check('ext: inspect: an in field narrows its range and edits through molten edit set-field', by('hp_max')?.range?.low === 1 && by('hp_max').range.high === 99 && by('hp_max').range.from === 'extension' && by('hp_max').edit?.via === 'molten edit' && by('hp_max').edit.op?.op === 'set-field' && by('hp_max').live?.from === 'objects', JSON.stringify(by('hp_max')))
  check('ext: inspect: a tunable edits through v', by('skirmish.SPEED')?.edit?.line === 'v skirmish.SPEED VALUE' && by('skirmish.SPEED').value === 0.25, JSON.stringify(by('skirmish.SPEED')))
  const noKind = run('ext', 'inspect', game, 'Ship', '--ext', example, '--json')
  check('ext: inspect of a kind the game hasn\'t is refused', noKind.status !== 0, noKind.stdout.slice(0, 200))

  // --- The stand-in host, with and without the extension: feeds, views, engine commands, and pixels with every view off. ---
  const host = (dir) => {
    copyFileSync(join(here, 'ext/ext_host.cpp'), join(dir, 'ext_host.cpp'))
    const c = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', `-I${desktop}`, 'ext_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: dir })
    return c.status === 0 ? null : c.stderr.slice(0, 800)
  }
  check('ext: the stand-in host compiles with the extension', host(withExt) === null, host(withExt))
  check('ext: and without one, on the host\'s own defaults', host(plain) === null, host(plain))
  const play = (dir, lines) => spawnSync(join(dir, 'host'), [], { encoding: 'utf8', cwd: dir, input: lines.join('\n') + '\n' }).stdout.trim().split('\n')
  const parse = (l) => { try { return JSON.parse(l.slice(l.indexOf('{'))) } catch { return null } }
  const engine = (run, command, args) => `engine ${JSON.stringify({ command, run, args })}`
  const script = ['draw 256 192', 'feed', 'view', 'feed on units', 'feed on unit-count', 'feed on tower-shots', 'f 30', 'feed off units', 'view on units', 'view on grid', 'f', 'draw 256 192', 'view off units', 'view off grid', 'draw 256 192',
    engine(1, 'engine.skirmish.speed', { speed: 0.5 }), engine(2, 'engine.skirmish.speed', { speed: 5 }), engine(3, 'engine.skirmish.focus', { id: 'Unit#1' }), engine(4, 'engine.skirmish.focus', { id: 'Unit#1\nseed 9' }), engine(5, 'engine.nope', {}),
    engine(6, 'engine.skirmish.debug', { on: true }), engine(7, 'engine.skirmish.reseed', { seed: 5, x: 1 }), engine(8, 'engine.skirmish.speed', { speed: '0.5' }), 'engine {"command": "engine.skirmish.speed", "run": 9', 'f', 'view bogus', 'feed on nope', 'f']
  const said = play(withExt, script)
  const bare = play(plain, script)
  const pictures = (out) => out.filter((l) => l.startsWith('picture ')).map(parse)
  const [off0, on, off1] = pictures(said)
  check('ext: a view that is on paints pixels', on?.painted > 0 && on.digest !== off0?.digest, JSON.stringify(on))
  check('ext: with every view off, the picture is the build without the extension\'s, pixel for pixel', off0?.painted === 0 && off1?.painted === 0 && off0.digest === pictures(bare)[0]?.digest && off1.digest === off0.digest, JSON.stringify([off0, off1, pictures(bare)[0]]))
  const samples = said.filter((l) => l.startsWith('feed {"name"')).map(parse)
  const units = samples.filter((s) => s.name === 'units')
  check('ext: a column feed samples every 10 frames from the frame it went on, rows as the snapshot writes them', units.slice(0, 3).map((s) => s.frame).join() === '1,11,21' && units[0].rows?.length === 2 && units[0].rows[0].id === 'Unit#1' && units[0].rows[0].hp === 50 && typeof units[0].rows[0].x === 'number', JSON.stringify(units.slice(0, 2)))
  check('ext: x moves between samples (the feed reads the live game)', units[1]?.rows?.[0]?.x > units[0]?.rows?.[0]?.x, JSON.stringify(units.slice(0, 2).map((s) => s.rows?.[0])))
  check('ext: a count feed and a value feed each say a value every 30 frames', samples.filter((s) => s.name === 'unit-count').slice(0, 2).map((s) => `${s.frame}:${s.value}`).join() === '1:2,31:2' && samples.find((s) => s.name === 'tower-shots')?.value >= 1, JSON.stringify(samples.filter((s) => s.name !== 'units')))
  const replies = said.filter((l) => l.startsWith('engine ')).map(parse)
  const reply = (n) => replies.find((r) => r?.run === n)
  check('ext: engine runs a tune op as the v line and says what v said', reply(1)?.ok === true && reply(1).result?.ran?.[0]?.op === 'tune' && reply(1).result.ran[0].line === 'v skirmish.SPEED 0.5' && /^Tuned skirmish.SPEED/.test(reply(1).result.ran[0].said), JSON.stringify(reply(1)))
  check('ext: an arg past its max is bad_args at args.speed, nothing run', reply(2)?.ok === false && reply(2).code === 'bad_args' && reply(2).field === 'args.speed', JSON.stringify(reply(2)))
  check('ext: select and frame run as sel and cam frame of a checked id', reply(3)?.ok === true && reply(3).result.ran.map((r) => r.line).join('|') === 'sel Unit#1|cam frame Unit#1' && said.includes('op sel Unit#1'), JSON.stringify(reply(3)))
  check('ext: an id carrying another line is refused, and no line of it runs', reply(4)?.ok === false && reply(4).field === 'args.id' && !said.some((l) => l.startsWith('op ') && l.includes('seed')), JSON.stringify(reply(4)))
  check('ext: a command no extension has is no_command', reply(5)?.ok === false && reply(5).code === 'no_command' && reply(5).field === 'command', JSON.stringify(reply(5)))
  check('ext: view and feed ops turn them on', reply(6)?.ok === true && reply(6).result.ran.map((r) => r.line).join('|') === 'view on units|feed on units', JSON.stringify(reply(6)))
  check('ext: an arg the command hasn\'t is refused', reply(7)?.ok === false && reply(7).field === 'args.x', JSON.stringify(reply(7)))
  check('ext: a number arg given as a string is refused (args stay JSON)', reply(8)?.ok === false && reply(8).field === 'args.speed', JSON.stringify(reply(8)))
  check('ext: a line that isn\'t JSON is still one engine reply: bad_line, ok false', replies.some((r) => r?.ok === false && r.code === 'bad_line' && r.run === null && r.command === null), said.filter((l) => l.startsWith('engine ')).slice(-3).join('\n'))
  check('ext: a bad view or feed line is Refused, in one line', said.includes('Refused view bogus: view takes on NAME or off NAME, or nothing to list them') && said.some((l) => l.startsWith('Refused feed on nope: no feed called nope')), said.filter((l) => l.startsWith('Refused')).join('\n'))
  check('ext: a play build without --ext lists no feeds or views, and says what it has when one is named', bare.some((l) => l.startsWith('feed {"frame"') && parse(l)?.feeds?.length === 0) && bare.includes('Refused feed on units: no feed called units is in this build: it has none') && bare.filter((l) => l.startsWith('engine ')).length === 9 && bare.filter((l) => l.startsWith('engine ')).every((l) => parse(l)?.ok === false && (parse(l).code === 'no_command' || parse(l).code === 'bad_line')), bare.slice(0, 6).join('\n'))

  // --- Live load: `ext load PATH` in a play build made without --ext, the same as built in, line for line and pixel for pixel. ---
  const live = play(plain, ['draw 256 192', `ext load ${example}`, 'ext', ...script.slice(1), 'ext unload keel.skirmish-debug', 'f', 'draw 256 192', 'feed', 'ext', 'f'])
  const loaded = live.map(parse).find((r, i) => live[i].startsWith('ext {') && r?.loaded === true)
  check('ext: ext load says what it loaded', loaded?.name === 'keel.skirmish-debug' && loaded.feeds.join() === 'units,unit-count,tower-shots' && loaded.views.join() === 'units,grid' && loaded.commands.length === 4 && loaded.inspectors.join() === 'Unit' && Object.keys(loaded).join() === 'frame,loaded,name,feeds,views,commands,inspectors', JSON.stringify(loaded))
  const listedLive = live.map(parse).find((r, i) => live[i].startsWith('ext {') && Array.isArray(r?.extensions) && r.extensions.length === 1)
  check('ext: ext lists it, loaded live', listedLive?.extensions[0].name === 'keel.skirmish-debug' && listedLive.extensions[0].load === 'live', JSON.stringify(listedLive))
  const same3 = (word) => [said, live].map((out) => out.filter((l) => l.startsWith(word)).join('\n'))
  check('ext: live, the feeds give the same rows in the same frames as built in', same3('feed {"name"')[0] === same3('feed {"name"')[1] && same3('feed {"name"')[0].length > 100, same3('feed {"name"').map((x) => x.slice(0, 200)).join(' / '))
  check('ext: live, the engine commands give the same replies', same3('engine ')[0] === same3('engine ')[1], same3('engine ').map((x) => x.slice(0, 300)).join(' / '))
  const livePics = pictures(live)
  check('ext: live, the views draw the same pixels as built in', livePics[0]?.digest === off0?.digest && livePics[1]?.digest === on?.digest && livePics[1]?.painted === on?.painted && livePics[2]?.digest === off1?.digest, JSON.stringify([livePics.slice(0, 3), [off0, on, off1]]))
  const unloaded = live.map(parse).find((r, i) => live[i].startsWith('ext {') && r?.unloaded === true)
  check('ext: ext unload lets it go: its view is drawn no more, and the pixels are the ones before it loaded', unloaded?.name === 'keel.skirmish-debug' && livePics[3]?.painted === 0 && livePics[3]?.digest === off0?.digest, JSON.stringify([unloaded, livePics[3]]))
  check('ext: after unload no feed, view or extension is left', live.some((l) => l.startsWith('feed {"frame"') && parse(l)?.feeds?.length === 0) && live.map(parse).some((r, i) => live[i].startsWith('ext {') && r?.extensions?.length === 0), live.filter((l) => /^(feed|ext) \{"frame"/.test(l)).slice(-3).join(" / "))
  {
    const lines = refusals.map((r) => `ext load ${r.dir}`)
    const out = play(plain, [...lines, 'f'])
    const bad = refusals.filter((r) => !out.some((l) => l.startsWith(`Refused ext load ${r.dir}: ${r.code} at ${r.field}, line ${r.line}: `)))
    check(`ext: ext load refuses each of the ${refusals.length} bad manifests with molten's code, field and line (one checker)`, refusals.length >= 20 && bad.length === 0, bad.slice(0, 3).map((r) => `${r.name}: ${r.code} ${r.field} ${r.line}`).join('; ') + ' | ' + out.slice(0, 3).join(' | '))
    const twice = play(plain, [`ext load ${example}`, `ext load ${example}`, 'f']).filter((l) => l.startsWith('Refused'))
    check('ext: loading it twice clashes (MOL1106)', twice.length === 1 && / MOL1106 at id, /.test(twice[0]), twice.join('\n'))
    const baked = play(withExt, [`ext load ${example}`, 'f']).filter((l) => l.startsWith('Refused'))
    check('ext: loading one already built in clashes too (MOL1106)', baked.length === 1 && /MOL1106/.test(baked[0]), baked.join('\n'))
    const odd = play(plain, ['ext load /nowhere/at/all', 'ext unload nope', 'ext frob', 'f']).filter((l) => l.startsWith('Refused'))
    check('ext: a path it can\'t read, a name it hasn\'t and a bad ext line are each refused', odd.length === 3 && /can't read/.test(odd[0]) && /no extension called nope/.test(odd[1]) && /ext takes load PATH/.test(odd[2]), odd.join('\n'))
  }

  // --- Level space: a view's spot on a level goes through the app's level_to_world, as the level's own things do. ---
  {
    const marks = join(here, 'ext/marks/marks.mol'), marksExt = join(here, 'ext/marks/ext')
    const c = json(run('ext', 'check', marksExt, '--json'))
    const shapesOf = c?.plan?.extensions?.[0]?.views?.map((v) => v.shapes[0].space).join()
    check('ext: on a level, a ground shape is in level space unless it says world', shapesOf === 'level,world' && c.plan.extensions[0].views.length === 2, JSON.stringify(c)?.slice(0, 300))
    const dir = join(root, 'marks')
    const built = run('build', '--target', 'cpp', '--play', marks, '-o', dir, '--json')
    const err = built.status === 0 ? host(dir) : built.stdout
    check('ext: the marks game builds for play, and the stand-in with it', err === null, err)
    const out = play(dir, [`ext load ${marksExt}`, 'view on crates', 'draw 64 64', 'view off crates', 'view on crates-world', 'draw 64 64'])
    const [lv, wd] = pictures(out)
    const mid = (b) => b ? [(b[0] + b[2]) / 2, (b[1] + b[3]) / 2] : null
    // Crate 1 is at (5, 5) on the level. The stand-in's level_to_world puts it at (4.5, 2.5): 4 pixels a unit is (18, 10).
    check('ext: a box in level space sits where level_to_world puts its row', JSON.stringify(mid(lv?.box)) === '[18,10]', JSON.stringify(lv))
    check('ext: the same box in world space sits at the row\'s own numbers', JSON.stringify(mid(wd?.box)) === '[20,20]', JSON.stringify(wd))
    const noLevel = variant('no-level', (e) => { e.views = [{ name: 'balls', shapes: [{ shape: 'box', kind: 'Ball', at: ['x', 'y'], plane: 'ground', space: 'level' }] }]; e.feeds = []; e.commands = []; e.inspectors = [] })
    const d = json(run('ext', 'check', noLevel, '--entry', join(here, 'fixtures/MOL1101.pass/main.mol'), '--json'))?.diagnostics?.[0]
    check('ext: level space in a game with no level is MOL1103', d?.code === 'MOL1103' && d.field === 'engine.views[0].shapes[0].space', JSON.stringify(d)?.slice(0, 300))
  }

  // --- Derived kinds (M21's `from`): written out before molten reads them, so their fields are ordinary fields, in the
  // order the hand-written copy has them, and a play build's reader gives the same rows as the hand copy's. ---
  {
    const tables = join(here, 'tables'), derived = join(here, 'ext/derived')
    const fromGame = join(tables, 'from/game.mol'), handGame = join(tables, 'hand/game.mol')
    const lf = json(run('ext', 'list', fromGame, '--json')), lh = json(run('ext', 'list', handGame, '--json'))
    const kinds = (l) => JSON.stringify(l?.kinds?.map((k) => ({ ...k, from: undefined })))
    const bat = lf?.kinds?.find((k) => k.name === 'Firebat')
    check('ext: list: a derived kind says its base, and its fields are its base\'s then its own', bat?.from === 'Unit' && bat.fields.map((f) => f.name).join() === 'id,owner,start_x,start_y,x,y,hp,armor,speed,needs,worth,fuel' && lf.kinds.find((k) => k.name === 'Unit')?.from === null && lf.kinds.find((k) => k.name === 'Medic')?.from === 'Marine', JSON.stringify(bat))
    check('ext: list: the derived game\'s kinds are the hand copy\'s, field for field', kinds(lf) === kinds(lh) && kinds(lf).length > 200, kinds(lf)?.slice(0, 300))
    const c = json(run('ext', 'check', derived, '--json'))
    check('ext: check: feeds and an inspector of derived kinds pass, and load live', c?.ok === true && c.load === 'live' && c.plan?.extensions?.[0]?.load === 'live', JSON.stringify(c)?.slice(0, 400))
    const ins = json(run('ext', 'inspect', fromGame, 'Firebat', '--ext', derived, '--json'))
    const f = (n) => ins?.inspectors?.[0]?.fields?.find((x) => x.field === n)
    check('ext: inspect: a derived kind says its base, an inherited field and its own both show', ins?.from === 'Unit' && f('hp')?.live?.from === 'feed' && f('fuel')?.type === 'u16' && f('owner')?.what === 'in' && f('owner').edit?.op?.kind === 'Firebat', JSON.stringify(ins)?.slice(0, 400))
    const rows = {}
    for (const [name, entry] of [['from', fromGame], ['hand', handGame]]) {
      const dir = join(root, `derived-${name}`)
      const built = run('build', '--target', 'cpp', '--play', entry, '-o', dir, '--json')
      const err = built.status === 0 ? host(dir) : built.stdout
      check(`ext: the ${name} game builds for play, and the stand-in with it`, err === null, err)
      rows[name] = play(dir, [`ext load ${derived}`, 'feed on firebats', 'feed on medics', 'f 6', 'f']).filter((l) => l.startsWith('feed {"name"'))
    }
    const first = rows.from.map(parse).find((s) => s.name === 'firebats')?.rows?.[0]
    // Firebat#2's hp is Unit's 40 doubled, then clamped to 1..90; its armor is its own 1; its fuel is 300 less tick 0's burn.
    check('ext: live, a derived kind\'s feed reads its overridden values and its own field', first?.id === 'Firebat#2' && first.hp === 80 && first.armor === 1 && first.fuel === 299, JSON.stringify(first))
    check('ext: live, the derived game\'s feeds give the hand copy\'s rows, frame for frame', rows.from.length >= 10 && rows.from.join('\n') === rows.hand.join('\n'), [rows.from.length, rows.hand.length, rows.from[0], rows.hand[0]].join(' / ').slice(0, 600))
  }

  // --- Every reply's keys are the golden file's, in its order. ---
  const shapes = {}
  for (const l of golden.split('\n')) {
    const [line, rest] = l.split('  =>  ')
    if (!rest) continue
    for (const alt of rest.replace(/  \[[^\]]+\]$/, '').split(' | ')) {
      const word = alt.split(' ')[0]
      if (!['feed', 'view', 'engine', 'ext'].includes(word) || !alt.includes('{')) continue
      ;(shapes[word] ??= []).push([...alt.matchAll(/"([a-z]+)"/g)].map((m) => m[1]).join(','))
    }
    void line
  }
  const replied = [...said, ...live].filter((l) => /^(feed|view|engine|ext) \{/.test(l))
  const off = replied.filter((l) => !shapes[l.split(' ')[0]].includes(Object.keys(parse(l) ?? {}).join(',')))
  check('ext: every feed, view, engine and ext line has the keys the golden file gives, in order', replied.length > 40 && replied.some((l) => l.startsWith('ext ')) && off.length === 0, off.slice(0, 3).join('\n'))
}
