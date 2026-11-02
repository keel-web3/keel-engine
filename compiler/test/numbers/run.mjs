// The numbers vectors: each RULE.mol with its RULE.vec, on each backend, from one runner.
// Usage: node compiler/test/numbers/run.mjs [--bin MOLTEN] [--only a,b] [--on cpp,wasm,ts,cut,gbc,gba,md,snes,n64,ps1,ds]
// cpp is C++ under UBSan, wasm is the same C++ in Node, ts is the TS engine in Node, cut is the C cut on this machine.
// The rest build a ROM and read its checkpoint off a tester. Those need the tools on yuna-mbp and the PC, so a run asks for them.
//
// A .vec line is `fn arg arg -> result`. A q8 or q4 is written raw. A real is a number, nan, inf, -inf or -0.
// `# no-cut: fn fn` names fns that can't reach a cut, because they use what a cut refuses.
import { execFile, execFileSync, spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { promisify } from 'node:util'

const here = dirname(fileURLToPath(import.meta.url))
process.env.MOLTEN_UNPROVED_SHIFTS = '1'  // A source can't write these any more, and a backend still has to say what they do.
const compiler = resolve(here, '../..')
const args = process.argv.slice(2)
const flag = (name) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : undefined }
const bin = resolve(flag('--bin') ?? join(compiler, 'build/molten'))
const hasEmcc = spawnSync('which', ['emcc'], { encoding: 'utf8' }).status === 0
const on = (flag('--on') ?? `cpp,${hasEmcc ? 'wasm,' : ''}ts,cut`).split(',')
const only = flag('--only')?.split(',')
const scratch = flag('--out') ?? join(compiler, `build/numbers-${process.pid}`)
const sh = promisify(execFile)
const roms = ['gbc', 'gba', 'md', 'snes', 'n64', 'ps1', 'ds']
const romCases = Number(flag('--rom-cases') ?? 64)
const early3d = (target) => ['n64', 'ps1', 'ds'].includes(target)
const romTotal = Number(flag('--rom-total') ?? 256)  // A ROM takes a while, so a rule's cases are thinned, keeping some of every fn.

const INTS = { u8: [8, false], i8: [8, true], u16: [16, false], i16: [16, true], u32: [32, false], i32: [32, true], u64: [64, false], i64: [64, true], q8: [16, true], q4: [16, true] }
const REALS = ['f32', 'f64', 'num']
const CTYPE = { u8: 'uint8_t', i8: 'int8_t', u16: 'uint16_t', i16: 'int16_t', u32: 'uint32_t', i32: 'int32_t', u64: 'uint64_t', i64: 'int64_t', q8: 'int16_t', q4: 'int16_t', f32: 'float', f64: 'double', num: 'double', bool: 'bool' }

function readRule(name) {
  const source = readFileSync(join(here, `${name}.mol`), 'utf8')
  const fns = {}
  // A range is a raw i64 to every engine but a cut, which is given the type as it's written.
  const held = (type) => type.replace(/^(int|real) in .*$/, 'i64')
  for (const m of source.matchAll(/^fn (\w+)\(([^)]*)\) -> (.*?) \{$/gm)) {
    const written = m[2].trim() ? m[2].split(',').map((p) => p.split(':')[1].trim()) : []
    fns[m[1]] = { params: written.map(held), written, result: held(m[3]), writtenResult: m[3] }
  }
  const noCut = new Set()
  const cases = []
  for (const [i, raw] of readFileSync(join(here, `${name}.vec`), 'utf8').split('\n').entries()) {
    const line = raw.trim()
    if (line.startsWith('# no-cut:')) line.slice(9).trim().split(/\s+/).forEach((n) => noCut.add(n))
    if (line === '' || line.startsWith('#')) continue
    const [left, want] = line.split(' -> ')
    const [fn, ...inputs] = left.trim().split(/\s+/)
    if (fns[fn] === undefined) throw new Error(`${name}.vec line ${i + 1}: no fn ${fn}`)
    if (inputs.length !== fns[fn].params.length) throw new Error(`${name}.vec line ${i + 1}: ${fn} takes ${fns[fn].params.length}`)
    cases.push({ fn, inputs, want: want.trim(), line: i + 1 })
  }
  const reaches = (c) => !noCut.has(c.fn) && [...fns[c.fn].written, fns[c.fn].writtenResult].every((t) => t in INTS && INTS[t][0] <= 32 || t === 'bool' || /^(int|real) in /.test(t))
  return { name, source, fns, cases, reaches }
}

// --- Values. What a backend printed is held to the .vec in one spelling: decimal for integers, bits for reals. ---

const cell = new DataView(new ArrayBuffer(8))
const realValue = (t) => (t === 'nan' ? NaN : t === 'inf' ? Infinity : t === '-inf' ? -Infinity : t === '-0' ? -0 : Number(t))
function bits(type, text) {
  const v = realValue(text)
  if (Number.isNaN(v)) return 'nan'
  if (type === 'f32') { cell.setFloat32(0, v); return cell.getUint32(0).toString(16).padStart(8, '0') }
  cell.setFloat64(0, v)
  return cell.getBigUint64(0).toString(16).padStart(16, '0')
}
const spelled = (type, text) => (REALS.includes(type) ? bits(type, text) : type === 'bool' ? (text === 'true' ? '1' : '0') : BigInt(text).toString())

function cppLiteral(type, text) {
  if (type === 'bool') return text
  if (type in INTS) return `${CTYPE[type]}(${BigInt.asUintN(64, BigInt(text))}ull)`
  const v = realValue(text)
  const suffix = type === 'f32' ? 'f' : ''
  if (Number.isNaN(v)) return `std::numeric_limits<${CTYPE[type]}>::quiet_NaN()`
  if (!Number.isFinite(v)) return `${v < 0 ? '-' : ''}std::numeric_limits<${CTYPE[type]}>::infinity()`
  if (Object.is(v, -0)) return `-0.0${suffix}`
  return `${v.toExponential()}${suffix}`
}

function cppDriver(rule) {
  const lines = rule.cases.map((c) => {
    const f = rule.fns[c.fn]
    return `  print(${c.fn}(${c.inputs.map((x, i) => cppLiteral(f.params[i], x)).join(', ')}));`
  })
  return `#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <limits>
#include "${rule.name}.hpp"
using namespace ${rule.name};
static void print(bool v) { printf("%d\\n", v ? 1 : 0); }
static void print(double v) { if (v != v) { puts("nan"); return; } uint64_t b; memcpy(&b, &v, 8); printf("%016" PRIx64 "\\n", b); }
static void print(float v) { if (v != v) { puts("nan"); return; } uint32_t b; memcpy(&b, &v, 4); printf("%08" PRIx32 "\\n", b); }
static void print(int8_t v) { printf("%d\\n", v); }
static void print(int16_t v) { printf("%d\\n", v); }
static void print(int32_t v) { printf("%" PRId32 "\\n", v); }
static void print(int64_t v) { printf("%" PRId64 "\\n", v); }
static void print(uint8_t v) { printf("%u\\n", v); }
static void print(uint16_t v) { printf("%u\\n", v); }
static void print(uint32_t v) { printf("%" PRIu32 "\\n", v); }
static void print(uint64_t v) { printf("%" PRIu64 "\\n", v); }
int main() {
${lines.join('\n')}
  return 0;
}
`
}

function jsDriver(rule, game) {
  const lit = (type, text) => {
    if (type === 'bool') return text
    if (type in INTS) return INTS[type][0] === 64 ? `${text}n` : text
    const v = realValue(text)
    return Number.isNaN(v) ? 'NaN' : Object.is(v, -0) ? '-0' : v === Infinity ? 'Infinity' : v === -Infinity ? '-Infinity' : `${v}`
  }
  const calls = rule.cases.map((c) => {
    const f = rule.fns[c.fn]
    return `show(${JSON.stringify(f.result)}, G[${JSON.stringify(`${rule.name}$${c.fn}`)}](${c.inputs.map((x, i) => lit(f.params[i], x)).join(', ')}))`
  })
  return `import * as G from ${JSON.stringify(pathToFileURL(game).href)}
const cell = new DataView(new ArrayBuffer(8))
function show(type, v) {
  if (type === 'bool') return console.log(v ? '1' : '0')
  if (typeof v === 'bigint') return console.log(String(v))
  if (type === 'f32' || type === 'f64' || type === 'num') {
    if (v !== v) return console.log('nan')
    if (type === 'f32') { cell.setFloat32(0, v); return console.log(cell.getUint32(0).toString(16).padStart(8, '0')) }
    cell.setFloat64(0, v)
    return console.log(cell.getBigUint64(0).toString(16).padStart(16, '0'))
  }
  // An integer has one spelling: -0 here is a bug even when it prints as 0.
  if (Object.is(v, -0)) return console.log('-0')
  console.log(String(v))
}
${calls.join('\n')}
`
}

// --- Each backend gives one line per case, in order. ---

async function cpp(rule, dir) {
  await sh(bin, ['build', '--target', 'cpp', join(here, `${rule.name}.mol`), '-o', dir, '--partial', '--keep-all'])
  writeFileSync(join(dir, 'drive.cpp'), cppDriver(rule))
  await sh('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-fsanitize=undefined', '-fno-sanitize-recover=undefined', `-I${dir}`, join(dir, 'drive.cpp'), '-o', join(dir, 'drive')])
  return (await sh(join(dir, 'drive'), { maxBuffer: 1 << 26 })).stdout.trim().split('\n')
}

async function wasm(rule, dir) {
  await sh(bin, ['build', '--target', 'cpp', join(here, `${rule.name}.mol`), '-o', dir, '--partial', '--keep-all'])
  writeFileSync(join(dir, 'drive.cpp'), cppDriver(rule))
  await sh('emcc', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', `-I${dir}`, join(dir, 'drive.cpp'), '-sENVIRONMENT=node', '-sSTACK_SIZE=16777216', '-o', join(dir, 'drive.cjs')])
  return (await sh('node', [join(dir, 'drive.cjs')], { maxBuffer: 1 << 26 })).stdout.trim().split('\n')
}

async function ts(rule, dir) {
  await sh(bin, ['build', '--target', 'browser', join(here, `${rule.name}.mol`), '-o', dir, '--partial', '--keep-all'])
  writeFileSync(join(dir, 'drive.mjs'), jsDriver(rule, join(dir, 'game.js')))
  return (await sh('node', [join(dir, 'drive.mjs')], { maxBuffer: 1 << 26 })).stdout.trim().split('\n')
}

// The fns, in a game with one row: arguments in fields, so no C compiler can work the answer out, and answers in fields.
function cutSource(rule, cases, moduleName) {
  const body = rule.source.replace(/^module .*$/m, '').replace(/^\/\/.*$/gm, '')
  const fields = []
  const lines = []
  const initial = (type, text) => (type === 'q8' ? `${Number(text) / 256}` : type === 'q4' ? `${Number(text) / 16}` : /^real in .* step 1\/(\d+)/.test(type) ? `${Number(text) / Number(/step 1\/(\d+)/.exec(type)[1])}` : text)
  cases.forEach((c, n) => {
    const f = rule.fns[c.fn]
    const names = c.inputs.map((x, i) => {
      fields.push(`var a${n}_${i}: ${f.written[i]} = ${initial(f.written[i], x)}`)
      return `a${n}_${i}`
    })
    fields.push(`var r${n}: ${f.writtenResult} = ${f.result === 'bool' ? 'false' : '0'}`)
    lines.push(`r${n} = ${c.fn}(${names.join(', ')})`)
  })
  // A rule of one copy is MOL0404, so a lone case gets a second line.
  if (lines.length === 1) {
    fields.push('var spin: bool = false')
    lines.push('spin = !spin')
  }
  const kind = (head, pad) => [`${pad}kind Row${head} {`, `${pad}  key id: u8`, `${pad}  tier core`, `${pad}  keep gbc 2`, `${pad}  keep n64 2`, ...fields.map((f) => `${pad}  ${f}`), `${pad}  rule step {`, ...lines.map((l) => `${pad}    ${l}`), `${pad}  }`, `${pad}}`].join('\n')
  const state = (head, pad) => `${pad}state run${head} {\n${pad}  on begin(b) {\n${pad}    spawn Row { id: 0 }\n${pad}  }\n${pad}}`
  const cuts = ['gbc', 'n64'].map((t) => `target ${t} {\n${kind(' whole', '  ')}\n${state(' whole', '  ')}\n}`).join('\n\n')
  return `module ${moduleName}\n\nuse stubs\n\nevent begin { seed: u32 }\n${body}\n${kind('', '')}\n\n${state('', '')}\n\n${cuts}\n`
}

// One checkpoint out of a save, by the cut's own table layout.
function fieldsOf(dir, sav) {
  const manifest = JSON.parse(readFileSync(join(dir, 'cut.json'), 'utf8'))
  const data = readFileSync(sav)
  if (data.toString('latin1', 0, 4) !== 'MOLT') throw new Error('the ROM never finished: no report in its save')
  let at = 32 + 4
  const out = {}
  for (const t of manifest.tables) {
    let count = 1
    if (!t.state) { count = data[at]; at += 1 }
    if (t.name === 'Row') {
      if (count !== 1) throw new Error(`Row has ${count} rows`)
      let f = at
      for (const c of t.columns) {
        const [width, signed] = INTS[c.type] ?? [8, false]
        out[c.name] = width === 32 ? (signed ? data.readInt32LE(f) : data.readUInt32LE(f)) : width === 16 ? (signed ? data.readInt16LE(f) : data.readUInt16LE(f)) : signed ? data.readInt8(f) : c.type === 'bool' ? (data[f] !== 0 ? 1 : 0) : data[f]
        f += c.size
      }
    }
    at += t.columns.reduce((a, c) => a + c.size, 0) * t.keep
  }
  return out
}

function thin(cases) {
  const byFn = new Map()
  for (const c of cases) byFn.set(c.fn, [...(byFn.get(c.fn) ?? []), c])
  const each = Math.max(2, Math.floor(romTotal / byFn.size))
  return [...byFn.values()].flatMap((list) => list.filter((_, i) => list.length <= each || Math.floor(i * each / list.length) !== Math.floor((i - 1) * each / list.length)))
}

async function cutChunks(rule, dir, target, size, each, cut = 'gbc') {
  const reach = target === 'host' ? rule.cases.filter(rule.reaches) : thin(rule.cases.filter(rule.reaches))
  const answers = new Map()
  for (let start = 0, part = 0; start < reach.length; start += size, part += 1) {
    const cases = reach.slice(start, start + size)
    const name = `${rule.name}_${part}`
    const folder = join(dir, name)
    mkdirSync(folder, { recursive: true })
    const entry = join(folder, 'probe.mol')
    writeFileSync(entry, cutSource(rule, cases, name))
    writeFileSync(join(folder, 'stubs.mol'), 'module stubs\n\nstub const input.pad: u8\n')
    const replay = join(folder, 'probe.replay.json')
    writeFileSync(replay, JSON.stringify({ schema: 'molten-replay@1', entry: 'probe.mol', target: cut, seed: 7, frames: cut === 'n64' ? 64 : 8, inputs: [] }))
    const got = await each(entry, replay, folder)
    cases.forEach((c, n) => answers.set(c, String(got[`r${n}`])))
  }
  return answers
}

async function hostCut(rule, dir) {
  return cutChunks(rule, dir, 'host', 300, async (entry, replay, folder) => {
    const out = join(folder, 'out')
    await sh(bin, ['build', '--target', 'gbc', entry, '-o', out, '--replay', replay, '--c-only', '--json'], { maxBuffer: 1 << 26 }).catch((e) => { throw new Error((e.stdout || e.message).slice(0, 600)) })
    for (const f of ['rt.h', 'main.c']) writeFileSync(join(out, f), readFileSync(join(here, '../gbc_host', f)))
    // The host stands in for rt.c, so what the machines run has to be what's tested here.
    const shipped = readFileSync(join(out, 'rt.c'), 'utf8')
    const copy = readFileSync(join(here, '../gbc_host/rt.h'), 'utf8')
    for (const fn of ['rt_wrap', 'rt_wrap32']) {
      const body = (text) => text.match(new RegExp(`${fn}\\(int\\d+_t a, int\\d+_t n\\) \\{[^]*?\\n\\}`))?.[0]
      if (body(shipped) !== body(copy)) throw new Error(`gbc_host/rt.h has another ${fn} than the runtime`)
    }
    await sh('clang', ['-std=c11', '-w', '-fpack-struct=1', 'main.c', '-o', 'run'], { cwd: out })
    await sh(join(out, 'run'), [join(out, 'host.sav')])
    return fieldsOf(out, join(out, 'host.sav'))
  })
}

async function romCut(rule, dir, target) {
  return cutChunks(rule, dir, target, romCases, async (entry, replay, folder) => {
    const out = join(folder, 'out')
    const built = JSON.parse((await sh(bin, ['build', '--target', target, entry, '-o', join(out, 'full'), '--replay', replay, '--json'], { maxBuffer: 1 << 26 }).catch((e) => { throw new Error((e.stdout || e.message).slice(0, 900)) })).stdout)
    const row = JSON.parse(execFileSync(bin, ['targets', '--json'], { encoding: 'utf8' })).targets.find((t) => t.id === target)
    await sh('sh', [join(compiler, 'testers', row.tester, 'play.sh'), built.rom, out, 'full', early3d(target) ? '64' : '8'], { maxBuffer: 1 << 26 })
    return fieldsOf(join(out, 'full'), join(out, 'full.sav'))
  }, early3d(target) ? 'n64' : 'gbc')
}

// --- The run. ---

let failed = 0
let held = 0
const note = (what) => { failed += 1; console.log(`FAIL  ${what}`) }

function hold(rule, backend, cases, got) {
  for (let i = 0; i < cases.length; i += 1) {
    const c = cases[i]
    const f = rule.fns[c.fn]
    const want = spelled(f.result, c.want)
    if (got[i] !== want) note(`${rule.name} on ${backend}: line ${c.line}, ${c.fn}(${c.inputs.join(', ')}) gave ${got[i]}, wanted ${want}`)
    else held += 1
  }
}

async function runRule(name) {
  const rule = readRule(name)
  for (const backend of on) {
    const dir = join(scratch, name, backend)
    mkdirSync(dir, { recursive: true })
    try {
      if (backend === 'cpp') hold(rule, backend, rule.cases, await cpp(rule, dir))
      else if (backend === 'wasm') hold(rule, backend, rule.cases, await wasm(rule, dir))
      else if (backend === 'ts') hold(rule, backend, rule.cases, await ts(rule, dir))
      else if (backend === 'cut' || roms.includes(backend)) {
        const answers = await (backend === 'cut' ? hostCut(rule, dir) : romCut(rule, dir, backend))
        const cases = [...answers.keys()]
        hold(rule, backend, cases, cases.map((c) => answers.get(c)))
      } else note(`no backend ${backend}`)
    } catch (e) {
      note(`${name} on ${backend}: ${String(e.stderr || e.message).slice(0, 700)}`)
    }
  }
}

const names = readdirSync(here).filter((f) => f.endsWith('.vec')).map((f) => f.slice(0, -4)).filter((n) => !only || only.includes(n))
const proof = !only || only.includes('ranges')
if (names.length === 0 && !proof) note('no rules')
rmSync(scratch, { recursive: true, force: true })
const wide = on.some((b) => roms.includes(b)) ? 1 : 4
for (let i = 0; i < names.length; i += wide) await Promise.all(names.slice(i, i + wide).map(runRule))
if (proof) {
  const ranges = spawnSync('node', [join(here, 'ranges.mjs'), '--bin', bin, '--out', join(scratch, 'ranges')], { encoding: 'utf8' })
  console.log(ranges.stdout.trim())
  if (ranges.status !== 0) note('the range proof failed')
}
if (!args.includes('--keep')) rmSync(scratch, { recursive: true, force: true })
console.log(`${held} vectors held on ${on.join(', ')}, ${names.length} rules, ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
