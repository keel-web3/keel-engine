#!/usr/bin/env node
// Makes the ref-1m fixture: a project directory with the tables editor-perf measures. [private]
//
//   node editor/perf/make-ref.mjs [--out DIR] [--scale 1] [--rebuild] [--no-hash]
//
// Output, all in <out>/.keel/local/tables/ in keel-table@1 layout (docs/editor/PROTOCOL.md, Fast data):
//   rows.table         1,000,000 rows: id tick x y value kind name       (the 1M-row table)
//   graph-nodes.table  5,000 nodes: id x y w h kind title;  graph-edges.table: a b
//   seeds.table        64 seeds: index seed name digest
//   logs.table         1,000,000 log lines: time level source msg
//   spans.table        100,000,000 timeline spans, packed 8 bytes each as two i32 columns:
//                      start (tick, nondecreasing) and lane_dur (lane in bits 16-21, duration in bits 0-15).
//                      A packed table, not an array of objects: 800 MB, read by positioned reads like the rest.
// Every row is a pure function of its number (ref-rows.mjs), so the same command gives the same bytes anywhere.
// <out>/.keel/local/ref-1m.json lists each file's size and sha-256 and the source hash printed at the end.
import crypto from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { writeTable } from './table-format.mjs'
import { edgesFrom, log, node, row, seed, span } from './ref-rows.mjs'

const here = path.dirname(fileURLToPath(import.meta.url))
const arg = (n, d) => { const i = process.argv.indexOf(`--${n}`); return i < 0 ? d : process.argv[i + 1] }
const flag = (n) => process.argv.includes(`--${n}`)

export const sizes = (scale) => ({
  rows: Math.max(1, Math.round(1e6 * scale)),
  nodes: Math.max(20, Math.round(5000 * scale)),
  seeds: scale >= 0.1 ? 64 : 8,
  logs: Math.max(1, Math.round(1e6 * scale)),
  spans: Math.max(1, Math.round(1e8 * scale)),
})

const sha = (file) => {
  const h = crypto.createHash('sha256')
  const fd = fs.openSync(file, 'r')
  const buf = Buffer.allocUnsafe(1 << 24)
  for (let n; (n = fs.readSync(fd, buf, 0, buf.length, null)) > 0;) h.update(buf.subarray(0, n))
  fs.closeSync(fd)
  return h.digest('hex')
}
const fileSha = (...names) => crypto.createHash('sha256').update(names.map((n) => fs.readFileSync(path.join(here, n))).reduce((a, b) => Buffer.concat([a, b]))).digest('hex')

/** The hash of what the generator is: its sources, so a changed rule is visible even before the data is rehashed. */
export const generatorHash = () => fileSha('ref-rows.mjs', 'table-format.mjs', 'make-ref.mjs')

export function makeRef({ out, scale = 1, rebuild = false, hash = true, say = console.log }) {
  const z = sizes(scale)
  const dir = path.join(out, '.keel', 'local', 'tables')
  const manifestFile = path.join(out, '.keel', 'local', 'ref-1m.json')
  fs.mkdirSync(dir, { recursive: true })
  const gen = generatorHash()
  if (!rebuild && fs.existsSync(manifestFile)) {
    const m = JSON.parse(fs.readFileSync(manifestFile, 'utf8'))
    const same = m.generatorHash === gen && m.scale === scale && Object.entries(m.files).every(([f, e]) => fs.existsSync(path.join(out, f)) && fs.statSync(path.join(out, f)).size === e.size)
    if (same) { say(`fixture is current: ${out}`); return m }
  }
  const t0 = Date.now()
  const step = (name, f) => { const t = Date.now(); const r = f(); say(`  ${name} ${((Date.now() - t) / 1000).toFixed(1)} s`); return r }
  const fixed = (type, n, fn) => (from, count) => {
    const a = new ({ i32: Int32Array, i64: BigInt64Array, f32: Float32Array, f64: Float64Array })[type](count)
    for (let i = 0; i < count; i++) a[i] = fn(from + i)
    return a
  }
  step('rows.table', () => writeTable(path.join(dir, 'rows.table'), z.rows, [
    { name: 'id', type: 'i32', fill: fixed('i32', z.rows, (i) => row(i).id) },
    { name: 'tick', type: 'i32', fill: fixed('i32', z.rows, (i) => row(i).tick) },
    { name: 'x', type: 'f32', fill: fixed('f32', z.rows, (i) => row(i).x) },
    { name: 'y', type: 'f32', fill: fixed('f32', z.rows, (i) => row(i).y) },
    { name: 'value', type: 'f64', fill: fixed('f64', z.rows, (i) => row(i).value) },
    { name: 'kind', type: 'utf8', str: (i) => row(i).kind },
    { name: 'name', type: 'utf8', str: (i) => row(i).name },
  ]))
  step('graph-nodes.table', () => writeTable(path.join(dir, 'graph-nodes.table'), z.nodes, [
    { name: 'id', type: 'i32', fill: fixed('i32', z.nodes, (i) => node(i).id) },
    { name: 'x', type: 'f32', fill: fixed('f32', z.nodes, (i) => node(i).x) },
    { name: 'y', type: 'f32', fill: fixed('f32', z.nodes, (i) => node(i).y) },
    { name: 'w', type: 'f32', fill: fixed('f32', z.nodes, (i) => node(i).w) },
    { name: 'h', type: 'f32', fill: fixed('f32', z.nodes, (i) => node(i).h) },
    { name: 'kind', type: 'utf8', str: (i) => node(i).kind },
    { name: 'title', type: 'utf8', str: (i) => node(i).title },
  ]))
  const from = [], to = []
  for (let i = 0; i < z.nodes; i++) for (const b of edgesFrom(i, z.nodes)) { from.push(i); to.push(b) }
  step('graph-edges.table', () => writeTable(path.join(dir, 'graph-edges.table'), from.length, [
    { name: 'a', type: 'i32', fill: (f, n) => Int32Array.from(from.slice(f, f + n)) },
    { name: 'b', type: 'i32', fill: (f, n) => Int32Array.from(to.slice(f, f + n)) },
  ]))
  step('seeds.table', () => writeTable(path.join(dir, 'seeds.table'), z.seeds, [
    { name: 'index', type: 'i32', fill: fixed('i32', z.seeds, (i) => seed(i).index) },
    { name: 'seed', type: 'i32', fill: fixed('i32', z.seeds, (i) => seed(i).seed) },
    { name: 'name', type: 'utf8', str: (i) => seed(i).name },
    { name: 'digest', type: 'utf8', str: (i) => seed(i).digest },
  ]))
  step('logs.table', () => writeTable(path.join(dir, 'logs.table'), z.logs, [
    { name: 'time', type: 'i64', fill: fixed('i64', z.logs, (i) => log(i).time) },
    { name: 'level', type: 'utf8', str: (i) => log(i).level },
    { name: 'source', type: 'utf8', str: (i) => log(i).source },
    { name: 'msg', type: 'utf8', str: (i) => log(i).msg },
  ]))
  step('spans.table', () => writeTable(path.join(dir, 'spans.table'), z.spans, [
    { name: 'start', type: 'i32', fill: fixed('i32', z.spans, (i) => span(i).start) },
    { name: 'lane_dur', type: 'i32', fill: fixed('i32', z.spans, (i) => span(i).laneDur) },
  ]))
  // A project Core can open: the E0 fixture's scene, and local data kept out of git.
  const scene = path.join(here, '..', 'fixtures', 'orbit-run', 'scene.json')
  if (fs.existsSync(scene)) fs.copyFileSync(scene, path.join(out, 'scene.json'))
  fs.writeFileSync(path.join(out, '.gitignore'), '.keel/local/\n')

  const files = {}
  for (const f of fs.readdirSync(dir).sort()) {
    const rel = path.posix.join('.keel/local/tables', f)
    files[rel] = { size: fs.statSync(path.join(dir, f)).size, sha256: hash ? step(`hash ${f}`, () => sha(path.join(dir, f))) : null }
  }
  const sourceHash = hash ? crypto.createHash('sha256').update(Object.entries(files).map(([f, e]) => `${f} ${e.size} ${e.sha256}\n`).join('') + JSON.stringify(z)).digest('hex') : null
  const manifest = { name: 'ref-1m', scale, counts: z, generatorHash: gen, sourceHash, files }
  fs.writeFileSync(manifestFile, JSON.stringify(manifest, null, 2) + '\n')
  say(`made ${out} in ${((Date.now() - t0) / 1000).toFixed(1)} s`)
  return manifest
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const scale = Number(arg('scale', 1))
  const out = path.resolve(arg('out', path.join(here, '.ref', scale === 1 ? 'ref-1m' : `ref-${scale}`)))
  const m = makeRef({ out, scale, rebuild: flag('rebuild'), hash: !flag('no-hash') })
  console.log(`counts       ${JSON.stringify(m.counts)}`)
  console.log(`generator    ${m.generatorHash}`)
  console.log(`source hash  ${m.sourceHash}`)
  console.log(`project      ${out}`)
}
