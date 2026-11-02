// The range proof. A table of expressions with their ranges worked by hand, then random expressions: the range the
// compiler gives has to hold the value worked out in exact BigInt, for every input tried.
// Usage: node ranges.mjs --bin molten [--out folder] [--sweep n] [--inputs n]
import { execFileSync, spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const opt = (name, fallback) => {
  const i = process.argv.indexOf(`--${name}`)
  return i < 0 ? fallback : process.argv[i + 1]
}
const bin = opt('bin', join(here, '../../build/molten'))
const out = opt('out', join(here, '../../build/numbers-ranges'))
const sweep = Number(opt('sweep', 2000))
const inputs = Number(opt('inputs', 520))
mkdirSync(out, { recursive: true })
let failed = 0
const fail = (text) => {
  failed += 1
  if (failed < 20) console.log(`FAIL  ${text}`)
}

const params = 'a: int in -3..7, b: int in 2..5, c: int in 0..255, d: int in -100..-1'

function ranges(name, exprs) {
  const body = exprs.map((x, i) => `fn p${i}(${params}) -> i64 {\n  return ${x}\n}\n`).join('\n')
  const file = join(out, `${name}.mol`)
  writeFileSync(file, `module ${name}\n\n${body}`)
  const run = spawnSync(bin, ['numbers', file, '--json'], { encoding: 'utf8', maxBuffer: 1 << 28 })
  if (run.status !== 0) return { error: run.stdout + run.stderr }
  const found = new Map()
  for (const f of JSON.parse(run.stdout).fns) found.set(f.fn.replace(/^.*\./, ''), [BigInt(f.low), BigInt(f.high)])
  return { found }
}

// The table: `expression | low | high`.
const rows = readFileSync(join(here, 'ranges.txt'), 'utf8').trim().split('\n').map((line) => {
  const parts = line.split(' | ')
  const high = parts.pop()
  const low = parts.pop()
  return { x: parts.join(' | '), low: BigInt(low), high: BigInt(high) }
})
const table = ranges('table', rows.map((r) => r.x))
if (table.error) fail(`table: ${table.error.slice(0, 600)}`)
else {
  rows.forEach((r, i) => {
    const got = table.found.get(`p${i}`)
    if (got === undefined || got[0] !== r.low || got[1] !== r.high) fail(`${r.x}: worked ${r.low}..${r.high}, compiler ${got?.join('..')}`)
  })
}

// A small repeatable random source.
let seed = 0x2545f491
const rand = (n) => {
  seed ^= seed << 13
  seed ^= seed >>> 17
  seed ^= seed << 5
  seed >>>= 0
  return seed % n
}
const pick = (list) => list[rand(list.length)]
const asr = (x, n) => x >> n
const leaves = [
  ['a', (v) => v.a], ['b', (v) => v.b], ['c', (v) => v.c], ['d', (v) => v.d],
]
function literal() {
  const n = BigInt(rand(40)) - 20n
  return [n < 0n ? `(${n})` : `${n}`, () => n]
}
function build(depth) {
  if (depth === 0 || rand(5) === 0) return rand(3) === 0 ? literal() : pick(leaves)
  const x = build(depth - 1)
  const y = build(depth - 1)
  const k = rand(13)
  const pair = (op, f) => [`(${x[0]} ${op} ${y[0]})`, (v) => f(x[1](v), y[1](v))]
  if (k === 0) return pair('+', (p, q) => p + q)
  if (k === 1) return pair('-', (p, q) => p - q)
  if (k === 2) return pair('*', (p, q) => p * q)
  if (k === 3) return [`(-${x[0]})`, (v) => -x[1](v)]
  if (k === 4) return [`min(${x[0]}, ${y[0]})`, (v) => { const p = x[1](v), q = y[1](v); return p < q ? p : q }]
  if (k === 5) return [`max(${x[0]}, ${y[0]})`, (v) => { const p = x[1](v), q = y[1](v); return p > q ? p : q }]
  if (k === 6) return [`abs(${x[0]})`, (v) => { const p = x[1](v); return p < 0n ? -p : p }]
  if (k === 7) {
    const low = literal(), high = literal()
    return [`clamp(${x[0]}, ${low[0]}, ${high[0]})`, (v) => { const p = x[1](v); const l = low[1](v), h = high[1](v); const r = p > l ? p : l; return r < h ? r : h }]
  }
  if (k === 8) {
    const n = BigInt(1 + rand(50))
    return [`wrap(${x[0]}, ${n})`, (v) => ((x[1](v) % n) + n) % n]
  }
  if (k === 9) return pair('&', (p, q) => p & q)
  if (k === 10) return pair('|', (p, q) => p | q)
  if (k === 11) return pair('xor', (p, q) => p ^ q)
  const s = BigInt(rand(6))
  if (rand(2) === 0) return [`(${x[0]} >> ${s})`, (v) => asr(x[1](v), s)]
  return [`(${x[0]} << ${s})`, (v) => x[1](v) << s]
}

let held = 0, refused = 0
const tries = []
while (tries.length < sweep) tries.push(build(1 + rand(4)))
// What's past 64 bits is refused, one expression at a time, so a batch goes in and those come out.
let live = tries
for (let round = 0; round < 8; round += 1) {
  const result = ranges('sweep', live.map((t) => t[0]))
  if (!result.error) {
    refused = tries.length - live.length
    live.forEach((t, i) => {
      const [low, high] = result.found.get(`p${i}`) ?? [0n, -1n]
      if (low > high) fail(`${t[0]}: no range`)
      for (let n = 0; n < inputs; n += 1) {
        const v = { a: BigInt(rand(11)) - 3n, b: BigInt(2 + rand(4)), c: BigInt(rand(256)), d: BigInt(-1 - rand(100)) }
        // The ends of each input are where a range is wrong, so a fifth of the tries sit there.
        if (rand(5) === 0) Object.assign(v, { a: pick([-3n, 7n]), b: pick([2n, 5n]), c: pick([0n, 255n]), d: pick([-100n, -1n]) })
        const value = t[1](v)
        if (value < low || value > high) fail(`${t[0]} at ${JSON.stringify(Object.fromEntries(Object.entries(v).map(([k, x]) => [k, String(x)])))} is ${value}, outside ${low}..${high}`)
        held += 1
      }
    })
    break
  }
  const bad = new Set([...result.error.matchAll(/"span":{"line":(\d+)/g)].map((m) => Number(m[1])))
  if (bad.size === 0) {
    fail(`sweep: ${result.error.slice(0, 400)}`)
    break
  }
  const lines = readFileSync(join(out, 'sweep.mol'), 'utf8').split('\n')
  const owner = (line) => {
    for (let i = line - 1; i >= 0; i -= 1) {
      const m = /^fn p(\d+)\(/.exec(lines[i])
      if (m) return Number(m[1])
    }
    return -1
  }
  const drop = new Set([...bad].map(owner))
  live = live.filter((_, i) => !drop.has(i))
}

console.log(`${rows.length} worked ranges, ${held} sweep values held in ${tries.length - refused} expressions (${refused} past 64 bits and refused), ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
