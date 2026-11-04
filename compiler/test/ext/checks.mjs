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
  const listed = json(run('ext', 'list', game, '--json'))
  const unit = listed?.kinds?.find((k) => k.name === 'Unit')
  check('ext: list gives each kind with its fields, what each is, its type and range', unit?.id === 'Unit#KEY' && unit.fields.map((f) => `${f.name}:${f.what}:${f.type}`).join(' ') === 'id:key:u32 owner:in:u8 start_x:in:f64 start_y:in:f64 hp_max:in:u8 x:var:f64 y:var:f64 hp:var:u8' && unit.fields.find((f) => f.name === 'hp').range?.high === 255, JSON.stringify(unit)?.slice(0, 400))
  check('ext: list gives the tunables with their ranges, the generators and the cameras', listed?.tunables?.map((t) => `${t.key}:${t.type}:${t.range?.from ?? null}`).join(' ') === 'skirmish.SPEED:f64:null skirmish.HEAL:u8:proven' && listed.generators?.length === 3 && Array.isArray(listed.cameras), JSON.stringify(listed?.tunables))
  check('ext: list says the sources, shapes, ops, arg types and link words', listed?.sources?.join() === 'value,column,count' && listed.shapes?.join() === 'box,line,label,grid' && listed.ops?.length === 10 && ['sel', 'v', 'feed', 'view', 'engine', 'ui', 'seed'].every((w) => listed.linkWords?.includes(w)), JSON.stringify(listed?.linkWords))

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
  const refused = (name, change, code, field) => {
    const dir = variant(name, change)
    const r = run('ext', 'check', dir, '--entry', game, '--json')
    const d = json(r)?.diagnostics?.[0]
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

  // --- The build: --ext only with --play, cpp and desktop; with it, two files more and one include; without, as before. ---
  const plain = join(root, 'play'), withExt = join(root, 'play-ext')
  const b0 = run('build', '--target', 'cpp', '--play', game, '-o', plain, '--json')
  const b1 = run('build', '--target', 'cpp', '--play', game, '-o', withExt, '--ext', example, '--json')
  check('ext: a play build with --ext says where extensions.json is', b0.status === 0 && b1.status === 0 && json(b1)?.extensions?.endsWith('extensions.json') && !('extensions' in (json(b0) ?? {})), b1.stdout.slice(0, 300) + b1.stderr)
  const files = (d) => readdirSync(d).sort().join(' ')
  check('ext: it adds molten_ext_link.hpp and extensions.json and nothing else', files(withExt) === files(plain).split(' ').concat(['extensions.json', 'molten_ext_link.hpp']).sort().join(' '), files(withExt))
  const same = readdirSync(plain).filter((f) => f !== 'game.cpp').every((f) => readFileSync(join(plain, f)).equals(readFileSync(join(withExt, f))))
  check('ext: every other file is byte for byte the same, and game.cpp only gains the include at its end', same && readFileSync(join(withExt, 'game.cpp'), 'utf8') === readFileSync(join(plain, 'game.cpp'), 'utf8') + '#include "molten_ext_link.hpp"\n')
  const header = readFileSync(join(withExt, 'molten_ext_link.hpp'), 'utf8')
  check('ext: the header reads the tables through the walker and nothing else of the game', header.includes('molten_game::tables(') && !/\bone_frame\b|\bnew_game\b|\bw\.\w+\s*=[^=]/.test(header))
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
  check('ext: a build without an extension refuses each line and says why', bare.filter((l) => l.startsWith('Refused ')).length === 12 && bare.filter((l) => l.startsWith('engine ')).length === 9 && bare.filter((l) => l.startsWith('engine ')).every((l) => parse(l)?.ok === false && parse(l).error.includes('no editor extension') || parse(l)?.code === 'bad_line'), bare.slice(0, 4).join('\n'))

  // --- Every reply's keys are the golden file's, in its order. ---
  const shapes = {}
  for (const l of golden.split('\n')) {
    const [line, rest] = l.split('  =>  ')
    if (!rest) continue
    for (const alt of rest.replace(/  \[[^\]]+\]$/, '').split(' | ')) {
      const word = alt.split(' ')[0]
      if (!['feed', 'view', 'engine'].includes(word) || !alt.includes('{')) continue
      ;(shapes[word] ??= []).push([...alt.matchAll(/"([a-z]+)"/g)].map((m) => m[1]).join(','))
    }
    void line
  }
  const off = said.filter((l) => /^(feed|view|engine) \{/.test(l)).filter((l) => !shapes[l.split(' ')[0]].includes(Object.keys(parse(l) ?? {}).join(',')))
  check('ext: every feed, view and engine line has the keys the golden file gives, in order', said.filter((l) => /^(feed|view|engine) \{/.test(l)).length > 20 && off.length === 0, off.slice(0, 3).join('\n'))
}
