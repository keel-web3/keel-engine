// The M3 gate. Melts Sprint 2's C++ and TS at one pinned commit, links what converted in place of the original functions, and
// runs Sprint 2's own vector runner over its own suites, unedited. A function is matched only if the suites pass with it in
// place, and fail when it's planted wrong: a function no vector can see stays wrapped, however plain it looks.
// Usage: node test/melt/prove.mjs [--write]   --write updates test/melt/proved from what this run found.
import { execFileSync, spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { cpus } from 'node:os'
import { basename, dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const PIN = '47dda81'  // sprint/engine-generative.
const here = dirname(fileURLToPath(import.meta.url))
const compiler = resolve(here, '../..')
const molten = process.env.MOLTEN_BIN ? resolve(process.env.MOLTEN_BIN) : join(compiler, 'build/molten')
const write = process.argv.includes('--write')
const cache = join(compiler, 'build/melt-cache')  // Sprint 2's objects. Survives between runs: nothing here changes them.
const out = join(compiler, 'build/melt')
const flags = ['-std=c++20', '-O1', '-ffp-contract=off', '-fno-fast-math']
const tree = join(cache, 'tree')
let fails = 0
const pass = (m) => console.log(`pass  ${m}`)
const fail = (m) => { console.log(`FAIL  ${m}`); fails += 1 }
const same = (m, a, b) => (a === b ? pass(`${m} (${a})`) : fail(`${m}: ${a} vs ${b}`))
const sha = (path) => createHash('sha256').update(readFileSync(path)).digest('hex')

if (!existsSync(join(tree, 'native/keel/src/core'))) {
  mkdirSync(tree, { recursive: true })
  execFileSync('sh', ['-c', `git archive ${PIN} native/keel vectors/manifest.json vectors/suites/maths.vec vectors/suites/elevation.vec vectors/suites/dmath-built.vec vectors/suites/dmath-table.vec packages/core/src packages/elevation/src packages/bake/src | tar -x -C '${tree}'`], { cwd: resolve(compiler, '..') })
}
rmSync(out, { recursive: true, force: true })
mkdirSync(join(out, 'obj'), { recursive: true })

const K = join(tree, 'native/keel')
const inc = (f) => join(K, 'include/keel', f)
const groups = {
  cpp: {
    core: [inc('sdf.hpp'), inc('noise.hpp'), inc('hash.hpp'), inc('dmath.hpp'), ...['sdf', 'noise', 'hash', 'dmath'].map((f) => join(K, `src/core/${f}.cpp`))],
    elevation: [inc('noise.hpp'), inc('elevation.hpp'), ...['grid', 'raycast', 'shape'].map((f) => join(K, `src/elevation/${f}.cpp`))],
    specimen: [inc('program.hpp'), inc('specimen.hpp'), inc('parts.hpp'), ...['specimen', 'specimen_read', 'parts'].map((f) => join(K, `src/bake/${f}.cpp`))],
  },
  ts: {
    core: ['sdf', 'math', 'hash', 'dmath'].map((f) => join(tree, `packages/core/src/${f}.ts`)),
    elevation: ['grid', 'raycast', 'shape'].map((f) => join(tree, `packages/elevation/src/${f}.ts`)),
    specimen: ['specimen', 'specimen-detail', 'specimen-matter', 'specimen-read', 'specimen-sprite', 'specimen-types', 'specimen-volumes'].map((f) => join(tree, `packages/bake/src/${f}.ts`)),
  },
}

function meltAll(folder, proved) {
  for (const lang of ['cpp', 'ts']) {
    for (const [group, files] of Object.entries(groups[lang])) {
      const args = ['melt', ...files, '--module', `melted.${group}`, '-o', join(folder, lang, group)]
      if (lang === 'cpp') args.push('--include', join(K, 'include'), '--include', join(K, 'include/keel'))
      if (proved) args.push('--proved', proved(lang, group))
      execFileSync(molten, args, { encoding: 'utf8' })
    }
  }
}
const report = (folder, lang, group) => JSON.parse(readFileSync(join(folder, lang, group, `${group}.melt.json`), 'utf8'))
const snake = (name) => name.replace(/([a-z0-9])([A-Z])/g, '$1_$2').replace(/([A-Za-z])([0-9])/g, '$1$2').toLowerCase()

const cppType = (t, ns) => {
  const plain = { f64: 'double', f32: 'float', i32: 'int32_t', u32: 'uint32_t', u64: 'uint64_t', i64: 'int64_t', u8: 'uint8_t', bool: 'bool', text: 'std::string' }
  if (plain[t]) return plain[t]
  if (t.startsWith('[') && !t.includes(';')) return `std::vector<${cppType(t.slice(1, -1), ns)}>`
  if (t.startsWith('[')) { const [e, n] = t.slice(1, -1).split('; '); return `std::array<${cppType(e, ns)}, ${n}>` }
  return `${ns}::${t}`
}
const byRef = (t) => t === 'text' || t.startsWith('[') && !t.includes(';') || /^[A-Z]/.test(t)

// What in this report can stand in for a linkable C++ function, and what the C++ originals are.
function plan(folder, lang, group) {
  const mine = report(folder, lang, group)
  const original = report(folder, 'cpp', group)
  const ns = `melted::${group}`
  const name = (f) => (lang === 'cpp' ? f.name : snake(f.name))
  const linkable = new Map()
  for (const f of original.functions) {
    if (!f.local && !f.name.includes('.') && !f.file.endsWith('.hpp') && f.status !== 'refused' && f.status !== 'outside') linkable.set(f.name, f)
    if (f.status === 'outside') linkable.set(f.name, f)
  }
  const fns = new Map(mine.functions.map((f) => [f.name, f]))
  const compatible = (f, o) => {
    if (f.params.length !== o.params.length) return false
    return f.params.every((p, k) => {
      const c = o.params[k]
      if (p.type === c.type) return !/^[A-Z]/.test(p.type) || lang === 'cpp' || sameFields(mine, original, p.type)
      return p.type === 'f64' && /^[iu]/.test(c.type)
    })
  }
  const reach = new Map()
  const stands = (f) => {  // A converted function can run only if everything it calls can.
    if (reach.has(f.name)) return reach.get(f.name)
    reach.set(f.name, true)
    let ok = true
    for (const c of f.calls) {
      const g = fns.get(c)
      if (g.status === 'converted' || g.status === 'matched') ok = ok && stands(g)
      else ok = ok && linkable.has(name(g)) && compatible(g, linkable.get(name(g))) && !swapName(g)
    }
    reach.set(f.name, ok)
    return ok
  }
  const swapName = (f) => (f.status === 'converted' || f.status === 'matched') && linkable.has(name(f))
  const swaps = [], stubs = new Map()
  for (const f of mine.functions) {
    if (f.status !== 'converted' && f.status !== 'matched') continue
    const o = linkable.get(name(f))
    if (o && o.status !== 'outside' && compatible(f, o) && stands(f)) swaps.push({ f, o })
  }
  const walk = (f, seen) => {
    if (seen.has(f.name)) return
    seen.add(f.name)
    for (const c of f.calls) {
      const g = fns.get(c)
      if (g.status === 'converted' || g.status === 'matched') walk(g, seen)
      else stubs.set(g.name, g)
    }
  }
  const seen = new Set()
  for (const { f } of swaps) walk(f, seen)
  const arg = (p, c, text, toKeel) => {
    if (/^[A-Z]/.test(p.type)) return toKeel ? `reinterpret_cast<const keel::${p.type}&>(${text})` : `reinterpret_cast<const ${ns}::${p.type}&>(${text})`
    if (p.type === 'text') return `std::string(${text})`
    if (p.type.startsWith('[') && !p.type.includes(';') && !toKeel) return `${cppType(p.type, ns)}(${text}.begin(), ${text}.end())`
    return p.type === c.type ? text : `static_cast<${cppType(toKeel ? c.type : p.type, ns)}>(${text})`
  }
  // dmath.cpp's other dhypot goes on being the original, since the name is renamed for the whole file.
  const hypot = swaps.find(({ o }) => o.name === 'dhypot')
  let shim = !hypot ? '' : hypot.o.params.length === 2
    ? 'namespace keel {\ndouble orig_dhypot(double, double, double);\ndouble dhypot(double a, double b, double c) { return orig_dhypot(a, b, c); }\n}\n'
    : 'namespace keel {\ndouble orig_dhypot(double, double);\ndouble dhypot(double a, double b) { return orig_dhypot(a, b); }\n}\n'
  for (const { f, o } of swaps) {
    const params = o.params.map((c) => `${c.source} ${c.name}`).join(', ')
    const args = f.params.map((p, k) => arg(p, o.params[k], o.params[k].name, false)).join(', ')
    shim += `namespace keel {\n${o.returns_source} ${o.name}(${params}) { return ${ns}::${f.name}(${args}); }\n}\n`
  }
  for (const g of stubs.values()) {
    const o = linkable.get(name(g))
    const params = g.params.map((p) => `${byRef(p.type) ? 'const ' : ''}${cppType(p.type, ns)}${byRef(p.type) ? '&' : ''} ${p.name}`).join(', ')
    const args = g.params.map((p, k) => arg(p, o.params[k], p.name, true)).join(', ')
    shim += `__attribute__((weak)) ${cppType(g.returns, ns)} stubs::${g.name}(${params}) { return keel::${o.name}(${args}); }\n`
  }
  return { swaps, shim, renames: swaps.map(({ o }) => ({ file: o.file, name: o.name })), mine, seen }
}
function sameFields(a, b, type) {
  const f = (r) => JSON.stringify(r.types.find((t) => t.name === type)?.fields)
  return f(a) === f(b)
}

// One at a time would take as long as the machine has; this keeps to what's free.
async function pool(jobs, width) {
  let next = 0
  const results = new Array(jobs.length)
  await Promise.all(Array.from({ length: width }, async () => {
    while (next < jobs.length) {
      const k = next++
      results[k] = await jobs[k]()
    }
  }))
  return results
}
const run = (file, args, env) => new Promise((done) => {
  const p = spawn(file, args, { env: { ...process.env, ...env }, stdio: ['ignore', 'pipe', 'pipe'] })
  let text = ''
  p.stdout.on('data', (d) => { text += d })
  p.stderr.on('data', (d) => { text += d })
  p.on('close', (code) => done({ code, text }))
})
const compile = async (source, object, extra = []) => {
  const c = source.endsWith('.c')
  const r = await run(c ? 'clang' : 'clang++', [...(c ? ['-std=c99', '-O1', '-ffp-contract=off', '-fno-fast-math'] : flags), `-I${join(K, 'include')}`, `-I${join(K, 'test')}`, ...extra, '-c', source, '-o', object], {})
  if (r.code !== 0) throw new Error(`${source}\n${r.text.slice(0, 2000)}`)
}

// Sprint 2's runner and the sources this gate doesn't swap.
const width = Math.max(2, Math.min(8, cpus().length - 2))
const opsStub = join(cache, 'other_ops.cpp')
writeFileSync(opsStub, `// The ops of the suites this gate doesn't run.\n#include "vectors/vectors.hpp"\nnamespace keel::vectors {\n${['specimen', 'look', 'screen', 'retro', 'physics', 'tree', 'road'].map((n) => `void add_${n}_ops(Table&) {}`).join('\n')}\n}\n`)
const sources = [
  ...readdirSync(join(K, 'src/core')).filter((f) => /\.(cpp|c)$/.test(f)).map((f) => join(K, 'src/core', f)),
  ...readdirSync(join(K, 'src/elevation')).filter((f) => f.endsWith('.cpp')).map((f) => join(K, 'src/elevation', f)),
  ...readdirSync(join(K, 'src/codec')).filter((f) => f.endsWith('.cpp')).map((f) => join(K, 'src/codec', f)),
  ...['main', 'core_ops', 'maths_ops', 'elevation_ops'].map((f) => join(K, `test/vectors/${f}.cpp`)),
  opsStub,
]
const objectOf = (source, renames) => {
  const tag = createHash('sha256').update(renames.join(',') + sha(source)).digest('hex').slice(0, 8)
  return join(cache, 'obj', `${basename(source)}.${tag}.o`)
}
async function objects(rename) {
  mkdirSync(join(cache, 'obj'), { recursive: true })
  const list = []
  const jobs = []
  for (const source of sources) {
    const here = rename.filter((r) => r.file === basename(source)).map((r) => r.name).sort()
    const object = objectOf(source, here)
    list.push(object)
    if (!existsSync(object)) jobs.push(() => compile(source, object, here.map((n) => `-D${n}=orig_${n}`)))
  }
  await pool(jobs, width)
  return list
}

// The vectors: Sprint 2's files and their own sums, only fewer of them.
const vectors = join(out, 'vectors')
mkdirSync(join(vectors, 'suites'), { recursive: true })
const manifest = JSON.parse(readFileSync(join(tree, 'vectors/manifest.json'), 'utf8'))
const kept = manifest.suites.filter((s) => /^suites\/(maths|elevation|dmath-built|dmath-table)\.vec$/.test(s.file))
writeFileSync(join(vectors, 'manifest.json'), JSON.stringify({ ...manifest, suites: kept }))
for (const s of kept) writeFileSync(join(vectors, 'suites', basename(s.file)), readFileSync(join(tree, 'vectors/suites', basename(s.file))))
const cases = kept.reduce((n, s) => n + (s.cases ?? 0), 0)

async function link(folder, lang, phase, plant) {
  const dir = join(out, phase, lang)
  mkdirSync(dir, { recursive: true })
  const renames = [], extras = [], planted = []
  for (const group of ['core', 'elevation']) {
    const gen = join(dir, group)
    execFileSync(molten, ['build', '--target', 'cpp', join(folder, lang, group, `${group}.mol`), '-o', gen, '--partial'], { encoding: 'utf8', stdio: 'pipe' })
    const p = plan(folder, lang, group)
    renames.push(...p.renames)
    if (plant) {
      // Every melted function gets a line that returns a wrong value when the run asks for it.
      let text = readFileSync(join(gen, `${group}.hpp`), 'utf8')
      text = `extern int melt_plant;\n${text}`.replace(/^inline ([a-z0-9_]+) ([a-zA-Z0-9_]+)\((.*)\) \{$/gm, (line, type, name) => {
        planted.push({ group, name })
        // A loop's carried struct has no 7, so its wrong value is all zeros.
        const wrong = type.endsWith('_carried') ? `${type}{}` : `static_cast<${type}>(7)`
        return `${line}\n  if (melt_plant == ${planted.length}) return ${wrong};`
      })
      writeFileSync(join(gen, `${group}.hpp`), text)
    }
    const shim = join(gen, 'shim.cpp')
    writeFileSync(shim, `#include "keel/elevation.hpp"\n#include "keel/hash.hpp"\n#include "keel/dmath.hpp"\n#undef HUGE\n#include "keel/noise.hpp"\n#include "keel/sdf.hpp"\n#include "${group}.hpp"\n${p.shim}`)
    const object = join(gen, 'shim.o')
    await compile(shim, object, [`-I${gen}`])
    extras.push(object)
  }
  if (plant) {
    const file = join(dir, 'plant.cpp')
    writeFileSync(file, '#include <cstdlib>\nint melt_plant = std::getenv("MELT_PLANT") ? std::atoi(std::getenv("MELT_PLANT")) : 0;\n')
    await compile(file, `${file}.o`)
    extras.push(`${file}.o`)
  }
  const exe = join(dir, 'vectors')
  const r = await run('clang++', [...await objects(renames), ...extras, '-o', exe], {})
  if (r.code !== 0) throw new Error(r.text.slice(0, 3000))
  return { exe, planted, swapped: renames.length }
}

const suiteLines = (text) => text.split('\n').filter((l) => /maths|elevation|dmath/.test(l)).join(' | ')

// First pass: everything that converted, with a line to plant in each.
meltAll(join(out, 'first'))
const proved = { cpp: {}, ts: {} }
let swappedFirst = 0
for (const lang of ['cpp', 'ts']) {
  const first = join(out, 'first')
  const { exe, planted, swapped } = await link(first, lang, 'first', true)
  swappedFirst += swapped
  const base = await run(exe, ['--vectors', vectors], {})
  if (base.code === 0) pass(`${lang}: the suites pass with ${swapped} functions swapped for compiled Molten: ${suiteLines(base.text)}`)
  else fail(`${lang}: the suites fail with compiled Molten in place: ${base.text.slice(0, 600)}`)
  const seen = await pool(planted.map((p, k) => () => run(exe, ['--vectors', vectors], { MELT_PLANT: String(k + 1) })), width)
  for (const group of ['core', 'elevation', 'specimen']) proved[lang][group] = []
  planted.forEach((p, k) => { if (seen[k].code !== 0) proved[lang][p.group].push(p.name) })
}

// The list is checked in, so a function can't fall out of matched without someone seeing it.
const provedPath = (lang, group) => join(here, 'proved', `${lang}.${group}.txt`)
for (const lang of ['cpp', 'ts']) {
  for (const group of ['core', 'elevation', 'specimen']) {
    const text = `${proved[lang][group].sort().join('\n')}\n`
    if (write) writeFileSync(provedPath(lang, group), text)
    same(`proved list ${lang}.${group}, ${proved[lang][group].length} functions`, sha(provedPath(lang, group)).slice(0, 12), createHash('sha256').update(text).digest('hex').slice(0, 12))
  }
}

// The real output, with only what's proved in Molten, twice.
const finalA = join(out, 'final'), finalB = join(out, 'again')
meltAll(finalA, provedPath)
meltAll(finalB, provedPath)
const files = (d) => readdirSync(d, { recursive: true }).filter((f) => /\.(mol|json)$/.test(f)).sort()
same('every melted file, two runs', files(finalA).length, files(finalB).length)
let moved = 0
for (const f of files(finalA)) moved += sha(join(finalA, f)) === sha(join(finalB, f)) ? 0 : 1
same('files that differ between two runs', moved, 0)

const totals = {}
for (const lang of ['cpp', 'ts']) {
  const { exe, swapped } = await link(finalA, lang, 'final', false)
  const r = await run(exe, ['--vectors', vectors], {})
  if (r.code === 0) pass(`${lang}: the final output holds the suites, ${swapped} functions swapped`)
  else fail(`${lang}: the final output fails its suites: ${r.text.slice(0, 600)}`)
  for (const group of ['core', 'elevation', 'specimen']) {
    const c = report(finalA, lang, group).counts
    totals[`${lang}.${group}`] = c
    pass(`melt ${lang}.${group}: ${c.matched} matched, ${c.wrapped} wrapped, ${c.refused} refused`)
  }
}

// A name out is a name in.
let invented = 0
for (const lang of ['cpp', 'ts']) {
  for (const [group, sources] of Object.entries(groups[lang])) {
    const text = sources.map((f) => readFileSync(f, 'utf8')).join('\n')
    const r = report(finalA, lang, group)
    const names = new Set()
    for (const f of r.functions) { names.add(f.name.split('.').pop()); for (const p of f.params) names.add(p.name) }
    for (const t of r.types) { names.add(t.name); for (const n of [...t.names, ...t.fields]) names.add(n) }
    for (const n of names) if (!new RegExp(`\\b${n.replace('$', '\\$')}\\b`).test(text)) { invented += 1; console.log(`  invented: ${n}`) }
  }
}
same('names out that aren\'t in the source', invented, 0)

const sum = (k) => Object.values(totals).reduce((n, c) => n + (c[k] ?? 0), 0)
console.log(`melt total: ${sum('matched')} matched, ${sum('wrapped')} wrapped, ${sum('refused')} refused, over ${cases} vector cases`)
process.exit(fails === 0 ? 0 : 1)
