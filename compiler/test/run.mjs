// The one test command: `node compiler/test/run.mjs`. It builds the compiler, then runs every check.
// `--fast` skips the evidence run. `--bin PATH --only CODE` runs one code's fixtures, for the mutant run.
import { execFileSync, spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { copyFileSync, cpSync, existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, realpathSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, relative, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const compiler = resolve(here, '..')
const args = process.argv.slice(2)
const flag = (name) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : undefined }
const only = flag('--only')
const bin = flag('--bin') ?? join(compiler, 'build/molten')
const fast = args.includes('--fast')
const scratch = join(compiler, 'build/test')
let failed = 0
let passed = 0
const fail = (name, why) => { failed += 1; console.log(`FAIL  ${name}: ${why}`) }
const ok = (name) => { passed += 1; if (only) console.log(`pass  ${name}`) }
const check = (name, condition, why = 'not as expected') => (condition ? ok(name) : fail(name, why))

function molten(...argv) {
  const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: compiler })
  return { code: r.status, out: r.stdout, err: r.stderr }
}

function diagnostics(result) {
  try {
    return JSON.parse(result.out).diagnostics ?? null
  } catch {
    return null
  }
}

if (!flag('--bin')) execFileSync(join(compiler, 'build.sh'), { stdio: 'inherit' })
rmSync(scratch, { recursive: true, force: true })
mkdirSync(scratch, { recursive: true })
// Every molten this runs writes its activity lines here (M14), never to the person's ~/.keel/activity.
process.env.KEEL_ACTIVITY_DIR = join(scratch, 'activity-suite')

// --- One pass and one fail fixture per code, and nothing left over. ---

const catalog = JSON.parse(molten('codes', '--json').out)
// A retired code keeps its entry, and has no fixtures: nothing raises it.
const retired = catalog.filter((c) => c.retired).map((c) => c.code)
const codes = catalog.map((c) => c.code).filter((c) => !retired.includes(c))
const fixtures = join(here, 'fixtures')

// Each code has one .pass and one .fail. `CODE.name.fail.mol` files, or `CODE.name.fail/` folders with a molten.json,
// add more ways to trip the same code.
const extraFails = (code) => readdirSync(fixtures).filter((f) => f.startsWith(`${code}.`) && f !== `${code}.fail.mol` && f !== `${code}.fail` && (f.endsWith('.fail.mol') || (f.endsWith('.fail') && existsSync(join(fixtures, f, 'molten.json'))))).map((f) => (f.endsWith('.mol') ? f.slice(0, -'.mol'.length) : f))

function runFixture(name, entry, path) {
  const text = readFileSync(entry, 'utf8')
  const run = text.match(/^\/\/ run: (.*)$/m)?.[1]
  const argv = run
    ? run.replaceAll('{file}', path).replaceAll('{dir}', dirname(path)).replaceAll('{out}', join(scratch, name)).split(' ').filter(Boolean)
    : ['check', path]
  return { text, result: molten(...argv, '--json') }
}

for (const code of only ? [only] : codes) {
  for (const name of [`${code}.pass`, `${code}.fail`, ...extraFails(code)]) {
    const side = name.endsWith('.pass') ? 'pass' : 'fail'
    const file = join(fixtures, `${name}.mol`)
    const folder = join(fixtures, name)
    const entry = existsSync(file) ? file : join(folder, 'main.mol')
    if (!existsSync(entry)) {
      fail(name, 'no fixture')
      continue
    }
    const { text, result } = runFixture(name, entry, entry)
    const found = diagnostics(result)
    if (found === null) {
      // Plain output from a command that succeeded, such as fmt or outline, isn't JSON.
      check(name, side === 'pass' && result.code === 0, `not JSON: ${result.out.slice(0, 80)}`)
      continue
    }
    if (side === 'pass') {
      const errors = found.filter((d) => d.severity === 'error')
      check(name, result.code === 0 && errors.length === 0 && found.length === 0, JSON.stringify(found.map((d) => d.code)))
      continue
    }
    const want = text.match(/^\/\/ expect: ((?:MOL|TGT)\d+)(?: line (\d+))?$/m)
    if (want === null || want[1] !== code) {
      fail(name, 'the fixture has no matching expect line')
      continue
    }
    const hits = found.filter((d) => d.code === code)
    const others = found.filter((d) => d.code !== code)
    // A notice (MOL0807's upgrade waiting) is reported and never changes the exit code.
    const notice = hits.length > 0 && hits.every((d) => d.severity === 'notice')
    if (notice) check(name + ' is a notice: it exits 0', result.code === 0, `exit code ${result.code}`)
    else check(name + ' fails', result.code !== 0, 'exit code 0')
    check(name + ' reports it', hits.length > 0, JSON.stringify(found.map((d) => `${d.code}:${d.span.line}`)))
    check(name + ' reports only it', others.length === 0, JSON.stringify(others.map((d) => `${d.code}:${d.span.line}`)))
    if (want[2]) check(name + ' on its line', hits.some((d) => d.span.line === Number(want[2])), JSON.stringify(hits.map((d) => d.span.line)))
    for (const d of hits) check(name + ' is complete', d.why && d.fix && typeof d.safe === 'boolean' && d.span.line > 0 && d.message, JSON.stringify(d))
  }
}

if (only) {
  console.log(failed === 0 ? 'passed' : 'failed')
  process.exit(failed === 0 ? 0 : 1)
}

for (const entry of readdirSync(fixtures)) {
  const code = entry.split('.')[0]
  check(`fixture ${entry} belongs to a code`, codes.includes(code))
}
check('MOL0501 is retired: a kind with no word is core', retired.includes('MOL0501') && catalog.find((c) => c.code === 'MOL0501').title.includes('retired'))
check('MOL0522 is retired: on chain takes deterministic false', retired.includes('MOL0522') && catalog.find((c) => c.code === 'MOL0522').title.includes('retired'))
check('catalog codes are unique', new Set(codes).size === codes.length)
for (const c of catalog) check(`${c.code} has why and fix`, c.title && c.why && c.fix)

// --- The four M0 files, byte for byte. ---

const examples = join(compiler, 'examples')
for (const file of ['terrain', 'flight', 'ship', 'hull', 'dock', 'stubs', 'damage', 'ships', 'gun', 'fleet', 'wreck', 'crate', 'world', 'one_planet', 'game', 'alpha', 'beta', 'pair']) {
  const r = molten('check', join(examples, `${file}.mol`), '--json')
  check(`${file}.mol checks clean`, r.code === 0, r.out)
}

// planet.mol passes `land`, a GeneratedBody's surface, not the body, to town_art. Passing `body` is a type error.
{
  const r = molten('check', join(examples, 'planet.mol'), '--json')
  check('planet.mol is clean', r.code === 0, r.out)
  const folder = join(scratch, 'planet-broken')
  mkdirSync(folder)
  for (const file of readdirSync(examples).filter((f) => f.endsWith('.mol'))) {
    const text = readFileSync(join(examples, file), 'utf8')
    writeFileSync(join(folder, file), file === 'planet.mol' ? text.replace('draw town_art(land) at', 'draw town_art(body) at') : text)
  }
  const found = diagnostics(molten('check', folder, '--json')) ?? []
  check('passing `body` to town_art is a type error', found.length === 1 && found[0].code === 'MOL0301' && found[0].span.line === 51, JSON.stringify(found))
}

// A build stands on the files it loads, so an error in one of them is reported, not hidden behind a crash.
{
  const folder = join(scratch, 'broken-use')
  mkdirSync(folder)
  for (const file of readdirSync(examples).filter((f) => f.endsWith('.mol'))) {
    const text = readFileSync(join(examples, file), 'utf8')
    writeFileSync(join(folder, file), file === 'world.mol' ? text.replace('fn along(n: i32) -> f64 {', 'fn along(n: i32) -> f64 { let') : text)
  }
  const r = molten('build', '--target', 'cpp', join(folder, 'one_planet.mol'), '-o', join(scratch, 'broken-use-out'), '--json')
  check('a build reports errors in files it uses', r.code === 1 && diagnostics(r)?.some((d) => d.code === 'MOL0110' && d.file.endsWith('world.mol')), `${r.code} ${r.out.slice(0, 200)}`)
}

// `lose` runs the kind's wear line. No name is special: this kind calls its var `marks` and has no damage model.
{
  const out = join(scratch, 'wear')
  const built = molten('build', '--target', 'cpp', join(fixtures, 'MOL0424.pass.mol'), '-o', out)
  check('a wear line under any name lowers', built.code === 0, built.out)
  const text = readFileSync(join(out, 'fixture.hpp'), 'utf8')
  check('lose runs the wear line', text.includes('t.marks[r] = Damage{mol::add(t.marks[r].blows, part)};'), text.slice(0, 200))
  writeFileSync(join(out, 'use.cpp'), '#include "fixture.hpp"\nint main() {}\n')
  const compiled = spawnSync('clang++', ['-std=c++20', '-fsyntax-only', `-I${out}`, join(out, 'use.cpp')], { encoding: 'utf8' })
  check('that output compiles', compiled.status === 0, compiled.stderr.slice(0, 300))
}

// Names are per module: the same type, event, recipe and kind in two modules, in one build.
{
  const folder = join(fixtures, 'MOL0211.pass')
  const out = join(scratch, 'names')
  const built = molten('build', '--target', 'cpp', join(folder, 'main.mol'), '-o', out, '--keep-all')
  check('two modules with the same names build together', built.code === 0, built.out)
  check('each recipe keeps its own manifest', existsSync(join(out, 'left.box.parts.json')) && existsSync(join(out, 'right.box.parts.json')))
  writeFileSync(join(out, 'use.cpp'), '#include "left.hpp"\n#include "right.hpp"\nint main() {\n  fix::left::Crates a; fix::right::Crates b; fix::left::Look l{1u}; fix::right::Look r{uint64_t(2)};\n  fix::left::ping p{}; p.n = 1; fix::right::ping q{}; q.n = 1.5;\n  a.hits.push_back(0); b.hits.push_back(0); a.count = b.count = 1;\n  fix::left::on_ping(a, 0, p); fix::right::on_ping(b, 0, q);\n  return a.hits[0] == 1 && b.hits[0] == 1.5 && sizeof(l) != sizeof(r) ? 0 : 1;\n}\n')
  const exe = join(out, 'use')
  const compile = spawnSync('clang++', ['-std=c++20', `-I${out}`, join(out, 'use.cpp'), '-DMOLTEN_STUBS', '-o', exe], { encoding: 'utf8' })
  check('that output compiles, with both of each', compile.status === 0, compile.stderr.slice(0, 400))
  if (compile.status === 0) check('each handler is its own', spawnSync(exe).status === 0)
  check('a whole folder checks, with a Look in two modules', molten('check', examples, '--json').code === 0)
}

// --- fmt. ---

for (const file of ['terrain', 'flight', 'ship', 'hull', 'planet', 'dock', 'stubs', 'damage', 'ships', 'gun', 'fleet', 'wreck', 'crate', 'world', 'one_planet', 'game', 'alpha', 'beta', 'pair']) {
  const r = molten('fmt', join(examples, `${file}.mol`), '--check')
  check(`${file}.mol is already formatted`, r.code === 0, r.out)
}
{
  const messy = join(here, 'format/messy.mol')
  const expected = readFileSync(join(here, 'format/messy.expected.mol'), 'utf8')
  const once = molten('fmt', messy).out
  check('fmt gives the expected bytes', once === expected, once)
  const copy = join(scratch, 'formatted.mol')
  writeFileSync(copy, once)
  check('fmt is idempotent', molten('fmt', copy).out === once)
  const comments = (text) => text.split('\n').filter((l) => l.includes('//')).length
  check('fmt keeps every comment', comments(readFileSync(messy, 'utf8')) === comments(once))
  check('fmt refuses a file that does not parse', molten('fmt', join(fixtures, 'MOL0110.fail.mol')).code !== 0)
  const empty = join(scratch, 'empty_event.mol')
  writeFileSync(empty, 'module empty_event\n\nevent drive_lost { }\n')
  check('fmt keeps an empty event as { }', molten('fmt', empty, '--check').code === 0, molten('fmt', empty).out)
}

// --- fmt on stdin, for an editor's unsaved buffer, and on folders. ---

{
  const piped = (input, ...argv) => {
    const r = spawnSync(bin, ['fmt', '-', ...argv], { encoding: 'utf8', cwd: compiler, input })
    return { code: r.status, out: r.stdout, err: r.stderr }
  }
  const messy = readFileSync(join(here, 'format/messy.mol'), 'utf8')
  const expected = readFileSync(join(here, 'format/messy.expected.mol'), 'utf8')
  check('fmt - formats stdin', piped(messy).out === expected)
  check('fmt - leaves a formatted file byte for byte', piped(expected).out === expected)
  const bad = piped('module bad\n\nfn f( -> i32 {\n', '--path', 'bad.mol', '--json')
  const said = (() => { try { return JSON.parse(bad.err).diagnostics } catch { return [] } })()
  check('fmt - on a parse error exits 1 with nothing on stdout', bad.code === 1 && bad.out === '', JSON.stringify(bad))
  check('fmt - names the code and the --path file', said.length > 0 && said[0].code.startsWith('MOL') && said[0].file === 'bad.mol', bad.err)
  check('fmt - --check says whether it would change', piped(messy, '--check').code === 1 && piped(expected, '--check').code === 0)
  for (const f of readdirSync(examples).filter((n) => n.endsWith('.mol'))) {
    const text = readFileSync(join(examples, f), 'utf8')
    check(`fmt - keeps ${f}`, piped(text).out === text)
  }

  const folder = join(scratch, 'fmt-folder')
  mkdirSync(join(folder, 'deep'), { recursive: true })
  mkdirSync(join(folder, '.hidden'), { recursive: true })
  writeFileSync(join(folder, 'one.mol'), expected)
  writeFileSync(join(folder, 'deep/two.mol'), messy)
  writeFileSync(join(folder, '.hidden/three.mol'), messy)
  const checked = molten('fmt', folder, '--check')
  check('fmt FOLDER --check names what would change', checked.code === 1 && checked.out.includes('two.mol') && !checked.out.includes('one.mol') && !checked.out.includes('three.mol'), checked.out)
  check('fmt FOLDER --check writes nothing', readFileSync(join(folder, 'deep/two.mol'), 'utf8') === messy)
  const listed = JSON.parse(molten('fmt', folder, '--check', '--json').out)
  check('fmt FOLDER --check --json lists each file', listed.ok === false && listed.files.length === 2 && listed.files.some((f) => f.file.endsWith('one.mol') && f.formatted), JSON.stringify(listed))
  check('fmt FOLDER without --check or --write is refused', molten('fmt', folder).code !== 0)
  check('fmt FOLDER --write formats every file under it', molten('fmt', folder, '--write').code === 0 && readFileSync(join(folder, 'deep/two.mol'), 'utf8') === expected)
  check('fmt FOLDER skips hidden folders', readFileSync(join(folder, '.hidden/three.mol'), 'utf8') === messy)
  check('fmt FOLDER --check passes after --write', molten('fmt', folder, '--check').code === 0)
  check('fmt on every example is stable', molten('fmt', examples, '--check').code === 0, molten('fmt', examples, '--check').out)
  // The VS Code extension's formatter, run under node with a stand-in for the editor.
  const ext = spawnSync('node', [join(compiler, 'editors/vscode/test/format.test.cjs'), resolve(bin), examples, join(here, 'format/messy.mol'), join(here, 'format/messy.expected.mol')], { encoding: 'utf8' })
  check('the VS Code formatter formats, keeps and reports', ext.status === 0, ext.stdout.slice(-600))
}

// --- fmt --numbers: what the number rules refuse, rewritten to keep its result. ---

{
  const folder = join(scratch, 'numbers-fmt')
  mkdirSync(folder, { recursive: true })
  const file = join(folder, 'bare.mol')
  writeFileSync(file, `module bare

// A comment stays where it is.
fn a(x: i32) -> u8 {
  return u8(x)    // and so does this one
}

fn b(x: f64) -> i32 {
  return i32(f64(u8(x * 2)) / 2)
}

fn c(x: q8) -> i32 {
  return i32(x)
}
`)
  check('a bare cast that can lose a value is refused', diagnostics(molten('check', file, '--json'))?.filter((d) => d.code === 'MOL0319').length === 4)
  check('fmt --numbers --check says there is work', molten('fmt', file, '--numbers', '--check').code === 1)
  check('fmt --numbers --check leaves the file', readFileSync(file, 'utf8').includes('return u8(x) '))
  check('fmt --numbers prints without writing', molten('fmt', file, '--numbers').out.includes('u8(x, wrap)') && readFileSync(file, 'utf8').includes('return u8(x) '))
  molten('fmt', file, '--numbers', '--write')
  const rewritten = readFileSync(file, 'utf8')
  check('fmt --numbers says what each did', rewritten.includes('return u8(x, wrap)    // and so does this one') && rewritten.includes('i32(f64(u8(x * 2, trunc)) / 2, trunc)') && rewritten.includes('i32(x, floor)'), rewritten)
  check('what it writes checks clean', molten('check', file, '--json').code === 0)
  check('fmt --numbers has nothing left to do', molten('fmt', file, '--numbers', '--check').code === 0)
  for (const f of readdirSync(examples).filter((n) => n.endsWith('.mol'))) check(`${f} needs no number rewrite`, molten('fmt', join(examples, f), '--numbers', '--check').code === 0)
}

// The space game's shapes: a cast inside a cast, and casts in a rule's when, a spawn in a loop, a list and a target's cut.
{
  const folder = join(scratch, 'numbers-fmt-shapes')
  mkdirSync(folder, { recursive: true })
  const file = join(folder, 'shapes.mol')
  writeFileSync(file, `module shapes

event begin { seed: u32 }

const TICK: f64 = 60

fn spread(side: f32) -> [f32] {
  return list(i in 0..8, f32(i) * side)
}

fn later(at: i64, roll: f64) -> i64 {
  return at + i64(60 + i32(roll * 120))
}

kind Ship {
  key id: u32
  tier core
  keep gbc 2
  var tick: i64 = 0
  var wait: i32 = 0
  var seen: u32 = 0
  rule cool when wrap(i32(tick), 6) == 0 {
    wait = i32(round(1.5 * TICK))
    seen = u32(tick) * 7
  }
}

state run {
  on begin(b) {
    for i in list(n in 0..3, n) {
      spawn Ship { id: u32(i) + 1 }
    }
  }
}

kind Spot {
  key id: u8
  tier core
  keep gbc 2
  var x: f64 = 0
  var vx: f64 = 0
  rule move {
    x = x + vx
  }
}

target gbc {
  kind Spot {
    key id: u8
    tier core
    keep gbc 2
    var x: q4 = 0
    var vx: q8 = 0
    rule move {
      x = x + q4(vx)
    }
  }
}
`)
  check('the shapes have 8 number errors', diagnostics(molten('check', file, '--json'))?.filter((d) => /^MOL03(19|21)$/.test(d.code)).length === 8)
  const r = molten('fmt', file, '--numbers', '--write')
  const out = readFileSync(file, 'utf8')
  check('fmt --numbers writes the shapes', r.code === 0 && out.includes('i64(i64(60 + i32(roll * 120, trunc), wrap))') && out.includes('spawn Ship { id: u32(i, wrap) + 1 }') && out.includes('rule cool when wrap(i32(tick, wrap), 6) == 0') && out.includes('f32(i, near) * side') && out.includes('x = x + q4(vx, floor)'), out)
  check('the shapes check clean after it', molten('check', file, '--json').code === 0)
  check('the shapes have nothing left to rewrite', molten('fmt', file, '--numbers', '--check').code === 0)
  // What stops it is said, not taken for "nothing to rewrite".
  const lost = join(folder, 'lost.mol')
  writeFileSync(lost, 'module lost\n\nuse gone.away\n\nfn f(x: i64) -> u8 {\n  return u8(x)\n}\n')
  const l = molten('fmt', lost, '--numbers', '--check')
  check('fmt --numbers says a module it can\'t find stops it', l.code === 1 && /MOL0203/.test(l.out + l.err), l.out + l.err)
  const broken = join(folder, 'broken')
  mkdirSync(broken, { recursive: true })
  writeFileSync(join(broken, 'a.mol'), 'module a\n\nuse b\n\nfn f(x: i64) -> u8 {\n  return u8(x)\n}\n')
  writeFileSync(join(broken, 'b.mol'), 'module b\n\nfn g( -> i32 {\n  return 1\n}\n')
  const k = molten('fmt', join(broken, 'a.mol'), '--numbers', '--write')
  check('fmt --numbers says a module that won\'t parse stops it', k.code === 1 && /MOL0/.test(k.out + k.err) && readFileSync(join(broken, 'a.mol'), 'utf8').includes('return u8(x)\n'), k.out + k.err)
}

// --- Numbers: every line of the doc's Numbers section has vectors and a plant, or a fixture. ---

{
  const lock = await import(join(compiler, 'test/numbers/lock.mjs'))
  const left = await lock.problems()
  check(`each of the ${lock.lines.length} Numbers lines is held`, left.length === 0, left.join('; '))
}

// --- AGENTS.md: small, current, and every error it lists is what the compiler flags. ---

{
  const text = molten('agents').out
  check('AGENTS.md is at most 8 KB', Buffer.byteLength(text) <= 8192, String(Buffer.byteLength(text)))
  check('AGENTS.md is generated', text === readFileSync(join(compiler, 'AGENTS.md'), 'utf8'), 'run molten agents -o AGENTS.md')
  const listed = JSON.parse(molten('agents', '--json').out).errors
  check('AGENTS.md lists errors', listed.length >= 20, String(listed.length))
  for (const { code, line } of listed) {
    const entry = join(fixtures, `${code}.fail.mol`)
    const { text: source, result } = runFixture(`${code}.fail`, entry, entry)
    const hits = (diagnostics(result) ?? []).filter((d) => d.code === code)
    const lines = source.split('\n')
    check(`AGENTS.md ${code}: its bad line is the flagged line`, hits.some((d) => lines[d.span.line - 1].trim() === line), JSON.stringify([line, hits.map((d) => lines[d.span.line - 1])]))
    check(`AGENTS.md ${code} is in the table`, text.includes(`| ${code} | \`${line}\` |`))
  }
  const sample = text.split('```')[1]
  const file = join(scratch, 'agents-sample.mol')
  writeFileSync(file, sample)
  const r = molten('check', file, '--json')
  check('AGENTS.md: its language sample checks', r.code === 0, r.out.slice(0, 400))
  for (const { 1: command } of text.matchAll(/^\| `([a-z]+)[ `]/gm)) {
    const help = spawnSync(bin, ['help'], { encoding: 'utf8' }).stdout
    check(`AGENTS.md command ${command} exists`, help.includes(`molten ${command} `))
  }
}

// --- Art by machine: the C++ twin gives what keel-modules' machine-art gives, case for case. ---

{
  const r = molten('art-check', join(here, 'art/machine-art.cases.json'))
  check('machine-art: the C++ twin matches the module', r.code === 0, r.out.slice(-600))
}

// `molten art` makes a target's art without its toolchain, before and after its rules, for the editor to show.
{
  const read = (entry, target) => { const r = molten('art', join(examples, entry), '--target', target); return r.code === 0 ? JSON.parse(r.out) : { error: r.out } }
  const gbc = read('gbc_game.mol', 'gbc')
  const px = (p) => p && p.rgba.length === p.width * p.height * 8
  check('art: GBC sprites before and after, and a backdrop only after', gbc.after?.sprites.length === 3 && gbc.before?.sprites.length === 3 && px(gbc.after.sprites[0]) && px(gbc.after.backdrop) && !gbc.before.backdrop, JSON.stringify(gbc).slice(0, 400))
  check('art: GBC sprites change with the rules', gbc.after?.sprites[0].rgba !== gbc.before?.sprites[0].rgba)
  const ps1 = read('early3d_game.mol', 'ps1')
  check('art: PS1 texture pages and textured meshes after, flat before', ps1.after?.pages.length > 0 && px(ps1.after.pages[0]) && ps1.after.meshes[0].uv?.length === ps1.after.meshes[0].tris * 6 && ps1.before?.pages.length === 0 && !ps1.before.meshes[0].uv, JSON.stringify(ps1).slice(0, 400))
  const none = molten('art', join(examples, 'gbc_game.mol'), '--target', 'n64')
  check('art: a game with no block for the cut says so', none.code !== 0 && /no `target early3d` section|no `fix` line of this game's `target n64` section|has no sheet: add `fix ship\(\.\.\.\)\.art/.test(none.out), none.out)
  check('art: a class with no pictures yet says so', read('gbc_game.mol', 'gba').shown === false)
  check('art: says which sections the build took, class first', JSON.stringify(ps1.sections) === JSON.stringify(['early3d', 'n64', 'ps1']) && ps1.section === 'early3d', JSON.stringify(ps1.sections))
}

// `molten targets ENTRY` lists every target section of a game and its modules, with each fix's fields, for the editor to edit.
{
  const r = molten('targets', join(examples, 'early3d_game.mol'), '--json')
  const all = r.code === 0 ? JSON.parse(r.out).sectionsWritten : []
  const ps1 = all.find((s) => s.name === 'ps1'), cls = all.find((s) => s.name === 'early3d')
  check('sections: lists the class section and the machine sections, with where each is', cls?.class === 'early-3d' && ps1 && !ps1.class && ps1.line === 21 && ps1.file.endsWith('early3d_game.mol') && ps1.shared === false, r.out.slice(0, 400))
  const station = ps1?.fixes[0]
  check('sections: a fix by its path and kind, field by field', station?.path === 'ship(seed: 21, role: freighter).art' && station.kind === 'art' && station.line === 22 && station.fields.map((f) => `${f.name}=${f.value}`).join(' ') === 'mesh=200 far=64 view=eight size=32 colours=15 as=station', JSON.stringify(station))
  const n64 = all.find((s) => s.name === 'n64' && s.module === 'space.ship')
  check('sections: a module\'s section lists the pieces it cuts', n64?.pieces.some((p) => p.kind === 'kind' && p.name === 'Ship') && n64.fixes.length === 0, JSON.stringify(n64?.pieces?.slice(0, 3)))
  // ship.mol names no class, so its `target n64` is the whole early 3D cut; early3d_game.mol's `target ps1` is the PS1 alone.
  check('sections: says what each section stands for, as a build reads it', JSON.stringify(n64?.classes) === '["early-3d","fixed-gpu","early-shaders"]' && !n64.machine && ps1.machine === 'ps1' && ps1.classes.length === 0 && JSON.stringify(cls.classes) === '["early-3d"]', JSON.stringify([n64?.classes, ps1?.machine]))
}

{
  const r = molten('targets', '--json')
  const j = r.code === 0 ? JSON.parse(r.out) : {}
  const e3 = j.classes?.find((c) => c.id === 'early-3d')
  check('targets: lists each class in words, with its section and where the profiles are', e3?.section === 'early3d' && /fixed point/.test(e3.numbers) && e3.art && j.classes.find((c) => c.id === 'browser') && !j.classes.find((c) => c.id === 'browser').section && existsSync(join(j.profiles ?? '', 'ps1.json')), r.out.slice(0, 300))
}

// --- Target sections: a class's section by its name, and a machine's own on top, which wins on that machine alone. ---

{
  const folder = join(scratch, 'sections')
  cpSync(examples, folder, { recursive: true })
  const fighter = (view) => `  fix ship(seed: 7, role: fighter).art mesh: 240 far: 64 view: ${view} size: 32 colours: 15 as: player`
  const game = (name, ...sections) => {
    const file = join(folder, `${name}.mol`)
    writeFileSync(file, `module space.${name}\n\nuse space.hull\n` + sections.map(([target, view]) => `\ntarget ${target} {\n${fighter(view)}\n}\n`).join(''))
    return file
  }
  const art = (file, target) => { const r = molten('art', file, '--target', target); return r.code === 0 ? JSON.parse(r.out) : { error: r.out } }
  const views = (file, target) => art(file, target).after?.sprites[0]?.views
  const sections = (file, target) => JSON.stringify(art(file, target).sections)

  const alone = game('sec_class', ['early3d', 'eight'])
  check('sections: a class section reaches each machine of its class', views(alone, 'n64') === 8 && views(alone, 'ps1') === 8 && views(alone, 'saturn') === 8)
  check('sections: a class section alone is the one listed', sections(alone, 'ps1') === '["early3d"]' && art(alone, 'ps1').sectionNote === undefined, sections(alone, 'ps1'))
  check('sections: a class section reaches no other class', /no `target fixedgpu` section \(or `target psp` for PSP alone\)/.test(art(alone, 'psp').error ?? ''), art(alone, 'psp').error)

  // The machine's section comes first in the file here, and still goes on top.
  const over = game('sec_over', ['ps1', 'four'], ['early3d', 'eight'])
  check('sections: a machine section wins on its machine', views(over, 'ps1') === 4, String(views(over, 'ps1')))
  check('sections: a machine section leaves the others as they were', views(over, 'n64') === 8 && views(over, 'saturn') === 8)
  check('sections: a build lists the class section, then the machine', sections(over, 'ps1') === '["early3d","ps1"]' && sections(over, 'n64') === '["early3d"]', sections(over, 'ps1'))

  const machine = game('sec_machine', ['ps1', 'four'])
  check('sections: a machine section with no class section works alone', views(machine, 'ps1') === 4 && sections(machine, 'ps1') === '["ps1"]')
  const missing = art(machine, 'n64').error ?? ''
  check('sections: no section for a machine names the class, and the machine alone', /MOL0516/.test(missing) && missing.includes('this game has no `target early3d` section (or `target n64` for Nintendo 64 alone), so nothing of it reaches Nintendo 64'), missing)
  // check is what editors and agents call first, so it says what fit says about a machine the game doesn't reach.
  const checked = (file, target) => diagnostics(molten('check', file, '--target', target, '--json')) ?? []
  const unreached = checked(machine, 'n64')
  // `art` loads the machine's cut as fit and build do, without waiting on a toolchain this machine may not have.
  const loaded = diagnostics(molten('art', machine, '--target', 'n64', '--json')) ?? []
  check('sections: check --target says MOL0516 as a build does', unreached.length === 1 && unreached[0].code === 'MOL0516' && loaded.length === 1 && loaded[0].code === 'MOL0516' && unreached[0].message === loaded[0].message, JSON.stringify([unreached, loaded]))
  check('sections: check --target is clean where a section reaches', checked(machine, 'ps1').length === 0 && checked(alone, 'n64').length === 0 && checked(alone, 'saturn').length === 0, JSON.stringify([checked(machine, 'ps1'), checked(alone, 'n64')]))
  check('sections: plain check is unchanged', checked(machine, 'browser').length === 0 && (diagnostics(molten('check', machine, '--json')) ?? []).length === 0)

  // An old cut name in a file that names no class is the whole class, as it always was, with a note.
  const old = game('sec_old', ['n64', 'eight'], ['ps1', 'four'])
  check('sections: an old name stands for its class', views(old, 'n64') === 8 && views(old, 'saturn') === 8 && views(old, 'ps1') === 4 && sections(old, 'ps1') === '["n64","ps1"]')
  check('sections: an old name gets a note naming the class', /Write `target early3d`/.test(art(old, 'ps1').sectionNote ?? ''), art(old, 'ps1').sectionNote)
  // Once a file names its class, the old name is that machine alone.
  const both = game('sec_both', ['early3d', 'eight'], ['n64', 'four'])
  check('sections: beside a class section, an old name is its machine alone', views(both, 'n64') === 4 && views(both, 'ps1') === 8 && sections(both, 'n64') === '["early3d","n64"]' && art(both, 'n64').sectionNote === undefined)

  // early3d_game.mol says `target early3d`. As `target n64` it gives every machine the same art, so the new name changes nothing.
  const renamed = join(folder, 'early3d_game.mol')
  writeFileSync(renamed, readFileSync(renamed, 'utf8').replace('target early3d {', 'target n64 {'))
  const same = (a, b) => { for (const x of [a, b]) { delete x.sections; delete x.sectionNote; delete x.layers } return JSON.stringify(a) === JSON.stringify(b) }
  for (const t of ['n64', 'ps1', 'saturn', 'psp', 'ps3']) {
    check(`sections: early3d_game's art on ${t} is the same under either name`, same(art(join(examples, 'early3d_game.mol'), t), art(renamed, t)))
  }

  // `targets ENTRY` lists each target's sections, for the editor.
  const tiles = join(folder, 'sec_tiles.mol')
  writeFileSync(tiles, 'module space.sec_tiles\n\nuse space.hull\n\ntarget tiles8 {\n  fix ship(seed: 7, role: fighter).art view: eight size: 16 colours: 3 as: player\n}\n\ntarget gbc {\n  fix ship(seed: 7, role: fighter).art view: four size: 16 colours: 3 as: player\n}\n')
  const listed = JSON.parse(molten('targets', tiles, '--json').out).targets
  const of = (id) => JSON.stringify(listed.find((t) => t.id === id)?.sections)
  check('targets: tiles8 and gbc on top for GBC, tiles8 alone for NES, nothing for SNES', of('gbc') === '["tiles8","gbc"]' && of('nes') === '["tiles8"]' && of('snes') === '[]', `${of('gbc')} ${of('nes')} ${of('snes')}`)
  check('targets: each class names its section', listed.find((t) => t.id === 'snes')?.section === 'tiles16' && listed.find((t) => t.id === 'ps1')?.section === 'early3d' && listed.find((t) => t.id === 'steam')?.section === undefined)
  check('sections: a class section checks clean', molten('check', tiles, '--json').code === 0 && molten('check', over, '--json').code === 0)

  // `fmt --sections` writes an old name as each class that shares its cut, so every build takes what it took.
  const fmt = molten('fmt', old, '--sections').out
  check('fmt --sections: n64 becomes early3d, fixedgpu and earlyshaders', /target early3d \{/.test(fmt) && /target fixedgpu \{/.test(fmt) && /target earlyshaders \{/.test(fmt) && !/target n64/.test(fmt) && /target ps1 \{/.test(fmt), fmt)
  const moved = join(folder, 'sec_moved.mol')
  writeFileSync(moved, fmt.replace('module space.sec_old', 'module space.sec_moved'))
  for (const t of ['n64', 'ps1', 'psp', 'ps3']) check(`fmt --sections: ${t} takes the same art`, same(art(old, t), art(moved, t)))
  check('fmt --sections: a file already naming its class is left alone', molten('fmt', both, '--sections').out === molten('fmt', both).out)
}

// --- Target groups: all, the named groups and `where` filters, over each profile's facts. ---

{
  // Every profile says what its hardware is, and where that comes from.
  const profiles = join(compiler, '..', 'recipes', 'targets')
  const keys = ['width', 'height', 'bits', 'cpu', 'fpu', 'draws', 'depth', 'colours', 'handheld', 'clock', 'entropy', 'source']
  for (const file of readdirSync(profiles).filter((f) => f.endsWith('.json'))) {
    const facts = JSON.parse(readFileSync(join(profiles, file), 'utf8')).facts ?? {}
    check(`facts: ${file} has every fact and a source`, keys.every((k) => k in facts) && facts.source.length > 20 && !('deterministic_only' in facts), JSON.stringify(facts))
  }
  const listed = JSON.parse(molten('targets', '--facts', '--json').out).targets
  check('targets --facts lists each profile\'s facts', listed.length >= 40 && listed.every((t) => t.facts?.draws !== undefined) && listed.find((t) => t.id === 'gbc').facts.width === 160)

  // The filter language: compare facts, and, or, not, in.
  const where = (f) => { const r = molten('targets', '--where', f, '--json'); return r.code === 0 ? JSON.parse(r.out).targets.sort().join(' ') : `error ${r.out}` }
  check('where: bits <= 8 is the 8-bit machines', where('bits <= 8') === 'gb gbc gg nes sms', where('bits <= 8'))
  check('where: and', where('height <= 240 and draws == tiles') === 'gb gba gbc gg md nes sms snes', where('height <= 240 and draws == tiles'))
  check('where: not, and a bare true-or-false fact', where('not fpu and draws == polygons') === 'ds ps1 saturn', where('not fpu and draws == polygons'))
  check('where: in', where('draws in [gpu-shaders]') === 'ps3 wiiu xbox360', where('draws in [gpu-shaders]'))
  check('where: or and brackets', where('(bits == 8 or bits == 16) and not handheld') === 'md nes sms snes', where('(bits == 8 or bits == 16) and not handheld'))
  check('where: quoted text', where('cpu == "Zilog Z80"') === 'gg sms', where('cpu == "Zilog Z80"'))
  check('where: any is no number, and == any finds it', !where('height <= 240').includes('steam') && where('width == any').includes('steam') && !where('width == any').includes('gbc'))
  check('where: a group name gives its filter', JSON.parse(molten('targets', '--where', 'handheld', '--json').out).filter === 'handheld == true' && where('handheld').includes('psp') && !where('handheld').includes('ps2'))
  for (const bad of ['bits <= eight', 'colour == 3', 'draws == tile', 'bits <', 'class == tiles8', 'bits <= 8 bits', 'draws < 3']) {
    const r = molten('targets', '--where', bad, '--json')
    check(`where: \`${bad}\` is MOL0520`, r.code !== 0 && r.out.includes('MOL0520'), r.out.slice(0, 300))
  }

  // Layers, weakest to strongest: all, a group or filter, the class, the machine. scope_game.mol shows them.
  const folder = join(scratch, 'groups')
  cpSync(examples, folder, { recursive: true })
  const speed = (entry, target) => {
    const run = join(folder, `speed-${target}.run.json`)
    writeFileSync(run, JSON.stringify({ schema: 'molten-replay@1', entry, seed: 1, frames: 2, target, inputs: [] }))
    const r = molten('snapshot', '--replay', run, `${entry === 'scope_game.mol' ? 'Scout' : 'Ship'}[0].at`, '--json')
    return r.code === 0 ? JSON.parse(r.out).value / 2 : r.out
  }
  check('groups: the machine section wins over the group', speed('scope_game.mol', 'ps1') === 3)
  check('groups: a group reaches each target it names', speed('scope_game.mol', 'n64') === 4 && speed('scope_game.mol', 'saturn') === 4 && speed('scope_game.mol', 'steam') === 4)
  check('groups: a filter reaches the targets its facts pass', speed('scope_game.mol', 'gbc') === 2 && speed('scope_game.mol', 'nes') === 2)
  check('groups: a target no group names keeps the full game', speed('scope_game.mol', 'snes') === 1)
  check('scope_game.mol checks clean, and fmt keeps it', molten('check', join(examples, 'scope_game.mol'), '--json').code === 0 && molten('fmt', join(examples, 'scope_game.mol'), '--check').code === 0)
  const scoped = JSON.parse(molten('targets', join(examples, 'scope_game.mol'), '--json').out).targets
  const of = (id) => scoped.find((t) => t.id === id)
  check('targets ENTRY: sections in layer order', JSON.stringify(of('ps1').sections) === '["all","3d","ps1"]' && JSON.stringify(of('gbc').sections) === '["all","where bits <= 8 and height <= 240","tiles8"]', JSON.stringify(of('ps1').sections))
  check('targets ENTRY: each layer says what matched it', JSON.stringify(of('ps1').layers.map((l) => l.layer)) === '["all","group","machine"]' && of('ps1').layers[1].filter.startsWith('draws in') && of('ps1').layers[1].facts.draws === 'polygons' && of('nes').layers[1].facts.height === '240')

  // A stronger layer over all is no conflict; two groups that meet on one path are.
  const game = (name, body) => { const file = join(folder, `${name}.mol`); writeFileSync(file, `module ${name}\n\nevent begin { seed: u32 }\n\nconst SPEED: i32 = 1\n\nkind Ship {\n  key id: u32\n  tier core\n\n  var at: i32 = 0\n\n  rule fly {\n    at = (at + SPEED) & 1023\n  }\n}\n\nstate game {\n  on begin(e) {\n    spawn Ship { id: 1 }\n  }\n}\n${body}`); return file }
  const layered = game('layered', '\ntarget all {\n  const SPEED: i32 = 2\n}\n\ntarget 3d {\n  const SPEED: i32 = 4\n}\n')
  check('groups: all is weaker than a group, with no conflict', molten('check', layered, '--json').code === 0 && speed('layered.mol', 'n64') === 4 && speed('layered.mol', 'gbc') === 2)
  const clash = game('clash', '\ntarget 3d {\n  const SPEED: i32 = 4\n}\n\ntarget where draws == polygons {\n  const SPEED: i32 = 5\n}\n\ntarget ps1 {\n  const SPEED: i32 = 3\n}\n')
  const found = diagnostics(molten('check', clash, '--json')) ?? []
  const conflict = found.filter((d) => d.code === 'MOL0519')
  check('groups: two groups setting one path is MOL0519, once', conflict.length === 1 && found.length === 1, JSON.stringify(found.map((d) => d.code)))
  check('groups: MOL0519 names both, the path and where they meet', /`target 3d` and `target where draws == polygons` both set `SPEED`, and both reach ds, n64, ps1, saturn/.test(conflict[0]?.message ?? '') && /machine section such as `target ds`/.test(conflict[0]?.message ?? ''), conflict[0]?.message)
  check('groups: a build meets the same conflict', /MOL0519/.test(molten('art', clash, '--target', 'n64').out))
  const apart = game('apart', '\ntarget 3d {\n  const SPEED: i32 = 4\n}\n\ntarget where draws == tiles {\n  const SPEED: i32 = 2\n}\n')
  check('groups: two groups that never meet on a target are fine', molten('check', apart, '--json').code === 0)

  // `require`: a name every target the section reaches must have, once every layer applies.
  const needs = game('needs', '\ntarget 3d {\n  require fog\n}\n\ntarget early3d {\n  fn fog() -> i32 {\n    return 1\n  }\n}\n')
  const missing = (diagnostics(molten('check', needs, '--json')) ?? []).filter((d) => d.code === 'MOL0521').map((d) => d.message).join('\n')
  check('require: a 3D target with no fog fails, naming it', missing.includes("`target 3d` requires `fog`, and PSP's build has none") && missing.includes('`target psp`'), missing.slice(0, 400))
  check('require: the targets that have it pass', !missing.includes("Nintendo 64's build") && !missing.includes("PlayStation's build") && !missing.includes('Game Boy'), missing.slice(0, 400))
  check('require: a build meets it too', /MOL0521/.test(molten('art', needs, '--target', 'psp').out))
  const layer = JSON.parse(molten('targets', join(examples, 'scope_game.mol'), '--json').out).sectionsWritten
  const wide = layer.find((x) => x.name === '3d'), filtered = layer.find((x) => x.name === 'where'), every = layer.find((x) => x.name === 'all')
  check('sections: a group says its layer, its filter and the targets it reaches', wide?.layer === 'group' && wide.filter.startsWith('draws in') && wide.reaches.includes('ps1') && !wide.reaches.includes('gbc') && !wide.machine, JSON.stringify(wide))
  check('sections: a where filter as written, and all reaching every target', filtered?.filter === 'bits <= 8 and height <= 240' && filtered.reaches.includes('gbc') && every?.layer === 'all' && every.reaches.length > 20, JSON.stringify([filtered, every?.reaches?.length]))
  const req = JSON.parse(molten('targets', needs, '--json').out).sectionsWritten.find((x) => x.name === '3d')
  check('sections: a require is a piece of its section', req?.pieces.some((x) => x.kind === 'require' && x.name === 'fog'), JSON.stringify(req?.pieces))

  // `fix PATH generate: MODE` goes through the layers like any fix, and a cartridge only builds ahead.
  const gen = (name, body) => { const file = join(folder, `${name}.mol`); writeFileSync(file, `module ${name}\n\nuse space.hull\n${body}`); return file }
  const modes = gen('modes', '\ntarget 3d {\n  fix ship(seed: 7, role: fighter) generate: first_run\n}\n\ntarget steam {\n  fix ship(seed: 7, role: fighter) generate: live\n}\n\ntarget where bits <= 8 {\n  fix ship(seed: 7, role: fighter) generate: build\n}\n')
  const mode = (file, id) => { const t = JSON.parse(molten('targets', file, '--json').out).targets.find((x) => x.id === id); return t.generate?.map((g) => `${g.mode}@${g.section}`).join(' ') ?? 'none' }
  check('generate: a group sets a path\'s mode', mode(modes, 'windows') === 'first_run@3d', mode(modes, 'windows'))
  check('generate: the machine\'s section wins', mode(modes, 'steam') === 'live@steam', mode(modes, 'steam'))
  check('generate: a filter reaches the 8-bit machines', mode(modes, 'gbc') === 'build@where bits <= 8' && mode(modes, 'snes') === 'none')
  check('generate: each target says its default', JSON.parse(molten('targets', '--json').out).targets.find((t) => t.id === 'gbc').generateDefault === 'build')
  const live = (diagnostics(molten('check', modes, '--json')) ?? []).filter((d) => d.code === 'MOL0515').map((d) => d.message).join('\n')
  check('generate: a cartridge can\'t take first_run', live.includes('`first_run` doesn\'t reach n64') && live.includes('only `generate: build`'), live.slice(0, 300))

  // The cost of baking: what each sheet and mesh adds to the build.
  const ps1 = JSON.parse(molten('art', join(examples, 'early3d_game.mol'), '--target', 'ps1').out).after
  const parts = ps1.sprites.reduce((n, x) => n + x.bytes, 0) + ps1.meshes.reduce((n, x) => n + x.bytes, 0)
  check('art: bake bytes add up on PS1', ps1.bakeBytes >= parts && parts > 0 && ps1.meshes.every((m) => m.bytes >= m.tris * 21), `${ps1.bakeBytes} ${parts}`)
  const gbc = JSON.parse(molten('art', join(examples, 'gbc_game.mol'), '--target', 'gbc').out).after
  check('art: bake bytes on GBC are its tiles, maps and palettes', gbc.bakeBytes === gbc.sprites.reduce((n, x) => n + x.bytes, 0) && gbc.sprites.every((x) => x.bytes === x.tiles * 16 + x.views * 4 + 8), JSON.stringify(gbc.sprites.map((x) => [x.bytes, x.tiles, x.views])))

  // A game that writes no group takes what it took: the old sections, in the old order, and no group layer.
  const old = JSON.parse(molten('art', join(examples, 'early3d_game.mol'), '--target', 'ps1').out)
  check('groups: a game with none has only its class and machine layers', JSON.stringify(old.layers.map((l) => l.layer)) === '["class","class","machine"]' && JSON.stringify(old.sections) === '["early3d","n64","ps1"]', JSON.stringify(old.layers))
}

// --- A run is a seed and inputs: the same file gives the same tables and ticks. ---

{
  const folder = join(scratch, 'runs')
  mkdirSync(folder, { recursive: true })
  const slice = join(folder, 'slice.mol')
  const base = readFileSync(join(here, 'protocol/slice.mol'), 'utf8')
  writeFileSync(slice, base)
  const run = join(folder, 'a.run.json')
  const json = (...argv) => JSON.parse(molten(...argv, '--json').out)
  const stepped = json('step', slice, '--ticks', '30', '--seed', '9', '--save', run, '--input', '{"send":"bump","to":2,"value":{"by":5}}')
  check('step keeps the run in a file', existsSync(run) && JSON.parse(readFileSync(run, 'utf8')).frames === 30)
  const first = json('snapshot', '--replay', run)
  const second = json('snapshot', '--replay', run)
  check('a run gives the same bytes twice', JSON.stringify(first) === JSON.stringify(second) && first.digest === stepped.digest, first.digest)
  check('a snapshot has every table', first.tables.map((t) => t.name).join() === 'Count,game' && first.tables[0].columns.hits[1] === 5, JSON.stringify(first.tables))
  check('a snapshot has lets', first.lets.Count[1].twice === first.tables[0].columns.n[1] * 2)
  check('the seed reaches the game', first.tables[1].columns.seed[0] === 9)
  check('replay holds', molten('replay', run).code === 0)
  const other = json('step', slice, '--ticks', '30', '--seed', '10')
  check('another seed is another digest', other.digest !== first.digest)
  check('a run steps on from its file', json('step', '--replay', run, '--ticks', '5').frame === 35)
  check('a path into a snapshot', json('snapshot', '--replay', run, 'Count[1].hits').value === 5)
  check('a frame before the end', json('snapshot', '--replay', run, '--frame', '12').tick === 12)

  // Rows and order: a planted change of each kind gives its own first frame.
  const old = join(folder, 'old')
  mkdirSync(old, { recursive: true })
  writeFileSync(join(old, 'slice.mol'), base)
  writeFileSync(slice, base.replace('hits = hits + b.by', 'hits = hits + b.by + 1'))
  const late = join(folder, 'b.run.json')
  writeFileSync(late, JSON.stringify({ schema: 'molten-replay@1', entry: 'slice.mol', seed: 1, frames: 12, inputs: [{ frame: 7, send: 'bump', to: 1, value: { by: 2 } }] }))
  const split = spawnSync(bin, ['diff', '--replay', late, '--before', join(old, 'slice.mol'), '--json'], { encoding: 'utf8', cwd: compiler })
  const told = JSON.parse(split.stdout)
  check('diff finds the first frame two versions split', told.firstFrame === 8 && told.changes[0].column === 'hits' && told.changes[0].before === 2 && told.changes[0].now === 3 && split.status === 3, split.stdout.slice(0, 300))
  const same = spawnSync(bin, ['diff', '--replay', late, '--before', slice, '--json'], { encoding: 'utf8', cwd: compiler })
  check('diff of a thing with itself is the same', same.status === 0 && JSON.parse(same.stdout).same === true, same.stdout.slice(0, 200))
  writeFileSync(slice, base)

  // A test must have failed before: same source can't count, and failing now can't pass.
  const proof = join(folder, 'one.replay.json')
  writeFileSync(proof, JSON.stringify({ schema: 'molten-replay@1', entry: 'slice.mol', seed: 1, frames: 3, inputs: [], expect: [{ frame: 3, path: 'Count[0].hits', equals: 1 }] }))
  check('mark-fail records the failure', diagnostics(molten('replay', proof, '--mark-fail', '--json')).some((d) => d.code === 'MOL0617'))
  const unfixed = diagnostics(molten('test', slice, '--json')) ?? []
  check('test refuses the source it failed on', unfixed.some((d) => d.code === 'MOL0616' || d.code === 'MOL0617'), JSON.stringify(unfixed))
  writeFileSync(slice, base.replace('var hits: i32 = 0', 'var hits: i32 = 1'))
  // known: a run names the frame and row, on both engines, and a shipped build wraps with no check.
  {
    const known = join(here, 'fixtures/MOL0618.fail/main.run.json')
    for (const engine of [[], ['--engine', 'ts']]) {
      const found = diagnostics(molten('replay', known, ...engine, '--json')) ?? []
      check(`a broken known names frame and row (${engine[1] ?? 'cpp'})`, found.length > 0 && /frame 2, Count\[0\]: a `known` broke at main.mol:\d+/.test(found[0].message), JSON.stringify(found).slice(0, 300))
    }
    const stepped = diagnostics(molten('step', join(here, 'fixtures/MOL0618.fail/main.mol'), '--ticks', '6', '--seed', '1', '--json')) ?? []
    check('step reports a broken known', stepped.some((d) => d.code === 'MOL0618'), JSON.stringify(stepped).slice(0, 300))
  }
  const fixed = molten('test', slice, '--json')
  check('test passes once it was fixed', fixed.code === 0, fixed.out.slice(0, 300))
  writeFileSync(slice, base)
  const pinned = join(folder, 'pin.replay.json')
  const bare = join(folder, 'bare.replay.json')
  writeFileSync(bare, JSON.stringify({ schema: 'molten-replay@1', entry: 'slice.mol', seed: 1, frames: 3, inputs: [] }))
  const unstamped = spawnSync(bin, ['replay', bare], { encoding: 'utf8', cwd: compiler })
  check('a replay with no digest says it pins nothing, not that the source changed', /no digest stamped/.test(unstamped.stdout) && !/source changed/.test(unstamped.stdout), unstamped.stdout.slice(0, 300))
  const pin = spawnSync(bin, ['replay', late, '--expect', 'Count[0].hits=9', '--save', pinned, '--json'], { encoding: 'utf8', cwd: compiler })
  check('--expect pins a value in a new file, and leaves the run alone', pin.status !== 0 && JSON.parse(readFileSync(pinned, 'utf8')).expect[0].equals === 9 && JSON.parse(readFileSync(late, 'utf8')).expect === undefined, pin.stdout.slice(0, 300))
}

{
  const entry = join(examples, 'ship.mol')
  const run = join(examples, 'six_ships.run.json')
  const json = (...argv) => JSON.parse(molten(...argv, '--json').out)
  const impact = json('impact', 'Ship.shield', entry)
  const spots = (list) => list.map((s) => s.in).join()
  check('impact finds both writes', spots(impact.writes) === 'Ship.recharge,Ship.hit', spots(impact.writes))
  check('impact finds a join shorthand', impact.reads.some((s) => s.kind === 'join'), spots(impact.reads))
  check('impact follows a let to its readers', impact.through.some((t) => t.via === 'Ship.shield_share' && t.reads.some((s) => s.kind === 'show')), JSON.stringify(impact.through.map((t) => t.via)))
  const why = json('why', 'Ship.cap', '--replay', run, '--frame', '300', '--row', '1')
  check('why gives the chain with real numbers', why.chain.value === 600 && why.chain.reads[0].name === 'locked' && why.chain.reads[0].value === true && why.chain.reads[0].reads[0].value === 3, JSON.stringify(why).slice(0, 300))
  const explain = json('explain', 'Ship.recharge', entry)
  check('explain sets the source by its C++', explain.source.includes('rule recharge') && explain.cpp.includes('inline void recharge('), JSON.stringify(explain).slice(0, 200))
  check('explain knows a code', json('explain', 'MOL0302').title === 'numbers don\'t mix')
  const one = json('see', 'ship(seed: 7, role: fighter).gun[0]', entry)
  const again = json('see', 'ship(seed: 7, role: fighter).gun[0]', entry)
  const png = readFileSync(one.image)
  check('see draws the same pixels twice', one.pixels === again.pixels && one.triangles === 20 && one.coverage > 0, JSON.stringify(one))
  check('see gives the bounds', one.bounds.z[1] > one.bounds.z[0], JSON.stringify(one.bounds))
  check('see writes a PNG', png.subarray(1, 4).toString() === 'PNG')
  const front = json('see', 'ship(seed: 7, role: fighter).gun[0]', entry, '--view', 'front')
  check('a view is a different picture', front.pixels !== one.pixels)
  const folder = join(scratch, 'seeing')
  mkdirSync(folder, { recursive: true })
  for (const f of readdirSync(examples)) if (f.endsWith('.mol') || f.endsWith('.bin') || f.endsWith('.hpp')) writeFileSync(join(folder, f), readFileSync(join(examples, f)))
  rmSync(join(folder, 'vectors'), { recursive: true, force: true })
  execFileSync('cp', ['-R', join(examples, 'vectors'), join(folder, 'vectors')])
  const art = join(folder, 'gun.replay.json')
  const expect = (pixels) => writeFileSync(art, JSON.stringify({ schema: 'molten-replay@1', entry: 'ship.mol', seed: 1, frames: 0, inputs: [], expect: [{ see: 'ship(seed: 7, role: fighter).gun[0]', pixels }] }))
  expect(one.pixels)
  check('a replay can pin art', molten('replay', art).code === 0, molten('replay', art).out.slice(0, 200))
  expect('0000000000000000')
  check('art that differs fails the replay', diagnostics(molten('replay', art, '--json')).some((d) => d.code === 'MOL0617'))
  const known = json('why', 'ASSIST_GAIN', entry)
  check('why gives a constant and who reads it', known.value === '2.5' && known.reads.some((r) => r.in === 'assist_axis'), JSON.stringify(known).slice(0, 200))
  const deep = json('why', 'Ship.speed', '--replay', run, '--frame', '300', '--row', '1').chain.reads[0]
  check('why walks a writer down to its constants', deep.calls.some((c) => c.startsWith('assist_axis')) && deep.consts.some((c) => c.startsWith('ASSIST_GAIN = 2.5')), JSON.stringify(deep).slice(0, 300))
  const inside = json('why', 'Ship.flight', '--replay', run, '--frame', '300', '--row', '1', '--into', 'assist_axis', '--depth', '1').inside
  check('why reaches into a fn, with its arguments', inside.length === 1 && inside[0].fn === 'assist_axis' && typeof inside[0].args.have === 'number' && typeof inside[0].returns === 'number', JSON.stringify(inside).slice(0, 300))
  const opened = json('why', 'Ship.flight', '--replay', run, '--frame', '300', '--row', '1', '--depth', '1').inside
  const stepped = opened.find((c) => c.fn === 'step')
  check('why shows a let in a fn, beside its source', stepped?.body.some((b) => b.let === 'spin' && b.source.startsWith('let spin') && b.value.length === 3), JSON.stringify(stepped?.body?.[0]).slice(0, 300))
  const table = json('why', 'Ship.design', '--replay', run, '--row', '1', '--into', 'flight_of', '--depth', '1').inside
  check('why opens the fn that made a row\'s art', table[0]?.returns?.forward === 90, JSON.stringify(table).slice(0, 300))
  const wrongRow = json('why', 'Ship.flight', '--replay', run, '--frame', '300', '--row', '0', '--into', 'assist_axis', '--depth', '1').inside
  check('why traces the row it was asked about', JSON.stringify(wrongRow) !== JSON.stringify(inside), JSON.stringify(wrongRow).slice(0, 200))
  const asIs = json('try', 'Ship[1].speed', '--replay', run, '--frame', '300')
  check('try leaves a value as a plain build gives it', asIs.value === json('snapshot', '--replay', run, 'Ship[1].speed', '--frame', '300').value, JSON.stringify(asIs).slice(0, 200))
  const nudged = json('try', 'Ship[1].speed', '--replay', run, '--frame', '300', '--set', 'ASSIST_GAIN=2')
  check('try --set changes a number with no edit', nudged.value !== asIs.value, String(nudged.value))
  const found = json('try', `Ship[1].speed=${nudged.value}`, '--replay', run, '--frame', '300')
  const best = found.numbers.find((n) => n.exact)
  check('try finds the number and value behind a wanted result', best?.number === 'flight.mol:21:26' && best.solved === '2', JSON.stringify(found.numbers.slice(0, 3)).slice(0, 400))
  const gunPath = 'ship(seed: 7, role: fighter).gun[0]'
  const gun = json('try', gunPath, examples)
  check('try says which numbers move a part', gun.numbers.length > 4 && gun.numbers.every((n) => n.parts.includes('gun[0]')), JSON.stringify(gun.numbers.slice(0, 2)).slice(0, 300))
  const wide = gun.numbers.find((n) => n.written.length <= 4 && Number(n.written) > 0)
  const shifted = json('try', gunPath, examples, '--set', `${wide.number}=${Number(wide.written) * 1.5}`)
  check('try --set changes art with no edit', shifted.pixels !== gun.pixels, shifted.pixels)
  const gives = json('try', gunPath, examples, '--pixels', shifted.pixels)
  check('try finds the number behind wanted pixels', gives.gives.some((g) => g.number === wide.number && Number(g.value) === Number(wide.written) * 1.5), JSON.stringify(gives.gives).slice(0, 300))
  const graph = json('see', 'Ship.shield', '--replay', run, '--row', '1')
  check('see graphs a value over a run', graph.series.length >= 12 && graph.series[0].value === 5000 && graph.series.at(-1).value === 4680, JSON.stringify(graph.series.slice(0, 2)))
  const map = json('see', 'Ship', '--replay', run)
  check('see maps a table by where it is, not its input', map.field === 'flight.at' && map.count === 6, JSON.stringify(map))
  const fit = join(fixtures, 'MOL0513.pass.mol')
  const cut = json('fit', fit, '--target', 'desktop', '--budget', '170')
  check('fit drops the lowest rank first', cut.lowered.length === 1 && cut.lowered[0].rank === 1 && cut.kept.length === 2, JSON.stringify(cut.lowered))
  check('fit with room keeps all', json('fit', fit, '--target', 'desktop', '--budget', '999').lowered.length === 0)
  const shipFit = json('fit', entry, '--target', 'phone')
  check('fit names what stays wrapped', shipFit.wrapped.length > 0 && shipFit.reachesSmallTargets === false)
  const engine = spawnSync('node', ['--no-warnings', join(here, 'protocol/compare.ts'), bin], { encoding: 'utf8' })
  check('game_snapshot fits a TS engine, to the byte', engine.status === 0, engine.stdout.slice(0, 400))
  const planted = spawnSync('node', ['--no-warnings', join(here, 'protocol/compare.ts'), bin, '--plant'], { encoding: 'utf8' })
  check('that comparison sees one bit of a real change', planted.status === 1, planted.stdout.slice(0, 200))
}

// --- The editor grammar knows every word the parser does. ---

{
  const grammarText = readFileSync(join(compiler, 'editors/vscode/syntaxes/molten.tmLanguage.json'), 'utf8')
  const grammar = JSON.parse(grammarText)
  const regexes = []
  const walk = (node) => {
    if (Array.isArray(node)) return node.forEach(walk)
    if (node && typeof node === 'object') for (const [k, v] of Object.entries(node)) (k === 'match' || k === 'begin' ? regexes.push(v) : walk(v))
  }
  walk(grammar.repository)
  for (const r of regexes) check(`grammar regex compiles: ${r.slice(0, 40)}`, (() => { try { new RegExp(r.replaceAll('(?=\\))', '(?=[)])')); return true } catch { return false } })())
  const source = (f) => readFileSync(join(compiler, 'src', f), 'utf8')
  const memberWords = source('parse_member.cpp').match(/bool known_member[\s\S]*?\{([\s\S]*?)\};/)[1].match(/"([a-z_]+)"/g).map((w) => w.slice(1, -1))
  const topWords = [...source('parse_decl.cpp').matchAll(/word == "([a-z_]+)"/g)].map((m) => m[1]).filter((w) => w !== 'from')
  const said = (w) => regexes.some((r) => new RegExp(`(^|[(|\\\\b])${w}([)|\\\\]|$)`).test(r))
  for (const w of new Set([...memberWords, ...topWords, 'module', 'use', 'stub', 'target', 'fix', 'rule', 'on', 'send', 'spawn', 'end', 'lose', 'tier', 'core', 'feature', 'detail', 'faithful', 'close', 'loose', 'extra', 'need', 'wrap', 'clamp', 'trunc', 'floor', 'ceil', 'round', 'near', 'known', 'wraps', 'saturates', 'exact', 'step', 'now', 'entropy'])) {
    check(`the grammar highlights \`${w}\``, said(w))
  }
  const pkg = JSON.parse(readFileSync(join(compiler, 'editors/vscode/package.json'), 'utf8'))
  check('the extension claims .mol for molten', pkg.contributes.languages[0].extensions.includes('.mol') && pkg.contributes.grammars[0].scopeName === grammar.scopeName)
}

// --- lint: names, layout, and --fix that keeps what the code does. ---

{
  // examples/kit is a game of its own with a theme, as examples/ui's station is, and a game has one theme: it's linted on its
  // own, and every other example together, as before.
  const kitGame = join(examples, 'kit')
  const rest = []
  const walk = (dir) => {
    for (const d of readdirSync(dir, { withFileTypes: true })) {
      const at = join(dir, d.name)
      if (d.isDirectory() && at !== kitGame && !d.name.startsWith('.') && d.name !== 'build' && d.name !== 'node_modules') walk(at)
      else if (d.isFile() && d.name.endsWith('.mol')) rest.push(at)
    }
  }
  walk(examples)
  rest.sort()
  const lints = [rest, [kitGame]].map((paths) => JSON.parse(molten('lint', ...paths, '--json').out))
  const said = lints.flatMap((l) => l.diagnostics)
  check('lint on the examples finds no naming or layout problem', said.every((d) => !/^MOL07(0|1)/.test(d.code)), JSON.stringify(said.map((d) => d.code + ' ' + d.message)))
  check('lint on the examples is only warnings', lints.every((l) => l.ok === true), JSON.stringify(said.filter((d) => d.severity !== 'warning').map((d) => `${d.code} ${d.file}:${d.span.line}`)))
  check('lint --json repeats exactly', molten('lint', ...rest, '--json').out === molten('lint', ...rest, '--json').out)

  const dir = join(scratch, 'lint-fix')
  rmSync(dir, { recursive: true, force: true })
  mkdirSync(dir, { recursive: true })
  const lib = `module demo.lib

// The top speed.
const maxSpeed: i32 = 40

fn SpeedOf(a: i32) -> i32 {
  return min(maxSpeed, a)
}
`
  const game = `module demo.game

use demo.lib

kind Runner {
  key id: u32
  tier core
  var speed: i32 = 0
  var topSpeed: i32 = 0

  rule run {
    speed = lib.SpeedOf(speed + 1)
    topSpeed = max(topSpeed, speed)
  }
}
`
  writeFileSync(join(dir, 'lib.mol'), lib)
  writeFileSync(join(dir, 'game.mol'), game)
  writeFileSync(join(dir, 'game.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'game.mol', seed: 1, frames: 2, inputs: [], expect: [{ frame: 2, path: 'Runner[1].topSpeed', equals: 0 }] }))
  check('the bad names check clean', molten('check', join(dir, 'game.mol'), '--json').code === 0, molten('check', join(dir, 'game.mol')).out)
  const found = JSON.parse(molten('lint', dir, '--json').out).diagnostics
  const of = (code, word) => found.find((d) => d.code === code && d.message.includes('`' + word + '`'))
  check('lint names the const', of('MOL0712', 'maxSpeed')?.applies === true && of('MOL0712', 'maxSpeed').edits.length === 2, JSON.stringify(found))
  check('lint names the fn, with its use in another file', of('MOL0711', 'SpeedOf')?.applies === true && new Set(of('MOL0711', 'SpeedOf').edits.map((e) => e.file)).size === 2)
  check('a name a replay holds is reported, not fixed', of('MOL0711', 'topSpeed')?.applies === false && of('MOL0711', 'topSpeed').blocked.includes('game.replay.json'))
  check('lint warnings exit 0', molten('lint', dir).code === 0)
  check('--deny makes them errors', molten('lint', dir, '--deny', 'MOL0711').code === 1)
  check('--allow turns one off', !JSON.parse(molten('lint', dir, '--json', '--allow', 'MOL0711').out).diagnostics.some((d) => d.code === 'MOL0711'))
  check('an unknown code is refused', molten('lint', dir, '--deny', 'MOL9999').code !== 0)

  const built = (out) => {
    const r = molten('build', '--target', 'cpp', join(dir, 'game.mol'), '-o', out, '--json')
    const files = {}
    if (existsSync(out)) for (const f of readdirSync(out)) files[f] = readFileSync(join(out, f), 'utf8')
    return { r, files }
  }
  const before = built(join(scratch, 'lint-fix-before'))
  check('it builds before the fix', before.r.code === 0 && Object.keys(before.files).length > 0, before.r.out.slice(0, 300))
  const fixed = JSON.parse(molten('lint', dir, '--fix', '--json').out)
  check('--fix says what it fixed', fixed.fixed.length === 2, JSON.stringify(fixed.fixed))
  const libAfter = readFileSync(join(dir, 'lib.mol'), 'utf8')
  const gameAfter = readFileSync(join(dir, 'game.mol'), 'utf8')
  check('--fix renames across files', libAfter.includes('const MAX_SPEED: i32 = 40') && libAfter.includes('min(MAX_SPEED, a)') && gameAfter.includes('lib.speed_of(speed + 1)'), libAfter + gameAfter)
  check('--fix keeps the comment', libAfter.includes('// The top speed.'))
  check('--fix leaves what a replay names', gameAfter.includes('topSpeed'))
  check('the fixed files check clean', molten('check', join(dir, 'game.mol'), '--json').code === 0)
  check('the fixed files stay formatted', molten('fmt', dir, '--check').code === 0)
  const after = built(join(scratch, 'lint-fix-after'))
  const renamed = (text) => text.replaceAll('maxSpeed', 'MAX_SPEED').replaceAll('SpeedOf', 'speed_of')
  for (const [f, text] of Object.entries(before.files)) {
    const want = renamed(text)
    const got = after.files[f]
    // A digest of the source changes with any edit, so only lines that name one may differ.
    const differ = (want ?? '').split('\n').filter((line, i) => line !== (got ?? '').split('\n')[i] && !/sha256|digest|source/i.test(line))
    check(`--fix keeps the lowered ${f}, but for the names`, got !== undefined && differ.length === 0, differ.slice(0, 3).join('\n'))
  }

  // A const nothing reads goes, with its comment; a use that reaches nothing goes.
  const clean = join(scratch, 'lint-remove')
  rmSync(clean, { recursive: true, force: true })
  cpSync(join(fixtures, 'MOL0721.fail'), clean, { recursive: true })
  writeFileSync(join(clean, 'extra.mol'), 'module demo.extra\n\n// Nobody reads this.\nconst UNREAD: i32 = 4\n\nfn top() -> i32 {\n  return 3\n}\n')
  molten('lint', clean, '--fix')
  check('--fix removes a use that reaches nothing', !readFileSync(join(clean, 'main.mol'), 'utf8').includes('use demo.helpers'))
  check('--fix removes an unread const and its comment', !readFileSync(join(clean, 'extra.mol'), 'utf8').includes('UNREAD') && !readFileSync(join(clean, 'extra.mol'), 'utf8').includes('Nobody'))
  check('what --fix removed checks clean', molten('check', clean, '--json').code === 0)

  // A file named for something else moves to its module's name, unless something goes with it by name.
  const moved = join(scratch, 'lint-move')
  rmSync(moved, { recursive: true, force: true })
  mkdirSync(moved, { recursive: true })
  writeFileSync(join(moved, 'wrong.mol'), 'module demo.right\n')
  writeFileSync(join(moved, 'kept.mol'), 'module demo.other\n')
  writeFileSync(join(moved, 'kept.host.hpp'), '// a host for kept.mol\n')
  molten('lint', moved, '--fix')
  check('--fix moves a file to its module name', existsSync(join(moved, 'right.mol')) && !existsSync(join(moved, 'wrong.mol')))
  check('--fix leaves a file with a host beside it', existsSync(join(moved, 'kept.mol')))

  // molten.json: root and prefix find a module in a folder, and lint levels.
  const proj = join(scratch, 'lint-project')
  rmSync(proj, { recursive: true, force: true })
  mkdirSync(join(proj, 'src/ships'), { recursive: true })
  writeFileSync(join(proj, 'molten.json'), JSON.stringify({ schema: 'molten-project@1', root: 'src', prefix: 'game', lint: { deny: ['MOL0711'] } }))
  writeFileSync(join(proj, 'src/main.mol'), 'module game.main\n\nuse game.ships.hull\n\nfn top() -> i32 {\n  return hull.size()\n}\n')
  writeFileSync(join(proj, 'src/ships/hull.mol'), 'module game.ships.hull\n\nfn size() -> i32 {\n  return 4\n}\n')
  check('check finds a module where molten.json says', molten('check', join(proj, 'src/main.mol'), '--json').code === 0, molten('check', join(proj, 'src/main.mol')).out)
  check('lint on a project is clean', molten('lint', proj).code === 0, molten('lint', proj).out)
  writeFileSync(join(proj, 'src/ships/hull.mol'), 'module game.ships.hull\n\nfn Size() -> i32 {\n  return 4\n}\n')
  writeFileSync(join(proj, 'src/main.mol'), 'module game.main\n\nuse game.ships.hull\n\nfn top() -> i32 {\n  return hull.Size()\n}\n')
  check('molten.json deny makes a lint an error', molten('lint', proj).code === 1)

  // molten.json paths: a game whose modules come from another checkout, as the space game uses the examples.
  const paths = join(scratch, 'lint-paths')
  rmSync(paths, { recursive: true, force: true })
  mkdirSync(join(paths, 'engine/examples'), { recursive: true })
  mkdirSync(join(paths, 'game'), { recursive: true })
  const run = (env, ...argv) => {
    const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: compiler, env: { ...process.env, MOLTEN_PATH: '', ...env } })
    return { code: r.status, out: r.stdout, err: r.stderr }
  }
  // The shared module breaks every rule lint has, so any lint of it would show.
  const shared = 'module space.flight\n\nconst topSpeed: i32 = 9\n\ntype Damage {\n  hits: i32\n}\n\nfn Thrust(a: i32) -> i32 {\n  return a + topSpeed\n}\n'
  writeFileSync(join(paths, 'engine/examples/flight.mol'), shared)
  writeFileSync(join(paths, 'game/game.mol'), 'module space.game\n\nuse space.flight\n\nfn wear(d: Damage) -> i32 {\n  return flight.Thrust(d.hits)\n}\n')
  const gameEntry = join(paths, 'game/game.mol')
  check('without paths a module from elsewhere is unknown', run({}, 'check', gameEntry).code !== 0)
  const project = (o) => writeFileSync(join(paths, 'game/molten.json'), JSON.stringify({ schema: 'molten-project@1', prefix: 'space', ...o }))
  project({ paths: ['../engine/examples'] })
  check('molten.json paths find a module in another folder', run({}, 'check', gameEntry, '--json').code === 0, run({}, 'check', gameEntry).out)
  check('build uses molten.json paths too', run({}, 'build', '--target', 'cpp', gameEntry, '-o', join(paths, 'out'), '--json').code === 0)
  const linted = JSON.parse(run({}, 'lint', join(paths, 'game'), '--json').out)
  check('lint on the game is clean, and never lints a module from a path', linted.ok === true && linted.diagnostics.length === 0, JSON.stringify(linted.diagnostics))
  check('lint ran the code rules, so the paths resolved', linted.checked === true)
  check('lint --fix never edits a module from a path', (run({}, 'lint', join(paths, 'game'), '--fix'), readFileSync(join(paths, 'engine/examples/flight.mol'), 'utf8') === shared))
  // An error in a path's module isn't the project's to report, but lint says the code rules didn't run.
  writeFileSync(join(paths, 'engine/examples/flight.mol'), shared.replace('return a + topSpeed', 'return a + topSpeed + true'))
  const broken = JSON.parse(run({}, 'lint', join(paths, 'game'), '--json').out)
  check('an error in a path module is not listed as the project\'s', broken.diagnostics.length === 0, JSON.stringify(broken.diagnostics))
  check('lint says the code rules did not run, and where the error is', broken.checked === false && /flight\.mol:\d+:\d+ MOL/.test(broken.unchecked ?? ''), JSON.stringify(broken))
  check('and says it in plain output', run({}, 'lint', join(paths, 'game')).out.includes("code rules (MOL0720-0722) didn't run"))
  writeFileSync(join(paths, 'engine/examples/flight.mol'), shared)
  // A name the game shares with a path's module isn't renamed, since the rename would reach that file.
  writeFileSync(join(paths, 'game/game.mol'), 'module space.game\n\nuse space.flight\n\nfn Thrust(d: Damage) -> i32 {\n  return flight.Thrust(d.hits)\n}\n')
  const shares = JSON.parse(run({}, 'lint', join(paths, 'game'), '--json').out).diagnostics.find((d) => d.code === 'MOL0711')
  check('a rename that would reach a path module is blocked', shares && shares.applies === false && /Thrust|module path/.test(shares.blocked), JSON.stringify(shares))
  writeFileSync(join(paths, 'game/game.mol'), 'module space.game\n\nuse space.flight\n\nfn wear(d: Damage) -> i32 {\n  return flight.Thrust(d.hits)\n}\n')
  // A path inside the project's folder is still not the project's.
  mkdirSync(join(paths, 'game/vendor'), { recursive: true })
  writeFileSync(join(paths, 'game/vendor/flight.mol'), shared)
  project({ paths: ['vendor'] })
  check('a path inside the project resolves', run({}, 'check', gameEntry, '--json').code === 0, run({}, 'check', gameEntry).out)
  const inside = JSON.parse(run({}, 'lint', join(paths, 'game'), '--json').out)
  check('lint skips a path inside the project', inside.diagnostics.every((d) => !d.file.includes('vendor')), JSON.stringify(inside.diagnostics))
  check('fmt skips a path inside the project', run({}, 'fmt', join(paths, 'game'), '--check').code === 0 || !run({}, 'fmt', join(paths, 'game'), '--check').out.includes('vendor'))
  rmSync(join(paths, 'game/vendor'), { recursive: true, force: true })
  // ${NAME}: from the environment, and a clear error when it isn't set.
  project({ paths: ['${KEEL_ENGINE_TEST}/examples'] })
  check('${NAME} in a path comes from the environment', run({ KEEL_ENGINE_TEST: join(paths, 'engine') }, 'check', gameEntry, '--json').code === 0)
  const unset = run({ KEEL_ENGINE_TEST: '' }, 'check', gameEntry)
  check('an unset ${NAME} stops check, and says which', unset.code !== 0 && unset.out.includes('MOL0730') && unset.out.includes('KEEL_ENGINE_TEST') && unset.out.includes("isn't set"), unset.out)
  const unsetLint = run({ KEEL_ENGINE_TEST: '' }, 'lint', join(paths, 'game'), '--json')
  check('lint says it once, as MOL0730', unsetLint.code !== 0 && JSON.parse(unsetLint.out).diagnostics.filter((d) => d.code === 'MOL0730').length === 1, unsetLint.out)
  project({ paths: ['${KEEL_ENGINE_TEST:-../engine}/examples'] })
  check('${NAME:-folder} falls back when NAME is not set', run({ KEEL_ENGINE_TEST: '' }, 'check', gameEntry, '--json').code === 0, run({ KEEL_ENGINE_TEST: '' }, 'check', gameEntry).out)
  check('and NAME wins when it is set', run({ KEEL_ENGINE_TEST: join(paths, 'nowhere') }, 'check', gameEntry).out.includes("isn't a folder"))
  project({ paths: ['../nowhere'] })
  check('a path that isn\'t a folder is refused', run({}, 'check', gameEntry).out.includes("isn't a folder"))
  project({ paths: '../engine/examples' })
  check('paths is a list', run({}, 'check', gameEntry).out.includes('paths is a list'))
  // MOLTEN_PATH still works with no molten.json, as the space game's build uses it today.
  rmSync(join(paths, 'game/molten.json'))
  check('MOLTEN_PATH still finds it', run({ MOLTEN_PATH: join(paths, 'engine/examples') }, 'check', gameEntry, '--json').code === 0)
}

// --- Projects: molten new, molten project, molten examples, and a project's host and replays folders. ---

{
  const base = join(scratch, 'projects')
  rmSync(base, { recursive: true, force: true })
  mkdirSync(base, { recursive: true })
  const at = (dir, ...argv) => {
    const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: dir, env: { ...process.env, MOLTEN_PATH: '', KEEL_EXAMPLES: join(base, 'shelf') } })
    return { code: r.status, out: r.stdout, err: r.stderr }
  }
  // An empty project: it checks, lints and formats clean, molten project lists it, and its replay plays.
  check('molten new makes a project', at(base, 'new', 'hello').code === 0)
  const hello = join(base, 'hello')
  for (const f of ['molten.json', 'src/game.mol', 'replays/game.replay.json', 'assets']) check(`molten new makes ${f}`, existsSync(join(hello, f)))
  check('a new project checks clean', at(hello, 'check', 'src/game.mol', '--json').code === 0, at(hello, 'check', 'src/game.mol').out)
  const helloLint = JSON.parse(at(hello, 'lint', '.', '--json').out)
  check('a new project lints clean', helloLint.ok && helloLint.checked && helloLint.diagnostics.length === 0, JSON.stringify(helloLint))
  check('a new project is formatted', at(hello, 'fmt', '--check').code === 0)
  const view = JSON.parse(at(base, 'project', 'hello', '--json').out)
  const p = view.project
  check('molten project reads it', view.ok === true && p.version === 2 && p.name === 'hello' && p.title === 'Hello' && p.entry === 'hello/src/game.mol' && p.checks === true, JSON.stringify(view).slice(0, 600))
  check('molten project lists modules, files, targets, replays and assets', p.modules.length === 1 && p.modules[0].own && p.files.length === 1 && p.targets[0]?.id === 'browser' && p.replays.files.length === 1 && p.replays.default === 'hello/replays/game.replay.json' && p.assets.folder === 'hello/assets')
  check('molten project from inside the project', JSON.parse(at(join(hello, 'src'), 'project', '--json').out).project?.name === 'hello')
  check('molten new refuses a folder with something in it', at(base, 'new', 'hello').code !== 0)
  if (!fast) {
    const played = at(hello, 'replay', '--json')
    check('a new project plays its replay, with no file named', played.code === 0 && JSON.parse(played.out).frames === 60, played.out.slice(0, 300) + played.err.slice(0, 300))
  }

  // What molten project says is missing, as MOL0731.
  const broken = join(base, 'broken')
  cpSync(hello, broken, { recursive: true })
  const json = JSON.parse(readFileSync(join(broken, 'molten.json'), 'utf8'))
  writeFileSync(join(broken, 'molten.json'), JSON.stringify({ ...json, name: 'broken', replay: 'replays/gone.replay.json', targets: ['browser', 'no-such-machine', { target: 'gbc', replay: 'replays/gbc.replay.json' }] }))
  const bad = JSON.parse(at(base, 'project', 'broken', '--json').out)
  const said = bad.diagnostics.map((d) => d.message).join('\n')
  check('molten project says a missing replay', bad.ok === false && /gone\.replay\.json/.test(said) && bad.diagnostics.every((d) => d.code === 'MOL0731'), said)
  check('molten project says an unknown target', /no-such-machine/.test(said))
  check('molten project says a target\'s missing replay', /gbc\.replay\.json/.test(said))
  check('molten project still lists what is there', bad.project.targets.some((t) => t.id === 'gbc' && t.class === 'tiles-8'))
  // A class or a lane stands for its machines.
  writeFileSync(join(broken, 'molten.json'), JSON.stringify({ ...json, name: 'broken', targets: ['tiles-8'] }))
  const byClass = JSON.parse(at(base, 'project', 'broken', '--json').out).project.targets
  check('a class in targets is every machine of it', byClass.length > 1 && byClass.every((t) => t.class === 'tiles-8' && t.from === 'tiles-8'), JSON.stringify(byClass.map((t) => t.id)))
  writeFileSync(join(broken, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'Broken', entry: 'src/game.mol' }))
  check('a bad name is MOL0730', JSON.parse(at(base, 'project', 'broken', '--json').out).diagnostics[0]?.code === 'MOL0730')
  writeFileSync(join(broken, 'molten.json'), JSON.stringify({ schema: 'molten-project@1', host: 'x' }))
  check('@2 fields are refused in @1', at(base, 'check', join(broken, 'src/game.mol')).out.includes('MOL0730'))
  check('molten project with no molten.json says so', at(scratch, 'project', '--json').code !== 0)

  // An example to copy, with a host folder, replays apart from the source, sections and module paths.
  const shelf = join(base, 'shelf')
  const ex = join(shelf, 'demo')
  mkdirSync(join(ex, 'src'), { recursive: true })
  mkdirSync(join(ex, 'host'), { recursive: true })
  mkdirSync(join(ex, 'replays'), { recursive: true })
  mkdirSync(join(shelf, 'shared'), { recursive: true })
  writeFileSync(join(shelf, 'shared/bits.mol'), 'module demo.bits\n\nfn step(a: i32) -> i32 {\n  return min(a + 1, 1000)\n}\n')
  writeFileSync(join(ex, 'src/stubs.mol'), 'module stubs\n\nstub fn hosted() -> i32\n')
  writeFileSync(join(ex, 'src/game.mol'), 'module demo.game\n\nuse demo.bits\nuse stubs\n\nkind Counter {\n  key id: u32\n  tier core\n  var steps: i32 = 0\n\n  rule climb {\n    steps = bits.step(steps) + hosted() + bonus()\n  }\n}\n\nfn bonus() -> i32 {\n  return 0\n}\n\ntarget gbc {\n  fn bonus() -> i32 {\n    return 0\n  }\n\n  core kind Counter whole {\n    key id: u8\n    keep gbc 2\n    var steps: u8 = 0\n\n    rule climb {\n      steps = steps + 1\n    }\n  }\n}\n')
  writeFileSync(join(ex, 'host/game.host.hpp'), '// The stub the game names.\n#pragma once\n\nnamespace stubs {\nint32_t hosted() { return 0; }\n}\n')
  writeFileSync(join(ex, 'replays/game.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: '../src/game.mol', seed: 1, frames: 30, inputs: [{ frame: 0, spawn: 'Counter', value: { id: 1 } }], expect: [{ frame: 30, path: 'Counter[0].steps', equals: 30 }] }, null, 2))
  writeFileSync(join(ex, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'demo', title: 'Demo', entry: 'src/game.mol', prefix: 'demo', paths: ['../shared'], host: 'host', targets: ['gbc'], replays: 'replays', replay: 'replays/game.replay.json', saves: 'demo.saves' }, null, 2))
  writeFileSync(join(shelf, 'examples.json'), JSON.stringify({ schema: 'molten-examples@1', examples: [{ id: 'demo', title: 'Demo', text: 'A counter.', folder: 'demo', thumbnail: 'demo/thumb.png' }] }))
  const listed = JSON.parse(at(base, 'examples', '--json').out).examples
  check('molten examples lists the shelf', listed.length === 1 && listed[0].id === 'demo' && listed[0].present === true && listed[0].folder === ex, JSON.stringify(listed))
  const exView = JSON.parse(at(base, 'project', ex, '--json').out)
  check('the example is a whole project', exView.ok === true && exView.project.checks === true, JSON.stringify(exView.diagnostics))
  const gbc = exView.project.targets.find((t) => t.id === 'gbc')
  check('molten project gives a target the sections it plays', gbc?.sections.length === 1 && gbc.sections[0].name === 'gbc' && gbc.sections[0].line === 20, JSON.stringify(gbc))
  check('a module from a path is listed, not owned', exView.project.modules.some((m) => m.name === 'demo.bits' && m.own === false))
  if (!fast) {
    const r = at(ex, 'replay', '--json')
    check('a replay apart from the source plays, with the host from the host folder', r.code === 0 && JSON.parse(r.out).failures === 0, r.out.slice(0, 400))
  }
  // A name a host file says isn't renamed, now that the host has a folder of its own.
  const exLint = JSON.parse(at(ex, 'lint', '.', '--json').out)
  check('the example lints clean', exLint.ok && exLint.diagnostics.length === 0, JSON.stringify(exLint.diagnostics))

  // A copy is the user's own: its name, title and saves, and paths that hold from where it lands.
  const copy = join(base, 'mine')
  check('molten new --example copies it', at(base, 'new', 'mine', '--example', 'demo', '--title', 'Mine').code === 0)
  const mine = JSON.parse(readFileSync(join(copy, 'molten.json'), 'utf8'))
  check('the copy has its own name, title and saves id', mine.name === 'mine' && mine.title === 'Mine' && mine.saves === 'mine' && mine.entry === 'src/game.mol')
  // The shelf is inside this engine's checkout, so its path is written from ${KEEL_ENGINE}; any other is made absolute.
  check('a relative path in the copy holds from anywhere', mine.paths.length === 1 && mine.paths[0] === '${KEEL_ENGINE}/' + relative(resolve(compiler, '..'), join(shelf, 'shared')), JSON.stringify(mine.paths))
  check('the copy checks clean', at(copy, 'check', 'src/game.mol', '--json').code === 0, at(copy, 'check', 'src/game.mol').out)
  check('the copy is a whole project', JSON.parse(at(base, 'project', 'mine', '--json').out).ok === true)
  check('the copy has the host and replays', existsSync(join(copy, 'host/game.host.hpp')) && existsSync(join(copy, 'replays/game.replay.json')))
  check('molten new --from copies a folder', at(base, 'new', 'again', '--from', ex).code === 0 && existsSync(join(base, 'again/src/game.mol')))
  check('an unknown example is refused', at(base, 'new', 'nope', '--example', 'nothing').code !== 0)
  // ${KEEL_ENGINE} with nothing set is the engine this molten came from.
  writeFileSync(join(copy, 'molten.json'), JSON.stringify({ ...mine, paths: ['${KEEL_ENGINE}/compiler/examples'] }))
  const engine = spawnSync(bin, ['project', copy, '--json'], { encoding: 'utf8', cwd: base, env: { ...process.env, KEEL_ENGINE: '' } })
  check('${KEEL_ENGINE} unset is this molten\'s engine', JSON.parse(engine.stdout).project?.paths[0] === join(compiler, 'examples'), engine.stdout.slice(0, 400))
}

// --- An installed molten: a copy outside any checkout finds the engine at ~/.keel/engine, or says how to. ---

{
  const away = mkdtempSync(join(tmpdir(), 'molten-installed-'))
  const home = join(away, 'home')
  mkdirSync(join(away, 'bin'), { recursive: true })
  mkdirSync(join(home, '.keel'), { recursive: true })
  const copied = join(away, 'bin/molten')
  cpSync(bin, copied)
  const clean = { ...process.env, HOME: home }
  for (const name of ['KEEL_ENGINE', 'KEEL_TARGETS_DIR', 'MOLTEN_PATH', 'KEEL_PRIVATE_DIR', 'KEEL_TARGET_PACKS', 'KEEL_EXAMPLES']) delete clean[name]
  const installed = (cwd, ...argv) => {
    const r = spawnSync(copied, argv, { encoding: 'utf8', cwd, env: clean })
    return { code: r.status, out: r.stdout, err: r.stderr }
  }
  // A project that ships on a machine and uses the engine's shared modules.
  const game = join(away, 'game')
  installed(away, 'new', 'game')
  const json = JSON.parse(readFileSync(join(game, 'molten.json'), 'utf8'))
  writeFileSync(join(game, 'molten.json'), JSON.stringify({ ...json, targets: ['gbc', 'tiles-16'] }))
  // Both classes take only what their sections bring whole, so the counter has a cut for each, sized for it.
  writeFileSync(join(game, 'src/game.mol'), readFileSync(join(game, 'src/game.mol'), 'utf8') + '\ntarget tiles8 {\n  kind Counter whole {\n    key id: u8\n    keep gbc 2\n    var steps: u8 = 0\n\n    rule climb {\n      steps = steps + 1\n    }\n  }\n}\n\ntarget tiles16 {\n  kind Counter whole {\n    key id: u8\n    keep gba 2, snes 2, md 2\n    var steps: u16 = 0\n\n    rule climb {\n      steps = steps + 1\n    }\n  }\n}\n')

  // No engine anywhere: one problem that says where molten looked and what to set, not "no target".
  const lost = JSON.parse(installed(away, 'project', 'game', '--json').out)
  const lostSaid = lost.diagnostics.map((d) => d.message).join('\n')
  check('installed, no engine: molten project says it found no profiles, once', lost.ok === false && lost.diagnostics.filter((d) => /no target profiles/.test(d.message)).length === 1 && /~\/\.keel\/engine/.test(lostSaid) && /KEEL_ENGINE/.test(lostSaid) && !/is no target/.test(lostSaid), lostSaid)
  writeFileSync(join(game, 'molten.json'), JSON.stringify({ ...json, paths: ['${KEEL_ENGINE}/compiler/examples'], targets: ['gbc', 'tiles-16'] }))
  const lostPath = installed(away, 'check', join(game, 'src/game.mol'))
  check('installed, no engine: ${KEEL_ENGINE} says where molten looked', lostPath.code !== 0 && /KEEL_ENGINE/.test(lostPath.out) && /~\/\.keel\/engine/.test(lostPath.out), lostPath.out.slice(0, 400))
  const lostTargets = installed(away, 'targets', '--json')
  check('installed, no engine: molten targets says how to point it at one', lostTargets.code !== 0 && /~\/\.keel\/engine/.test(lostTargets.out), lostTargets.out.slice(0, 300))

  // ~/.keel/engine linked to this checkout: everything the engine supplies is found.
  symlinkSync(resolve(compiler, '..'), join(home, '.keel/engine'))
  const found = JSON.parse(installed(away, 'project', 'game', '--json').out)
  check('installed: molten project reads every target through ~/.keel/engine', found.ok === true && found.project.targets.some((t) => t.id === 'gbc') && found.project.targets.filter((t) => t.from === 'tiles-16').length > 1, JSON.stringify(found.diagnostics))
  check('installed: ${KEEL_ENGINE} is ~/.keel/engine', found.project.paths[0]?.endsWith('/compiler/examples') && existsSync(found.project.paths[0]), JSON.stringify(found.project.paths))
  const targetsList = installed(away, 'targets', '--json')
  check('installed: molten targets lists the profiles', targetsList.code === 0 && JSON.parse(targetsList.out).targets?.some((t) => t.id === 'gbc'), targetsList.out.slice(0, 300))
  const toolsList = installed(away, 'tools', 'list', '--json')
  check('installed: molten tools keeps tools under the home it runs in', toolsList.code === 0 && JSON.parse(toolsList.out).folder === join(home, '.keel/tools'), toolsList.out.slice(0, 300) + toolsList.err.slice(0, 300))
  const pins = installed(away, 'tools', 'list', 'gbc', '--json')
  check('installed: molten tools reads a target\'s pins from the engine', pins.code === 0 && JSON.parse(pins.out).tools.some((t) => t.id === 'gbdk-2020'), pins.out.slice(0, 300))
  const artHere = molten('art', join(examples, 'gbc_game.mol'), '--target', 'gbc')
  const artThere = installed(away, 'art', join(examples, 'gbc_game.mol'), '--target', 'gbc')
  check('installed: molten art gives what the checkout\'s molten gives', artHere.code === 0 && artThere.code === artHere.code && artThere.out === artHere.out, artThere.out.slice(0, 200) + artThere.err.slice(0, 200))
  check('installed: a project checks with the engine\'s modules', installed(game, 'check', 'src/game.mol', '--json').code === 0)
  // KEEL_ENGINE, when set to an engine, wins over ~/.keel/engine.
  const named = spawnSync(copied, ['project', 'game', '--json'], { encoding: 'utf8', cwd: away, env: { ...clean, HOME: join(away, 'nowhere'), KEEL_ENGINE: resolve(compiler, '..') } })
  check('installed: KEEL_ENGINE names the engine', JSON.parse(named.stdout).ok === true, named.stdout.slice(0, 300))
  rmSync(away, { recursive: true, force: true })
}

// --- molten lsp: a scripted session over stdio. ---

{
  const session = spawnSync('node', [join(here, 'lsp_session.mjs'), resolve(bin), scratch, join(here, 'format/messy.mol'), join(here, 'format/messy.expected.mol')], { encoding: 'utf8', timeout: 60000 })
  const lines = session.stdout.split('\n').filter((l) => /^(pass|FAIL)  /.test(l))
  for (const line of lines) check(line.slice(6), line.startsWith('pass'), line)
  check('lsp: the session ran every check', lines.length >= 23 && session.status === 0, session.stdout.slice(-400) + session.stderr.slice(-400))
  // The VS Code extension's client for it, under node with a stand-in for the editor.
  const wired = spawnSync('node', [join(compiler, 'editors/vscode/test/lsp.test.cjs'), resolve(bin), scratch], { encoding: 'utf8', timeout: 60000 })
  check('the VS Code extension drives molten lsp', wired.status === 0, wired.stdout.slice(-600))
  // The editor's molten.modulePaths, for a game with no molten.json: one scripted exchange, with and without it.
  const game = join(scratch, 'lsp-paths')
  rmSync(game, { recursive: true, force: true })
  mkdirSync(join(game, 'engine'), { recursive: true })
  mkdirSync(join(game, 'game'), { recursive: true })
  writeFileSync(join(game, 'engine/flight.mol'), 'module space.flight\n\nfn thrust(a: i32) -> i32 {\n  return a + 1\n}\n')
  const text = 'module space.game\n\nuse space.flight\n\nfn go() -> i32 {\n  return flight.thrust(2)\n}\n'
  writeFileSync(join(game, 'game/game.mol'), text)
  const uri = pathToFileURL(join(game, 'game/game.mol')).href
  const frame = (m) => { const b = JSON.stringify({ jsonrpc: '2.0', ...m }); return `Content-Length: ${Buffer.byteLength(b)}\r\n\r\n${b}` }
  const exchange = (options) => {
    const input = [
      frame({ id: 1, method: 'initialize', params: { processId: null, rootUri: pathToFileURL(game).href, capabilities: {}, initializationOptions: options } }),
      frame({ method: 'textDocument/didOpen', params: { textDocument: { uri, languageId: 'molten', version: 1, text } } }),
      frame({ id: 2, method: 'shutdown', params: null }),
      frame({ method: 'exit', params: null }),
    ].join('')
    const r = spawnSync(bin, ['lsp'], { input, encoding: 'utf8', timeout: 20000, env: { ...process.env, MOLTEN_PATH: '' } })
    const notes = []
    let rest = Buffer.from(r.stdout ?? '', 'utf8')
    for (let head = rest.indexOf('\r\n\r\n'); head >= 0; head = rest.indexOf('\r\n\r\n')) {
      const length = Number(/Content-Length: (\d+)/.exec(rest.slice(0, head).toString())?.[1] ?? -1)
      if (length < 0 || rest.length < head + 4 + length) break
      notes.push(JSON.parse(rest.slice(head + 4, head + 4 + length).toString('utf8')))
      rest = rest.slice(head + 4 + length)
    }
    return notes.filter((n) => n.method === 'textDocument/publishDiagnostics' && n.params.uri === uri).pop()?.params.diagnostics
  }
  const without = exchange({})
  check('lsp: without module paths, the used module is missing', Array.isArray(without) && without.some((d) => d.severity === 1), JSON.stringify(without))
  const withPaths = exchange({ modulePaths: ['engine'] })
  check('lsp: molten.modulePaths finds it, relative to the workspace', Array.isArray(withPaths) && withPaths.length === 0, JSON.stringify(withPaths))
}

// --- outline. ---

{
  const text = molten('outline', 'Ship', examples).out
  check('outline matches its snapshot', text === readFileSync(join(here, 'outline/Ship.txt'), 'utf8'), text)
  const json = JSON.parse(molten('outline', 'Ship', examples, '--json').out)
  check('outline --json names the kind', json.kind === 'kind' && json.name === 'Ship' && json.file.endsWith('ship.mol'))
  const shield = json.members.find((m) => m.name === 'shield_share')
  check('outline --json gives inferred types', shield?.type === 'num', JSON.stringify(shield))
  const body = JSON.stringify(json)
  check('outline has no rule bodies', !body.includes('shield_wait - 1') && !text.includes('spawn Bolt'))
}

// --- check --json is the same bytes every time. ---

{
  const a = molten('check', join(examples, 'planet.mol'), '--json').out
  const b = molten('check', join(examples, 'planet.mol'), '--json').out
  check('check --json repeats exactly', a === b)
}

// --- Lowered semantics, compiled and run under the undefined behaviour sanitizer. ---

{
  const out = join(scratch, 'lower')
  mkdirSync(out)
  const built = molten('build', '--target', 'cpp', join(here, 'lower/numbers.mol'), '-o', join(out, 'gen'))
  check('numbers.mol lowers in full', built.code === 0, built.out)
  const exe = join(out, 'numbers')
  {
    // A planet: home, draw space and spawn each are all C++ now, with no --partial, and what it writes compiles.
    const planet = join(out, 'planet')
    const whole = molten('build', '--target', 'cpp', join(here, '../examples/planet.mol'), '-o', planet)
    check('planet.mol builds without --partial', whole.code === 0 && !/Partial build/.test(readFileSync(join(planet, 'planet.hpp'), 'utf8')), whole.out.slice(0, 400))
    writeFileSync(join(planet, 'all.cpp'), '#include "molten_world.hpp"\nint main() {}\n')
    const typed = spawnSync('clang++', ['-std=c++20', '-fsyntax-only', '-w', `-I${planet}`, join(planet, 'all.cpp')], { encoding: 'utf8' })
    check('planet.mol\'s C++ compiles', typed.status === 0, typed.stderr.slice(0, 400))
  }
  {
    const each = spawnSync(bin, ['replay', join(here, 'each/each.replay.json'), '--json'], { encoding: 'utf8', cwd: compiler, env: { ...process.env, MOLTEN_PATH: join(here, '../examples') } })
    check('spawn each makes one row per item, once, from its row', each.status === 0, each.stdout.slice(0, 500))
  }
  for (const name of ['plain', 'cut']) {
    const held = spawnSync(bin, ['replay', join(here, `motion/${name}.replay.json`), '--json'], { encoding: 'utf8', cwd: compiler })
    check(`fix on anim and camera: the ${name} build reads its own frames, view and camera`, held.status === 0, held.stdout.slice(0, 500))
  }
  for (const [name, line, code] of [['frames', 'fix Car.anim.drive frames: 0', 'MOL0515'], ['view', 'fix Car.anim.drive view: sideways', 'MOL0515'], ['name', 'fix Car.anim.nope frames: 4', 'MOL0514'], ['owner', 'fix Bus.anim.drive frames: 4', 'MOL0514'], ['field', 'fix Car.anim.drive speed: 4', 'MOL0514'], ['camera value', 'fix game.camera = sideways', 'MOL0'], ['camera owner', 'fix Car.camera view: top', 'MOL0514']]) {
    const bad = join(out, 'motion_bad.mol')
    writeFileSync(bad, readFileSync(join(here, 'motion/motion.mol'), 'utf8').replace(line.includes('camera') ? 'fix game.camera = top_down' : 'fix Car.anim.drive frames: 4 view: top', line))
    const got = spawnSync(bin, ['build', '--target', 'gbc', bad, '-o', join(out, 'motion_bad'), '--json'], { encoding: 'utf8', cwd: compiler })
    check(`a bad motion fix is refused: ${name}`, got.status !== 0 && got.stdout.includes(code), (got.stdout + got.stderr).slice(0, 300))
  }
  {
    // Save and load through the real stores: a folder natively, localStorage in WASM. A bad save starts a new game.
    const folder = join(out, 'save')
    mkdirSync(folder, { recursive: true })
    const made = spawnSync(bin, ['step', join(here, 'save/keep.mol'), '--ticks', '1', '--seed', '1', '--save', join(folder, 'x.json')], { encoding: 'utf8', cwd: compiler, env: { ...process.env, MOLTEN_RUN_SOURCE: folder } })
    check('save: the game is written', made.status === 0, (made.stdout + made.stderr).slice(0, 300))
    const host = join(folder, 'keep')
    const built = spawnSync('clang++', ['-std=c++20', '-O1', '-w', `-I${folder}`, join(here, 'save/keep.cpp'), '-o', host], { encoding: 'utf8' })
    check('save: the host compiles', built.status === 0, built.stderr.slice(0, 600))
    const store = join(folder, 'store')
    const go = (mode) => spawnSync(host, [mode, store], { encoding: 'utf8' }).stdout.trim()
    check('save: a first run has nothing to load', go('run') === '25 25 0', go.name)
    const file = join(store, 'keep-test.save')
    check('save: load brings back only what save names', go('load') === '26 1 1')
    const good = readFileSync(file, 'utf8')
    check('save: the file names its schema', JSON.parse(good).schema === 'molten-save@1')
    writeFileSync(file, good.replace('"coins":26', '"coins":999'))
    check('save: a changed file is refused', go('load') === '1 1 0')
    writeFileSync(file, good.slice(0, good.length - 9))
    check('save: a cut file is refused', go('load') === '1 1 0')
    writeFileSync(file, good.replace('molten-save@1', 'molten-save@9'))
    check('save: another schema is refused', go('load') === '1 1 0')
    rmSync(store, { recursive: true, force: true })
    writeFileSync(store, 'not a folder')
    check('save: a store that can\'t write still plays', go('run') === '25 25 0')
    if (spawnSync('emcc', ['--version'], { encoding: 'utf8' }).status === 0) {
      const page = join(folder, 'keep.mjs')
      const wasm = spawnSync('emcc', ['-std=c++20', '-O1', '-w', `-I${folder}`, join(here, 'save/keep.cpp'), '-sMODULARIZE', '-sEXPORT_ES6', '-sENVIRONMENT=node', '-sEXPORTED_FUNCTIONS=_main,_malloc', '-sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8', '-o', page], { encoding: 'utf8' })
      check('save: the WASM host compiles', wasm.status === 0, wasm.stderr.slice(0, 600))
      const script = `import make from ${JSON.stringify(page)}; const lines = []; const items = new Map(); const run = async () => { await make({ print: (l) => lines.push(l) }); };
globalThis.localStorage = { getItem: (k) => items.get(k) ?? null, setItem: (k, v) => items.set(k, v), removeItem: (k) => items.delete(k) };
await run(); await run();
Object.defineProperty(globalThis, 'localStorage', { get() { throw new Error('blocked'); } });
await run();
console.log(JSON.stringify(lines));`
      const script_file = join(folder, 'page.mjs')
      writeFileSync(script_file, script)
      const seen = spawnSync(process.execPath, [script_file], { encoding: 'utf8' })
      check('save: localStorage keeps it, and a blocked store still plays', seen.stdout.trim() === '["25 25 0","50 25 1","25 25 0"]', (seen.stdout + seen.stderr).slice(0, 400))
    }
  }
  const compile = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-fsanitize=undefined', '-fno-sanitize-recover=undefined', `-I${out}`, join(here, 'lower/numbers.cpp'), '-o', exe], { encoding: 'utf8' })
  check('numbers compiles', compile.status === 0, compile.stderr)
  if (compile.status === 0) {
    const run = spawnSync(exe, { encoding: 'utf8' })
    check('numbers behave as Molten says', run.status === 0, run.stdout + run.stderr)
  }
}


// --- A screen on the engine, read from another kind, and a module found by MOLTEN_PATH. ---

{
  const entry = join(here, 'screen/shop.mol')
  const env = { ...process.env, MOLTEN_PATH: join(here, 'screen/more') }
  const tool = (...argv) => { const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: compiler, env }); return { code: r.status, out: r.stdout, err: r.stderr } }
  check('a module outside the folder is unknown without MOLTEN_PATH', molten('check', entry, '--json').code !== 0)
  const checked = tool('check', entry, '--json')
  check('MOLTEN_PATH finds a module', checked.code === 0, checked.out.slice(0, 400))
  const out = join(scratch, 'shop')
  const built = tool('build', '--target', 'cpp', entry, '-o', out, '--keep-all', '--json')
  check('the screen builds', built.code === 0, built.out.slice(0, 600))
  const header = built.code === 0 ? readFileSync(join(out, 'shop.hpp'), 'utf8') : ''
  check('a button names its action and is off when asked', header.includes('stubs::ui::button("Buy", !(') && header.includes('"game.buy"'), header.slice(0, 200))
  check('a button has no quotes in its label', !header.includes('\\"Buy\\"'))
  check('a table row ends', header.includes('stubs::ui::cell("Good"') && header.includes('stubs::ui::row();'))
  const stepped = tool('step', entry, '--ticks', '4', '--seed', '1', '--save', join(scratch, 'shop.replay.json'), '--json')
  check('it runs', stepped.code === 0, stepped.out.slice(0, 600))
  const seen = JSON.parse(tool('snapshot', entry, '--frame', '2', '--json').out)
  const crates = seen.tables.find((t) => t.name === 'Crate').columns
  check('closest takes the row with the least, and an optional if holds a value', JSON.stringify(crates.nearest) === '[2,2,3]' && JSON.stringify(crates.picked) === '[1,2,3]', JSON.stringify(crates))
  check('code_at, text_size and holes', seen.lets.game[0].line === 'Cargo 4 97 5', JSON.stringify(seen.lets))
  const fix = join(scratch, 'rs')
  mkdirSync(fix, { recursive: true })
  spawnSync(bin, ['step', entry, '--ticks', '1', '--seed', '1', '--save', join(scratch, 'shop2.replay.json')], { encoding: 'utf8', cwd: compiler, env: { ...env, MOLTEN_RUN_SOURCE: fix } })
  check('a state read is passed to the row', readFileSync(join(fix, 'shop.hpp'), 'utf8').includes('state_game'))
}

// --- melt: each function comes out one of three ways, and a function never comes out changed. ---

{
  const folder = join(scratch, 'melt')
  mkdirSync(folder)
  const source = join(folder, 'small.cpp')
  writeFileSync(source, `namespace n {
struct P { double x, y; std::vector<float> rows; };
enum class Kind { box, wedge };
double gap(double a, double b, double c) { return a - (b - c); }
double soft(double v) {
  double h = v < 0 ? 0 : v;
  h = h * h;
  if (h > 1) h = 1;
  return h;
}
double row(const P& p, int i) { return p.x + p.rows[i]; }
double half(const P& p, int i) { return p.rows[i] * 0.5; }
double half_left(const P& p, int i) { return 0.5 * p.rows[i]; }
double total(double n) { double s = 0; for (int i = 0; i < 3; ++i) s += n; return s; }
double walk(double x, int n) { double s = 0, a = 1; for (int i = 0; i < n; ++i) { s += a * x; a *= 0.5; x = x + i; } return s + a; }
double stop(double n) { double s = 0; for (int i = 0; i < 3; ++i) { if (s > n) break; s += 1; } return s; }
double twos(double n) { double s = 0; for (int i = 0; i < 6; i += 2) s += n; return s; }
template <class T> T same(T v) { return v; }
void clear(P& p) { p.x = 0; }
}
`)
  const melted = (...more) => molten('melt', source, '--module', 'melted.small', '-o', join(folder, 'out'), '--json', ...more)
  const first = melted()
  check('melt runs', first.code === 0, first.out)
  const report = JSON.parse(first.out)
  const status = Object.fromEntries(report.functions.map((f) => [f.name, f.status]))
  check('melt: converted, wrapped and refused', JSON.stringify(status) === JSON.stringify({ gap: 'converted', soft: 'converted', row: 'converted', half: 'converted', half_left: 'converted', total: 'converted', walk: 'converted', stop: 'wrapped', twos: 'wrapped', same: 'refused', clear: 'refused' }), JSON.stringify(status))
  check('melt: every function out says why', report.functions.every((f) => (f.status === 'converted') === !f.reason))
  const mol = readFileSync(join(folder, 'out/small.mol'), 'utf8')
  check('melt keeps the brackets the source has', mol.includes('return a - (b - c)'), mol)
  check('melt gives a later value of a local its own let', mol.includes('let h_2 = h * h') && mol.includes('let h_3 = if h_2 > 1 { 1 } else { h_2 }'), mol)
  check('melt reads a float as a double where C++ does', mol.includes('p.x + f64(p.rows[i])'), mol)
  check('melt keeps a float op double in double', mol.includes('f64(p.rows[i]) * 0.5') && mol.includes('0.5 * f64(p.rows[i])'), mol)
  check('melt turns a loop into a fold', mol.includes('fold(i in 0..3, carried = s, total_turn(carried, i, n))'), mol)
  check('melt carries every value a turn changes, parameters too', mol.includes('type walk_carried {\n  s: f64\n  a: f64\n  x: f64\n}') && mol.includes('let x_2 = turns_2.x') && mol.includes('fold(i in 0..n, carried = walk_carried(s, a, x), walk_turn(carried, i))'), mol)
  check('melt reads what a loop left, not what it started with', mol.includes('return s_2 + a_2'), mol)
  check('melt keeps the names of types and fields', mol.includes('type P {') && mol.includes('type Kind = box | wedge'), mol)
  check('melt wraps behind a typed interface', readFileSync(join(folder, 'out/stubs.mol'), 'utf8').includes('stub fn stop(n: f64) -> f64'))
  check('melt repeats exactly', melted().out === first.out)
  {
    const ts = join(folder, 'loop.ts')
    writeFileSync(ts, 'export function turns(n: number): number { let s = 0; for (let i = 0; i < n; i += 1) s += i * 3; return s; }\n')
    const out = molten('melt', ts, '--module', 'melted.turns', '-o', join(folder, 'loop'), '--json')
    const text = readFileSync(join(folder, 'loop/turns.mol'), 'utf8')
    check('melt keeps a JS count a double', out.code === 0 && text.includes('f64(i, near) * 3'), text)
    check('melt rounds a JS limit up, as i < n reads it', text.includes('0..i64(ceil(n), trunc)'), text)
  }
  {
    const bad = join(folder, 'bad.cpp')
    writeFileSync(bad, `const double in = 1;\nconst unsigned long long K = 0xFFFF'FFFFULL;\nconst int OCT = 010;\ndouble reads(double x) { return x + in; }\nuint64_t mask(uint64_t a) { return a & K; }\nint eight() { return OCT; }\ndouble twice(double x) { return x + x; }\n`)
    const out = JSON.parse(molten('melt', bad, '--module', 'melted.bad', '-o', join(folder, 'bad'), '--json').out)
    const of = Object.fromEntries(out.functions.map((f) => [f.name, f.status]))
    check('melt: one bad const takes only what reads it', of.reads === 'wrapped' && of.twice === 'converted' && of.mask === 'converted' && of.eight === 'converted', JSON.stringify(of))
    const text = readFileSync(join(folder, 'bad/bad.mol'), 'utf8')
    check('melt: a const comes out as its value', text.includes('const K: u64 = 4294967295') && text.includes('const OCT: i32 = 8'), text)
  }
  for (const [file, name] of [['numbers.cpp', 'c'], ['numbers.ts', 't']]) {
    const out = JSON.parse(molten('melt', join(here, 'melt', file), '--module', `melted.${name}`, '-o', join(folder, `num_${name}`), '--json').out)
    const differs = out.functions.filter((f) => /differs|stops early/.test(f.reason ?? ''))
    check(`melt: ${file} agrees with its source`, out.verified && differs.length === 0, JSON.stringify(differs))
    check(`melt: ${file} ran each converted fn`, out.functions.every((f) => f.status !== 'converted' || f.checked > 0), JSON.stringify(out.functions.filter((f) => !f.checked && f.status === 'converted').map((f) => [f.name, f.not_run])))
    const off = JSON.parse(molten('melt', join(here, 'melt', file), '--module', `melted.${name}`, '-o', join(folder, `off_${name}`), '--json', '--no-verify').out)
    check(`melt: --no-verify says so`, off.verified === false && off.functions.every((f) => f.checked === undefined))
  }
  const list = join(folder, 'proved.txt')
  writeFileSync(list, 'gap\n')
  const proved = JSON.parse(melted('--proved', list).out)
  const after = Object.fromEntries(proved.functions.map((f) => [f.name, f.status]))
  check('melt: only what a vector holds is matched', after.gap === 'matched' && after.soft === 'wrapped', JSON.stringify(after))
  const built = molten('check', join(folder, 'out/small.mol'))
  check('what melt writes checks', built.code === 0, built.out)
  // The fold gives what the loop gave: both compiled, the original beside the melted one.
  melted()
  const gen = join(folder, 'gen')
  const lowered = molten('build', '--target', 'cpp', join(folder, 'out/small.mol'), '-o', gen, '--partial', '--keep-all')
  check('what melt writes lowers', lowered.code === 0, lowered.out)
  writeFileSync(join(folder, 'same.cpp'), `#include "small.hpp"\n#include <cstdio>\nnamespace o { double walk(double x, int n) { double s = 0, a = 1; for (int i = 0; i < n; ++i) { s += a * x; a *= 0.5; x = x + i; } return s + a; } }\nint main() { for (int n = -1; n < 40; n += 1) for (double x : {0.0, 1.5, -7.25}) if (o::walk(x, n) != melted::small::walk(x, n)) { std::printf("%d %g\\n", n, x); return 1; } }\n`)
  const same = spawnSync('clang++', ['-std=c++20', '-ffp-contract=off', '-DMOLTEN_STUBS', `-I${gen}`, join(folder, 'same.cpp'), '-o', join(folder, 'same')], { encoding: 'utf8' })
  check('the fold compiles', same.status === 0, same.stderr.slice(0, 300))
  if (same.status === 0) check('the fold gives what the loop gave', spawnSync(join(folder, 'same')).status === 0)
}

// --- "deterministic": false. A rule may read `now` and `entropy()`; its replays play and prove nothing; the maths, the
// tick and generation don't change, and a deterministic game is built byte for byte as before. ---

{
  const base = join(scratch, 'determinism')
  rmSync(base, { recursive: true, force: true })
  const game = join(base, 'live')
  mkdirSync(game, { recursive: true })
  const at = (dir, ...argv) => {
    const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: dir, env: { ...process.env, MOLTEN_PATH: '' } })
    return { code: r.status, out: r.stdout, err: r.stderr }
  }
  const project = (fields) => writeFileSync(join(game, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'live', entry: 'main.mol', ...fields }, null, 2))
  writeFileSync(join(game, 'main.mol'), `module live.main

kind Dice {
  key id: u32
  tier core
  var rolled: u32 = 0
  var seen: f64 = 0

  rule roll {
    rolled = rem(entropy(), 6)
    seen = now
  }

  always rolled < 6
}

state game {
  var started: bool = false

  rule begin when !started {
    spawn Dice { id: 1 }
    started = true
  }
}
`)
  // An expect that a real roll can't be held to: not compared, since the run proves nothing.
  writeFileSync(join(game, 'play.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'main.mol', seed: 1, frames: 20, inputs: [], expect: [{ frame: 20, path: 'Dice[1].rolled', equals: 9 }] }))
  project({ deterministic: false, targets: ['browser', 'gbc', { target: 'steam', deterministic: true }, 'onchain'] })

  // What each target takes, and why: molten project and molten targets say the same.
  const view = JSON.parse(at(game, 'project', '--json').out)
  const det = (id) => view.project.targets.find((t) => t.id === id)
  check('determinism: molten project says the project default', view.project.deterministic === false && det('browser')?.deterministic === false && det('browser').deterministicFrom === 'project default', JSON.stringify(view).slice(0, 800))
  check('determinism: a target entry overrides it', det('steam')?.deterministic === true && det('steam').deterministicFrom === 'target override')
  check('determinism: on chain takes false as a browser does', det('onchain')?.deterministic === false && det('onchain').deterministicFrom === 'project default' && det('onchain').clock === true && det('onchain').entropy === true, JSON.stringify(det('onchain')))
  check('determinism: a machine with no clock says so', det('gbc')?.clock === false && det('gbc').entropy === false && det('browser').clock === true)
  check('determinism: a replay with no target proves nothing here', view.project.replays.files[0]?.proof === false)
  const listed = JSON.parse(at(game, 'targets', 'main.mol', '--json').out).targets
  const t = (id) => listed.find((x) => x.id === id)
  check('determinism: molten targets ENTRY says each target', t('browser').deterministic === false && t('steam').deterministicFrom === 'target override' && t('onchain').deterministic === false && t('onchain').deterministicFrom === 'project default' && t('ps2').deterministicFrom === 'project default', JSON.stringify(t('steam')))
  check('determinism: molten targets with no project is deterministic everywhere', JSON.parse(molten('targets', '--json').out).targets.every((x) => x.deterministic === true && x.deterministicFrom === 'project default'))
  check('determinism: the text table has the column', /deterministic/.test(at(game, 'targets', 'main.mol').out.split('\n')[0]) && /^onchain .* false /m.test(at(game, 'targets', 'main.mol').out))
  const facts = JSON.parse(molten('targets', '--facts', '--json').out).targets
  check('determinism: profiles say clock and entropy, and on chain has both', facts.find((x) => x.id === 'onchain').facts.clock === true && facts.find((x) => x.id === 'onchain').facts.entropy === true && facts.every((x) => !('deterministic_only' in x.facts)) && facts.find((x) => x.id === 'gbc').facts.clock === false && facts.find((x) => x.id === 'steam').facts.entropy === true)
  const where = (f) => JSON.parse(molten('targets', '--where', f, '--json').out).targets
  check('determinism: a filter reads the new facts', !where('not clock').includes('onchain') && where('not clock').includes('gbc') && !where('not clock').includes('browser') && !where('not entropy').includes('server'))

  // Plain check reports what each machine molten.json names would refuse; a machine's own check says it alone.
  const plain = diagnostics(at(game, 'check', 'main.mol', '--json')) ?? []
  const codes = plain.map((d) => d.code).sort().join(' ')
  check('determinism: check reports gbc and steam, not browser or on chain', codes === 'MOL0405 MOL0406 MOL0523 MOL0523' && plain.some((d) => /Game Boy Color/.test(d.message)) && plain.some((d) => /steam/.test(d.message)) && !plain.some((d) => /On chain/.test(d.message)), codes)
  check('determinism: browser takes it', at(game, 'check', 'main.mol', '--target', 'browser', '--json').code === 0)
  check('determinism: on chain takes it, as browser does', at(game, 'check', 'main.mol', '--target', 'onchain', '--json').code === 0, at(game, 'check', 'main.mol', '--target', 'onchain').out)

  // The runtimes: the C++ host has steady_clock and random_device, the TS host performance.now and crypto.
  project({ deterministic: false, targets: ['browser'] })
  const cpp = join(base, 'cpp')
  check('determinism: it builds as C++', at(game, 'build', '--target', 'cpp', 'main.mol', '-o', cpp).code === 0)
  const header = existsSync(join(cpp, 'main.hpp')) ? readFileSync(join(cpp, 'main.hpp'), 'utf8') : ''
  check('determinism: the C++ reads the steady clock and random_device', /steady_clock/.test(header) && /random_device/.test(header) && /mol_live::entropy\(\)/.test(header) && /mol_live::now\(\)/.test(header), header.slice(0, 600))
  check('determinism: molten.hpp is untouched', !/steady_clock|random_device/.test(readFileSync(join(cpp, 'molten.hpp'), 'utf8')))
  const ts = join(base, 'ts')
  check('determinism: it builds as TS', at(game, 'build', '--target', 'ts', 'main.mol', '-o', ts).code === 0)
  const tsCode = existsSync(join(ts, 'game.ts')) ? readFileSync(join(ts, 'game.ts'), 'utf8') : ''
  check('determinism: the TS reads performance.now and crypto', /performance\.now\(\)/.test(tsCode) && /crypto\.getRandomValues/.test(tsCode), tsCode.slice(0, 400))
  check('determinism: it builds for the browser', at(game, 'build', '--target', 'browser', 'main.mol', '-o', join(base, 'web')).code === 0)

  // Replays play as smoke and are never compared.
  for (const engine of [[], ['--engine', 'ts']]) {
    const r = at(game, 'replay', 'play.replay.json', '--json', ...engine)
    const out = (() => { try { return JSON.parse(r.out) } catch { return {} } })()
    check(`determinism: a replay plays and isn't a proof ${engine.join(' ')}`, r.code === 0 && out.ok === true && out.proof === false && out.note === 'not a proof (deterministic: false)', r.out.slice(0, 400))
  }
  // On chain too: a run there is a smoke run, as on every other machine.
  writeFileSync(join(game, 'chain.run.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'main.mol', target: 'onchain', seed: 1, frames: 20, inputs: [] }))
  const chain = at(game, 'replay', 'chain.run.json', '--json')
  check('determinism: an on-chain replay isn\'t a proof', chain.code === 0 && JSON.parse(chain.out || '{}').proof === false, chain.out.slice(0, 400))
  rmSync(join(game, 'chain.run.json'))
  check('determinism: replay says so in words', /not a proof \(deterministic: false\)/.test(at(game, 'replay', 'play.replay.json').out))
  check('determinism: a replay can\'t be marked as failing', at(game, 'replay', 'play.replay.json', '--mark-fail', '--json').code !== 0)
  const tested = JSON.parse(at(game, 'test', 'main.mol', '--json').out)
  check('determinism: test plays each replay and proves none', tested.ok === true && tested.held === 0 && tested.proof === false && tested.replays[0]?.status === 'not a proof (deterministic: false)', JSON.stringify(tested).slice(0, 400))
  writeFileSync(join(game, 'main.mol'), readFileSync(join(game, 'main.mol'), 'utf8').replace('always rolled < 6', 'always rolled < 0'))
  check('determinism: an always line still holds a run to it', at(game, 'replay', 'play.replay.json').code !== 0)
  writeFileSync(join(game, 'main.mol'), readFileSync(join(game, 'main.mol'), 'utf8').replace('always rolled < 0', 'always rolled < 6'))
  check('determinism: a rule that only reads the world isn\'t a copy', !(JSON.parse(at(game, 'lint', '.', '--json').out).diagnostics ?? []).some((d) => d.code === 'MOL0722' || d.code === 'MOL0404'))

  // Deterministic again: it's MOL0405 and MOL0406, and the fix names molten.json.
  project({ targets: ['browser'] })
  const back = diagnostics(at(game, 'check', 'main.mol', '--json')) ?? []
  check('determinism: a deterministic game refuses both', back.map((d) => d.code).sort().join(' ') === 'MOL0405 MOL0406' && back.every((d) => /"deterministic": false/.test(d.fix)), JSON.stringify(back).slice(0, 400))

  // molten.json: a wrong value is MOL0730, like any other field. On chain takes false: MOL0522 is retired.
  for (const [bad, fields] of [['a string', { deterministic: 'no' }], ['a number on a target', { targets: [{ target: 'browser', deterministic: 1 }] }]]) {
    project(fields)
    check(`determinism: deterministic as ${bad} is MOL0730`, diagnostics(at(game, 'check', 'main.mol', '--json'))?.[0]?.code === 'MOL0730')
  }
  project({ deterministic: false, targets: ['onchain'] })
  const taken = JSON.parse(at(game, 'project', '--json').out)
  check('determinism: molten project takes false on chain', taken.ok === true && taken.project.targets[0]?.deterministic === false, JSON.stringify(taken.diagnostics))
  // Generation stays a function of its key there too: a recipe reading entropy() is MOL0430 whatever the toggle says.
  const art = join(base, 'chain-art')
  mkdirSync(art, { recursive: true })
  writeFileSync(join(art, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'art', entry: 'main.mol', deterministic: false, targets: ['onchain'] }))
  writeFileSync(join(art, 'main.mol'), 'module art\nrecipe r(seed: u32) {\n  identity = seed + entropy()\n  level full = seed\n}\n')
  for (const on of [[], ['--target', 'onchain']]) {
    const found = diagnostics(at(art, 'check', 'main.mol', '--json', ...on)) ?? []
    check(`determinism: on chain, generation still can't read entropy ${on.join(' ')}`, found.some((d) => d.code === 'MOL0430' && d.span.line === 3), JSON.stringify(found))
  }

  // A deterministic game's build is what it was: nothing of `now` or `entropy()` reaches it.
  const plainOut = join(base, 'ship')
  molten('build', '--target', 'cpp', join(examples, 'ship.mol'), '-o', plainOut, '--partial')
  check('determinism: a deterministic build has no clock', existsSync(join(plainOut, 'ship.hpp')) && !/MOLTEN_LIVE|steady_clock/.test(readFileSync(join(plainOut, 'ship.hpp'), 'utf8')))
}

// --- Weights and `need` (M8): one game for desktop, web and Game Boy Color, each piece at its level. ---

{
  const base = join(scratch, 'weights')
  rmSync(base, { recursive: true, force: true })
  const game = join(base, 'm8')
  mkdirSync(game, { recursive: true })
  const source = readFileSync(join(here, 'weights/m8/main.mol'), 'utf8')
  const layout = JSON.parse(readFileSync(join(here, 'weights/m8/molten.json'), 'utf8'))
  const at = (...argv) => {
    const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: game, env: { ...process.env, MOLTEN_PATH: '' } })
    return { code: r.status, out: r.stdout, err: r.stderr }
  }
  const write = (text) => writeFileSync(join(game, 'main.mol'), text)
  const project = (fields) => writeFileSync(join(game, 'molten.json'), JSON.stringify({ ...layout, ...fields }, null, 2))
  const grid = () => {
    try { return JSON.parse(at('support', 'main.mol', '--json').out) } catch { return null }
  }
  const codes = (r) => (diagnostics(r) ?? []).map((d) => d.code).sort().join(' ')
  write(source)
  project({})

  const g = grid()
  check('weights: support --json has its schema and the three pipelines', g?.schema === 'molten-support@1' && g.pipelines.map((p) => p.id).join(' ') === 'steam web gbc', JSON.stringify(g)?.slice(0, 400))
  const cell = (path, id) => g?.rows.find((r) => r.path === path)?.cells[id]?.outcome
  for (const id of ['steam', 'web']) check(`weights: ${id} runs every piece exactly`, g?.rows.every((r) => r.cells[id].outcome === 'exact'), JSON.stringify(g?.pipelines.find((p) => p.id === id)?.counts))
  check('weights: on gbc the core rule is its section\'s version', cell('Ship.fly', 'gbc') === 'hybrid')
  check('weights: on gbc the faithful effect is a stand-in', cell('Ship.shine', 'gbc') === 'hybrid')
  check('weights: on gbc the extras are dropped', cell('Ship.spark', 'gbc') === 'dropped' && cell('Ship.sparks', 'gbc') === 'dropped')
  check('weights: on gbc the need piece is its part', cell('glow', 'gbc') === 'custom' && g.rows.find((r) => r.path === 'glow').cells.gbc.section === 'gbc')
  check('weights: faithful art is baked fewer colours on gbc, extra art is dropped', cell('hull', 'gbc') === 'hybrid' && /colours/.test(g.rows.find((r) => r.path === 'hull').cells.gbc.why) && cell('trail', 'gbc') === 'dropped')
  check('weights: a group sets its members\' level', g?.rows.find((r) => r.path === 'Ship.spark')?.weight === 4 && g.rows.find((r) => r.path === 'Ship.spark').from === 'its group')
  check('weights: a member inherits its parent\'s', g?.rows.find((r) => r.path === 'play.begin')?.from === 'inherited from play')
  check('weights: no cell failed', g?.failed.length === 0, JSON.stringify(g?.failed))
  check('weights: the text grid has the level column', /^Ship\.fly\s+core \(0\)\s+exact\s+exact\s+hybrid/m.test(at('support', 'main.mol').out))
  check('weights: the game checks clean', at('check', 'main.mol').code === 0)
  check('weights: support --json is the same bytes every time', at('support', 'main.mol', '--json').out === at('support', 'main.mol', '--json').out)

  // Desktop and web: the same run, the same digest.
  writeFileSync(join(game, 'play.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'main.mol', seed: 1, frames: 5, inputs: [], expect: [{ frame: 5, path: 'Ship[0].x', equals: 4 }] }))
  const runs = [[], ['--engine', 'ts']].map((engine) => { try { return JSON.parse(at('replay', 'play.replay.json', '--json', ...engine).out) } catch { return {} } })
  check('weights: desktop and web replays agree', runs.every((r) => r.ok === true) && runs[0].digest === runs[1].digest, JSON.stringify(runs))
  check('weights: it builds as C++ and TS', at('build', '--target', 'cpp', 'main.mol', '-o', join(base, 'cpp')).code === 0 && at('build', '--target', 'ts', 'main.mol', '-o', join(base, 'ts')).code === 0)
  if (existsSync(join(process.env.GBDK_HOME ?? join(process.env.HOME ?? '', '.cache/gbdk-4.5.0'), 'bin/lcc'))) {
    const rom = at('build', '--target', 'gbc', 'main.mol', '-o', join(base, 'gbc'))
    check('weights: the gbc cut builds a ROM', rom.code === 0 && existsSync(join(base, 'gbc/game.gbc')), rom.out + rom.err)
  }

  // Without its part, the need piece is MOL0525 at its declaration, naming gbc.
  write(source.replace(/  fn glow\(x: f64\) -> f64 \{\n    return x\n  \}\n\n/, ''))
  const missing = diagnostics(at('check', 'main.mol', '--json')) ?? []
  check('weights: no part is MOL0525, naming gbc', missing.length === 1 && missing[0].code === 'MOL0525' && missing[0].span.line === 23 && /on gbc/.test(missing[0].message), JSON.stringify(missing))
  check('weights: the grid says failed with MOL0525', grid()?.failed.some((f) => f.path === 'glow' && f.pipeline === 'gbc' && f.code === 'MOL0525'))

  // A part of another shape is MOL0527 at the part.
  write(source.replace('  fn glow(x: f64) -> f64 {\n    return x', '  fn glow(x: f64) -> i64 {\n    return 1'))
  const shape = diagnostics(at('check', 'main.mol', '--json')) ?? []
  check('weights: a part of another shape is MOL0527', shape.length > 0 && shape.every((d) => d.code === 'MOL0527') && /\(x: f64\) -> f64/.test(shape[0].message), JSON.stringify(shape))

  // A core rule that reads an extra var: MOL0526 at the use, naming where it's dropped.
  write(source.replace('    x = x + 1\n  }\n\n  faithful', '    x = x + f64(sparks, near)\n  }\n\n  faithful'))
  const use = diagnostics(at('check', 'main.mol', '--json')) ?? []
  check('weights: a core rule reading an extra var is MOL0526, naming gbc', use.length === 1 && use[0].code === 'MOL0526' && /gbc \(dropped\)/.test(use[0].message) && /extra \(4\)/.test(use[0].message), JSON.stringify(use))

  // A core piece gbc can't take stops the build there, naming it.
  const rock = source.replace('core state play {', 'core kind Rock {\n  key id: u32\n  var x: u32 = 0\n\n  rule drift {\n    x = x + 1\n  }\n}\n\ncore state play {')
  write(rock)
  const unmet = diagnostics(at('check', 'main.mol', '--json')) ?? []
  check('weights: a core rule gbc can\'t take is MOL0524', unmet.length === 1 && unmet[0].code === 'MOL0524' && /on gbc/.test(unmet[0].message), JSON.stringify(unmet))
  check('weights: MOL0524 names the machine\'s section when one machine lacks it', /`kind Rock whole` in `target gbc`/.test(unmet[0]?.message ?? ''), unmet[0]?.message)
  write(rock.replace('target gbc {', 'target tiles8 {'))
  project({ targets: ['steam', 'web', 'gbc', 'gb'] })
  const both = diagnostics(at('check', 'main.mol', '--json')) ?? []
  check('weights: and the class\'s when every machine of it does', both.length === 1 && /gb: .*`target tiles8`/.test(both[0].message) && !/`target gbc`/.test(both[0].message), JSON.stringify(both.map((d) => d.message)))
  project({})
  write(rock)
  const stopped = at('build', '--target', 'gbc', 'main.mol', '-o', join(base, 'gbc-rock'), '--json')
  check('weights: the gbc build stops, naming Game Boy Color', stopped.code !== 0 && (diagnostics(stopped) ?? []).some((d) => d.code === 'MOL0524' && /gbc/.test(d.message)), stopped.out.slice(0, 400))
  check('weights: the C++ build of it still goes', at('build', '--target', 'cpp', 'main.mol', '-o', join(base, 'cpp-rock')).code === 0)
  write(rock.replace('core kind Rock', 'extra kind Rock'))
  check('weights: marked extra, gbc drops it', at('check', 'main.mol').code === 0 && grid()?.rows.find((r) => r.path === 'Rock').cells.gbc.outcome === 'dropped')

  // The default level: molten.json's "weight", and a target's own; a word of its own stays.
  write(source)
  project({ weight: 'close', targets: ['steam', 'web', { target: 'gbc', weight: 'extra' }] })
  const d = grid()
  const pipe = (id) => d?.pipelines.find((p) => p.id === id)
  check('weights: molten.json sets the default', pipe('steam')?.weight.word === 'close' && pipe('steam').weight.weight === 2 && pipe('steam').weight.from === 'project default', JSON.stringify(pipe('steam')))
  check('weights: a target entry overrides it', pipe('gbc')?.weight.word === 'extra' && pipe('gbc').weight.from === 'target override' && /gbc/.test(pipe('gbc').weight.why))
  const glow = d?.rows.find((r) => r.path === 'glow')
  check('weights: a piece with no word takes it', glow?.cells.steam.weight === 2 && glow.cells.gbc.weight === 4)
  check('weights: an explicit core stays core', d?.rows.find((r) => r.path === 'Ship').cells.gbc.weight === 0 && d.rows.find((r) => r.path === 'Ship.fly').cells.steam.weight === 0)
  const view = JSON.parse(at('project', '--json').out).project
  const vt = (id) => view.targets.find((t) => t.id === id)
  check('weights: molten project says each target\'s', vt('steam')?.weight.word === 'close' && vt('steam').weightFrom === 'project default' && vt('gbc')?.weight.weight === 4 && vt('gbc').weightFrom === 'target override' && vt('gbc').weightWhy.length > 0, JSON.stringify(vt('gbc')))
  const listed = JSON.parse(at('targets', 'main.mol', '--json').out).targets
  check('weights: molten targets says the same', listed.find((t) => t.id === 'gbc')?.weight.word === 'extra' && listed.find((t) => t.id === 'ps2')?.weight.word === 'close' && listed.find((t) => t.id === 'ps2').weightFrom === 'project default')
  check('weights: with no project, the default is core everywhere', JSON.parse(molten('targets', '--json').out).targets.every((t) => t.weight.word === 'core' && t.weightFrom === 'project default'))
  for (const [bad, fields] of [['a word it doesn\'t know', { weight: 'medium' }], ['a number', { weight: 2 }], ['a bad word on a target', { targets: [{ target: 'gbc', weight: 'most' }] }]]) {
    project(fields)
    check(`weights: weight as ${bad} is MOL0730`, diagnostics(at('check', 'main.mol', '--json'))?.[0]?.code === 'MOL0730')
  }
  project({})

  // lint: a need part for a pipeline that already runs the shared piece exactly is MOL0732.
  write(source.replace('target gbc {', 'target steam {\n  fn glow(x: f64) -> f64 {\n    return x * 0.5\n  }\n}\n\ntarget gbc {'))
  const linted = diagnostics(at('lint', 'main.mol', '--json')) ?? []
  check('weights: lint finds a part where the shared piece runs', linted.some((d) => d.code === 'MOL0732' && /Steam/.test(d.message)), JSON.stringify(linted.map((d) => d.code)))
  check('weights: support marks it custom', grid()?.rows.find((r) => r.path === 'glow').cells.steam.outcome === 'custom')
  write(source)
  check('weights: lint is clean on the game itself', !(diagnostics(at('lint', 'main.mol', '--json')) ?? []).some((d) => d.code === 'MOL0732'))

  // The old tiers are levels, and fmt --weights writes them as words.
  const old = 'module stubs\n\nstub type Art\n\nstub fn draw.spot(x: f64, y: f64, look: u8) -> Art\n\nkind Ship {\n  key id: u32\n  tier core\n  // The x.\n  var x: f64 = 0\n\n  rule fly {\n    x = x + 1\n  }\n\n  draw spot(x, 0, 1) tier detail\n  draw spot(x, 1, 1) tier feature else spot(x, 1, 0)\n}\n'
  writeFileSync(join(game, 'old.mol'), old)
  const fmt = at('fmt', '--weights', 'old.mol')
  const rewritten = fmt.out
  check('weights: fmt --weights writes the words', fmt.code === 0 && /^core kind Ship \{/m.test(rewritten) && !/tier /.test(rewritten) && /^  extra draw spot\(x, 0, 1\)$/m.test(rewritten) && /^  faithful draw spot\(x, 1, 1\) else spot\(x, 1, 0\)$/m.test(rewritten), rewritten)
  check('weights: fmt --weights keeps the comments', /  \/\/ The x\.\n  var x/.test(rewritten))
  writeFileSync(join(game, 'fresh.mol'), rewritten)
  check('weights: fmt --weights is idempotent', at('fmt', '--weights', 'fresh.mol').out === rewritten, at('fmt', '--weights', 'fresh.mol').out + at('fmt', '--weights', 'fresh.mol').err)
  check('weights: plain fmt leaves tiers alone', at('fmt', 'old.mol').out === old)
  const lowered = (file) => { const r = at('build', '--target', 'cpp', file, '-o', join(base, file), '--partial'); return r.code === 0 ? readdirSync(join(base, file)).filter((f) => f.endsWith('.hpp')).sort().map((f) => readFileSync(join(base, file, f), 'utf8')).join('') : r.out }
  const norm = (t) => t.replaceAll(/(old|fresh)\.mol:\d+/g, 'x.mol').replaceAll(/(old|fresh)\.mol/g, 'x.mol')
  const before = lowered('old.mol')
  const after = lowered('fresh.mol')
  check('weights: tier and word lower the same', before.length > 0 && /faithful \(1\), else/.test(before) && norm(before) === norm(after), before.slice(0, 300) + ' | ' + after.slice(0, 300))

  // The words are words only before a declaration: a value may still be called close or core.
  writeFileSync(join(game, 'names.mol'), 'module m8.names\n\ntype Range {\n  close: u32\n  need: u32\n}\n\nfn core(close: u32, extra: u32) -> u32 {\n  let loose = close + extra\n  return loose\n}\n\nfn far(r: Range) -> u32 {\n  return core(r.close, r.need)\n}\n')
  const names = at('check', 'names.mol', '--json')
  check('weights: close, core, need and extra still work as names', names.code === 0, names.out.slice(0, 400))
  check('weights: and format as they were', at('fmt', 'names.mol', '--check').code === 0)

  // The LSP: hover gives the level and where it comes from, MOL0526 shows as you type, and completion offers the words.
  const typed = source.replace('    x = x + 1\n  }\n\n  faithful', '    x = x + f64(sparks, near)\n  }\n\n  faithful')
  const uri = pathToFileURL(join(game, 'main.mol')).href
  const lines = typed.split('\n')
  const pos = (needle, extra = 0) => { const line = lines.findIndex((l) => l.includes(needle)); return { line, character: lines[line].indexOf(needle) + extra } }
  const frame = (m) => { const b = JSON.stringify({ jsonrpc: '2.0', ...m }); return `Content-Length: ${Buffer.byteLength(b)}\r\n\r\n${b}` }
  const input = [
    frame({ id: 1, method: 'initialize', params: { processId: null, rootUri: pathToFileURL(game).href, capabilities: {} } }),
    frame({ method: 'textDocument/didOpen', params: { textDocument: { uri, languageId: 'molten', version: 1, text: typed } } }),
    frame({ id: 2, method: 'textDocument/hover', params: { textDocument: { uri }, position: pos('rule spark', 5) } }),
    frame({ id: 3, method: 'textDocument/hover', params: { textDocument: { uri }, position: pos('need fn glow', 8) } }),
    frame({ id: 4, method: 'textDocument/completion', params: { textDocument: { uri }, position: { line: pos('  var lit').line, character: 2 } } }),
    frame({ id: 5, method: 'shutdown', params: null }),
    frame({ method: 'exit', params: null }),
  ].join('')
  const r = spawnSync(bin, ['lsp'], { input, encoding: 'utf8', timeout: 30000, cwd: game, env: { ...process.env, MOLTEN_PATH: '' } })
  const notes = []
  let rest = Buffer.from(r.stdout ?? '', 'utf8')
  for (let head = rest.indexOf('\r\n\r\n'); head >= 0; head = rest.indexOf('\r\n\r\n')) {
    const length = Number(/Content-Length: (\d+)/.exec(rest.slice(0, head).toString())?.[1] ?? -1)
    if (length < 0 || rest.length < head + 4 + length) break
    notes.push(JSON.parse(rest.slice(head + 4, head + 4 + length).toString('utf8')))
    rest = rest.slice(head + 4 + length)
  }
  const reply = (id) => JSON.stringify(notes.find((n) => n.id === id)?.result ?? null)
  const shown = notes.filter((n) => n.method === 'textDocument/publishDiagnostics' && n.params.uri === uri).pop()?.params.diagnostics ?? []
  check('lsp: MOL0526 shows as you type', shown.some((d) => d.code === 'MOL0526'), JSON.stringify(shown.map((d) => d.code)))
  check('lsp: hover gives a group member\'s level', /extra \(4\)/.test(reply(2)) && /its group/.test(reply(2)), reply(2))
  check('lsp: hover gives the default level and need', /core \(0\)/.test(reply(3)) && /need/.test(reply(3)), reply(3))
  check('lsp: completion offers the words at the start of a declaration', ['core', 'faithful', 'close', 'loose', 'extra', 'need'].every((w) => reply(4).includes(`"label":"${w}"`)), reply(4).slice(0, 400))
}

// --- M8 fixes: what porting a game to twenty pipelines turned up. Each game here is the least that shows one. ---

{
  const base = join(scratch, 'm8fixes')
  rmSync(base, { recursive: true, force: true })
  const make = (name, text, targets, more = {}) => {
    const dir = join(base, name)
    mkdirSync(dir, { recursive: true })
    writeFileSync(join(dir, 'main.mol'), text)
    for (const [file, body] of Object.entries(more)) writeFileSync(join(dir, file), body)
    if (targets) writeFileSync(join(dir, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name, entry: 'main.mol', prefix: name, targets }))
    return dir
  }
  const run = (dir, ...argv) => { const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: dir, env: { ...process.env, MOLTEN_PATH: '' } }); return { code: r.status, out: r.stdout, err: r.stderr } }
  const found = (dir, ...argv) => diagnostics(run(dir, ...argv, '--json')) ?? []
  const codes = (list) => list.map((d) => d.code).join(' ')
  const grid = (dir) => { try { return JSON.parse(run(dir, 'support', 'main.mol', '--json').out) } catch { return null } }
  const gbdk = existsSync(join(process.env.GBDK_HOME ?? join(process.env.HOME ?? '', '.cache/gbdk-4.5.0'), 'bin/lcc'))
  const shared = (name) => `module ${name}.main\n\nevent begin { seed: u32 }\n\ncore kind Ship {\n  key id: u32\n  var x: f64 = 0\n  let seen = play.started\n\n  core rule fly {\n    x = x + 1\n  }\n}\n\ncore state play {\n  var started: bool = false\n\n  rule begin when !started {\n    spawn Ship { id: 1 }\n    started = true\n  }\n}\n`
  const ship = (keep) => `  core kind Ship whole {\n    key id: u8\n    ${keep}\n    var x: u8 = 0\n\n    rule fly {\n      x = x + 1\n    }\n  }\n`
  const play = '  core state play whole {\n    on begin(b) {\n      spawn Ship { id: 0 }\n    }\n  }\n'
  const section = (head, body) => `\ntarget ${head} {\n${body}}\n`

  // 1. A machine whose name starts with a digit lexes after `keep`, as it does after `target`, in any place in the list.
  const lex = make('lex', shared('lex') + section('fixedgpu', ship('keep 3ds 2, n64 2') + '\n' + play), ['steam', '3ds'])
  check('m8 fixes: `keep 3ds N` lexes', found(lex, 'check', 'main.mol').length === 0, codes(found(lex, 'check', 'main.mol')))
  writeFileSync(join(lex, 'main.mol'), shared('lex') + section('fixedgpu', ship('keep n64 2, 3ds 2, new3ds 2') + '\n' + play))
  check('m8 fixes: and after a comma', found(lex, 'check', 'main.mol').length === 0 && run(lex, 'fmt', 'main.mol', '--check').code === 0, codes(found(lex, 'check', 'main.mol')))
  check('m8 fixes: a word that starts with a digit is still no number elsewhere', codes(found(make('lexbad', 'module lexbad.main\n\nconst A: i32 = 3ds\n'), 'check', 'main.mol')) === 'MOL0103')

  // 2. A whole cut split between a group section and a class section: plain check plays each machine as its build
  // takes it, so it agrees with every `--target` check.
  const split = make('split', shared('split') + section('where class in ["early-3d"]', ship('keep n64 2')) + section('early3d', play), ['steam', 'n64'])
  const early = ['n64', 'ps1', 'ds', 'saturn']
  check('m8 fixes: each early 3D machine checks clean on its own', early.every((t) => found(split, 'check', 'main.mol', '--target', t).length === 0), early.map((t) => codes(found(split, 'check', 'main.mol', '--target', t))).join('|'))
  check('m8 fixes: and plain check agrees', found(split, 'check', 'main.mol').length === 0, JSON.stringify(found(split, 'check', 'main.mol').map((d) => d.message)))
  // A group that misses a machine of the class leaves that machine's build without its Ship: both say so.
  const short = make('short', shared('short') + section('where id == "n64"', ship('keep n64 2')) + section('early3d', play), ['steam', 'n64'])
  check('m8 fixes: a machine the group misses fails on its own', found(short, 'check', 'main.mol', '--target', 'ps1').length > 0 && found(short, 'check', 'main.mol', '--target', 'n64').length === 0)
  check('m8 fixes: and plain check fails with it', found(short, 'check', 'main.mol').length > 0)
  // A replay of the class plays the class section with the groups that reach every machine of it.
  writeFileSync(join(split, 'class.run.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'main.mol', target: 'early3d', seed: 1, frames: 3, inputs: [] }))
  const classPlay = run(split, 'snapshot', '--replay', 'class.run.json', 'Ship[0].x', '--json')
  check('m8 fixes: a class replay plays its groups too', classPlay.code === 0 && JSON.parse(classPlay.out).value === 3, classPlay.out.slice(0, 300))

  // 3. A fn nothing in a cut's build calls isn't exact there: it isn't in the build, so it's dropped, saying why.
  const m8 = readFileSync(join(here, 'weights/m8/main.mol'), 'utf8')
  const labelled = m8.replace('core kind Ship {', '// Text and a real, and the GBC cut never calls it.\nfaithful fn label(x: f64) -> text {\n  return "at {x}"\n}\n\nfaithful recipe wing(seed: u32) {\n  identity = seed\n  level full = art(identity)\n}\n\ncore kind Ship {').replace('    lit = lit + glow(x)\n', '    lit = lit + glow(x)\n    let said = label(x)\n')
  const unreached = make('unreached', labelled, ['steam', 'web', 'gbc'])
  const ug = grid(unreached)
  const ucell = (path, id) => ug?.rows.find((r) => r.path === path)?.cells[id]
  check('m8 fixes: a fn the cut never calls is dropped on gbc', ucell('label', 'gbc')?.outcome === 'dropped' && /calls it/.test(ucell('label', 'gbc')?.why ?? ''), JSON.stringify(ucell('label', 'gbc')))
  check('m8 fixes: and exact where it runs', ucell('label', 'steam')?.outcome === 'exact' && ucell('label', 'web')?.outcome === 'exact')
  check('m8 fixes: a recipe nothing bakes on gbc is dropped there', ucell('wing', 'gbc')?.outcome === 'dropped' && ucell('hull', 'gbc')?.outcome === 'hybrid', JSON.stringify(ucell('wing', 'gbc')))
  check('m8 fixes: the need part is still custom', ucell('glow', 'gbc')?.outcome === 'custom' && ug?.failed.length === 0)

  // 4. Art no fix bakes for a cut: check, support and the build all stop on it, with the same MOL0516.
  const stubs = 'module stubs\n\nstub type Art\nstub fn draw.model(art: any, x: q4, y: q4, z: q4, heading: u8) -> Art\n'
  const sheetless = (fix) => `module sheet.main\n\nuse stubs\n\nevent begin { seed: u32 }\n\nfn art(seed: u32) -> [f32] {\n  return list(i in 0..1, f32(seed, near))\n}\n\nrecipe hull(seed: u32) {\n  identity = seed\n  part body = art(identity) tag structure { number: 0 }\n  level full = art(identity)\n}\n\ncore kind Ship {\n  key id: u32\n  var x: f64 = 0\n\n  rule fly {\n    x = x + 1\n  }\n}\n\ncore state play {\n  var started: bool = false\n\n  rule begin when !started {\n    spawn Ship { id: 1 }\n    started = true\n  }\n}\n\ntarget early3d {\n${fix}  core kind Ship whole {\n    key id: u8\n    keep n64 2\n    in seed: u32\n\n    art look = hull(seed)\n\n    var x: q4 = 0\n\n    rule fly {\n      x = x + 1\n    }\n\n    draw model(look, x, 0, 0, 0)\n  }\n\n  core state play whole {\n    on begin(b) {\n      spawn Ship { id: 0, seed: 7 }\n    }\n  }\n}\n`
  const sheet = make('sheet', sheetless(''), ['steam', 'n64'], { 'stubs.mol': stubs })
  const noSheet = (list) => list.find((d) => d.code === 'MOL0516' && /has no sheet/.test(d.message))
  const plain = found(sheet, 'check', 'main.mol')
  const targeted = found(sheet, 'check', 'main.mol', '--target', 'n64')
  const sg = grid(sheet)
  check('m8 fixes: plain check stops on art with no sheet', noSheet(plain) !== undefined && noSheet(plain).span.line === 41, JSON.stringify(plain))
  check('m8 fixes: check --target says the same', noSheet(targeted) !== undefined && noSheet(targeted).message === noSheet(plain)?.message, JSON.stringify(targeted))
  check('m8 fixes: support fails the cell, with the code', run(sheet, 'support', 'main.mol').code !== 0 && sg?.failed.some((f) => f.path === 'Ship' && f.pipeline === 'n64' && f.code === 'MOL0516'), JSON.stringify(sg?.failed))
  // `art` loads the machine's cut as fit and build do, without waiting on a toolchain this machine may not have.
  const built = found(sheet, 'art', 'main.mol', '--target', 'n64')
  check('m8 fixes: the build stops on the same line', noSheet(built)?.span.line === 41 && noSheet(built)?.message === noSheet(plain)?.message, JSON.stringify(built))
  writeFileSync(join(sheet, 'main.mol'), sheetless('  fix hull(seed: 7).art view: eight size: 32 colours: 15\n\n'))
  check('m8 fixes: with its fix, check and support are clean', found(sheet, 'check', 'main.mol').length === 0 && run(sheet, 'support', 'main.mol').code === 0, codes(found(sheet, 'check', 'main.mol')))

  // 5. `keep` is read for every machine: the machine's own line, then its class's, then the shared cut's.
  const keeps = make('keeps', shared('keeps') + section('fixedgpu', ship('keep psp 3') + '\n' + play), ['steam', 'psp'])
  check('m8 fixes: `keep psp N` sizes the PSP build', found(keeps, 'check', 'main.mol').length === 0 && grid(keeps)?.failed.length === 0, JSON.stringify(found(keeps, 'check', 'main.mol')))
  writeFileSync(join(keeps, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'keeps', entry: 'main.mol', prefix: 'keeps', targets: ['steam', 'psp', '3ds'] }))
  const lacking = found(keeps, 'check', 'main.mol')
  check('m8 fixes: a machine with no line of its own says which line it needs', lacking.some((d) => d.code === 'MOL0516' && /keep 3ds N/.test(d.message) && /keep fixedgpu N/.test(d.message)), JSON.stringify(lacking))
  writeFileSync(join(keeps, 'main.mol'), shared('keeps') + section('fixedgpu', ship('keep psp 3, fixedgpu 4') + '\n' + play))
  check('m8 fixes: a class line covers the rest of the class', found(keeps, 'check', 'main.mol').length === 0, codes(found(keeps, 'check', 'main.mol')))
  for (const [bad, why] of [['keep steam 3', /Steam/], ['keep nope 3', /isn't a target/]]) {
    writeFileSync(join(keeps, 'main.mol'), shared('keeps') + section('fixedgpu', ship(`${bad}, n64 2`) + '\n' + play))
    const got = found(keeps, 'check', 'main.mol')
    check(`m8 fixes: \`${bad}\` is MOL0504, never ignored`, got.some((d) => d.code === 'MOL0504' && why.test(d.message)), JSON.stringify(got))
  }
  if (gbdk) {
    // The gb and gbc builds of one cut, each sized by its own line.
    const sized = make('sized', m8.replace('keep gbc 2', 'keep gbc 2, gb 3'), ['steam', 'gbc', 'gb'])
    const kept = (t) => { const r = run(sized, 'build', '--target', t, 'main.mol', '-o', join(base, `sized-${t}`)); if (r.code !== 0) return r.out + r.err; return JSON.parse(readFileSync(join(base, `sized-${t}`, 'cut.json'), 'utf8')).tables.find((x) => x.name === 'Ship')?.keep }
    check('m8 fixes: gb takes `keep gb 3`, gbc `keep gbc 2`', kept('gb') === 3 && kept('gbc') === 2, `${kept('gb')} ${kept('gbc')}`)
  }

  // 6. A build takes a replay of its machine or of its class, and still refuses another class's.
  const replayFor = (target) => { const file = join(keeps, `${target}.replay.json`); writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry: 'main.mol', target, seed: 1, frames: 2, inputs: [] })); return file }
  writeFileSync(join(keeps, 'main.mol'), shared('keeps') + section('fixedgpu', ship('keep psp 3, fixedgpu 4, n64 2') + '\n' + play) + section('early3d', ship('keep n64 2') + '\n' + play))
  const refused = (machine, target) => /isn't a replay/.test(run(keeps, 'build', '--target', machine, 'main.mol', '-o', join(base, `replay-${machine}-${target}`), '--replay', replayFor(target), '--json').out)
  check('m8 fixes: a PSP build takes a PSP replay', !refused('psp', 'psp'))
  check('m8 fixes: and one of its class, by the class\'s section name', !refused('psp', 'fixedgpu'))
  // A replay's target is what `molten replay` plays, and a class id names no section there, so it would play the shared game.
  check('m8 fixes: a class id is no replay target', refused('psp', 'fixed-gpu'))
  check('m8 fixes: and refuses an early 3D one', refused('psp', 'n64') && refused('psp', 'early3d') && refused('psp', 'gbc'))
  check('m8 fixes: an early 3D build still takes the n64 cut\'s', !refused('ps1', 'n64') && !refused('n64', 'n64') && refused('n64', 'psp'))
  const why = run(keeps, 'build', '--target', 'psp', 'main.mol', '-o', join(base, 'replay-why'), '--replay', replayFor('n64'), '--json').out
  check('m8 fixes: the refusal says what to record', /fixed-gpu/.test(why) && /psp/.test(why), why.slice(0, 400))

  // 7. Messages use the level words, and fit says nothing about sums when there are none.
  const drawn = make('drawn', 'module stubs\n\nstub type Art\n\nstub fn draw.spot(x: f64, y: f64, look: u8) -> Art\n\ncore kind Ship {\n  key id: u32\n  var x: f64 = 0\n\n  rule fly {\n    x = x + 1\n  }\n\n  extra draw spot(x, 0, 1)\n  faithful draw spot(x, 1, 1) else spot(x, 1, 0)\n}\n', ['steam'])
  const paths = (grid(drawn)?.rows ?? []).map((r) => r.path)
  check('m8 fixes: support paths have no old tier words', paths.length > 0 && paths.some((p) => p.startsWith('Ship: draw spot(x, 1, 1)')) && !paths.some((p) => / tier /.test(p)), JSON.stringify(paths))
  check('m8 fixes: outline has none either', !/ tier /.test(run(drawn, 'outline', 'Ship', 'main.mol').out), run(drawn, 'outline', 'Ship', 'main.mol').out)
  if (gbdk) {
    const fitted = run(make('fitted', m8, ['steam', 'gbc']), 'fit', 'main.mol', '--target', 'gbc')
    check('m8 fixes: fit prints no empty in-between line', fitted.code === 0 && !/nothing past the word/.test(fitted.out) && !/ tier /.test(fitted.out), fitted.out + fitted.err)
  }

  // 8. support on a file that doesn't compile fails with check's own diagnostics.
  const broken = join(base, 'broken')
  mkdirSync(broken, { recursive: true })
  cpSync(join(examples, 'gbc_game.mol'), join(broken, 'main.mol'))
  const checked = found(broken, 'check', 'main.mol')
  const supported = run(broken, 'support', 'main.mol', '--json')
  check('m8 fixes: the copied game is MOL0203', checked.length > 0 && checked.every((d) => d.code === 'MOL0203'), codes(checked))
  check('m8 fixes: support fails with the same diagnostics', supported.code !== 0 && JSON.stringify(diagnostics(supported)) === JSON.stringify(checked), supported.out.slice(0, 400))
  check('m8 fixes: and so does its text form', run(broken, 'support', 'main.mol').code !== 0 && /MOL0203/.test(run(broken, 'support', 'main.mol').out))

  // 9. Each pipeline names what decides it, so machines that come out the same can share a column.
  const grouped = make('grouped', shared('grouped') + section('where class in ["early-3d"]', ship('keep n64 2')) + section('early3d', play) + section('ps1', '  const PS1: i32 = 1\n'), ['steam', 'windows', 'n64', 'ds', 'ps1'])
  const gg = grid(grouped)
  const group = (id) => gg?.pipelines.find((p) => p.id === id)?.group
  check('m8 fixes: machines of one class with the same sections share the class', JSON.stringify(group('n64')) === JSON.stringify(group('ds')) && group('n64')?.name === 'early3d' && group('n64')?.label === 'Early 3D' && group('n64')?.from === 'target early3d', JSON.stringify([group('n64'), group('ds')]))
  check('m8 fixes: a machine with its own section stands alone', group('ps1')?.name === 'ps1' && group('ps1')?.from === 'target ps1' && group('ps1')?.label === 'PlayStation', JSON.stringify(group('ps1')))
  check('m8 fixes: the shared game groups by class', group('steam')?.name === group('windows')?.name && group('steam')?.name === 'modern-gpu' && group('steam')?.from === 'the shared game', JSON.stringify([group('steam'), group('windows')]))
}

// --- Evidence. ---

// --- A target's real build: fit from GBDK's own numbers, and the cut's C held to its C++. ---

const gbdk = process.env.GBDK_HOME ?? join(process.env.HOME ?? '', '.cache/gbdk-4.5.0')
if (!only && existsSync(join(gbdk, 'bin/lcc'))) {
  const game = join(compiler, 'examples/gbc_game.mol')
  const play = join(compiler, 'examples/gbc_play.replay.json')
  const fit = JSON.parse(molten('fit', game, '--target', 'gbc', '--json').out)
  const limit = (name) => fit.limits.find((l) => l.name === name)
  check('gbc fit measures the build', /GBDK/.test(fit.unit) && limit('rom').used > 8000 && limit('wram').used > 500 && limit('tiles').used > 56, fit.unit)
  check('gbc fit is inside its budgets', fit.limits.every((l) => l.used === null || l.used <= l.budget))
  check('gbc fit keeps everything with room', fit.kept.length === 8 && fit.dropped.length === 0 && fit.lowered.length === 0)
  check('gbc budgets are the hardware', limit('sprites').budget === 40 && limit('rom').budget === 1900000 && limit('lines').budget === 154)
  const tight = JSON.parse(molten('fit', game, '--target', 'gbc', '--budget', '20', '--json').out)
  check('a tight fit drops detail first', tight.dropped[0]?.tier === 'detail' && tight.dropped[0]?.rank === 1 && tight.kept.some((p) => p.tier === 'feature'), JSON.stringify(tight.dropped))
  const tighter = JSON.parse(molten('fit', game, '--target', 'gbc', '--budget', '19', '--json').out)
  check('else lowers a feature', tighter.lowered.length === 1 && tighter.lowered[0].else !== undefined, JSON.stringify(tighter.lowered))
  check('core not fitting is an error', diagnostics(molten('fit', game, '--target', 'gbc', '--budget', '4', '--json'))?.[0]?.code === 'MOL0512')
  check('n64 fit says what it stands on', /stand-in/.test(JSON.parse(molten('fit', game, '--target', 'n64', '--cut', 'gbc', '--json').out).unit))
  const measured = join(scratch, 'measured.json')
  writeFileSync(measured, '{"mostLines":150}\n')
  const lines = JSON.parse(molten('fit', game, '--target', 'gbc', '--measured', measured, '--json').out).limits.find((l) => l.name === 'lines')
  check('fit takes a measured tick', lines.used === 150 && lines.room === 4)

  // Two fixes of one key are one palette: three sheets, three palettes, a fourth sharing.
  const twin = join(scratch, 'twin')
  cpSync(join(compiler, 'examples'), twin, { recursive: true })
  const twinEntry = join(twin, 'gbc_game.mol')
  writeFileSync(twinEntry, readFileSync(twinEntry, 'utf8').replace('as: player', 'as: player\n  fix ship(seed: 7, role: fighter).art view: eight size: 16 colours: 3 as: again'))
  const twinOut = join(scratch, 'twin-out')
  molten('build', '--target', 'gbc', twinEntry, '-o', twinOut, '--json')
  check('sheets of one palette share it', /SHEET_PALETTES 3\b/.test(readFileSync(join(twinOut, 'sheets.h'), 'utf8')))

  const held = molten('replay', play)
  check('the cut replays natively', held.code === 0 && /digest/.test(held.out), held.out + held.err)
  const out = join(scratch, 'gbc')
  const built = JSON.parse(molten('build', '--target', 'gbc', game, '-o', out, '--replay', play, '--json').out)
  check('a GBC ROM builds', built.ok === true && built.romBytes === 32768, JSON.stringify(built))
  const rom = readFileSync(built.rom)
  check('ROM header is CGB only, MBC5 with battery RAM', rom[0x143] === 0xC0 && rom[0x147] === 0x1B && rom[0x149] === 4)
  const manifest = JSON.parse(readFileSync(join(out, 'cut.json'), 'utf8'))
  const player = manifest.sheets.find((x) => x.name === 'player')
  check('a sheet is eight views, deduped', player.views === 8 && player.tiles > 0 && player.tiles < player.before, JSON.stringify(player))
  check('a sheet has real ship in it', /[1-9]/.test(readFileSync(join(out, 'sheets.h'), 'utf8').split('sheet_map')[0]))
  const bad = molten('build', '--target', 'gbc', game, '-o', out, '--replay', join(compiler, 'examples/ship.replay.json'), '--json')
  check('a replay of the wrong game is refused', bad.code !== 0)

  const host = join(scratch, 'gbc-host')
  mkdirSync(host, { recursive: true })
  for (const f of ['game.c', 'replay.h']) writeFileSync(join(host, f), readFileSync(join(out, f)))
  for (const f of ['rt.h', 'main.c']) writeFileSync(join(host, f), readFileSync(join(here, 'gbc_host', f)))
  const cc = spawnSync('clang', ['-std=c11', '-w', '-fpack-struct=1', 'main.c', '-o', 'run'], { cwd: host, encoding: 'utf8' })
  check('the cut C builds on the host', cc.status === 0, cc.stderr.slice(0, 400))
  spawnSync(join(host, 'run'), [join(host, 'host.sav')])
  const same = spawnSync('node', [join(here, 'replay_compare.mjs'), out, join(host, 'host.sav'), play, bin], { encoding: 'utf8' })
  const compared = same.status === 0 ? JSON.parse(same.stdout.trim().split('\n').pop()) : {}
  check('the cut C equals its C++, field by field', compared.different === 0 && compared.compared > 4000, same.stdout + same.stderr.slice(0, 400))

  // Play in the viewport: the SameBoy tester, live, once it's installed with its live mode. It's never installed here.
  const live = JSON.parse(molten('targets', '--json').out).targets.find((t) => t.id === 'gbc').tools.find((t) => t.role === 'tester')?.live
  if (live) {
    const r = spawnSync('node', [join(compiler, 'testers/sameboy/live_check.mjs'), '--bin', bin, '--out', join(scratch, 'live')], { encoding: 'utf8', timeout: 600000 })
    for (const line of r.stdout.split('\n').filter((l) => /^(pass|FAIL) {2}/.test(l))) check(`live: ${line.slice(6).split(':')[0]}`, line.startsWith('pass'), line)
    check('the SameBoy tester plays live for the viewport', r.status === 0, r.stdout.slice(-600) + r.stderr.slice(-400))
  }

  // Targets: every profile has a class, nothing licensed builds without its pack, and a pack changes no public file.
  // What holds a range: the smallest that fits, a clear stop past the machine, and what the sums in between cost.
  {
    const folder = join(scratch, 'storage')
    mkdirSync(folder, { recursive: true })
    const game = (type, more = '') => `module store\n\nkind Row {\n  key id: u8\n  tier core\n  keep gbc 2\n\n  var hp: ${type} = 0\n${more}\n}\n\nstate run {\n}\n\ntarget gbc {\n  kind Row whole {\n    key id: u8\n    tier core\n    keep gbc 2\n\n    var hp: ${type} = 0\n${more}\n  }\n\n  state run whole {\n  }\n}\n`
    writeFileSync(join(folder, 'stubs.mol'), 'module stubs\n')
    const cases = [['int in 0..255', 'u8'], ['int in -1..1', 'i8'], ['int in 0..256', 'u16'], ['int in -129..0', 'i16'], ['int in 0..65536', 'u32'], ['int in -32769..0', 'i32'], ['real in 0..1 step 1/256', 'u16']]
    for (const [type, storage] of cases) {
      writeFileSync(join(folder, 'store.mol'), game(type))
      const got = JSON.parse(spawnSync(bin, ['numbers', join(folder, 'store.mol'), '--target', 'gbc', '--json'], { encoding: 'utf8' }).stdout || '{}')
      check(`${type} is ${storage} on a GBC`, got.values?.find((v) => v.value === 'Row.hp')?.storage === storage, JSON.stringify(got).slice(0, 300))
    }
    writeFileSync(join(folder, 'store.mol'), game('int in 0..5000000000'))
    const past = spawnSync(bin, ['build', '--target', 'gbc', join(folder, 'store.mol'), '-o', join(folder, 'out'), '--c-only', '--json'], { encoding: 'utf8' })
    check('a range past the machine is MOL0516, naming what fits', past.stdout.includes('MOL0516') && past.stdout.includes('0..4294967295'), past.stdout.slice(0, 400))
    const numbers = join(compiler, 'test/numbers')
    writeFileSync(join(folder, 'stubs.mol'), 'module stubs\n\nstub const input.pad: u8\n')
    writeFileSync(join(folder, 'range_game.mol'), readFileSync(join(numbers, 'range_game.mol')))
    const fitted = JSON.parse(spawnSync(bin, ['fit', join(folder, 'range_game.mol'), '--target', 'gbc', '--json'], { encoding: 'utf8' }).stdout || '{}')
    check('fit shows the cost of sums in between', fitted.between?.some((b) => b.bits === 32 && b.count > 0), JSON.stringify(fitted.between))
    const game16 = spawnSync('node', [join(numbers, 'range_game.mjs'), '--bin', bin, '--on', 'host'], { encoding: 'utf8' })
    check('one digest on C++, TS and the cut C, with narrow storage or wide', game16.status === 0 && game16.stdout.includes('one digest'), game16.stdout.slice(-600))
  }
  const listed = JSON.parse(molten('targets', '--json').out).targets
  // The tester folder is the owner's: a yes or no comes out, and nothing else about it.
  {
    const folder = join(scratch, 'testers')
    const named = (env) => spawnSync(bin, ['targets', '--json'], { encoding: 'utf8', env: { ...process.env, ...env } })
    mkdirSync(join(folder, 'ps2'), { recursive: true })
    mkdirSync(join(folder, 'xbox'), { recursive: true })
    const empty = JSON.parse(named({ KEEL_TESTERS_DIR: folder }).stdout).targets
    check('a BIOS tester with no file is not ready', ['ps2', 'ps3', 'xbox', 'saturn'].every((id) => empty.find((t) => t.id === id).testerReady === false))
    check('a target that needs no file and pins no tester says nothing', !('testerReady' in empty.find((t) => t.id === 'android')))
    writeFileSync(join(folder, 'ps2', 'bios.bin'), 'x')
    writeFileSync(join(folder, 'xbox', 'bios.bin'), 'x')
    const some = named({ KEEL_TESTERS_DIR: folder })
    const after = JSON.parse(some.stdout).targets
    check('its file there makes it ready', after.find((t) => t.id === 'ps2').testerReady === true)
    check('every file it needs has to be there', after.find((t) => t.id === 'xbox').testerReady === false)
    // The files a pin needs, and where they go, are the recipe's and the editor shows them; of the owner's own files only a yes or no leaves.
    const x = createHash('sha256').update('x').digest('hex')
    check('only a yes or no leaves the tester folder', after.every((t) => (t.testerFiles ?? []).every((f) => Object.keys(f).sort().join() === 'file,have')) && !some.stdout.includes(x), JSON.stringify(after.find((t) => t.id === 'ps2')?.testerFiles))
    const atHome = spawnSync(bin, ['targets', '--json'], { encoding: 'utf8', env: { ...process.env, KEEL_TESTERS_DIR: '', HOME: join(scratch, 'nobody') } })
    check('the folder defaults to ~/.keel/testers', JSON.parse(atHome.stdout).targets.find((t) => t.id === 'ps2').testerReady === false)
    mkdirSync(join(scratch, 'nobody/.keel/testers/ps2'), { recursive: true })
    writeFileSync(join(scratch, 'nobody/.keel/testers/ps2/bios.bin'), 'x')
    const home = spawnSync(bin, ['targets', '--json'], { encoding: 'utf8', env: { ...process.env, KEEL_TESTERS_DIR: '', HOME: join(scratch, 'nobody') } })
    check('the home folder is read', JSON.parse(home.stdout).targets.find((t) => t.id === 'ps2').testerReady === true)
  }
  const row = (id) => listed.find((t) => t.id === id)
  check('every target has a class', listed.length >= 40 && listed.every((t) => t.class !== ''), String(listed.length))
  check('16-bit targets each name their toolchain', row('gba').class === 'tiles-16' && row('gba').builder === 'devkitARM', JSON.stringify(row('gba')))
  check('8-bit targets share a builder', ['gb', 'gbc', 'nes', 'sms', 'gg'].every((id) => row(id).class === 'tiles-8' && row(id).builder === 'GBDK'), JSON.stringify(row('nes')))
  for (const [id, file] of [['gb', 'game.gb'], ['nes', 'game.nes'], ['sms', 'game.sms'], ['gg', 'game.gg']]) {
    if (!row(id).present || row(id).present === 'no') continue
    const dir = join(scratch, 'one-source-' + id)
    const built = spawnSync(bin, ['build', '--target', id, game, '-o', dir, '--replay', play, '--json'], { encoding: 'utf8', cwd: compiler })
    check(`one source builds for ${id}`, built.status === 0 && existsSync(join(dir, file)), built.stdout.slice(0, 300))
  }
  check('a NES cart is MMC1 with battery RAM', (() => {
    const file = join(scratch, 'one-source-nes', 'game.nes')
    if (!existsSync(file)) return true
    const head = readFileSync(file)
    return head.length === 16 + 32768 && head[6] === 0x12 && head[7] === 8 && head[10] === 0x90
  })())
  check('licensed targets show locked', ['switch', 'switch2', 'ps4', 'ps5', 'xbox-one', 'xbox-series'].every((id) => row(id).locked === true))
  check('gbc says what proves it', row('gbc').proven.length > 0 && row('saturn').proven.length === 0)
  const pack = join(here, 'standin_pack')
  const packed = (...args) => spawnSync(bin, args, { encoding: 'utf8', cwd: compiler, env: { ...process.env, KEEL_TARGET_PACKS: pack } })
  const unlocked = JSON.parse(packed('targets', '--json').stdout).targets.find((t) => t.id === 'switch')
  check('a pack unlocks its target', unlocked.locked === false && unlocked.builder === 'pack', JSON.stringify(unlocked))
  const packOut = join(scratch, 'pack')
  const gated = spawnSync('sh', [join(here, 'replay_gate.sh'), 'switch', game, play, packOut], { encoding: 'utf8', cwd: compiler, env: { ...process.env, KEEL_TARGET_PACKS: pack } })
  const packReport = gated.status === 0 ? JSON.parse(gated.stdout.trim().split('\n').pop()) : {}
  check('a stand-in pack passes the shared gate', packReport.different === 0 && packReport.compared > 4000, gated.stdout.slice(-300) + gated.stderr.slice(0, 400))

  const stamina = join(scratch, 'stamina')
  const made = molten('build', '--target', 'gbc', join(compiler, 'examples/stamina.mol'), '-o', stamina, '--json')
  check('stamina builds for gbc', made.code === 0, made.out)
  const egress = '/Users/ravonus/dev/egress/src/core'
  if (existsSync(egress)) {
    const dir = join(stamina, 'host')
    mkdirSync(dir, { recursive: true })
    writeFileSync(join(dir, 'game.c'), readFileSync(join(stamina, 'game.c')))
    writeFileSync(join(dir, 'rt.h'), readFileSync(join(here, 'stamina/host/rt.h')))
    writeFileSync(join(dir, 'compare.c'), readFileSync(join(here, 'stamina/compare.c')))
    const c = spawnSync('clang', ['-std=c11', '-w', `-I${egress}`, '-DEG_BANKED=', 'compare.c', join(egress, 'eg_stamina.c'), '-o', 'compare'], { cwd: dir, encoding: 'utf8' })
    const r = spawnSync(join(dir, 'compare'), { encoding: 'utf8' })
    const result = c.status === 0 && r.status === 0 ? JSON.parse(r.stdout) : {}
    check('stamina in Molten equals Egress C', result.wrong === 0 && result.checked > 300000, c.stderr.slice(0, 300) + r.stdout)
  }
}

// --- Tools on demand: `molten tools` against a release server on this machine. ---

if (!only) {
  const r = spawnSync('node', [join(here, 'tools/run.mjs'), '--bin', bin], { encoding: 'utf8' })
  const lines = r.stdout.split('\n').filter((l) => l.startsWith('pass  ') || l.startsWith('FAIL  '))
  check('tools: every check ran', r.status !== null && lines.length >= 40, (r.stdout + r.stderr).slice(-600))
  for (const line of lines) check(`tools: ${line.slice(6).split(':')[0]}`, line.startsWith('pass'), line)
}

// --- The numbers vectors, on every backend this machine has. ---

if (!only) {
  const r = spawnSync('node', [join(here, 'numbers/run.mjs'), '--bin', bin], { encoding: 'utf8' })
  check('numbers vectors', r.status === 0, (r.stdout + r.stderr).slice(-600))
}

if (!fast) {
  const r = spawnSync(join(here, 'evidence/run.sh'), { encoding: 'utf8', env: { ...process.env, MOLTEN_BIN: resolve(bin) } })
  console.log(r.stdout.split('\n').map((l) => l.slice(0, 120)).join('\n'))
  check('evidence', r.status === 0, r.stderr.slice(0, 400))
}

{
  const list = JSON.parse(spawnSync(bin, ['targets', '--json'], { encoding: 'utf8' }).stdout).targets
  check('browser has its builder', list.find((t) => t.id === 'browser')?.builder === 'browser' && list.find((t) => t.id === 'browser')?.present === 'here')
  const dir = mkdtempSync(join(tmpdir(), 'molten-ts-'))
  const r = spawnSync(bin, ['build', '--target', 'ts', join(here, 'ts/maths.mol'), '-o', dir, '--partial', '--keep-all'], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: join(here, '../examples') } })
  check('--target ts builds the maths', r.status === 0 && existsSync(join(dir, 'game.ts')), r.stdout + r.stderr)
  rmSync(dir, { recursive: true, force: true })
  const e = spawnSync(bin, ['try', 'x.mol', '--engine', 'ts'], { encoding: 'utf8' })
  check('--engine ts refuses what it can\'t run', e.status !== 0 && e.stdout.concat(e.stderr).includes('--engine ts'))
}

if (!fast) {
  const r = spawnSync(join(here, 'ts/gate.sh'), [join(tmpdir(), `molten-ts-gate-${process.pid}`)], { encoding: 'utf8' })
  console.log(r.stdout.split('\n').map((l) => l.slice(0, 120)).join('\n'))
  check('C++, WASM and TS agree', r.status === 0, r.stderr.slice(0, 400))
}

// --- Sends to a key more than one row holds land on the same row, in the same order, on C++ and TS. ---

{
  const order = join(here, 'order/order.replay.json')
  const run = (...more) => { const r = spawnSync(bin, ['replay', order, '--json', ...more], { encoding: 'utf8', cwd: compiler }); try { return JSON.parse(r.stdout).digest } catch { return r.stdout + r.stderr } }
  const cpp = run(), ts = run('--engine', 'ts')
  check('deliver: C++ and TS land sends to a shared key on the same row', cpp === ts && cpp === 'cea63c1a0633c48f', `${cpp} vs ${ts}`)
  const snap = JSON.parse(spawnSync(bin, ['snapshot', '--replay', order, '--frame', '6', '--json'], { encoding: 'utf8', cwd: compiler }).stdout)
  const cell = snap.tables.find((t) => t.name === 'Cell').columns
  const hit = cell.log.map((l, n) => (String(l) !== '0' ? n : -1)).filter((n) => n >= 0)
  check('deliver: the first row of a key takes its sends', hit.join(',') === '0,1,2,3,4', hit.join(','))
}

// --- molten project set and unset: one writer for molten.json, checked before it writes, the rest of the text kept. ---

{
  const base = join(scratch, 'project-set')
  rmSync(base, { recursive: true, force: true })
  mkdirSync(base, { recursive: true })
  const run = (dir, ...argv) => {
    const r = spawnSync(bin, argv, { encoding: 'utf8', cwd: dir, env: { ...process.env, MOLTEN_PATH: '' } })
    let json = null
    try { json = JSON.parse(r.stdout) } catch {}
    return { code: r.status, out: r.stdout, err: r.stderr, json }
  }
  // A copy of a fixture folder, its molten.json rewritten when `layout` is given.
  const copy = (name, from, layout) => {
    const dir = join(base, name)
    cpSync(from, dir, { recursive: true })
    if (layout !== undefined) writeFileSync(join(dir, 'molten.json'), layout)
    return dir
  }
  const read = (dir) => readFileSync(join(dir, 'molten.json'), 'utf8')
  const m8 = join(here, 'weights/m8')
  const m8Text = readFileSync(join(m8, 'molten.json'), 'utf8')

  // Set and then unset gives back the same bytes, on each layout a person writes.
  const layouts = {
    'multi-line': m8Text,
    'one-line targets': m8Text.replace(/"targets": \[[^\]]*\]/, '"targets": ["steam", "web", "gbc"]'),
    'objects': m8Text.replace(/"targets": \[[^\]]*\]/, '"targets": [\n    "steam",\n    { "target": "web", "replay": "web.replay.json" },\n    {\n      "target": "gbc",\n      "replay": "gbc.replay.json"\n    }\n  ]'),
    'compact': JSON.stringify(JSON.parse(m8Text)),
    'CRLF': m8Text.replaceAll('\n', '\r\n'),
    'no trailing newline': m8Text.replace(/\n$/, ''),
  }
  for (const [name, layout] of Object.entries(layouts)) {
    const dir = copy(`trip-${name.replaceAll(' ', '-')}`, m8, layout)
    for (const [field, value, target] of [['deterministic', 'false'], ['weight', 'core'], ['deterministic', 'false', 'gbc'], ['deterministic', 'false', 'web'], ['weight', 'core', 'steam']]) {
      const on = target ? ['--target', target] : []
      const set = run(dir, 'project', 'set', field, value, ...on, '--json')
      const after = read(dir)
      check(`project set ${name}: ${field} ${target ?? ''} writes`, set.code === 0 && set.json?.ok === true && set.json.changed === true && after !== layout, set.out.slice(0, 400))
      check(`project set ${name}: ${field} ${target ?? ''} reads back`, JSON.parse(after)[field] !== undefined || JSON.parse(after).targets.some((t) => t?.target === target && t[field] !== undefined), after)
      check(`project set ${name}: ${field} ${target ?? ''} changes one value`, after.split(/\r?\n/).length - layout.split(/\r?\n/).length <= 1, after)
      const unset = run(dir, 'project', 'unset', field, ...on, '--json')
      check(`project set ${name}: ${field} ${target ?? ''} round-trips byte for byte`, unset.code === 0 && read(dir) === layout, JSON.stringify([unset.out.slice(0, 300), read(dir)]))
    }
  }

  // Where a new key goes, and how a bare target becomes an object and back.
  {
    const dir = copy('where', m8)
    run(dir, 'project', 'set', 'deterministic', 'false', '--json')
    check('project set: a new key goes after entry', read(dir).includes('"entry": "main.mol",\n  "deterministic": false,\n  "prefix"'), read(dir))
    run(dir, 'project', 'set', 'weight', 'core', '--json')
    check('project set: a second goes beside the first', read(dir).includes('"deterministic": false,\n  "weight": "core",\n  "prefix"'), read(dir))
    run(dir, 'project', 'set', 'deterministic', 'true', '--json')
    check('project set: a value changes in place', read(dir).includes('"deterministic": true,\n  "weight": "core"'), read(dir))
    writeFileSync(join(dir, 'molten.json'), m8Text)
    run(dir, 'project', 'set', 'deterministic', 'false', '--target', 'gbc', '--json')
    check('project set --target: a bare target becomes an object', read(dir).includes('    { "target": "gbc", "deterministic": false }\n  ]'), read(dir))
    run(dir, 'project', 'set', 'weight', 'core', '--target', 'gbc', '--json')
    check('project set --target: a key goes at the end of its object', read(dir).includes('{ "target": "gbc", "deterministic": false, "weight": "core" }'), read(dir))
    run(dir, 'project', 'unset', 'deterministic', '--target', 'gbc', '--json')
    run(dir, 'project', 'unset', 'weight', '--target', 'gbc', '--json')
    check('project unset --target: its last field gone, it is a bare name again', read(dir) === m8Text, read(dir))
    const same = run(dir, 'project', 'unset', 'weight', '--json')
    check('project unset: nothing to unset changes nothing', same.code === 0 && same.json?.changed === false && read(dir) === m8Text, same.out)
    check('project set: no temp file is left', readdirSync(dir).every((f) => f === 'molten.json' || f === 'main.mol'), readdirSync(dir).join(' '))
    const text = run(dir, 'project', 'set', 'weight', 'core')
    check('project set: says what it did in words', text.code === 0 && /weight/.test(text.out) && /core/.test(text.out), text.out + text.err)
  }

  // --json: the field, old and new, the target and the file, with diagnostics.
  {
    const dir = copy('shape', m8)
    const first = run(dir, 'project', 'set', 'deterministic', 'false', '--target', 'gbc', '--json').json
    check('project set --json: its shape', first?.ok === true && first.changed === true && first.field === 'deterministic' && first.target === 'gbc' && first.old === null && first.new === false && first.file === 'molten.json' && Array.isArray(first.diagnostics) && first.diagnostics.length === 0, JSON.stringify(first))
    const second = run(dir, 'project', 'set', 'deterministic', 'true', '--target', 'gbc', '--json').json
    check('project set --json: the old value', second?.old === false && second.new === true, JSON.stringify(second))
    const top = run(dir, 'project', 'set', 'weight', 'core', '--json').json
    check('project set --json: no target is null, a word is a string', top?.target === null && top.new === 'core' && top.old === null, JSON.stringify(top))
    const gone = run(dir, 'project', 'unset', 'weight', '--json').json
    check('project unset --json: new is null', gone?.old === 'core' && gone.new === null && gone.changed === true, JSON.stringify(gone))
    const from = run(base, 'project', 'set', 'shape', 'weight', 'core', '--json').json
    check('project set PATH: a folder before the field', from?.ok === true && from.file === 'shape/molten.json', JSON.stringify(from))
  }

  // Refused: the file stays as it was, and the diagnostics come back as usual.
  const refused = (name, dir, argv, code) => {
    const before = read(dir)
    const r = run(dir, 'project', ...argv, '--json')
    check(`project set refuses ${name}`, r.code !== 0 && r.json?.ok === false && r.json.changed === false && r.json.diagnostics.some((d) => d.code === code), r.out.slice(0, 600))
    check(`project set refuses ${name}: the file is untouched`, read(dir) === before)
    check(`project set refuses ${name}: no temp file`, readdirSync(dir).filter((f) => f.includes('molten.json')).join(' ') === 'molten.json', readdirSync(dir).join(' '))
  }
  {
    const dir = copy('values', m8)
    refused('a weight that is no level (MOL0730)', dir, ['set', 'weight', 'heavy'], 'MOL0730')
    refused('a deterministic that is no truth (MOL0730)', dir, ['set', 'deterministic', 'maybe'], 'MOL0730')
    refused('a field it has no entry for', dir, ['set', 'colour', 'red'], 'MOL0604')
    refused('a target the file does not name (MOL0731)', dir, ['set', 'deterministic', 'false', '--target', 'onchain'], 'MOL0731')
    const named = run(dir, 'project', 'set', 'deterministic', 'false', '--target', 'onchain', '--json').json
    check('project set: an unnamed target says which are', /steam/.test(named?.diagnostics[0]?.message) && /gbc/.test(named.diagnostics[0].message), JSON.stringify(named))
    refused('a set with no value', dir, ['set', 'weight'], 'MOL0604')
  }
  {
    // A machine with no clock, made to read it: the project's false reaches gbc.
    const layout = readFileSync(join(fixtures, 'MOL0405.override.fail/molten.json'), 'utf8').replace(/\{\s*"target": "steam",\s*"deterministic": true\s*\}/, '{ "target": "gbc", "deterministic": true }')
    const dir = copy('MOL0523-clock', join(fixtures, 'MOL0405.override.fail'), layout)
    refused('gbc reading the clock (MOL0523)', dir, ['unset', 'deterministic', '--target', 'gbc'], 'MOL0523')
    // On chain takes false, as any browser does.
    const chain = copy('onchain', join(fixtures, 'MOL0405.override.fail'), layout.replace('"gbc"', '"onchain"'))
    const took = run(chain, 'project', 'unset', 'deterministic', '--target', 'onchain', '--json')
    check('project set: on chain takes false', took.code === 0 && took.json?.changed === true && run(chain, 'check', 'main.mol', '--json').code === 0, took.out.slice(0, 400))
  }
  {
    // A game that reads the clock: it can't be made deterministic where it reads it.
    const dir = copy('MOL0405', join(fixtures, 'MOL0405.override.fail'))
    check('project set: the fixture reads the clock on steam', (diagnostics(run(dir, 'check', 'main.mol', '--json')) ?? []).some((d) => d.code === 'MOL0405'))
    const freed = run(dir, 'project', 'unset', 'deterministic', '--target', 'steam', '--json')
    check('project unset: a change that clears a problem is written', freed.code === 0 && freed.json?.changed === true && run(dir, 'check', 'main.mol', '--json').code === 0, freed.out.slice(0, 400))
    check('project unset: a multi-line object with only its name left is a bare name', /"browser",\n    "steam"\n  \]/.test(read(dir)), read(dir))
    refused('steam reading the clock (MOL0405)', dir, ['set', 'deterministic', 'true', '--target', 'steam'], 'MOL0405')
    refused('the game reading the clock (MOL0405)', dir, ['set', 'deterministic', 'true'], 'MOL0405')
    refused('the game reading the clock, unset (MOL0405)', dir, ['unset', 'deterministic'], 'MOL0405')
  }
  {
    // A machine with no randomness, made to read it.
    const layout = readFileSync(join(fixtures, 'MOL0523.fail/molten.json'), 'utf8').replace('"gbc"', '{ "target": "gbc", "deterministic": true }')
    const dir = copy('MOL0523', join(fixtures, 'MOL0523.fail'), layout)
    refused('gbc reading entropy (MOL0523)', dir, ['unset', 'deterministic', '--target', 'gbc'], 'MOL0523')
  }
  {
    // A molten.json that's wrong already: a set that fixes it is written, one that doesn't is refused with what's new.
    const dir = copy('broken', m8, m8Text.replace('"prefix": "m8",', '"prefix": "m8",\n  "weight": "heavy",'))
    const fixed = run(dir, 'project', 'set', 'weight', 'core', '--json')
    check('project set: fixes a bad value', fixed.code === 0 && fixed.json?.old === 'heavy' && read(dir).includes('"weight": "core"'), fixed.out.slice(0, 400))
  }
  {
    const r = run(base, 'project', 'set', 'weight', 'core', '--json')
    check('project set with no molten.json says so', r.code !== 0 && r.json?.diagnostics?.[0]?.code === 'MOL0731', r.out.slice(0, 300))
  }
  check('molten help names project set', /molten project set /.test(spawnSync(bin, ['help'], { encoding: 'utf8' }).stdout))
}

// --- Agent activity (M14): one log that agents, molten and the Claude Code hook write to, and the editor follows. ---

{
  const base = join(scratch, 'activity')
  rmSync(base, { recursive: true, force: true })
  mkdirSync(base, { recursive: true })
  const hook = join(compiler, 'tools/activity-hook.mjs')
  const secret = 'env-held-value-9f8e7d6c5b4a'
  // No agent but the one a test names, and a value in the environment that must never reach the log.
  const envFor = (dir, more = {}) => {
    const e = { ...process.env, MOLTEN_PATH: '', KEEL_ACTIVITY_DIR: dir, KEEL_TEST_SECRET: secret, ...more }
    for (const name of ['KEEL_AGENT_ID', 'KEEL_AGENT_NAME', 'KEEL_AGENT_PROVIDER', 'KEEL_AGENT_PARENT', 'CLAUDE_CODE_SESSION_ID', 'CLAUDE_SESSION_ID', 'CLAUDECODE', 'CODEX_SANDBOX', 'CODEX_SANDBOX_NETWORK_DISABLED']) if (!(name in more)) delete e[name]
    return e
  }
  const agent = { KEEL_AGENT_ID: 'agent-7', KEEL_AGENT_NAME: 'tester' }
  const run = (dir, cwd, argv, more = agent) => {
    const r = spawnSync(bin, argv, { encoding: 'utf8', cwd, env: envFor(dir, more) })
    return { code: r.status, out: r.stdout, err: r.stderr }
  }
  const raw = (dir) => (existsSync(dir) ? readdirSync(dir).filter((f) => f.endsWith('.jsonl')).sort().map((f) => readFileSync(join(dir, f), 'utf8')).join('') : '')
  const logged = (dir) => raw(dir).split('\n').filter(Boolean).map((l) => { try { return JSON.parse(l) } catch { return { torn: l } } })
  const sleep = (ms) => new Promise((done) => setTimeout(done, ms))
  const real = (p) => realpathSync.native(p)

  // The format: every field, in order, on one short line in a file named for the UTC day.
  const one = join(base, 'one')
  const work = join(base, 'work')
  mkdirSync(join(work, '.git'), { recursive: true })
  mkdirSync(join(work, 'src'), { recursive: true })
  writeFileSync(join(work, '.git/HEAD'), 'ref: refs/heads/sprint/test\n')
  const posted = run(one, work, ['activity', 'post', 'step', 'Moving the gate\nto the left', '--files', 'src/a.mol', join(work, 'src/b.mol'), '/elsewhere/c.mol', '--json'])
  const lines = logged(one)
  const first = lines[0]
  const day = new Date().toISOString().slice(0, 10)
  check('activity post writes one line', posted.code === 0 && lines.length === 1 && JSON.parse(posted.out).ok === true, posted.out + posted.err)
  check('activity: a file a UTC day', existsSync(join(one, `${day}.jsonl`)) || existsSync(join(one, `${new Date(Date.now() - 60000).toISOString().slice(0, 10)}.jsonl`)), readdirSync(one).join())
  check('activity: the fields, in order', JSON.stringify(Object.keys(first ?? {})) === '["schema","t","agent","parent","project","cwd","branch","kind","files","text"]', JSON.stringify(first))
  check('activity: schema, time and agent', first?.schema === 'keel-activity@1' && /^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}Z$/.test(first.t) && Math.abs(Date.parse(first.t) - Date.now()) < 60000 && JSON.stringify(first.agent) === '{"id":"agent-7","name":"tester","provider":"agent"}' && first.parent === null, JSON.stringify(first))
  check('activity: the project and cwd are where it ran, with its branch, and files are relative to cwd', first?.project === real(work) && first.cwd === real(work) && first.branch === 'sprint/test' && JSON.stringify(first.files) === '["src/a.mol","src/b.mol","/elsewhere/c.mol"]', JSON.stringify(first))
  const sub = JSON.parse(run(one, join(work, 'src'), ['activity', 'post', 'step', 'From below', '--files', 'b.mol', '--json']).out).line
  check('activity: from a folder below, cwd is that folder and the project is above it', sub.cwd === real(join(work, 'src')) && sub.project === real(work) && JSON.stringify(sub.files) === '["b.mol"]', JSON.stringify(sub))
  check('activity: text is one line', first?.kind === 'step' && first.text === 'Moving the gate to the left', JSON.stringify(first))
  check('activity: --project names it', JSON.parse(run(one, base, ['activity', 'post', 'done', 'Shipped', '--project', work, '--json']).out).line.project === real(work))
  const many = Array.from({ length: 200 }, (_, i) => `src/a/rather/long/folder/name/file-${i}.mol`)
  run(one, work, ['activity', 'post', 'edit', 'x'.repeat(900), '--files', ...many])
  const big = raw(one).split('\n').filter(Boolean).at(-1)
  check('activity: a line is at most 4096 bytes, with what was left out counted', Buffer.byteLength(big) + 1 <= 4096 && JSON.parse(big).more === 200 - JSON.parse(big).files.length && JSON.parse(big).files.length > 0 && JSON.parse(big).text.length === 200, big)
  for (const [why, argv] of [['an unknown kind', ['post', 'thinking', 'x']], ['no text', ['post', 'step', '  ']], ['two texts', ['post', 'step', 'a', 'b']], ['a bad --since', ['--since', 'yesterday']], ['an unknown option', ['--tail']], ['post with kind note', ['post', 'note', 'x']], ['a note to no one', ['note', 'x']], ['an empty note', ['note', 'agent-7', ' ']]]) {
    check(`activity refuses ${why}`, run(one, work, ['activity', ...argv]).code !== 0)
  }
  check('activity: nothing refused is written', logged(one).length === 4)

  // Who: KEEL_AGENT_ID and KEEL_AGENT_NAME, else the Claude Code session, else a person.
  const who = join(base, 'who')
  run(who, work, ['activity', 'post', 'start', 'Claude'], { CLAUDE_CODE_SESSION_ID: '2514a24e-1e1a-4b09-8374-216b6b39315e' })
  run(who, work, ['activity', 'post', 'start', 'Me'], {})
  run(who, work, ['activity', 'post', 'start', 'Named'], { KEEL_AGENT_ID: 'bot-1' })
  run(who, work, ['activity', 'post', 'start', 'Codex'], { KEEL_AGENT_ID: 'cx-1', CODEX_SANDBOX: 'seatbelt' })
  run(who, work, ['activity', 'post', 'start', 'Told'], { KEEL_AGENT_ID: 'kid', KEEL_AGENT_NAME: 'Kid', KEEL_AGENT_PROVIDER: 'molten', KEEL_AGENT_PARENT: 'bot-1' })
  const ids = logged(who).map((l) => `${l.agent.id}/${l.agent.name}/${l.agent.provider}/${l.parent}`)
  check('activity: the agent from the environment', JSON.stringify(ids) === JSON.stringify(['2514a24e-1e1a-4b09-8374-216b6b39315e/claude-2514a24e/claude-code/null', 'person/person/person/null', 'bot-1/bot-1/agent/null', 'cx-1/cx-1/codex/null', 'kid/Kid/molten/bot-1']), JSON.stringify(ids))

  // Many writers at once, molten and the hook: every line whole, none lost.
  const crowd = join(base, 'crowd')
  const spawnFailures = []
  const spawned = (command, argv, more, input) => new Promise((done) => {
    const child = spawn(command, argv, { cwd: work, env: envFor(crowd, more), stdio: [input === undefined ? 'ignore' : 'pipe', 'ignore', 'pipe'] })
    let err = ''
    child.stderr.on('data', (chunk) => { err += chunk })
    child.on('error', (error) => { spawnFailures.push(`${command}: ${error.message}`) })
    child.on('close', (code, signal) => {
      if (code !== 0) spawnFailures.push(`${command}: ${signal ?? code}: ${err}`)
      done()
    })
    if (input !== undefined) {
      child.stdin.on('error', (error) => { spawnFailures.push(`${command} stdin: ${error.message}`) })
      child.stdin.end(input)
    }
  })
  const files = Array.from({ length: 8 }, (_, i) => `src/crowd/writer/folder/${i}.mol`)
  const workers = Array.from({ length: 12 }, async (_, w) => {
    for (let i = 0; i < 20; i += 1) {
      if (w % 4 === 3) await spawned('node', [hook], {}, JSON.stringify({ session_id: `hook-${w}`, cwd: work, hook_event_name: 'PostToolUse', tool_name: 'Bash', tool_input: { command: 'true', description: `w${w} i${i}` } }))
      else await spawned(bin, ['activity', 'post', 'step', `w${w} i${i}`, '--files', ...files], { KEEL_AGENT_ID: `w${w}` })
    }
  })
  await Promise.all(workers)
  check('activity: all concurrent writers succeed', spawnFailures.length === 0, spawnFailures.join('\n'))
  const crowdRaw = raw(crowd).split('\n').filter(Boolean)
  const crowdLines = logged(crowd)
  const seen = new Set(crowdLines.map((l) => l.text))
  check('activity: 12 writers at once, 240 whole lines', crowdLines.length === 240 && crowdLines.every((l) => !l.torn && l.schema === 'keel-activity@1') && crowdRaw.every((l) => Buffer.byteLength(l) < 4096), `${crowdLines.length} lines, ${crowdLines.filter((l) => l.torn).length} torn`)
  check('activity: no line lost', Array.from({ length: 12 }, (_, w) => Array.from({ length: 20 }, (_, i) => `w${w} i${i}`)).flat().every((t) => seen.has(t)), [...seen].length)

  // --follow: a line written after it starts, into a file that wasn't there, shows up.
  const follow = join(base, 'follow')
  const follower = spawn(bin, ['activity', '--follow', '--json'], { cwd: work, env: envFor(follow, agent) })
  let streamed = ''
  follower.stdout.on('data', (d) => { streamed += d })
  await sleep(700)
  run(follow, work, ['activity', 'post', 'result', 'Seen live'])
  for (let i = 0; i < 50 && !streamed.includes('Seen live'); i += 1) await sleep(100)
  run(follow, work, ['activity', 'post', 'result', 'And the next'])
  for (let i = 0; i < 50 && !streamed.includes('And the next'); i += 1) await sleep(100)
  follower.kill()
  const got = streamed.split('\n').filter(Boolean)
  check('activity --follow sees new lines as they land', got.length === 2 && JSON.parse(got[0]).text === 'Seen live' && JSON.parse(got[1]).text === 'And the next', streamed)

  // molten's own writes: one edit or run line each, with the files, and none from a command that changed nothing.
  const own = join(base, 'own')
  const projects = join(base, 'projects')
  mkdirSync(projects, { recursive: true })
  check('activity: molten new', run(own, projects, ['new', 'hello']).code === 0)
  const hello = join(projects, 'hello')
  const helloReal = real(hello)
  run(own, hello, ['check', 'src/game.mol'])
  run(own, hello, ['fmt', '--check'])
  check('activity: a command that writes nothing says nothing', logged(own).length === 1, JSON.stringify(logged(own)))
  const setRun = run(own, hello, ['project', 'set', 'deterministic', 'false', '--json'])
  run(own, hello, ['project', 'set', 'deterministic', 'false', '--json'])
  run(own, hello, ['build', '--target', 'cpp', 'src/game.mol', '-o', 'out'])
  run(own, hello, ['build', '--target', 'cpp', 'src/missing.mol', '-o', 'out2'])
  const tools = join(base, 'tools')
  run(own, hello, ['tools', 'remove', 'gbc'], { ...agent, KEEL_TOOLS_DIR: tools })
  const loose = join(base, 'loose')
  mkdirSync(join(loose, '.git'), { recursive: true })
  writeFileSync(join(loose, 'one.mol'), 'module one\n\nconst   A: i32 =   1\n')
  writeFileSync(join(loose, 'two.mol'), 'module two\n\nconst   B: i32 =   2\n')
  writeFileSync(join(loose, 'lib.mol'), 'module lib\n\n// The top speed.\nconst maxSpeed: i32 = 40\n\nfn top(a: i32) -> i32 {\n  return min(maxSpeed, a)\n}\n')
  run(own, loose, ['fmt', 'one.mol', '--write'])
  run(own, loose, ['fmt', '.', '--write', '--json'])
  run(own, loose, ['fmt', '.', '--write', '--json'])
  const linted = run(own, loose, ['lint', '.', '--fix', '--json'])
  const mine = logged(own)
  const by = (text) => mine.filter((l) => l.text === text)
  check('activity: molten new is an edit of the new project', by('new hello')[0]?.kind === 'edit' && by('new hello')[0].project === helloReal && by('new hello')[0].cwd === real(projects) && JSON.stringify(by('new hello')[0].files) === '["hello"]', JSON.stringify(mine[0]))
  check('activity: project set logs molten.json, once a change', setRun.code === 0 && by('project set deterministic false').length === 1 && by('project set deterministic false')[0].kind === 'edit' && JSON.stringify(by('project set deterministic false')[0].files) === '["molten.json"]' && by('project set deterministic false')[0].project === helloReal, setRun.out + JSON.stringify(mine))
  check('activity: build is a run, with its output folder', by('build --target cpp src/game.mol')[0]?.kind === 'run' && JSON.stringify(by('build --target cpp src/game.mol')[0].files) === '["out"]', JSON.stringify(mine))
  check('activity: a failed build says so', by('build --target cpp src/missing.mol: failed').length === 1, JSON.stringify(mine))
  check('activity: tools remove is a run, with the tools folder', by('tools remove gbc')[0]?.kind === 'run' && by('tools remove gbc')[0].files[0] === real(base) + '/tools', JSON.stringify(mine))
  const fmts = mine.filter((l) => l.text.startsWith('fmt'))
  check('activity: fmt --write on a file, then a folder: what each changed, and nothing the third time', JSON.stringify(fmts.map((l) => [l.kind, l.text, ...l.files])) === '[["edit","fmt --write: 1 file","one.mol"],["edit","fmt --write: 1 file","two.mol"]]' && fmts.every((l) => l.project === real(loose)), JSON.stringify(fmts))
  const lints = mine.filter((l) => l.text.startsWith('lint'))
  check('activity: lint --fix lists the files it fixed', lints.length === 1 && lints[0].kind === 'edit' && lints[0].files.includes('lib.mol') && /MAX_SPEED/.test(readFileSync(join(loose, 'lib.mol'), 'utf8')), linted.out.slice(0, 400) + JSON.stringify(lints))
  check('activity: molten writes as the agent it runs for', mine.every((l) => l.agent.id === 'agent-7' && l.agent.name === 'tester'))
  if (!fast) {
    const stepped = run(own, hello, ['step', 'src/game.mol', '--ticks', '2', '--save', 'replays/two.replay.json'])
    check('activity: step --save logs the file it kept', stepped.code === 0 && JSON.stringify(logged(own).filter((l) => l.text === 'step --save').map((l) => l.files)) === '[["replays/two.replay.json"]]', stepped.out.slice(0, 300) + stepped.err.slice(0, 300))
  }

  // The Claude Code hook: PostToolUse's JSON in, the same lines out.
  const hooked = join(base, 'hooked')
  const sample = (tool, input, more = {}) => JSON.stringify({ session_id: 'c0ffee00-1111-2222-3333-444455556666', transcript_path: '/tmp/t.jsonl', cwd: hello, permission_mode: 'default', hook_event_name: 'PostToolUse', tool_name: tool, tool_input: input, tool_response: { ok: true, stdout: 'TOOL-OUTPUT-SECRET' }, tool_use_id: 'toolu_01', ...more })
  const feed = (text, more = {}) => spawnSync('node', [hook], { input: text, encoding: 'utf8', cwd: base, env: envFor(hooked, more) })
  const fed = [
    feed(sample('Edit', { file_path: join(hello, 'src/game.mol'), old_string: 'OLD-TEXT-SECRET', new_string: 'NEW-TEXT-SECRET' })),
    feed(sample('Write', { file_path: join(hello, 'notes/plan.md'), content: 'FILE-CONTENTS-SECRET' })),
    feed(sample('NotebookEdit', { notebook_path: join(work, 'look.ipynb'), new_source: 'CELL-SECRET' })),
    feed(sample('Bash', { command: 'curl -H "Authorization: Bearer BASH-COMMAND-SECRET" https://x', description: 'Fetch the release list' })),
    feed(sample('Bash', { command: 'echo BASH-COMMAND-SECRET' })),
    feed(sample('Read', { file_path: join(hello, 'src/game.mol') })),
    feed(sample('Edit', { file_path: join(hello, 'src/game.mol') }, { hook_event_name: 'PreToolUse' })),
    feed('not json'),
    feed(sample('Bash', { command: 'make', description: 'Build it' }), { KEEL_AGENT_ID: 'named', KEEL_AGENT_NAME: 'Builder' }),
  ]
  check('activity hook: never fails the tool, and prints nothing', fed.every((r) => r.status === 0 && r.stdout === ''), JSON.stringify(fed.map((r) => [r.status, r.stdout, r.stderr])))
  const hookLines = logged(hooked)
  const said = hookLines.map((l) => `${l.kind}|${l.project === helloReal ? 'hello' : l.project === real(work) ? 'work' : l.project}|${l.files.join(',')}|${l.text}|${l.agent.name}`)
  check('activity hook: Edit, Write and NotebookEdit are edits; Bash is a run with its description; nothing else', JSON.stringify(said) === JSON.stringify([
    'edit|hello|src/game.mol|Edit src/game.mol|claude-c0ffee00',
    'edit|hello|notes/plan.md|Write notes/plan.md|claude-c0ffee00',
    `edit|work|${real(work)}/look.ipynb|NotebookEdit ${real(work)}/look.ipynb|claude-c0ffee00`,
    'run|hello||Fetch the release list|claude-c0ffee00',
    'run|hello||ran a command|claude-c0ffee00',
    'run|hello||Build it|Builder',
  ]), JSON.stringify(said, null, 1))
  check('activity hook: its lines are molten\'s, field for field', hookLines.every((l) => JSON.stringify(Object.keys(l)) === JSON.stringify(Object.keys(first)) && JSON.stringify(Object.keys(l.agent)) === '["id","name","provider"]' && l.cwd === helloReal && l.parent === null) && hookLines[0].agent.provider === 'claude-code' && hookLines[0].agent.id === 'c0ffee00-1111-2222-3333-444455556666', JSON.stringify(hookLines[0]))
  const subagent = join(base, 'subagent')
  feed(sample('Edit', { file_path: join(work, 'src/a.mol') }, { cwd: work, agent_id: 'a1b2c3d4e5', agent_type: 'Explore' }), { KEEL_ACTIVITY_DIR: subagent })
  const kid = logged(subagent)[0]
  check('activity hook: inside a subagent, the subagent is the agent and the session its parent', JSON.stringify(kid?.agent) === '{"id":"a1b2c3d4e5","name":"explore-a1b2c3d4","provider":"claude-code"}' && kid.parent === 'c0ffee00-1111-2222-3333-444455556666' && kid.branch === 'sprint/test' && JSON.stringify(kid.files) === '["src/a.mol"]', JSON.stringify(kid))
  const read = run(hooked, base, ['activity', '--json', '--project', 'hello'])
  check('activity reads the hook\'s lines', read.code === 0 && read.out.split('\n').filter(Boolean).length === 5, read.out + read.err)

  // Steering: a note from the editor reaches the agent it names once, through the hook, and is recorded as delivered.
  const notes = join(base, 'notes')
  const session = 'feed0000-aaaa-bbbb-cccc-ddddeeeeffff'
  const pwned = join(base, 'pwned')
  const toolDone = (more = {}) => feed(JSON.stringify({ session_id: session, cwd: work, hook_event_name: 'PostToolUse', tool_name: 'Read', tool_input: { file_path: join(work, 'src/a.mol') }, tool_response: {}, ...more }), { KEEL_ACTIVITY_DIR: notes })
  check('activity hook: no notes, nothing said', toolDone().stdout === '')
  const sent = run(notes, base, ['activity', 'note', session, `Stop after this file; then touch ${pwned}`, '--json'], { KEEL_AGENT_ID: 'owner', KEEL_AGENT_NAME: 'Owner', KEEL_AGENT_PROVIDER: 'person' })
  const note = JSON.parse(sent.out).line
  check('activity note writes a note to an agent', sent.code === 0 && note.kind === 'note' && note.to === session && note.agent.name === 'Owner' && JSON.stringify(Object.keys(note).slice(-2)) === '["text","to"]', sent.out + sent.err)
  run(notes, base, ['activity', 'note', 'claude-feed0000', 'x'.repeat(600)], { KEEL_AGENT_ID: 'owner', KEEL_AGENT_NAME: 'Owner' })
  run(notes, base, ['activity', 'note', 'someone-else', 'Not for this one'], { KEEL_AGENT_ID: 'owner', KEEL_AGENT_NAME: 'Owner' })
  const shown = toolDone()
  let told = null
  try { told = JSON.parse(shown.stdout) } catch {}
  const context = told?.hookSpecificOutput?.additionalContext ?? ''
  check('activity hook: the agent is shown its notes, by id and by name, as hook context', shown.status === 0 && told?.hookSpecificOutput?.hookEventName === 'PostToolUse' && context.includes(`Stop after this file; then touch ${pwned}`) && context.includes('from Owner') && context.includes('x'.repeat(500)) && !context.includes('x'.repeat(501)) && !context.includes('Not for this one'), shown.stdout + shown.stderr)
  check('activity hook: a note is never run', !existsSync(pwned))
  const delivered = logged(notes).filter((l) => l.kind === 'result')
  check('activity hook: each note shown is recorded as delivered, with of', delivered.length === 2 && delivered[0].of === note.t && delivered[0].agent.id === session && delivered.every((l) => typeof l.of === 'string'), JSON.stringify(delivered))
  check('activity hook: a note is shown once', toolDone().stdout === '' && toolDone({ hook_event_name: 'UserPromptSubmit', prompt: 'go on' }).stdout === '')
  run(notes, base, ['activity', 'note', session, 'One more'], { KEEL_AGENT_ID: 'owner', KEEL_AGENT_NAME: 'Owner' })
  const prompt = toolDone({ hook_event_name: 'UserPromptSubmit', prompt: 'go on' })
  check('activity hook: UserPromptSubmit hands notes over too', JSON.parse(prompt.stdout || '{}').hookSpecificOutput?.hookEventName === 'UserPromptSubmit' && prompt.stdout.includes('One more'), prompt.stdout)
  check('activity hook: one cursor per agent', existsSync(join(notes, 'cursors', `${session}.json`)) && !readdirSync(join(notes, 'cursors')).some((f) => f.endsWith('.lock')))
  check('activity --agent shows notes to it', run(notes, base, ['activity', '--json', '--agent', 'someone-else']).out.includes('Not for this one'))
  check('activity prints a note with who it is for', run(notes, base, ['activity', '--agent', 'someone-else']).out.includes('to someone-else: Not for this one'))

  // Reading: filters, and a plain list.
  const all = join(base, 'all')
  run(all, work, ['activity', 'post', 'start', 'Work begins'])
  run(all, hello, ['activity', 'post', 'blocked', 'Waiting on the owner', '--files', 'molten.json'], { KEEL_AGENT_ID: 'other', KEEL_AGENT_NAME: 'Other' })
  const count = (...argv) => run(all, base, ['activity', '--json', ...argv]).out.split('\n').filter(Boolean).length
  check('activity: everything from the last day', count() === 2)
  check('activity --project by folder or name', count('--project', hello) === 1 && count('--project', 'hello') === 1 && count('--project', 'work') === 1 && count('--project', 'nowhere') === 0)
  check('activity --agent by id or name', count('--agent', 'other') === 1 && count('--agent', 'tester') === 1 && count('--agent', 'agent-7') === 1)
  check('activity --since', count('--since', '10m') === 2 && count('--since', '2999-01-01') === 0 && count('--since', '2000-01-01T00:00') === 2 && count('--since', 'all') === 2)
  const plain = run(all, base, ['activity']).out
  check('activity prints a plain list', /^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d  tester +start +work +Work begins$/m.test(plain) && /Other +blocked +hello +Waiting on the owner\n {4}molten\.json$/m.test(plain), plain)

  // Nothing secret: no file's contents, no command, no environment value, nothing shaped like a key.
  const secrets = join(base, 'secrets')
  run(secrets, work, ['activity', 'post', 'step', 'Deploy with password: hunter2, api_key=abc123def, token ghp_abcdefghijklmnopqrstuvwxyz0123 and 0x4c0883a69102937d6231471b5dbb6204fe5129617082792ae468d01a3f362318'])
  feed(sample('Bash', { command: 'deploy', description: 'Deploy with GITHUB_TOKEN=ghp_abcdefghijklmnopqrstuvwxyz0123 and sk-live-aaaaaaaaaaaaaaaaaaaaaaaa' }), { KEEL_ACTIVITY_DIR: secrets })
  const redacted = logged(secrets).map((l) => l.text)
  check('activity: keys and passwords are written [redacted]', redacted[0] === 'Deploy with password: [redacted] api_key=[redacted] token [redacted] and [redacted]' && redacted[1] === 'Deploy with GITHUB_TOKEN=[redacted] and [redacted]', JSON.stringify(redacted))
  const everything = [one, who, crowd, follow, own, hooked, subagent, notes, all, secrets].map(raw).join('')
  for (const leak of [secret, 'hunter2', 'abc123def', 'ghp_abcdef', '4c0883a69102937d', 'sk-live', 'FILE-CONTENTS-SECRET', 'OLD-TEXT-SECRET', 'NEW-TEXT-SECRET', 'CELL-SECRET', 'BASH-COMMAND-SECRET', 'TOOL-OUTPUT-SECRET', 'curl', 'echo']) {
    check(`activity: never logs ${leak.slice(0, 12)}`, !everything.includes(leak))
  }
  check('activity: the suite\'s own molten runs log to its folder', existsSync(process.env.KEEL_ACTIVITY_DIR))
}

// --- molten-save@1 is the same text on C++ and TS, and keel-save@1 keeps it in two slots. ---

{
  const dir = join(scratch, 'save-kinds')
  mkdirSync(join(dir, 'cpp'), { recursive: true })
  const made = spawnSync(bin, ['step', join(here, 'save/kinds.mol'), '--ticks', '1', '--seed', '1'], { encoding: 'utf8', cwd: compiler, env: { ...process.env, MOLTEN_RUN_SOURCE: join(dir, 'cpp') } })
  const built = spawnSync('clang++', ['-std=c++20', '-O1', '-w', `-I${join(dir, 'cpp')}`, join(here, 'save/text.cpp'), '-o', join(dir, 'text')], { encoding: 'utf8' })
  const web = spawnSync(bin, ['build', '--target', 'browser', join(here, 'save/kinds.mol'), '-o', join(dir, 'web')], { encoding: 'utf8', cwd: compiler })
  check('save kinds: C++ and TS builds', made.status === 0 && built.status === 0 && web.status === 0, (made.stdout + made.stderr + built.stderr + web.stdout + web.stderr).slice(0, 600))
  const cpp = (...a) => spawnSync(join(dir, 'text'), a, { encoding: 'utf8' }).stdout.replace(/\n$/, '')
  const ts = (...a) => spawnSync(process.execPath, [join(here, 'save/text.mjs'), join(dir, 'web'), ...a], { encoding: 'utf8' }).stdout.replace(/\n$/, '')
  for (const n of ['0', '1', '5']) check(`save kinds: TS writes C++'s bytes after ${n} frames`, cpp(n) === ts(n) && cpp(n).startsWith('{"schema":"molten-save@1"'), `${cpp(n).slice(0, 200)}\n${ts(n).slice(0, 200)}`)
  writeFileSync(join(dir, 'ts.json'), ts('4'))
  writeFileSync(join(dir, 'cpp.json'), cpp('4'))
  check('save kinds: C++ loads what TS wrote', cpp('load', join(dir, 'ts.json')) === ts('4'))
  check('save kinds: TS loads what C++ wrote', ts('load', join(dir, 'cpp.json')) === cpp('4'))
  writeFileSync(join(dir, 'bad.json'), cpp('4').replace('"count":4', '"count":5'))
  check('save kinds: both refuse a changed file', cpp('load', join(dir, 'bad.json')) === 'refused' && ts('load', join(dir, 'bad.json')) === 'refused')
  const slots = spawnSync(process.execPath, ['--experimental-strip-types', '--no-warnings', join(here, 'save/slots.mjs'), join(dir, 'web'), join(compiler, '../packages/keel/src/save.ts')], { encoding: 'utf8' })
  const lines = slots.stdout.trim().split('\n')
  check('save slots: every check ran', lines.length === 14, slots.stdout + slots.stderr)
  for (const line of lines) check(`save slots: ${line.slice(5)}`, line.startsWith('pass'), line)
  const kept = spawnSync(bin, ['step', join(here, 'save/kinds.mol'), '--ticks', '2', '--engine', 'ts', '--save', join(dir, 'kept.replay.json'), '--json'], { encoding: 'utf8', cwd: compiler })
  check('--engine ts keeps a run with --save', kept.status === 0 && existsSync(join(dir, 'kept.replay.json')), (kept.stdout + kept.stderr).slice(0, 300))
}

// --- Tuning a playing game (M12): a play build reads its numbers at run time, and `v` reaches it without a rebuild. ---

{
  const dir = join(scratch, 'tunables')
  const game = join(here, 'tunables/game.mol')
  const gold = join(here, 'tunables/shipping')
  const build = (...a) => spawnSync(bin, ['build', ...a, '--json'], { encoding: 'utf8', cwd: compiler, env: { ...process.env, MOLTEN_PATH: '' } })
  const listOf = (d) => { try { return JSON.parse(readFileSync(join(d, 'tunables.json'), 'utf8')) } catch { return null } }

  // The list: every number const the compiler needn't fold, and nothing that sizes or bounds anything.
  const cpp = build('--target', 'cpp', '--play', game, '-o', join(dir, 'cpp'))
  const ts = build('--target', 'ts', '--play', game, '-o', join(dir, 'ts'))
  check('tunables: cpp and ts play builds', cpp.status === 0 && ts.status === 0 && JSON.parse(cpp.stdout).tunables === join(dir, 'cpp/tunables.json'), (cpp.stdout + cpp.stderr + ts.stdout + ts.stderr).slice(0, 600))
  const list = listOf(join(dir, 'cpp'))
  const named = (n) => list?.tunables.find((t) => t.name === n)
  check('tunables: the list has its schema and source', list?.schema === 'molten-tunables@1' && list.entry === 'game.mol' && /^[0-9a-f]{64}$/.test(list.source), JSON.stringify(list)?.slice(0, 300))
  check('tunables: a speed, what reads it, fixed point, a byte and a shift count are listed, in source order', list?.tunables.map((t) => t.name).join(' ') === 'SPEED DRAG STEP LIFE SHIFT', JSON.stringify(list?.tunables.map((t) => t.name)))
  check('tunables: a range\'s end is left out, and a proved shift count is tunable where it\'s proved', !named('LIMIT') && JSON.stringify(named('SHIFT')?.range) === '{"low":0,"high":2147483647,"from":"proven"}', JSON.stringify(named('SHIFT')))
  check('tunables: a const that isn\'t a number is left out', !named('PUSH'))
  const speed = named('SPEED')
  check('tunables: each says name, module, type, file, line and value', speed?.module === 'tune_game' && speed.key === 'tune_game.SPEED' && speed.type === 'f64' && speed.file === 'game.mol' && speed.line === 11 && speed.value === 1.5 && speed.written === '1.5' && speed.range === null, JSON.stringify(speed))
  check('tunables: a const worked out from another says its value and how it\'s written', named('DRAG')?.value === 0.1875 && named('DRAG').written === 'SPEED / 8', JSON.stringify(named('DRAG')))
  check('tunables: ranges are the type\'s, in its own units', JSON.stringify(named('LIFE')?.range) === '{"low":0,"high":255,"from":"proven"}' && JSON.stringify(named('STEP')?.range) === '{"low":-128,"high":127.99609375,"from":"proven"}' && named('LIFE').value === 200, JSON.stringify([named('LIFE'), named('STEP')]))
  check('tunables: the TS play build lists the same', JSON.stringify(listOf(join(dir, 'ts'))) === JSON.stringify(list))
  const ranged = join(dir, 'ranged.mol')
  writeFileSync(ranged, readFileSync(game, 'utf8').replace('const LIFE: u8 = 200', 'const LIFE: int in 10..250 = 200').replace('    if age < LIFE {', '    if i64(age) < LIFE {'))
  const r = build('--target', 'cpp', '--play', ranged, '-o', join(dir, 'ranged'))
  check('tunables: a declared range says so', r.status === 0 && JSON.stringify(listOf(join(dir, 'ranged'))?.tunables.find((t) => t.name === 'LIFE')?.range) === '{"low":10,"high":250,"from":"declared"}', (r.stdout + r.stderr).slice(0, 400))

  // Shipping builds are the bytes the compiler made before play builds existed: shipping/ holds them.
  const shipped = [['cpp', 'tune_game.hpp'], ['cpp', 'molten_world.hpp'], ['ts', 'game.ts'], ['browser', 'game.js']]
  for (const t of ['cpp', 'ts', 'browser']) build('--target', t, game, '-o', join(dir, `ship-${t}`))
  for (const [t, file] of shipped) {
    const now = existsSync(join(dir, `ship-${t}`, file)) ? readFileSync(join(dir, `ship-${t}`, file), 'utf8') : ''
    check(`tunables: a shipping ${t} build's ${file} is unchanged`, now === readFileSync(join(gold, file === 'game.js' ? 'game.js' : file), 'utf8'), now.slice(0, 200))
  }
  check('tunables: a shipping build keeps its consts folded and has no table', /inline constexpr double SPEED = 1\.5;/.test(readFileSync(join(dir, 'ship-cpp/tune_game.hpp'), 'utf8')) && !existsSync(join(dir, 'ship-cpp/tunables.json')) && !existsSync(join(dir, 'ship-cpp/molten_tune.hpp')) && !/tune\$|retune/.test(readFileSync(join(dir, 'ship-ts/game.ts'), 'utf8')))
  check('tunables: a cut target refuses --play', /never takes `v`/.test(build('--target', 'gbc', '--play', game, '-o', join(dir, 'gbc')).stdout))
  const broken = join(dir, 'broken.mol')
  writeFileSync(broken, 'module broken\nconst X: u8 = 300\n')
  check('tunables: a desktop target takes --play', !/never takes `v`/.test(build('--target', 'steam-mac', '--play', broken, '-o', join(dir, 'steam-mac')).stdout))
  check('tunables: wasm refuses --play', build('--target', 'wasm', '--play', game, '-o', join(dir, 'wasm')).status !== 0)

  // The C++ play build, driven as the desktop host drives it, against full rebuilds with each value.
  copyFileSync(join(here, 'tunables/link_host.cpp'), join(dir, 'cpp/link_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + resolve(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(dir, 'cpp') })
  check('tunables: the C++ play build compiles in a host', host.status === 0, host.stderr.slice(0, 600))
  const ticks = 300
  const rebuilt = (edits, engine = []) => {
    const at = join(dir, `rebuilt-${Object.values(edits).join('-') || 'source'}`)
    mkdirSync(at, { recursive: true })
    let text = readFileSync(game, 'utf8')
    for (const [from, to] of Object.entries(edits)) text = text.replace(from, to)
    writeFileSync(join(at, 'game.mol'), text)
    writeFileSync(join(at, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'game.mol', seed: 1, frames: ticks, inputs: [] }))
    try { return JSON.parse(spawnSync(bin, ['replay', join(at, 'run.replay.json'), '--json', ...engine], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: '' } }).stdout).digest } catch { return null }
  }
  const source = rebuilt({})
  const faster = rebuilt({ 'const SPEED: f64 = 1.5': 'const SPEED: f64 = 2.25' })
  const all = rebuilt({ 'const SPEED: f64 = 1.5': 'const SPEED: f64 = 2.25', 'const STEP: q8 = 0.25': 'const STEP: q8 = 0.5', 'const LIFE: u8 = 200': 'const LIFE: u8 = 100' })
  check('tunables: the rebuilds differ', source && faster && all && new Set([source, faster, all]).size === 3, JSON.stringify([source, faster, all]))
  const lines = [`g ${ticks}`, 'd', 'v SPEED 2.25', `g ${ticks}`, 'd', 'w', 'v STEP 0.5', 'v LIFE 100', `g ${ticks}`, 'd', 'v SPEED', 'v STEP', 'v LIFE 200', `g ${ticks}`, 'd',
    'v SPEED abc', 'v LIFE 300', 'v LIFE 1.5', 'v STEP 0.3', 'v LIMIT 5', 'v SHIFT -1', 'v NOPE 1', `g ${ticks}`, 'd']
  const drive = (command, args, cwd) => spawnSync(command, args, { encoding: 'utf8', cwd, input: lines.join('\n') + '\n' }).stdout.trim().split('\n')
  const said = drive(join(dir, 'cpp/host'), ['--record'], join(dir, 'cpp'))
  const digests = said.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ')[2])
  check('tunables: an untuned play build plays as the shipping one', digests[0] === source, JSON.stringify([digests[0], source]))
  check('tunables: v SPEED then g to the tick gives a full rebuild\'s digest there', digests[1] === faster, JSON.stringify([digests[1], faster]))
  check('tunables: v takes effect from tick 0, on top of earlier tunings', digests[2] === all, JSON.stringify([digests[2], all]))
  check('tunables: v NAME alone, or the source\'s value, puts the source back', digests[3] === source && said.includes('Tuned tune_game.SPEED back to the source\'s 1.5: from tick 0, at the next g') && said.includes('Tuned tune_game.LIFE to 200, as the source has it: from tick 0, at the next g'), said.join('\n'))
  check('tunables: a refused value changes nothing', digests[4] === source, JSON.stringify(digests))
  check('tunables: a value is taken with a line naming it', said.includes('Tuned tune_game.SPEED to 2.25: from tick 0, at the next g'), said.join('\n'))
  const refusals = [
    'Refused v SPEED abc: `abc` isn\'t a number',
    'Refused v LIFE 300: `300` is outside u8, which holds 0..255',
    'Refused v LIFE 1.5: `1.5` isn\'t a whole number, and u8 holds whole numbers',
    'Refused v STEP 0.3: `0.3` isn\'t a value q8 holds: it goes in steps of 1/256',
    'Refused v LIMIT 5: LIMIT is fixed: it\'s an end of a range type, which sets how values are held (game.mol:30), so changing it takes a rebuild',
    'Refused v SHIFT -1: `-1` is outside 0..2147483647, the values the compiler proved SHIFT\'s checks for: past the low end, game.mol:41: the shift count `SHIFT` has to be 0 or more',
    'Refused v NOPE 1: nothing tunable is called NOPE: tunables.json lists what is',
  ]
  for (const line of refusals) check(`tunables: refused with a line: ${line.slice(10, 30)}`, said.includes(line), said.join('\n'))
  const tape = said.slice(said.indexOf('v tune_game.SPEED 2.25'))
  check('tunables: a tuned tape records its values, its source, and that it proves nothing', tape[0] === 'v tune_game.SPEED 2.25' && tape[1] === `source ${list?.source}` && tape[2] === 'proof false', said.join('\n'))

  // The TS play build's `tune` and `retune`, on the same lines.
  const web = drive(process.execPath, ['--no-warnings', join(here, 'tunables/drive.mjs'), join(dir, 'ts')], dir)
  const webDigests = web.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ')[2])
  check('tunables: TS gives the same digests as C++ and the rebuilds', JSON.stringify(webDigests) === JSON.stringify(digests) && rebuilt({ 'const SPEED: f64 = 1.5': 'const SPEED: f64 = 2.25' }, ['--engine', 'ts']) === faster, JSON.stringify([webDigests, digests]))
  check('tunables: TS says the same lines', JSON.stringify(web.filter((l) => /^(Tuned|Refused)/.test(l))) === JSON.stringify(said.filter((l) => /^(Tuned|Refused)/.test(l))), web.join('\n'))
}

// --- Levels (M15): a game starts on its `level` file, `molten level edit` changes it one undoable op at a time, and `level FILE` reaches a playing build. ---

{
  const dir = join(scratch, 'levels')
  const game = join(dir, 'game')
  cpSync(join(compiler, 'examples/skirmish'), game, { recursive: true })
  const level = join(game, 'skirmish.level.json')
  const entry = join(game, 'skirmish.mol')
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env: { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' } })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  // Every file the level is: itself and its chunk files, by path under the game's folder.
  const files = (root = game) => {
    const out = {}
    const walk = (d) => { for (const f of readdirSync(d, { withFileTypes: true })) f.isDirectory() ? walk(join(d, f.name)) : (out[relative(root, join(d, f.name))] = readFileSync(join(d, f.name), 'utf8')) }
    walk(root)
    return JSON.stringify(out)
  }
  const edit = (op, at = level) => json(run('level', 'edit', at, typeof op === 'string' ? op : JSON.stringify(op), '--json'))

  check('levels: the example checks clean', run('check', entry, '--json').status === 0 && run('level', 'check', level, '--json').status === 0, run('level', 'check', level, '--json').stdout.slice(0, 400))
  const palette = json(run('level', 'palette', '--entry', entry, '--json'))
  const ids = (palette?.generators ?? []).map((g) => g.id)
  check('levels: the palette lists the three wired generators, from the catalog', palette?.schema === 'molten-level-palette@1' && ['keel/biome:relief', 'keel/flora:scatter', 'keel/terrain:bridges'].every((id) => ids.includes(id)), JSON.stringify(ids))
  check('levels: palette generators carry category, typed params, biomes and where they run', (palette?.generators ?? []).every((g) => g.category && g.version && Array.isArray(g.params) && Array.isArray(g.biomes) && (g.runs === 'native' || g.runs === 'browser only')), JSON.stringify(palette?.generators?.[0]))
  check('levels: the palette groups by biome and by category', palette?.byCategory?.flora?.includes('keel/flora:scatter') && palette?.byBiome?.taiga?.includes('keel/flora:scatter') && palette?.biomes?.includes('meadow'), JSON.stringify([palette?.byCategory, Object.keys(palette?.byBiome ?? {})]))
  check('levels: the palette names the game\'s kinds a level can place', JSON.stringify(palette?.kinds?.map((k) => k.name ?? k)) === JSON.stringify(['Unit', 'Tower']) || (palette?.kinds ?? []).length === 2, JSON.stringify(palette?.kinds))

  // Each op, then its inverse: the second gives back every file's bytes, chunk files included.
  const original = files()
  const ops = [
    { op: 'move', kind: 'Unit', key: 1, at: [12, 9.5] },
    { op: 'place', kind: 'Unit', key: 3, owner: 2, at: [40, 30], fields: { hp_max: 20 } },
    { op: 'delete', kind: 'Tower', key: 10 },
    { op: 'set-field', kind: 'Unit', key: 2, field: 'hp_max', value: 99 },
    { op: 'set-field', kind: 'Unit', key: 2, field: 'owner', value: 1 },
    { op: 'place', id: 'south_woods', gen: 'keel/flora:scatter', seed: 4, region: 'woods', density: 3, params: { plant: 'fir' } },
    { op: 'set-field', id: 'north_woods', field: 'params.spacing', value: 2.5 },
    { op: 'set-field', id: 'north_woods', field: 'seed', value: 99 },
    { op: 'delete', id: 'river_bridges' },
    { op: 'region', name: 'camp', rect: [40, 30, 48, 36] },
    { op: 'region', name: 'gate', rect: [28, 20, 36, 28] },
    { op: 'region', name: 'gate', remove: true },
    { op: 'region', name: 'woods', rect: [0, 0, 20, 20], biome: 2 },
    { op: 'paint', layer: 'biome', cells: [[3, 3, 1], [40, 40, 1], [33, 2, 2]] },
    { op: 'layer', name: 'height', fill: 0 },
  ]
  for (const op of ops) {
    const did = edit(op)
    const changed = files()
    const undo = did?.ok ? edit(did.inverse) : null
    check(`levels: ${op.op} applies and changes the level`, did?.ok === true && did.changed === true && changed !== original, JSON.stringify(did).slice(0, 400))
    check(`levels: ${op.op}'s inverse gives back the bytes`, undo?.ok === true && files() === original, JSON.stringify([op, did?.inverse, undo]).slice(0, 600))
  }
  const paint = edit({ op: 'paint', layer: 'biome', cells: [[40, 40, 1]] })
  check('levels: a stroke writes only the chunks it touches', JSON.stringify(paint?.files.map((f) => relative(game, f))) === JSON.stringify(['skirmish.level.json', 'skirmish.chunks/biome/1_1.hex']), JSON.stringify(paint?.files))
  edit(paint?.inverse ?? '{}')
  check('levels: painting back to the fill removes the chunk file', files() === original && !existsSync(join(game, 'skirmish.chunks/biome/1_1.hex')))

  // Refusals leave every file as it was, and name the problem.
  const refusals = [
    [{ op: 'place', kind: 'Unit', key: 4, owner: 9, at: [1, 1], fields: { hp_max: 1 } }, 'MOL0801'],
    [{ op: 'place', kind: 'Tank', key: 4, at: [1, 1] }, 'MOL0802'],
    [{ op: 'set-field', kind: 'Unit', key: 1, field: 'hp_max', value: 300 }, 'MOL0803'],
    [{ op: 'move', kind: 'Unit', key: 77, at: [1, 1] }, 'MOL0805'],
    [{ op: 'place', id: 'tunnels', gen: 'keel/terrain:tunnels', seed: 1, at: [2, 2] }, 'MOL0806'],
    [{ op: 'set-field', id: 'north_woods', field: 'version', value: '0.0.1' }, 'MOL0807'],
    [{ op: 'paint', layer: 'biome', cells: [[1, 1, 9]] }, 'MOL0801'],
    [{ op: 'region', name: 'woods', remove: true }, 'MOL0801'],
    ['{"op": "move"', 'MOL0805'],
  ]
  for (const [op, code] of refusals) {
    const r = edit(op)
    check(`levels: a refused ${op.op ?? 'bad op'} (${code}) leaves the files as they were`, r?.ok === false && files() === original && r.diagnostics.some((d) => d.code === code), JSON.stringify(r).slice(0, 400))
  }

  // An existing problem doesn't block an edit; only a new one does.
  const worn = join(dir, 'worn')
  cpSync(game, worn, { recursive: true })
  const wornLevel = join(worn, 'skirmish.level.json')
  writeFileSync(wornLevel, readFileSync(wornLevel, 'utf8').replace('"version": "0.1.0", "seed": 7', '"version": "0.0.1", "seed": 7'))
  const onWorn = edit({ op: 'move', kind: 'Unit', key: 1, at: [7, 7] }, wornLevel)
  check('levels: a problem the level had doesn\'t refuse an unrelated edit', onWorn?.ok === true, JSON.stringify(onWorn).slice(0, 400))
  check('levels: level check reports the pinned old version', json(run('level', 'check', wornLevel, '--json'))?.diagnostics?.some((d) => d.code === 'MOL0807'))

  // The game: placed things are spawned at tick 0, the same on C++ and TS, and the level is in the source digest.
  const ticks = 60
  const replayOf = (folder, engine = [], entryFile = 'skirmish.mol') => {
    writeFileSync(join(folder, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: entryFile, seed: 1, frames: ticks, inputs: [] }))
    try { return JSON.parse(run('replay', join(folder, 'run.replay.json'), '--json', ...engine).stdout).digest } catch { return null }
  }
  const moved = join(dir, 'moved')
  cpSync(game, moved, { recursive: true })
  const move = { op: 'move', kind: 'Unit', key: 1, at: [20, 9] }
  edit(move, join(moved, 'skirmish.level.json'))
  const before = replayOf(game)
  const after = replayOf(moved)
  check('levels: a level edit changes the game', before && after && before !== after, JSON.stringify([before, after]))
  check('levels: TS spawns the level as C++ does', replayOf(game, ['--engine', 'ts']) === before && replayOf(moved, ['--engine', 'ts']) === after)
  const step = json(run('step', entry, '--ticks', '1', '--json'))
  check('levels: the placed rows are there at tick 1', JSON.stringify(step).includes('"Unit"') && JSON.stringify(step).includes('"Tower"'), JSON.stringify(step).slice(0, 300))
  // An entry of `use`s, targets and the `level` line is the whole game, as one of `use`s and targets is: replay runs it all.
  const named = join(dir, 'named')
  cpSync(game, named, { recursive: true })
  writeFileSync(join(named, 'skirmish.mol'), readFileSync(entry, 'utf8').replace('level "skirmish.level.json"\n', ''))
  writeFileSync(join(named, 'game.mol'), 'module game\n\nuse skirmish\n\nlevel "skirmish.level.json"\n')
  check('levels: an entry naming the level from its uses checks clean', run('check', join(named, 'game.mol'), '--json').status === 0, run('check', join(named, 'game.mol'), '--json').stdout.slice(0, 400))
  check('levels: an entry of uses and a level line is the whole game, on C++ and TS', replayOf(named, [], 'game.mol') === before && replayOf(named, ['--engine', 'ts'], 'game.mol') === before, JSON.stringify([replayOf(named, [], 'game.mol'), before]))

  // A play build takes `level FILE` the way it takes `v`, and the next g plays the edited level from tick 0.
  const build = (...a) => run('build', ...a, '--json')
  const cpp = build('--target', 'cpp', '--play', entry, '-o', join(dir, 'cpp'))
  const ts = build('--target', 'ts', '--play', entry, '-o', join(dir, 'ts'))
  check('levels: cpp and ts play builds', cpp.status === 0 && ts.status === 0 && existsSync(join(dir, 'cpp/molten_level_link.hpp')), (cpp.stdout + cpp.stderr + ts.stdout).slice(0, 600))
  copyFileSync(join(here, 'levels/link_host.cpp'), join(dir, 'cpp/link_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(dir, 'cpp') })
  check('levels: the C++ play build compiles in a host', host.status === 0, host.stderr.slice(0, 600))
  const broken = join(dir, 'broken.level.json')
  writeFileSync(broken, readFileSync(level, 'utf8').replace('"kind": "Tower"', '"kind": "Tank"'))
  const lines = [`g ${ticks}`, 'd', `level ${join(moved, 'skirmish.level.json')}`, `g ${ticks}`, 'd', `level ${broken}`, `g ${ticks}`, 'd', `level ${level}`, `g ${ticks}`, 'd']
  const drive = (command, a, cwd) => spawnSync(command, a, { encoding: 'utf8', cwd, input: lines.join('\n') + '\n' }).stdout.trim().split('\n')
  const said = drive(join(dir, 'cpp/host'), [], join(dir, 'cpp'))
  const digests = said.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ')[2])
  check('levels: a play build plays its level as the shipping one', digests[0] === before, JSON.stringify([digests, before]))
  check('levels: `level FILE` then g gives a fresh build\'s digest of the edited level', digests[1] === after, JSON.stringify([digests, after]))
  check('levels: a refused level changes nothing', digests[2] === after && said.some((l) => l.startsWith('Refused the level: ') && l.includes('Tank')), said.join('\n'))
  check('levels: the original level plays as it did', digests[3] === before, JSON.stringify(digests))
  check('levels: a taken level says so', said.filter((l) => l === 'Took the level: it plays from tick 0 at the next g').length === 2, said.join('\n'))
  const web = drive(process.execPath, ['--no-warnings', join(here, 'levels/drive.mjs'), join(dir, 'ts')], dir)
  check('levels: TS level_set gives the same digests and lines as C++', JSON.stringify(web) === JSON.stringify(said), JSON.stringify([web, said]))

  // A newer generator in the catalog is a notice: the level builds as it was saved, and only `level upgrade` moves it.
  const engineAt = (name, flora, kept) => {
    const root = join(dir, name)
    for (const m of ['biome', 'flora', 'terrain']) {
      mkdirSync(join(root, 'packages', m), { recursive: true })
      let g = readFileSync(join(compiler, '..', 'packages', m, 'generators.json'), 'utf8')
      if (m === 'flora' && kept) g = g.replace('"params": [', `"kept": [{"version": "${kept}"}],\n      "params": [`)
      writeFileSync(join(root, 'packages', m, 'generators.json'), g)
    }
    mkdirSync(join(root, 'packages/biome/src'), { recursive: true })
    copyFileSync(join(compiler, '../packages/biome/src/biomes.ts'), join(root, 'packages/biome/src/biomes.ts'))
    const cat = JSON.parse(readFileSync(join(compiler, '../catalog/catalog.json'), 'utf8'))
    cat.modules = cat.modules.filter((m) => ['keel/biome', 'keel/flora', 'keel/terrain'].includes(m.id)).map((m) => (m.id === 'keel/flora' ? { ...m, version: flora } : m))
    mkdirSync(join(root, 'catalog'), { recursive: true })
    writeFileSync(join(root, 'catalog/catalog.json'), JSON.stringify(cat, null, 2))
    cpSync(join(compiler, 'examples/skirmish'), join(root, 'game'), { recursive: true })
    return join(root, 'game')
  }
  const was = engineAt('engine-was', '0.1.0')
  const bumped = engineAt('engine-bumped', '0.2.0', '0.1.0')
  const lost = engineAt('engine-lost', '0.2.0')
  const outputs = (game, tag) => {
    const out = {}
    for (const [target, play] of [['cpp', false], ['cpp', true], ['ts', false], ['ts', true], ['browser', false]]) {
      const at = join(dir, `out-${tag}-${target}${play ? '-play' : ''}`)
      const r = run('build', '--target', target, ...(play ? ['--play'] : []), join(game, 'skirmish.mol'), '-o', at, '--json')
      out[`${target}${play ? '-play' : ''}`] = { status: r.status, diagnostics: json(r)?.diagnostics, files: files(at) }
    }
    return out
  }
  const before7 = outputs(was, 'was'), after7 = outputs(bumped, 'bumped')
  check('levels: an old pin builds byte for byte as before the catalog moved on, on every target', Object.keys(before7).every((t) => before7[t].status === 0 && after7[t].status === 0 && before7[t].files === after7[t].files), JSON.stringify(Object.keys(before7).map((t) => [t, before7[t].status, after7[t].status, before7[t].files === after7[t].files])))
  check('levels: each build says an upgrade waits, as a notice', Object.values(after7).every((o) => o.diagnostics?.length === 1 && o.diagnostics[0].code === 'MOL0807' && o.diagnostics[0].severity === 'notice') && Object.values(before7).every((o) => (o.diagnostics ?? []).length === 0), JSON.stringify(after7['cpp'].diagnostics))
  const checked = run('check', join(bumped, 'skirmish.mol'), '--json'), checkedText = run('check', join(bumped, 'skirmish.mol'))
  check('levels: check exits 0 with the notice, in JSON and text', checked.status === 0 && json(checked)?.ok === true && json(checked)?.diagnostics?.[0]?.severity === 'notice' && checkedText.status === 0 && /: notice: MOL0807: skirmish\.level\.json:\d+: generator north_woods is keel\/flora:scatter version 0\.1\.0, and 0\.2\.0 is out/.test(checkedText.stdout), checked.stdout + checkedText.stdout)
  const levelChecked = run('level', 'check', join(bumped, 'skirmish.level.json'), '--json')
  check('levels: level check exits 0 with the notice', levelChecked.status === 0 && json(levelChecked)?.diagnostics?.some((d) => d.code === 'MOL0807' && d.severity === 'notice'), levelChecked.stdout)
  const gone = run('check', join(lost, 'skirmish.mol'), '--json')
  check('levels: a pin nothing keeps is an error, MOL0807', gone.status === 1 && json(gone)?.diagnostics?.some((d) => d.code === 'MOL0807' && d.severity === 'error' && d.message.includes('nothing can make it')), gone.stdout)
  const pinned = readFileSync(join(bumped, 'skirmish.level.json'), 'utf8')
  const bumpedFiles = files(bumped)
  const up = json(spawnSync(bin, ['level', 'upgrade', '--entry', 'skirmish.mol', '--json'], { encoding: 'utf8', cwd: bumped, env: { ...process.env, MOLTEN_PATH: '' } }))
  const upgraded = readFileSync(join(bumped, 'skirmish.level.json'), 'utf8')
  check('levels: level upgrade changes only the pin', up?.ok === true && up.changed === true && upgraded === pinned.replace('"version": "0.1.0", "seed": 7', '"version": "0.2.0", "seed": 7') && upgraded !== pinned, JSON.stringify(up))
  check('levels: and answers a pin as its inverse', JSON.stringify(up?.inverse) === JSON.stringify({ op: 'pin', versions: { north_woods: '0.1.0' } }), JSON.stringify(up?.inverse))
  check('levels: an upgraded level has no notice', json(run('check', join(bumped, 'skirmish.mol'), '--json'))?.diagnostics?.length === 0)
  const back = edit(up?.inverse ?? {}, join(bumped, 'skirmish.level.json'))
  check('levels: the pin gives back the file exactly', back?.ok === true && files(bumped) === bumpedFiles, JSON.stringify(back))
  const one = json(run('level', 'upgrade', join(bumped, 'skirmish.level.json'), '--gen', 'north_woods', '--json'))
  const none = json(run('level', 'upgrade', join(bumped, 'skirmish.level.json'), '--json'))
  check('levels: upgrade --gen ID upgrades that one, and then there is nothing left to', one?.ok === true && one.changed === true && none?.ok === true && none.changed === false && JSON.stringify(none.inverse) === '{"op":"pin","versions":{}}', JSON.stringify([one, none]))
  check('levels: upgrade refuses a generator that isn\'t placed, and changes nothing', json(run('level', 'upgrade', join(bumped, 'skirmish.level.json'), '--gen', 'nope', '--json'))?.diagnostics?.[0]?.code === 'MOL0805')
  const lostUp = json(run('level', 'upgrade', join(lost, 'skirmish.level.json'), '--json'))
  check('levels: a level whose pin can\'t be found upgrades out of it', lostUp?.ok === true && run('check', join(lost, 'skirmish.mol'), '--json').status === 0, JSON.stringify(lostUp))
  const palette7 = json(run('level', 'palette', '--entry', join(bumped, 'skirmish.mol'), '--json'))
  check('levels: the palette lists the versions a generator keeps', JSON.stringify(palette7?.generators?.find((g) => g.id === 'keel/flora:scatter')?.kept) === '["0.1.0"]', JSON.stringify(palette7?.generators?.find((g) => g.id === 'keel/flora:scatter')))

  // A shipping build has no link, and a game with no level is as it was: the tunables goldens above hold that.
  const ship = build('--target', 'cpp', entry, '-o', join(dir, 'ship'))
  check('levels: a shipping build has no level link', ship.status === 0 && !existsSync(join(dir, 'ship/molten_level_link.hpp')) && !readdirSync(join(dir, 'ship')).some((f) => readFileSync(join(dir, 'ship', f), 'utf8').includes('keel_level')))
}

// --- A cut's level: the GBC cut starts on the game's level, less what it drops, and places a kind it replaces whole by
// key, x, y and same-named fields. Its C++, its TS and its C (on the host here) start on the same rows. ---

{
  const dir = join(scratch, 'level-cut')
  cpSync(join(here, 'levels/cut'), dir, { recursive: true })
  const entry = join(dir, 'main.mol')
  const level = join(dir, 'cut.level.json')
  const original = readFileSync(level, 'utf8')
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env: { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' } })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const replayFile = (name, target) => {
    const file = join(dir, `${name}.replay.json`)
    writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry: 'main.mol', ...(target ? { target } : {}), seed: 7, frames: 64, inputs: [] }))
    return file
  }
  const tableAt = (file, name, frame = 1) => json(run('snapshot', '--replay', file, '--frame', String(frame), '--json'))?.tables?.find((t) => t.name === name)
  const hostC = (file, tag) => {
    const out = join(dir, `c-${tag}`)
    const built = run('build', '--target', 'gbc', entry, '-o', out, '--replay', file, '--c-only', '--json')
    if (built.status !== 0) return { built: built.stdout + built.stderr }
    for (const f of ['rt.h', 'main.c']) writeFileSync(join(out, f === 'rt.h' ? 'rt.h' : 'host_main.c'), readFileSync(join(here, 'gbc_host', f)))
    const cc = spawnSync('clang', ['-std=c11', '-w', '-fpack-struct=1', 'host_main.c', '-o', 'run'], { cwd: out, encoding: 'utf8' })
    if (cc.status !== 0) return { cc: cc.stderr.slice(0, 400) }
    spawnSync(join(out, 'run'), [join(out, 'host.sav')])
    const same = spawnSync('node', [join(here, 'replay_compare.mjs'), out, join(out, 'host.sav'), file, bin], { encoding: 'utf8' })
    return { c: readFileSync(join(out, 'game.c'), 'utf8'), status: same.status, report: same.status === 0 ? JSON.parse(same.stdout.trim().split('\n').pop()) : same.stdout + same.stderr.slice(0, 400) }
  }

  check('level cut: the game and its GBC cut check clean', run('check', entry, '--json').status === 0 && run('check', entry, '--target', 'gbc', '--json').status === 0, run('check', entry, '--target', 'gbc', '--json').stdout.slice(0, 400))
  const full = replayFile('full')
  const gbc = replayFile('gbc', 'gbc')
  const fullStations = tableAt(full, 'Station')
  check('level cut: the full game places every station and gate', fullStations?.count === 2 && tableAt(full, 'Gate')?.count === 1, JSON.stringify(fullStations))
  const cutStations = tableAt(gbc, 'Station')
  check('level cut: the cut\'s C++ places its own stations by key, x, y and seed', cutStations?.count === 2 && JSON.stringify(cutStations.columns.x) === '[48,88]' && JSON.stringify(cutStations.columns.y) === '[64,96]' && JSON.stringify(cutStations.columns.seed) === '[7,9]', JSON.stringify(cutStations))
  check('level cut: and leaves out the gates it drops', (tableAt(gbc, 'Gate')?.count ?? 0) === 0, JSON.stringify(tableAt(gbc, 'Gate')))
  const digest = (file, engine = []) => json(run('replay', file, '--json', ...engine))?.digest
  check('level cut: the cut\'s TS plays the cut\'s level as its C++ does', digest(gbc) && digest(gbc, ['--engine', 'ts']) === digest(gbc), JSON.stringify([digest(gbc), digest(gbc, ['--engine', 'ts'])]))
  if (spawnSync('clang', ['--version']).status === 0) {
    const host = hostC(gbc, 'placed')
    check('level cut: the cut\'s C places the level\'s rows as a fixed table', /level_Station\[2\]/.test(host.c ?? '') && !/level_Gate/.test(host.c ?? ''), JSON.stringify(host).slice(0, 400))
    check('level cut: the cut\'s C equals its C++, field by field', host.status === 0 && host.report.different === 0 && host.report.compared > 0, JSON.stringify(host).slice(0, 400))
  }

  // A scene: a seed and a kind generator, solved at build time at the level's own seed, to the full game's spots.
  writeFileSync(level, original.replace('"size": [16, 16],', '"size": [16, 16],\n  "seed": 5,').replace(',\n    {"kind": "Station", "key": 0, "at": [3, 4], "fields": {"seed": 7}},\n    {"kind": "Station", "key": 1, "at": [5.5, 6], "fields": {"seed": 9}}', '').replace('"gens": [],', '"gens": [\n    {"id": "ring", "gen": "Station", "seed": 3, "count": 2, "key": 0, "at": [8, 8], "radius": 5, "params": {"seed": {"range": [1, 9]}}}\n  ],'))
  check('level cut: a scene level checks clean on the cut', run('check', entry, '--json').status === 0, run('check', entry, '--json').stdout.slice(0, 400))
  const sceneFull = tableAt(full, 'Station'), sceneCut = tableAt(gbc, 'Station')
  check('level cut: the cut\'s generated stations stand where the full game\'s do', sceneFull?.count === 2 && sceneCut?.count === 2 && JSON.stringify(sceneCut.columns.x) === JSON.stringify(sceneFull.columns.x.map((v) => v * 16)) && JSON.stringify(sceneCut.columns.y) === JSON.stringify(sceneFull.columns.y.map((v) => v * 16)) && JSON.stringify(sceneCut.columns.seed) === JSON.stringify(sceneFull.columns.seed), JSON.stringify([sceneFull, sceneCut]))
  if (spawnSync('clang', ['--version']).status === 0) {
    const host = hostC(gbc, 'scene')
    check('level cut: the cut\'s C equals its C++ on a scene level', host.status === 0 && host.report.different === 0, JSON.stringify(host).slice(0, 400))
  }

  // What can't map is MOL0810, naming the cut and the field, never a quiet drop.
  writeFileSync(level, original.replace('"fields": {"seed": 7}', '"fields": {"seed": 7, "hue": 3}'))
  writeFileSync(join(dir, 'game.mol'), readFileSync(join(here, 'levels/cut/game.mol'), 'utf8').replace('  in seed: u32\n  var spin: f64', '  in seed: u32\n  in hue: u8\n  var spin: f64'))
  writeFileSync(level, readFileSync(level, 'utf8').replace('"fields": {"seed": 9}', '"fields": {"seed": 9, "hue": 1}'))
  const unmapped = json(run('check', entry, '--json'))?.diagnostics ?? []
  check('level cut: a field the cut\'s kind hasn\'t is MOL0810, naming the cut and the field', unmapped.length > 0 && unmapped.every((d) => d.code === 'MOL0810') && unmapped.some((d) => d.message.includes('`Station whole` in `target gbc` has no `in hue`')), JSON.stringify(unmapped).slice(0, 600))
  writeFileSync(join(dir, 'game.mol'), readFileSync(join(here, 'levels/cut/game.mol'), 'utf8'))
  writeFileSync(level, original.replace('{"kind": "Station", "key": 1,', '{"kind": "Station", "key": 2, "at": [7, 7], "fields": {"seed": 1}},\n    {"kind": "Station", "key": 1,'))
  const over = [json(run('check', entry, '--json'))?.diagnostics ?? [], json(run('build', '--target', 'gbc', entry, '-o', join(dir, 'c-over'), '--c-only', '--json'))?.diagnostics ?? []]
  check('level cut: more rows than the cut keeps is MOL0810, in check and build', over.every((ds) => ds.some((d) => d.code === 'MOL0810' && d.message.includes('places 3 rows of Station') && d.message.includes('`Station whole` in `target gbc` keeps 2'))), JSON.stringify(over).slice(0, 600))
  writeFileSync(level, original)
}

// --- Tunable ranges: a const the compiler proved things from is tunable inside the values every one of those proofs holds for. ---

{
  const dir = join(scratch, 'tune-ranges')
  const game = join(here, 'tunables/ranges.mol')
  const gold = join(here, 'tunables/ranges-shipping')
  const build = (...a) => spawnSync(bin, ['build', ...a, '--json'], { encoding: 'utf8', cwd: compiler, env: { ...process.env, MOLTEN_PATH: '' } })
  const listOf = (d) => { try { return JSON.parse(readFileSync(join(d, 'tunables.json'), 'utf8')) } catch { return null } }
  const cpp = build('--target', 'cpp', '--play', game, '-o', join(dir, 'cpp'))
  const ts = build('--target', 'ts', '--play', game, '-o', join(dir, 'ts'))
  check('tune ranges: cpp and ts play builds', cpp.status === 0 && ts.status === 0, (cpp.stdout + cpp.stderr + ts.stdout + ts.stderr).slice(0, 600))
  const list = listOf(join(dir, 'cpp'))
  const seed = list?.tunables.find((t) => t.name === 'SEED')
  check('tune ranges: a seed in `x + 1` and `x * 31 + y` is tunable over every value both fit u32 for', JSON.stringify(seed?.range) === '{"low":0,"high":138547332,"from":"proven"}' && seed.value === 7, JSON.stringify(seed))
  check('tune ranges: the list says which proof breaks past the end', seed?.breaks?.above === 'ranges.mol:34: `SEED * 31` has to fit in u32' && seed.breaks.below === null, JSON.stringify(seed?.breaks))
  check('tune ranges: a range type\'s end and an animation\'s counts stay fixed', list?.tunables.map((t) => t.name).join(' ') === 'SEED', JSON.stringify(list?.tunables.map((t) => t.name)))
  check('tune ranges: the TS play build lists the same', JSON.stringify(listOf(join(dir, 'ts'))) === JSON.stringify(list))

  // Shipping builds still fold: ranges-shipping/ holds what the compiler made before ranges were searched.
  for (const t of ['cpp', 'ts', 'browser']) build('--target', t, game, '-o', join(dir, `ship-${t}`))
  for (const [t, file] of [['cpp', 'seeded.hpp'], ['cpp', 'molten_world.hpp'], ['ts', 'game.ts'], ['browser', 'game.js']]) {
    const now = existsSync(join(dir, `ship-${t}`, file)) ? readFileSync(join(dir, `ship-${t}`, file), 'utf8') : ''
    check(`tune ranges: a shipping ${t} build's ${file} is unchanged`, now === readFileSync(join(gold, file), 'utf8'), now.slice(0, 200))
  }
  check('tune ranges: a shipping build keeps SEED folded', /inline constexpr uint32_t SEED = 7/.test(readFileSync(join(dir, 'ship-cpp/seeded.hpp'), 'utf8')))

  // The play build in the host, against full rebuilds with each value.
  copyFileSync(join(here, 'tunables/link_host.cpp'), join(dir, 'cpp/link_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + resolve(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(dir, 'cpp') })
  check('tune ranges: the C++ play build compiles in a host', host.status === 0, host.stderr.slice(0, 600))
  const ticks = 20
  const rebuilt = (value, engine = []) => {
    const at = join(dir, `rebuilt-${value}`)
    mkdirSync(at, { recursive: true })
    writeFileSync(join(at, 'ranges.mol'), readFileSync(game, 'utf8').replace('const SEED: u32 = 7', `const SEED: u32 = ${value}`))
    writeFileSync(join(at, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'ranges.mol', seed: 1, frames: ticks, inputs: [] }))
    try { return JSON.parse(spawnSync(bin, ['replay', join(at, 'run.replay.json'), '--json', ...engine], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: '' } }).stdout).digest } catch { return null }
  }
  const [source, mid, edge] = [7, 1000, 138547332].map((v) => rebuilt(v))
  check('tune ranges: the rebuilds differ', source && mid && edge && new Set([source, mid, edge]).size === 3, JSON.stringify([source, mid, edge]))
  const lines = [`g ${ticks}`, 'd', 'v SEED 1000', `g ${ticks}`, 'd', 'v SEED 138547332', `g ${ticks}`, 'd', 'v SEED 138547333', 'v CAP 60', 'v walk_frames 8', `g ${ticks}`, 'd']
  const drive = (command, args, cwd) => spawnSync(command, args, { encoding: 'utf8', cwd, input: lines.join('\n') + '\n' }).stdout.trim().split('\n')
  const said = drive(join(dir, 'cpp/host'), ['--record'], join(dir, 'cpp'))
  const digests = said.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ')[2])
  check('tune ranges: an untuned play build plays as the shipping one', digests[0] === source, JSON.stringify([digests[0], source]))
  check('tune ranges: v SEED inside the range gives a full rebuild\'s digest', digests[1] === mid, JSON.stringify([digests[1], mid]))
  check('tune ranges: v SEED at the end of the range is taken, and gives a full rebuild\'s digest', said.includes('Tuned seeded.SEED to 138547332: from tick 0, at the next g') && digests[2] === edge, JSON.stringify([digests[2], edge]))
  check('tune ranges: one past the end is refused, naming the proof that would break', said.includes('Refused v SEED 138547333: `138547333` is outside 0..138547332, the values the compiler proved SEED\'s checks for: past the high end, ranges.mol:34: `SEED * 31` has to fit in u32') && digests[3] === edge, said.join('\n'))
  check('tune ranges: a range type\'s end is refused as fixed', said.includes('Refused v CAP 60: CAP is fixed: it\'s an end of a range type, which sets how values are held (ranges.mol:18), so changing it takes a rebuild'), said.join('\n'))
  check('tune ranges: an animation\'s count is refused as fixed', said.includes('Refused v walk_frames 8: walk_frames is fixed: it\'s an animation\'s count, which cuts the art, so changing it takes a rebuild'), said.join('\n'))
  const web = drive(process.execPath, ['--no-warnings', join(here, 'tunables/drive.mjs'), join(dir, 'ts')], dir)
  const webDigests = web.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ')[2])
  check('tune ranges: TS gives the same digests as C++ and the rebuilds', JSON.stringify(webDigests) === JSON.stringify(digests) && rebuilt(1000, ['--engine', 'ts']) === mid, JSON.stringify([webDigests, digests]))
  check('tune ranges: TS says the same lines', JSON.stringify(web.filter((l) => /^(Tuned|Refused)/.test(l))) === JSON.stringify(said.filter((l) => /^(Tuned|Refused)/.test(l))), web.join('\n'))

  // A const worked out from SEED, that a proof was worked out from too, moves with it: its proofs bound SEED, and a fresh
  // start works it out again.
  const derived = join(dir, 'derived')
  mkdirSync(derived, { recursive: true })
  const derive = (text) => text.replace('const CAP: i32 = 50\n', 'const CAP: i32 = 50\nconst PILOT: u32 = SEED * 64\n').replace('    started = true', '    spawn Rock { id: 3, seed: PILOT + 100 }\n    started = true')
  writeFileSync(join(derived, 'derived.mol'), derive(readFileSync(game, 'utf8')))
  const d = build('--target', 'cpp', '--play', join(derived, 'derived.mol'), '-o', join(derived, 'cpp'))
  const dseed = listOf(join(derived, 'cpp'))?.tunables.find((t) => t.name === 'SEED')
  check('tune ranges: a const worked out from the seed bounds it too', d.status === 0 && JSON.stringify(dseed?.range) === '{"low":0,"high":67108862,"from":"proven"}' && dseed.breaks.above === 'derived.mol:36: `PILOT + 100` has to fit in u32', JSON.stringify(dseed) + d.stdout.slice(0, 300))
  copyFileSync(join(here, 'tunables/link_host.cpp'), join(derived, 'cpp/link_host.cpp'))
  spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + resolve(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(derived, 'cpp') })
  const moved = spawnSync(join(derived, 'cpp/host'), ['--record'], { encoding: 'utf8', cwd: join(derived, 'cpp'), input: ['v SEED 1000', 'v PILOT 5', `g ${ticks}`, 'd'].join('\n') + '\n' }).stdout.trim().split('\n')
  const again = join(derived, 'rebuilt')
  mkdirSync(again, { recursive: true })
  writeFileSync(join(again, 'derived.mol'), derive(readFileSync(game, 'utf8')).replace('const SEED: u32 = 7', 'const SEED: u32 = 1000'))
  writeFileSync(join(again, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'derived.mol', seed: 1, frames: ticks, inputs: [] }))
  let whole = null
  try { whole = JSON.parse(spawnSync(bin, ['replay', join(again, 'run.replay.json'), '--json'], { encoding: 'utf8', env: { ...process.env, MOLTEN_PATH: '' } }).stdout).digest } catch {}
  check('tune ranges: the const worked out from it is refused, and moves with it', moved.includes('Refused v PILOT 5: PILOT is fixed: it\'s worked out from SEED, which is tunable, so it moves with that, so changing it takes a rebuild') && whole && moved.at(-1).split(' ')[2] === whole, moved.join('\n') + ' ' + whole)
}

// --- Saved states (M13): a play build holds a state every 300 ticks, `g` steps on from the nearest, and S/L save and load one. ---

{
  const dir = join(scratch, 'states')
  const game = join(here, 'states/game.mol')
  const desk = resolve(compiler, '../native/platform/desktop/src')
  const env = { ...process.env, MOLTEN_PATH: '' }
  const build = (...a) => spawnSync(bin, ['build', ...a, '--json'], { encoding: 'utf8', cwd: compiler, env })
  const standIn = (at) => {
    copyFileSync(join(here, 'tunables/link_host.cpp'), join(at, 'link_host.cpp'))
    return spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: at })
  }
  const drive = (at, lines, more = {}) => spawnSync(join(at, 'host'), ['--record'], { encoding: 'utf8', cwd: at, input: lines.join('\n') + '\n', env: { ...process.env, ...more } }).stdout.trim().split('\n')
  const digestsOf = (said) => said.filter((l) => l.startsWith('tick ')).map((l) => l.split(' ').slice(1).join(' '))
  const replayed = (entry, text, ticks, edits = {}, engine = []) => {
    const at = join(dir, `replay-${Object.values(edits).join('-') || 'source'}-${ticks}`)
    mkdirSync(at, { recursive: true })
    for (const [from, to] of Object.entries(edits)) text = text.replace(from, to)
    writeFileSync(join(at, entry), text)
    writeFileSync(join(at, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry, seed: 1, frames: ticks, inputs: [] }))
    try { return JSON.parse(spawnSync(bin, ['replay', join(at, 'run.replay.json'), '--json', ...engine], { encoding: 'utf8', env }).stdout).digest } catch { return null }
  }
  const source = readFileSync(game, 'utf8')

  const cpp = build('--target', 'cpp', '--play', game, '-o', join(dir, 'cpp'))
  check('states: a play build has molten_state.hpp, included last', cpp.status === 0 && existsSync(join(dir, 'cpp/molten_state.hpp')) && readFileSync(join(dir, 'cpp/game.cpp'), 'utf8').trimEnd().endsWith('#include "molten_state.hpp"'), (cpp.stdout + cpp.stderr).slice(0, 400))
  check('states: a game with no replay has no start.json', cpp.status === 0 && JSON.parse(cpp.stdout).start === null && !existsSync(join(dir, 'cpp/start.json')), cpp.stdout)
  build('--target', 'cpp', game, '-o', join(dir, 'ship'))
  const shipped = existsSync(join(dir, 'ship')) ? readdirSync(join(dir, 'ship')) : []
  check('states: a shipping build has none of it', shipped.includes('molten_world.hpp') && !shipped.includes('molten_state.hpp') && !shipped.includes('start.json') && !shipped.some((f) => /molten_state|MOLTEN_STATES|keel_state/.test(readFileSync(join(dir, 'ship', f), 'utf8'))), shipped.join(' '))
  const compiled = standIn(join(dir, 'cpp'))
  check('states: the stand-in host compiles with the host\'s own editor_states.hpp', compiled.status === 0, compiled.stderr.slice(0, 600))

  // Every g, back and forth to ticks picked at random, gives what playing from tick 0 gives.
  let seed = 12345
  const random = (n) => { seed = (seed * 1103515245 + 12345) % 2147483648; return seed % n }
  const ticks = [0, 299, 300, 301, 3600, 1, 2999, 3000, 600, 599]
  for (let i = 0; i < 40; i += 1) ticks.push(random(3601))
  const jumps = ['g 3600', 'h', ...ticks.flatMap((t) => [`g ${t}`, 'd'])]
  const held = drive(join(dir, 'cpp'), jumps)
  const fromZero = drive(join(dir, 'cpp'), jumps, { KEEL_EDITOR_STATES_MB: '0' })
  check('states: a state is held every 300 ticks, 0 to 3600', held[0]?.startsWith('held 13 every 300 bytes ') && held[0].endsWith(' at 0,300,600,900,1200,1500,1800,2100,2400,2700,3000,3300,3600') && Number(held[0].split(' ')[5]) > 0, held[0])
  check('states: with KEEL_EDITOR_STATES_MB=0 none are', fromZero[0] === 'held 0 every 300 bytes 0 at ', fromZero[0])
  check('states: 50 jumps back and forth give a replay from tick 0\'s digests', digestsOf(held).length === ticks.length && JSON.stringify(digestsOf(held)) === JSON.stringify(digestsOf(fromZero)), JSON.stringify([digestsOf(held).slice(0, 6), digestsOf(fromZero).slice(0, 6)]))
  check('states: and the ticks are the ones asked for', JSON.stringify(digestsOf(held).map((d) => Number(d.split(' ')[0]))) === JSON.stringify(ticks))
  const byReplay = [3600, 1234, 301].map((t) => replayed('game.mol', source, t))
  const at = (t) => digestsOf(held)[ticks.indexOf(t)]?.split(' ')[1]
  check('states: a jump\'s digest is molten replay\'s at that tick', byReplay[0] === at(3600) && byReplay[2] === at(301) && byReplay[1] === digestsOf(drive(join(dir, 'cpp'), ['g 3600', 'g 1234', 'd']))[0]?.split(' ')[1], JSON.stringify([byReplay, at(3600), at(301)]))

  // Past the cap, K doubles: fewer states, the same digests.
  const capped = drive(join(dir, 'cpp'), jumps, { KEEL_EDITOR_STATES_MB: '0.005' })
  const [, count, , every, , bytes] = capped[0].split(' ')
  check('states: past the cap K doubles and the states fit', Number(every) > 300 && Number(count) < 13 && Number(count) >= 2 && Number(bytes) <= 0.005 * 1048576, capped[0])
  check('states: and every jump is still a replay from tick 0', JSON.stringify(digestsOf(capped)) === JSON.stringify(digestsOf(fromZero)))

  // A v drops what's held after tick 0; the next g plays the tuned game from a fresh start.
  const tuned = drive(join(dir, 'cpp'), ['g 3600', 'v SPEED 1', 'g 1200', 'h', 'd', 'g 900', 'd', 'v SPEED', 'g 2000', 'd'])
  const slower = replayed('game.mol', source, 1200, { 'const SPEED: f64 = 0.75': 'const SPEED: f64 = 1' })
  check('states: v drops the states held after tick 0', tuned.includes('held 5 every 300 bytes ' + tuned.find((l) => l.startsWith('held'))?.split(' ')[5] + ' at 0,300,600,900,1200'), tuned.join('\n'))
  check('states: and the tuned game\'s jumps are a rebuild\'s', digestsOf(tuned)[0] === `1200 ${slower}` && digestsOf(tuned)[1] === `900 ${replayed('game.mol', source, 900, { 'const SPEED: f64 = 0.75': 'const SPEED: f64 = 1' })}` && digestsOf(tuned)[2] === `2000 ${replayed('game.mol', source, 2000)}`, JSON.stringify([digestsOf(tuned), slower]))

  // S and L: a state file, round trips, and refusals.
  const file = join(dir, 'at-1234.state'), tunedFile = join(dir, 'tuned-900.state')
  const trip = drive(join(dir, 'cpp'), ['g 1234', 'd', `S ${file}`, 'g 3000', `L ${file}`, 'd', 'g 1300', 'd', 'v SPEED 1', 'g 900', 'd', `S ${tunedFile}`, 'v SPEED', 'g 2000', `L ${tunedFile}`, 'd', 'w'])
  const tripDigests = digestsOf(trip)
  check('states: S says where it saved', trip.includes(`Saved the state at tick 1234 to ${file}`), trip.join('\n'))
  check('states: L loads paused at its tick, with the digest it was saved at', trip.includes(`Loaded the state ${file} at tick 1234, paused: a starting point, not a proof`) && tripDigests[1] === tripDigests[0], trip.join('\n'))
  check('states: and plays on from there as a replay does', tripDigests[2] === `1300 ${replayed('game.mol', source, 1300)}`, JSON.stringify(tripDigests))
  check('states: a tuned state loads with its tunings', tripDigests[4] === tripDigests[3] && tripDigests[3] === `900 ${replayed('game.mol', source, 900, { 'const SPEED: f64 = 0.75': 'const SPEED: f64 = 1' })}` && trip.includes('v state_game.SPEED 1'), JSON.stringify(tripDigests))
  const state = (() => { try { return JSON.parse(readFileSync(tunedFile, 'utf8')) } catch { return null } })()
  const listed = JSON.parse(readFileSync(join(dir, 'cpp/tunables.json'), 'utf8'))
  check('states: molten-state@1 holds entry, source, tick, tape, tunables and tables, and proves nothing', state?.schema === 'molten-state@1' && state.entry === 'game.mol' && state.source === listed.source && state.tick === 900 && state.proof === false &&
    JSON.stringify(state.tunables) === '{"state_game.SPEED":"1"}' && state.tape === 'keel-tape 1 1\nr 900 0 0 0 0 0\n' && state.digest === tripDigests[3].split(' ')[1] && state.snapshot?.schema === 'molten-snapshot@1' && state.snapshot.digest === state.digest &&
    state.snapshot.tables.some((t) => t.name === 'Mote' && t.count > 0), JSON.stringify(state)?.slice(0, 500))
  const changed = join(dir, 'changed')
  mkdirSync(changed, { recursive: true })
  writeFileSync(join(changed, 'game.mol'), source.replace('const LIFE: i64 = 400', 'const LIFE: i64 = 401'))
  build('--target', 'cpp', '--play', join(changed, 'game.mol'), '-o', join(changed, 'cpp'))
  standIn(join(changed, 'cpp'))
  const other = JSON.parse(readFileSync(join(changed, 'cpp/tunables.json'), 'utf8')).source
  const refused = drive(join(changed, 'cpp'), ['g 50', `L ${file}`, 'd'])
  check('states: a state from other sources is refused, saying why', refused.includes(`Refused the state ${file}: it was saved from sources whose sha256 is ${listed.source}, and this build's is ${other}: a state loads only into the build it was saved from`) && digestsOf(refused)[0]?.startsWith('50 '), refused.join('\n'))
  writeFileSync(join(dir, 'tampered.state'), readFileSync(file, 'utf8').replace(/"digest":"[0-9a-f]{16}"/, '"digest":"0000000000000000"'))
  const odd = drive(join(dir, 'cpp'), [`L ${join(dir, 'cpp/tunables.json')}`, `L ${join(dir, 'tampered.state')}`])
  check('states: a file that isn\'t a state is refused', odd[0] === `Refused the state ${join(dir, 'cpp/tunables.json')}: it isn't a molten-state@1 file`, odd.join('\n'))
  check('states: a state whose tables its tape doesn\'t play to is refused', /^Refused the state .*tampered\.state: its tables aren't what its tape plays to: the file says digest 0000000000000000, and its tape gives [0-9a-f]{16}$/.test(odd[1] ?? ''), odd.join('\n'))

  // TS: game.ts's hold and put give the same jumps.
  const ts = build('--target', 'ts', '--play', game, '-o', join(dir, 'ts'))
  const web = (more) => spawnSync(process.execPath, ['--no-warnings', join(here, 'tunables/drive.mjs'), join(dir, 'ts')], { encoding: 'utf8', cwd: dir, input: jumps.filter((l) => l !== 'h').join('\n') + '\n', env: { ...process.env, ...more } }).stdout.trim().split('\n')
  check('states: a TS play build exports hold and put', ts.status === 0 && /export function hold\(g\)/.test(readFileSync(join(dir, 'ts/game.ts'), 'utf8')) && /export function put\(held\)/.test(readFileSync(join(dir, 'ts/game.ts'), 'utf8')), (ts.stdout + ts.stderr).slice(0, 400))
  check('states: TS jumps from held states give C++\'s replay digests', JSON.stringify(digestsOf(web({}))) === JSON.stringify(digestsOf(fromZero)) && JSON.stringify(digestsOf(web({ KEEL_EDITOR_STATES_MB: '0' }))) === JSON.stringify(digestsOf(fromZero)), JSON.stringify(digestsOf(web({})).slice(0, 4)))
  check('states: a shipping TS build has no hold', !/export function hold/.test(readFileSync(join(scratch, 'tunables/ship-ts/game.ts'), 'utf8')))

  // Where a play build starts: ship.mol's replay, six_ships.run.json, at frame 0, so its ships fly from tick 1.
  const ship = build('--target', 'cpp', '--play', join(compiler, 'examples/ship.mol'), '-o', join(dir, 'ship-play'))
  const start = (() => { try { return JSON.parse(readFileSync(join(dir, 'ship-play/start.json'), 'utf8')) } catch { return null } })()
  const six = JSON.parse(readFileSync(join(compiler, 'examples/six_ships.run.json'), 'utf8'))
  check('states: ship.mol starts from six_ships.run.json\'s inputs at frame 0', ship.status === 0 && start?.schema === 'molten-start@1' && start.from === 'six_ships.run.json' && JSON.stringify(start.inputs) === JSON.stringify(six.inputs.filter((j) => j.frame === 0)) && JSON.parse(ship.stdout).start === join(dir, 'ship-play/start.json'), (ship.stdout + ship.stderr).slice(0, 400))
  const shipHost = standIn(join(dir, 'ship-play'))
  const flying = join(dir, 'ship-1.state')
  const shipSaid = shipHost.status === 0 ? drive(join(dir, 'ship-play'), ['g 1', 'd', `S ${flying}`, 'g 600', 'd', 'g 1', 'd']) : []
  const shipState = (() => { try { return JSON.parse(readFileSync(flying, 'utf8')) } catch { return null } })()
  const ships = shipState?.snapshot.tables.find((t) => t.name === 'Ship')?.count
  check('states: ship.mol\'s play build has its ships at tick 1', shipHost.status === 0 && ships === six.inputs.filter((j) => j.frame === 0 && j.spawn === 'Ship').length && ships > 0, shipHost.stderr.slice(0, 400) + JSON.stringify(ships))
  const shipReplay = (frames) => {
    const r = join(dir, `ship-start-${frames}.replay.json`)
    writeFileSync(r, JSON.stringify({ schema: 'molten-replay@1', entry: join(compiler, 'examples/ship.mol'), seed: 1, frames, inputs: start?.inputs ?? [] }))
    try { return JSON.parse(spawnSync(bin, ['replay', r, '--json'], { encoding: 'utf8', env }).stdout).digest } catch { return null }
  }
  const shipDigests = digestsOf(shipSaid)
  check('states: and its digest is molten replay\'s of the same inputs, at 1 and 600, back and forth', shipDigests[0] === `1 ${shipReplay(1)}` && shipDigests[1] === `600 ${shipReplay(600)}` && shipDigests[2] === shipDigests[0], JSON.stringify([shipDigests, shipReplay(1)]))
}

// --- The editor's views (EW): class views, what's at a pixel, and places. compiler/test/views/checks.mjs. ---

{
  const { views } = await import(join(here, 'views/checks.mjs'))
  views({ bin, scratch, check })
}

// --- Triggers (M15): `on EVENT(e) trigger "NAME" folder "F" off when C { ... }`, region events, `molten triggers` and `molten edit`. ---

{
  const dir = join(scratch, 'triggers')
  const game = join(dir, 'game')
  cpSync(join(compiler, 'examples/skirmish'), game, { recursive: true })
  const entry = join(game, 'skirmish.mol')
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const edit = (op) => json(run('edit', entry, typeof op === 'string' ? op : JSON.stringify(op), '--json'))
  const source = () => readFileSync(entry, 'utf8')

  // The one form: every word fmt writes back byte for byte, in its order.
  const forms = join(dir, 'forms.mol')
  const text = 'module forms\n\nevent hit { energy: u32 }\n\nkind Ship {\n  key id: u32\n  var shield: u32 = 100\n\n  on hit(h) trigger "Take a hit" folder "Combat" off when shield > h.energy {\n    shield = shield - h.energy\n  }\n}\n'
  writeFileSync(forms, text)
  check('triggers: fmt writes a trigger\'s words back byte for byte', run('fmt', forms, '--check').status === 0, run('fmt', forms).stdout)
  writeFileSync(forms, text.replace(' off when', ' when').replace(' folder "Combat"', ''))
  check('triggers: and each word on its own', run('fmt', forms, '--check').status === 0 && run('check', forms, '--json').status === 0, run('check', forms, '--json').stdout.slice(0, 300))
  writeFileSync(forms, text.replace('trigger "Take a hit" folder "Combat"', 'folder "Combat" trigger "Take a hit"'))
  check('triggers: the words go in one order', run('check', forms, '--json').status === 1)

  // A trigger made only with `molten edit` ops, each one undo step: the inverse gives back the bytes.
  const original = source()
  const level = readFileSync(join(game, 'skirmish.level.json'), 'utf8')
  const gate = edit({ op: 'region', name: 'gate', rect: [28, 0, 36, 12] })
  check('triggers: molten edit sends a level op to the game\'s level', gate?.ok === true && readFileSync(join(game, 'skirmish.level.json'), 'utf8') !== level, JSON.stringify(gate).slice(0, 300))
  const id = 'Unit.on.enter(gate)'
  const named = 'Unit.on.enter(gate) "Halve at the gate"'
  const ops = [
    { op: 'add-trigger', owner: 'Unit', event: 'enter', region: 'gate' },
    { op: 'add-condition', trigger: id, when: 'hp > 10' },
    { op: 'add-action', trigger: id, action: 'hp = hp - 5' },
    { op: 'set-trigger', trigger: id, name: 'Halve at the gate', folder: 'Gates' },
    { op: 'set-argument', node: named, index: 0, value: 'hp - 7' },
  ]
  for (const op of ops) {
    const before = source()
    const did = edit(op)
    const after = source()
    const undo = did?.ok ? edit(did.inverse) : null
    const back = source()
    const again = undo?.ok ? edit(op) : null
    check(`triggers: ${op.op} applies through fmt`, did?.ok === true && did.changed === true && after !== before && run('fmt', entry, '--check').status === 0, JSON.stringify(did).slice(0, 400))
    check(`triggers: ${op.op}'s inverse gives back the bytes`, undo?.ok === true && back === before && again?.ok === true && source() === after, JSON.stringify([did?.inverse, undo]).slice(0, 400))
  }
  check('triggers: the edits wrote one canonical trigger', source().includes('  on enter(region "gate") trigger "Halve at the gate" folder "Gates" when hp > 10 {\n    hp = hp - 7\n  }\n'), source())

  // It plays: a replay proves it, on C++ and TS.
  const replay = join(game, 'gate.replay.json')
  writeFileSync(replay, JSON.stringify({ schema: 'molten-replay@1', entry: 'skirmish.mol', seed: 1, frames: 200, inputs: [], expect: [{ frame: 80, path: 'Unit[0].hp', equals: 50 }, { frame: 200, path: 'Unit[0].hp', equals: 43 }, { frame: 200, path: 'Unit[1].hp', equals: 40 }] }))
  const proved = json(spawnSync(bin, ['replay', replay, '--json'], { encoding: 'utf8', env }))
  const provedTs = json(spawnSync(bin, ['replay', replay, '--json', '--engine', 'ts'], { encoding: 'utf8', env }))
  check('triggers: a trigger made only by edit ops plays, and molten replay proves it', proved?.ok === true && proved.failures === 0 && provedTs?.ok === true && provedTs.digest === proved.digest, JSON.stringify([proved, provedTs]).slice(0, 600))
  writeFileSync(join(dir, 'unmade.mol'), original)
  copyFileSync(join(game, 'skirmish.level.json'), join(dir, 'skirmish.level.json'))
  writeFileSync(join(dir, 'unmade.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'unmade.mol', seed: 1, frames: 200, inputs: [], expect: [{ frame: 200, path: 'Unit[0].hp', equals: 43 }] }))
  check('triggers: and without it the same expect fails', json(spawnSync(bin, ['replay', join(dir, 'unmade.replay.json'), '--json'], { encoding: 'utf8', env }))?.ok === false)

  // Refusals leave the file as it was.
  const kept = source()
  const refusals = [
    [{ op: 'add-action', trigger: named, action: 'hp = 300' }, 'MOL0305'],
    [{ op: 'add-action', trigger: 'Unit.on.nope', action: 'hp = 1' }, 'MOL0808'],
    [{ op: 'add-trigger', owner: 'Unit', event: 'enter', region: 'nowhere' }, 'MOL0804'],
    [{ op: 'add-condition', trigger: named, when: 'hp >' }, 'MOL0808'],
    [{ op: 'teleport' }, 'MOL0808'],
  ]
  for (const [op, code] of refusals) {
    const r = edit(op)
    check(`triggers: a refused ${op.op} (${code}) leaves the file as it was`, r?.ok === false && source() === kept && r.diagnostics.some((d) => d.code === code), JSON.stringify(r).slice(0, 400))
  }
  writeFileSync(entry, kept.replace('rule walk {', 'rule  walk {'))
  check('triggers: a file not in fmt\'s form is refused, untouched', edit({ op: 'add-action', trigger: named, action: 'hp = 1' })?.diagnostics?.[0]?.message.includes('molten fmt') && source() === kept.replace('rule walk {', 'rule  walk {'))
  writeFileSync(entry, kept)

  // The palette, from the game's own declarations.
  const palette = json(run('triggers', entry, '--json'))
  const t = palette?.triggers?.[0]
  check('triggers: the palette has the level\'s regions and the region events', palette?.schema === 'molten-triggers@1' && JSON.stringify(palette.regions) === '["gate","woods"]' && palette.events.some((e) => e.name === 'enter' && e.region), JSON.stringify(palette).slice(0, 400))
  check('triggers: kinds with their fields and what can be written', palette?.owners?.find((o) => o.name === 'Unit')?.fields?.find((f) => f.name === 'hp')?.writable === true && palette.owners.find((o) => o.name === 'Unit').regionEvents === true && palette.owners.find((o) => o.name === 'Tower').regionEvents === true)
  check('triggers: actions from the game: spawn each kind, set, end', ['spawn', 'set', 'end'].every((f) => palette?.actions?.some((x) => x.form === f)) && palette.actions.some((x) => x.kind === 'Tower'))
  check('triggers: each trigger by id, with its name, folder, on, when, actions and span', t?.id === named && t.name === 'Halve at the gate' && t.folder === 'Gates' && t.on === true && t.when === 'hp > 10' && JSON.stringify(t.actions) === '["hp = hp - 7"]' && t.span.line > 0, JSON.stringify(t))
  const off = edit({ op: 'set-trigger', trigger: named, off: true })
  const offReplay = json(spawnSync(bin, ['replay', replay, '--json'], { encoding: 'utf8', env }))
  check('triggers: an off trigger never runs', off?.ok === true && source().includes('folder "Gates" off when') && offReplay?.ok === false, JSON.stringify(offReplay).slice(0, 300))
  edit(off?.inverse ?? {})
  check('triggers: and on again it does', json(spawnSync(bin, ['replay', replay, '--json'], { encoding: 'utf8', env }))?.ok === true && source() === kept)

  // A region event tests the region the game was built with: a play build refuses a level whose regions moved.
  const cpp = run('build', '--target', 'cpp', '--play', entry, '-o', join(dir, 'cpp'), '--json')
  const ts = run('build', '--target', 'ts', '--play', entry, '-o', join(dir, 'ts'), '--json')
  copyFileSync(join(here, 'levels/link_host.cpp'), join(dir, 'cpp/link_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + resolve(compiler, '../native/platform/desktop/src'), 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: join(dir, 'cpp') })
  const moved = join(dir, 'moved.level.json'), placed = join(dir, 'placed.level.json')
  const now = readFileSync(join(game, 'skirmish.level.json'), 'utf8')
  writeFileSync(moved, now.replace('"rect": [28, 0, 36, 12]', '"rect": [28, 0, 36, 13]'))
  writeFileSync(placed, now.replace('"at": [6, 5.5]', '"at": [7, 5.5]'))
  const lines = [`level ${moved}`, `level ${placed}`, 'g 200', 'd'].join('\n') + '\n'
  const said = host.status === 0 ? spawnSync(join(dir, 'cpp/host'), [], { encoding: 'utf8', cwd: join(dir, 'cpp'), input: lines }).stdout.trim().split('\n') : []
  const web = spawnSync(process.execPath, ['--no-warnings', join(here, 'levels/drive.mjs'), join(dir, 'ts')], { encoding: 'utf8', cwd: dir, input: lines }).stdout.trim().split('\n')
  check('triggers: a play build refuses a level whose regions moved, and takes one whose things did', cpp.status === 0 && host.status === 0 && said[0] === 'Refused the level: its regions aren\'t the ones this build\'s region events test: a region change takes a rebuild' && said[1] === 'Took the level: it plays from tick 0 at the next g', JSON.stringify([said, host.stderr.slice(0, 300)]))
  check('triggers: TS says the same', ts.status === 0 && JSON.stringify(web) === JSON.stringify(said), JSON.stringify([web, said]))
}

// --- The graph (M15): `molten graph` nodes by id with spans, edges, and `molten edit` connect. ---

{
  const dir = join(scratch, 'graph')
  mkdirSync(dir, { recursive: true })
  const entry = join(dir, 'flow.mol')
  copyFileSync(join(here, 'triggers/flow.mol'), entry)
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const graph = () => json(run('graph', entry, '--json'))
  const edit = (op) => json(run('edit', entry, JSON.stringify(op), '--json'))
  const g = graph()
  const ids = (x) => JSON.stringify((x?.nodes ?? []).map((n) => n.id).sort())
  check('graph: nodes are kinds, states, flows, rules, ons and actions, by id, with spans', JSON.stringify(g?.nodes?.map((n) => [n.id, n.type])) === JSON.stringify([['Bot', 'kind'], ['Bot.rule.wake', 'rule'], ['Bot.rule.chase', 'rule'], ['Bot.rule.nap', 'rule'], ['game', 'state'], ['game.action.pass', 'action'], ['Hud', 'flow']]) && g.nodes.every((n) => n.span.line > 0 && n.span.endLine >= n.span.line), JSON.stringify(g?.nodes))
  check('graph: there is room for material nodes', g?.nodeTypes?.includes('material'))
  check('graph: reads and writes, and a flow reads the state it shows by', g?.edges?.some((e) => e.from === 'Bot.rule.wake' && e.to === 'Bot' && e.type === 'writes' && e.field === 't') && g.edges.some((e) => e.from === 'Hud' && e.to === 'game' && e.type === 'reads' && e.field === 'turns'), JSON.stringify(g?.edges))
  // Ids hold across fmt and reordering.
  const text = readFileSync(entry, 'utf8')
  const reordered = text.replace(/  rule wake[^]*?\n  }\n\n/, '').replace('  rule nap when', '  rule wake when mode == idle {\n    t = t + 1\n  }\n\n  rule nap when')
  writeFileSync(entry, reordered)
  const after = graph()
  check('graph: ids hold when members are reordered', reordered !== text && ids(after) === ids(g) && after.nodes.findIndex((n) => n.id === 'Bot.rule.wake') > g.nodes.findIndex((n) => n.id === 'Bot.rule.wake'), JSON.stringify(after?.nodes?.map((n) => n.id)))
  writeFileSync(entry, reordered.replaceAll('  ', '    '))
  run('fmt', entry, '--write')
  check('graph: and across fmt', ids(graph()) === ids(g) && readFileSync(entry, 'utf8') === reordered, readFileSync(entry, 'utf8'))
  writeFileSync(entry, text)
  // connect: a transition between states is the write the target's `when` reads; a spawn, a spawn.
  const before = readFileSync(entry, 'utf8')
  const linked = edit({ op: 'connect', from: 'Bot.rule.wake', to: 'Bot.rule.chase', type: 'transition' })
  const withLink = graph()
  check('graph: connect adds the transition, through fmt', linked?.ok === true && readFileSync(entry, 'utf8').includes('  rule wake when mode == idle {\n    t = t + 1\n    mode = hunt\n  }') && run('fmt', entry, '--check').status === 0, JSON.stringify(linked))
  check('graph: and the graph shows it', withLink?.edges?.some((e) => e.from === 'Bot.rule.wake' && e.to === 'Bot.rule.chase' && e.type === 'transition' && e.field === 'mode' && e.value === 'hunt'), JSON.stringify(withLink?.edges))
  const undone = edit(linked?.inverse ?? {})
  check('graph: its inverse gives back the bytes', undone?.ok === true && readFileSync(entry, 'utf8') === before, JSON.stringify(undone))
  edit({ op: 'connect', from: 'Bot.rule.wake', to: 'Bot.rule.chase', type: 'transition' })
  const cut = edit({ op: 'disconnect', from: 'Bot.rule.wake', to: 'Bot.rule.chase', type: 'transition' })
  check('graph: disconnect takes it away, and its inverse puts it back', cut?.ok === true && readFileSync(entry, 'utf8') === before && edit(cut.inverse)?.ok === true && readFileSync(entry, 'utf8').includes('mode = hunt'), JSON.stringify(cut))
  writeFileSync(entry, before)
  const spawned = edit({ op: 'connect', from: 'Bot.rule.nap', to: 'Bot', type: 'spawn', fields: { id: 't + 100' } })
  const withSpawn = graph()
  check('graph: connect a spawn', spawned?.ok === true && readFileSync(entry, 'utf8').includes('    spawn Bot { id: t + 100 }\n') && withSpawn?.edges?.some((e) => e.from === 'Bot.rule.nap' && e.to === 'Bot' && e.type === 'spawns'), JSON.stringify(spawned))
  check('graph: and undo it', edit(spawned?.inverse ?? {})?.ok === true && readFileSync(entry, 'utf8') === before)
  const refused = edit({ op: 'connect', from: 'Bot.rule.wake', to: 'game.action.pass', type: 'transition' })
  check('graph: a transition to what has no `when VAR == VALUE` is refused, untouched', refused?.ok === false && refused.diagnostics[0].code === 'MOL0808' && readFileSync(entry, 'utf8') === before, JSON.stringify(refused))
  // A region trigger is an on node, its edges read from the rule it runs in.
  const tg = json(run('graph', join(scratch, 'triggers/game/skirmish.mol'), '--json'))
  check('graph: a region trigger is an on node with its trigger, and its reads and writes', tg?.nodes?.some((n) => n.id === 'Unit.on.enter(gate) "Halve at the gate"' && n.type === 'on' && n.region === 'gate' && n.trigger === 'Halve at the gate' && n.folder === 'Gates') && tg.edges.some((e) => e.from === 'Unit.on.enter(gate) "Halve at the gate"' && e.type === 'writes' && e.field === 'hp') && !tg.nodes.some((n) => n.id.includes('trigger_region')), JSON.stringify(tg?.nodes?.map((n) => n.id)))
}

// --- The Flow trace (E5): a play build's rules, edge values and events on the link, by the graph's ids. trace/checks.mjs. ---

await (await import('./trace/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- The scene (EU): recording off by default, `molten assets`, the seed, lock and burn. scene/checks.mjs. ---

await (await import('./scene/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- The editor's shapes in the running game: ids, the gate, the live level, digests and the page. shapes/checks.mjs. ---

await (await import('./shapes/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- Level transforms (EU1): rot, scale and parent, checked, edited, spawned the same in C++ and TS. xform/checks.mjs. ---

await (await import('./xform/checks.mjs')).default({ bin, scratch, check, compiler, here })
await (await import('./xform/world-checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- Reading a face's rows: check and every build agree on each query. rows/checks.mjs. ---

await (await import('./rows/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- `molten snapshot --level L`: the game started on another level, as a build naming it. levels/snapshot.mjs. ---

await (await import('./levels/snapshot.mjs')).default({ bin, scratch, check, compiler, here })

// --- A level's catalog generators in the running game: the ports, ids, pick, sel, frame, re-roll, locks, versions. gens/checks.mjs. ---

await (await import('./gens/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- M16 cameras: C++ and TS bits, the replay with and without them, `read`, and the build. cameras/checks.mjs. ---

await (await import('./cameras/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- Asset import (M20): the sidecar, reimport, --watch, the decoders, assets and the build. import/checks.mjs. ---

await (await import('./import/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- M19 editor extensions (keel-editor-ext@1): check, list, inspect, the build, the stand-in host, the golden lines. ext/checks.mjs. ---

await (await import('./ext/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- The UI layer (M17): syntax, C++ and TS pixels at three scales, a replay's navigation, digests with and without it. ui/checks.mjs. ---

await (await import('./ui/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- The UI kit (M18): the recipe's JSON in C++ and TS, its cache, the layer drawing from it on both, seeds, families, support. ui/kit.mjs. ---

await (await import('./ui/kit.mjs')).default({ bin, scratch, check, compiler, here })
// --- Data tables (M21): `from`, `molten table`, the object editor's edit ops, tunables. tables/checks.mjs. ---

await (await import('./tables/checks.mjs')).default({ bin, scratch, check, compiler, here })

// --- Attached behaviours share the real kind/rule/event tables and the native/TS level readers. ---

await (await import('./behaviours/checks.mjs')).default({ bin, scratch, check, compiler, here })

console.log(`${passed} passed, ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
