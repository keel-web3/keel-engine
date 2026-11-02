// N4's gate. Builds the compiler once for each number rule with that rule off, then melts test/melt/numbers.cpp and numbers.ts.
// melt's own check must wrap something and name the input, and nothing else here looks at the answers.
// Usage: node test/melt/self.mjs [--bin PATH] [--repeat]
import { execFileSync, spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import plants from './plants.mjs'

const here = dirname(fileURLToPath(import.meta.url))
const compiler = resolve(here, '../..')
const dir = join(compiler, 'build/melt-self')
const flags = ['-std=c++20', '-O0']
const sources = [join(here, 'numbers.cpp'), join(here, 'numbers.ts')]
rmSync(dir, { recursive: true, force: true })
mkdirSync(join(dir, 'obj'), { recursive: true })

const melt = (bin, out) => sources.map((source, k) => {
  const name = `n${k}`
  const run = spawnSync(bin, ['melt', source, '--module', `melted.${name}`, '-o', join(out, name)], { encoding: 'utf8' })
  if (run.status !== 0) throw new Error(run.stdout + run.stderr)
  return JSON.parse(readFileSync(join(out, name, `${name}.melt.json`), 'utf8'))
})
const caught = (reports) => reports.flatMap((r) => r.functions).filter((f) => /differs from its source|stops early/.test(f.reason ?? ''))

const real = join(compiler, 'build/molten')
const clean = melt(real, join(dir, 'clean'))
let fails = 0
if (caught(clean).length > 0) {
  fails += 1
  console.log(`FAIL  the clean compiler wraps by difference: ${caught(clean).map((f) => f.reason).join('; ')}`)
}
const inputs = clean.flatMap((r) => r.functions).reduce((n, f) => n + (f.checked ?? 0), 0)
console.log(`clean: ${clean.flatMap((r) => r.functions).filter((f) => f.checked).length} functions checked on ${inputs} edge inputs, none differ`)

const others = readdirSync(join(compiler, 'src')).filter((f) => f.endsWith('.cpp') && f !== 'melt.cpp')
for (const file of others) execFileSync('clang++', [...flags, '-c', join(compiler, 'src', file), '-o', join(dir, 'obj', `${file}.o`)])
const objects = others.map((f) => join(dir, 'obj', `${f}.o`))
const text = readFileSync(join(compiler, 'src/melt.cpp'), 'utf8')
mkdirSync(join(dir, 'src'))
for (const f of readdirSync(join(compiler, 'src'))) if (f.endsWith('.hpp') || f.endsWith('.def')) writeFileSync(join(dir, 'src', f), readFileSync(join(compiler, 'src', f)))
execFileSync('sh', ['-c', `cp -R ${JSON.stringify(join(compiler, 'recipes'))} ${JSON.stringify(dir)}/recipes 2>/dev/null || true`])
for (const [rule, find, replace] of plants) {
  if (!text.includes(find)) {
    fails += 1
    console.log(`FAIL  ${rule}: the plant no longer finds its line`)
    continue
  }
  const planted = join(dir, 'src/melt.cpp')
  writeFileSync(planted, text.replace(find, replace))
  const exe = join(dir, 'molten')
  execFileSync('clang++', [...flags, planted, ...objects, '-o', exe])
  const found = caught(melt(exe, join(dir, 'planted')))
  if (found.length === 0) {
    fails += 1
    console.log(`SURVIVED  ${rule}`)
  } else {
    console.log(`caught  ${rule}: ${found.length} wrapped, first ${found[0].name}: ${found[0].reason.slice(0, 110)}`)
  }
}
rmSync(dir, { recursive: true, force: true })
console.log(fails === 0 ? 'every rule off is caught' : `${fails} failed`)
process.exit(fails === 0 ? 0 : 1)
