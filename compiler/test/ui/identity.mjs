// The UI layer's promise to every game that doesn't use it: the compiler writes exactly the bytes it did. Builds each .mol
// under examples/ and test/ with two compilers, as cpp, ts and browser, and each again with --play, and compares every file written
// (and the tools' own answer, when a build refuses). A game on the layer is listed apart: its bytes are meant to change.
//
//   node compiler/test/ui/identity.mjs OLD_MOLTEN NEW_MOLTEN [--jobs N]
import { execFileSync, spawn } from 'node:child_process'
import { mkdtempSync, readdirSync, readFileSync, rmSync, statSync } from 'node:fs'
import { tmpdir, cpus } from 'node:os'
import { dirname, join, relative } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const root = join(here, '../..')
const [oldMolten, newMolten] = process.argv.slice(2)
if (!oldMolten || !newMolten) {
  console.error('usage: node compiler/test/ui/identity.mjs OLD_MOLTEN NEW_MOLTEN [--jobs N]')
  process.exit(2)
}
const jobsAt = process.argv.indexOf('--jobs')
const jobs = jobsAt > 0 ? Number(process.argv[jobsAt + 1]) : Math.max(1, Math.min(6, cpus().length - 2))

const files = []
const walk = (dir) => {
  for (const name of readdirSync(dir)) {
    const path = join(dir, name)
    if (statSync(path).isDirectory()) walk(path)
    else if (name.endsWith('.mol')) files.push(path)
  }
}
walk(join(root, 'examples'))
walk(join(root, 'test'))
files.sort()

const forms = [['cpp'], ['ts'], ['browser'], ['cpp', '--play'], ['ts', '--play'], ['browser', '--play']]
const scratch = mkdtempSync(join(tmpdir(), 'molten-identity-'))

function run(molten, file, form, out) {
  return new Promise((resolve) => {
    const child = spawn(molten, ['build', '--target', form[0], ...form.slice(1), file, '-o', out, '--json'], { cwd: dirname(file) })
    let text = ''
    child.stdout.on('data', (d) => (text += d))
    child.stderr.on('data', (d) => (text += d))
    child.on('close', (code) => resolve({ code, text }))
  })
}

function tree(dir) {
  const out = new Map()
  const go = (d) => {
    let names = []
    try { names = readdirSync(d) } catch { return }
    for (const name of names) {
      const path = join(d, name)
      if (statSync(path).isDirectory()) go(path)
      else out.set(relative(dir, path), readFileSync(path))
    }
  }
  go(dir)
  return out
}

const onLayer = (file) => /^\s*theme\s*\{|^\s*screen\s+\w+[^{\n]*\bon\s+(screen|world|panel)\b/m.test(readFileSync(file, 'utf8'))
let same = 0
let wrote = 0
const changed = []
const layer = []
let n = 0
async function one(file, k) {
  if (onLayer(file)) {
    layer.push(relative(root, file))
    return
  }
  for (const [f, form] of forms.entries()) {
    // One folder for both, so a path either prints is the same.
    const out = join(scratch, `${k}-${f}`)
    const ra = await run(oldMolten, file, form, out)
    const ta = tree(out)
    rmSync(out, { recursive: true, force: true })
    const rb = await run(newMolten, file, form, out)
    const tb = tree(out)
    rmSync(out, { recursive: true, force: true })
    let diff = ra.code !== rb.code || ra.text !== rb.text ? 'the tools answered differently' : ''
    for (const [name, bytes] of ta) {
      if (diff) break
      if (!tb.has(name)) diff = `${name} is gone`
      else if (!bytes.equals(tb.get(name))) diff = `${name} changed`
    }
    for (const name of tb.keys()) if (!diff && !ta.has(name)) diff = `${name} is new`
    if (diff) changed.push(`${relative(root, file)} (${form.join(' ')}): ${diff}`)
    else same += 1
    if (ta.size > 0) wrote += 1
  }
}
const queue = files.map((f, k) => [f, k])
await Promise.all(Array.from({ length: jobs }, async () => {
  while (queue.length) {
    const [f, k] = queue.shift()
    await one(f, k)
    n += 1
  }
}))
rmSync(scratch, { recursive: true, force: true })
console.log(`identity: ${files.length} files, ${same} builds byte-identical (${wrote} of them wrote files), ${changed.length} changed, ${layer.length} on the UI layer (meant to change)`)
for (const c of changed) console.log(`  changed: ${c}`)
for (const l of layer) console.log(`  on the layer: ${l}`)
process.exit(changed.length ? 1 : 0)
