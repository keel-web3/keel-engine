// The one test command: `node compiler/test/run.mjs`. It builds the compiler, then runs every check.
// `--fast` skips the evidence run. `--bin PATH --only CODE` runs one code's fixtures, for the mutant run.
import { execFileSync, spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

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

// --- One pass and one fail fixture per code, and nothing left over. ---

const catalog = JSON.parse(molten('codes', '--json').out)
const codes = catalog.map((c) => c.code)
const fixtures = join(here, 'fixtures')

// Each code has one .pass and one .fail. `CODE.name.fail.mol` files add more ways to trip the same code.
const extraFails = (code) => readdirSync(fixtures).filter((f) => f.startsWith(`${code}.`) && f.endsWith('.fail.mol') && f !== `${code}.fail.mol`).map((f) => f.slice(0, -'.mol'.length))

function runFixture(name, entry, path) {
  const text = readFileSync(entry, 'utf8')
  const run = text.match(/^\/\/ run: (.*)$/m)?.[1]
  const argv = run
    ? run.replaceAll('{file}', path).replaceAll('{out}', join(scratch, name)).split(' ').filter(Boolean)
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
    const want = text.match(/^\/\/ expect: (MOL\d+)(?: line (\d+))?$/m)
    if (want === null || want[1] !== code) {
      fail(name, 'the fixture has no matching expect line')
      continue
    }
    const hits = found.filter((d) => d.code === code)
    const others = found.filter((d) => d.code !== code)
    check(name + ' fails', result.code !== 0, 'exit code 0')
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
  const compile = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-fsanitize=undefined', '-fno-sanitize-recover=undefined', `-I${out}`, join(here, 'lower/numbers.cpp'), '-o', exe], { encoding: 'utf8' })
  check('numbers compiles', compile.status === 0, compile.stderr)
  if (compile.status === 0) {
    const run = spawnSync(exe, { encoding: 'utf8' })
    check('numbers behave as Molten says', run.status === 0, run.stdout + run.stderr)
  }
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
    check('melt keeps a JS count a double', out.code === 0 && text.includes('f64(i) * 3'), text)
    check('melt rounds a JS limit up, as i < n reads it', text.includes('0..i32(ceil(n))'), text)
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

// --- Evidence. ---

if (!fast) {
  const r = spawnSync(join(here, 'evidence/run.sh'), { encoding: 'utf8', env: { ...process.env, MOLTEN_BIN: resolve(bin) } })
  console.log(r.stdout.split('\n').map((l) => l.slice(0, 120)).join('\n'))
  check('evidence', r.status === 0, r.stderr.slice(0, 400))
}

console.log(`${passed} passed, ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
