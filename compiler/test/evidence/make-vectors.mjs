// Writes the golden vectors that terrain.mol's `vector` lines name, from the real height.ts.
// Usage: node --experimental-strip-types compiler/test/evidence/make-vectors.mjs [path to height.ts]
// A real number is stored as its 64 bits, so a vector can't round.
import { mkdirSync, writeFileSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const source = resolve(process.argv[2] ?? join(here, 'height.ts'))
const { heightAt, displayHeights } = await import(pathToFileURL(source).href)
const out = join(here, '../../examples/vectors')
mkdirSync(out, { recursive: true })

const view = new DataView(new ArrayBuffer(8))
const bits = (x) => { view.setFloat64(0, x); return `0x${view.getBigUint64(0).toString(16).padStart(16, '0')}` }
let r = 2024
const next = () => { r = (Math.imul(r, 1664525) + 1013904223) >>> 0; return r }
const unit = () => { const x = next() / 2 ** 31 - 1, y = next() / 2 ** 31 - 1, z = next() / 2 ** 31 - 1, l = Math.sqrt(x * x + y * y + z * z); return [x / l, y / l, z / l] }
const radii = [6371000, 3389500, 1737400, 12000000]

function write(name, fn, count, value) {
  const cases = []
  for (let i = 0; i < count; i += 1) {
    const at = unit(), radius = radii[i % radii.length], seed = next()
    cases.push(`{"in":[[${at.map((v) => `"${bits(v)}"`).join(',')}],"${bits(radius)}",${seed}],"out":"${bits(value(at, radius, seed))}"}`)
  }
  writeFileSync(join(out, name), `{"fn":"${fn}","from":"packages/planet/src/height.ts","cases":[\n${cases.join(',\n')}\n]}\n`)
}

write('height.json', 'heightAt', 256, (a, radius, seed) => heightAt(a[0], a[1], a[2], radius, seed))
const shown = (octaves) => (a, radius, seed) => {
  const o = new Float64Array(1)
  displayHeights(Float64Array.from(a), o, 1, radius, seed, octaves)
  return o[0]
}
write('height_near.json', 'displayHeights, 14 octaves', 64, shown(14))
write('height_far.json', 'displayHeights, 6 octaves', 64, shown(6))
