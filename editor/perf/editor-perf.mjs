#!/usr/bin/env node
// editor-perf: drives a real build of the shell in Electron and checks the speed table (docs/editor/SPRINTS.md). [private]
//
//   node editor/perf/editor-perf.mjs [--dist DIR] [--project DIR] [--rounds 5] [--force] [--hidden] [--out FILE]
//   node editor/perf/editor-perf.mjs --check        small fixture, one round, quick. Never a pass.
//
// What it measures, in a fresh Electron process per round, same steps every round:
//   cold start        process launch to the shell's first frame with the project open (ui-ready)
//   idle memory       every Electron process plus the viewport and Core, 4 s after the first frame
//   1M-row scroll     a full-size table over the page, a real wheel event a frame, p50/p99 of the work done in each
//                     frame, and of the gap between frames (a frame the display missed)
//   panel open        view key press until the second frame after it, for all eight views
//   graph pan         5,000 nodes and their wires, all in view, panned a step a frame
// The graph is a canvas harness (src/kit/node-canvas.ts) because the Flow view is small DOM until E6.
// Frame work is the main-thread time of the frame's script and drawing. On a 60 Hz screen the gap between frames can't be
// 8.33 ms, so the 8.33 ms line applies to the work, and a frame the screen dropped (gap over 1.5 refresh periods in the
// p99) fails it separately.
// The pass lines are in PASS below, from the speed table. A run passes only when it wasn't forced, wasn't --check, ran at
// least 3 matched rounds, every round started with the machine quiet enough, and the median of the rounds' p99 meets each line.
import { execFileSync } from 'node:child_process'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { buildHash, electronVersion, launch, shellDir } from './launch.mjs'
import { generatorHash, makeRef } from './make-ref.mjs'

const here = path.dirname(fileURLToPath(import.meta.url))
const argv = process.argv.slice(2)
const flag = (n) => argv.includes(`--${n}`)
const arg = (n, d) => { const i = argv.indexOf(`--${n}`); return i < 0 ? d : argv[i + 1] }

const PASS = { coldMs: 2500, idleMb: 500, scrollWorkMs: 8.33, panelOpenMs: 66, panWorkMs: 8.33, dropGapFactor: 1.5 }
const MIN_ROUNDS = 3
const check = flag('check'), force = flag('force')
const rounds = Number(arg('rounds', check ? 1 : 5))
const cores = os.cpus().length
const loadLimit = Math.round((12 / 11) * cores * 10) / 10 // 12 on the 11-core gate host
const scale = check ? 0.01 : 1
const N = check ? { fling: 240, jump: 90, pan: 120, cycles: 1 } : { fling: 900, jump: 300, pan: 600, cycles: 12 }

const load1 = () => os.loadavg()[0]
const pct = (a, p) => { const s = [...a].sort((x, y) => x - y); return s[Math.min(s.length - 1, Math.floor((p / 100) * s.length))] }
const median = (a) => pct(a, 50)
const round2 = (n) => Math.round(n * 100) / 100
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))

if (load1() > loadLimit && !force) {
  console.error(`editor-perf: refused. 1-minute load is ${load1().toFixed(1)} on ${cores} cores (limit ${loadLimit}). A refused run is not a pass.`)
  console.error('Run it on yuna-mbp (see ~/.claude/CLAUDE.md), or pass --force for numbers that are marked not a pass.')
  process.exit(2)
}

/** The commit HEAD points at, read from .git without running git. */
function commit() {
  // A copy sent to another machine has no .git, so it says which commit it is.
  if (process.env.KEEL_PERF_COMMIT) return process.env.KEEL_PERF_COMMIT
  try {
    let dir = here
    while (!fs.existsSync(path.join(dir, '.git')) && dir !== path.dirname(dir)) dir = path.dirname(dir)
    let git = path.join(dir, '.git')
    if (fs.statSync(git).isFile()) git = path.resolve(dir, fs.readFileSync(git, 'utf8').replace('gitdir:', '').trim())
    const head = fs.readFileSync(path.join(git, 'HEAD'), 'utf8').trim()
    if (!head.startsWith('ref:')) return head
    const ref = head.slice(5)
    const common = fs.existsSync(path.join(git, 'commondir')) ? path.resolve(git, fs.readFileSync(path.join(git, 'commondir'), 'utf8').trim()) : git
    for (const base of [git, common]) if (fs.existsSync(path.join(base, ref))) return fs.readFileSync(path.join(base, ref), 'utf8').trim()
    const packed = fs.readFileSync(path.join(common, 'packed-refs'), 'utf8').split('\n').find((l) => l.endsWith(' ' + ref))
    return packed ? packed.split(' ')[0] : 'unknown'
  } catch { return 'unknown' }
}

const dist = path.resolve(arg('dist', path.join(shellDir, 'dist')))
const project = path.resolve(arg('project', path.join(here, '.ref', scale === 1 ? 'ref-1m' : `ref-${scale}`)))
console.log(`fixture: ${project}`)
const fixture = makeRef({ out: project, scale })
const tables = path.join(project, '.keel', 'local', 'tables')

async function oneRound(r) {
  const startLog = path.join(os.tmpdir(), `keel-perf-start-${process.pid}-${r}.log`)
  fs.rmSync(startLog, { force: true })
  const t0 = Date.now()
  const app = await launch({
    dist,
    env: { KEEL_PROJECT: project, KEEL_PERF: '1', KEEL_E0_STARTLOG: startLog, KEEL_E0_T0: String(t0), ...(flag('hidden') ? { KEEL_E0_HIDE: '1' } : { KEEL_E0_NOFOCUS: '1' }) },
  })
  try {
    const page = await app.firstWindow()
    const errors = []
    page.on('pageerror', (e) => errors.push(e.message))
    page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()) })
    for (let i = 0; i < 400 && !fs.existsSync(startLog); i++) await sleep(50)
    if (!fs.existsSync(startLog)) throw new Error('the shell never reported its first frame')
    const coldMs = JSON.parse(fs.readFileSync(startLog, 'utf8').trim().split('\n')[0]).ms
    await page.waitForFunction(() => window.__keelPerf, null, { timeout: 15000 })
    await sleep(4000) // settle
    const metrics = await app.evaluate(({ app: a }) => a.getAppMetrics().map((m) => ({ pid: m.pid, type: m.type, kb: m.memory.workingSetSize })))
    // Anything else the shell started (the viewport, Core) is a child of the main process: add its resident size.
    const mainPid = app.process().pid
    const table = execFileSync('ps', ['-A', '-o', 'pid=,ppid=,rss=,comm=']).toString().trim().split('\n').map((l) => l.trim().split(/\s+/)).map(([pid, ppid, rss, ...comm]) => ({ pid: +pid, ppid: +ppid, kb: +rss, name: path.basename(comm.join(' ')) }))
    const known = new Set([mainPid, ...metrics.map((m) => m.pid)])
    const tree = new Set([mainPid])
    for (let grew = true; grew;) { grew = false; for (const p of table) if (!tree.has(p.pid) && tree.has(p.ppid)) { tree.add(p.pid); grew = true } }
    const others = table.filter((p) => tree.has(p.pid) && !known.has(p.pid) && !/^(ps)$/.test(p.name))
    const otherKb = others.reduce((a, p) => a + p.kb, 0)
    const idleMb = (metrics.reduce((a, m) => a + m.kb, 0) + otherKb) / 1024
    const out = { round: r, loadAtStart: round2(load1()), coldMs, idleMb: round2(idleMb), processes: [...metrics.map((m) => ({ type: m.type, mb: round2(m.kb / 1024) })), ...others.map((p) => ({ type: p.name, mb: round2(p.kb / 1024) }))] }
    const probe = (fn, ...a) => page.evaluate(([f, args]) => window.__keelPerf[f](...args), [fn, a])
    out.refreshMs = round2(await probe('refresh'))
    out.panel = await probe('openPanels', N.cycles)
    await probe('openTable', path.join(tables, 'rows.table'))
    await probe('scroll', 'fling', 120) // warm
    out.scroll = await probe('scroll', 'fling', N.fling)
    out.jump = await probe('scroll', 'jump', N.jump)
    await probe('close')
    await probe('openGraph', path.join(tables, 'graph-nodes.table'), path.join(tables, 'graph-edges.table'))
    await probe('pan', 'fit', 60) // warm
    out.panFit = await probe('pan', 'fit', N.pan)
    out.panZoom = await probe('pan', 'zoom', N.pan)
    await probe('close')
    out.loadAtEnd = round2(load1())
    out.errors = errors
    return out
  } finally {
    await app.close()
  }
}

const results = []
for (let r = 1; r <= rounds; r++) {
  if (load1() > loadLimit && !force) { console.error(`editor-perf: round ${r} refused, load ${load1().toFixed(1)} is over ${loadLimit}.`); process.exit(2) }
  process.stdout.write(`round ${r}/${rounds} (load ${load1().toFixed(1)}) ... `)
  const t = Date.now()
  const out = await oneRound(r)
  results.push(out)
  console.log(`${((Date.now() - t) / 1000).toFixed(0)} s: cold ${out.coldMs} ms, idle ${out.idleMb} MB, scroll work p99 ${round2(out.scroll.work.p99)} ms, panel p99 ${round2(out.panel.p99)} ms, pan p99 ${round2(out.panFit.work.p99)} ms`)
}

// Each metric: the p99 (or value) of every round, and the median across rounds is what's judged.
const per = (f) => results.map(f)
const judge = (name, values, line, unit, extra = {}) => ({ name, rounds: values.map(round2), median: round2(median(values)), worst: round2(Math.max(...values)), line, unit, ok: median(values) <= line, ...extra })
const refresh = median(per((o) => o.refreshMs))
const dropped = (key) => per((o) => (typeof key === 'function' ? key(o) : o[key].gap.p99))
const metrics = [
  judge('cold start with a project open', per((o) => o.coldMs), PASS.coldMs, 'ms'),
  judge('idle memory, all processes', per((o) => o.idleMb), PASS.idleMb, 'MB'),
  judge('1M-row scroll, frame work p99', per((o) => o.scroll.work.p99), PASS.scrollWorkMs, 'ms', { p50: round2(median(per((o) => o.scroll.work.p50))) }),
  judge('1M-row scroll, frame gap p99 (dropped frames)', dropped('scroll'), round2(refresh * PASS.dropGapFactor), 'ms'),
  judge('panel open, p99', per((o) => o.panel.p99), PASS.panelOpenMs, 'ms', { p50: round2(median(per((o) => o.panel.p50))) }),
  judge('graph 5,000 nodes, pan, frame work p99', per((o) => o.panFit.work.p99), PASS.panWorkMs, 'ms', { p50: round2(median(per((o) => o.panFit.work.p50))) }),
  judge('graph 5,000 nodes, pan, frame gap p99 (dropped frames)', dropped('panFit'), round2(refresh * PASS.dropGapFactor), 'ms'),
]
const ranOk = rounds >= MIN_ROUNDS && !force && !check && results.every((o) => o.loadAtStart <= loadLimit && !o.errors.length)
const metricsOk = metrics.every((m) => m.ok)
const verdict = ranOk && metricsOk ? 'PASS' : !ranOk ? 'NOT A PASS (run does not count)' : 'FAIL'
const why = [force && '--force', check && '--check', rounds < MIN_ROUNDS && `only ${rounds} rounds`, results.some((o) => o.loadAtStart > loadLimit) && 'load over the limit', results.some((o) => o.errors.length) && 'page errors'].filter(Boolean)

const host = os.hostname().split('.')[0]
const stamp = new Date().toISOString().slice(0, 10)
const report = {
  verdict, notAPassBecause: why, metricsMeetLines: metricsOk,
  host, date: new Date().toISOString(), commit: commit(), sourceHash: fixture.sourceHash, generatorHash: generatorHash(), fixtureCounts: fixture.counts,
  buildHash: buildHash(dist), dist, electron: electronVersion(), node: process.version, platform: `${os.platform()} ${os.release()} ${os.arch()}`, cpu: os.cpus()[0].model, cores, memGb: Math.round(os.totalmem() / 2 ** 30),
  loadLimit, loadAtStart: results[0].loadAtStart, loadAtEnd: results.at(-1).loadAtEnd, displayRefreshMs: round2(refresh), rounds: results.length, forced: force, check,
  passLines: PASS, metrics, detail: results,
  notes: ['Frame work is main-thread script and drawing time per frame; it does not include raster or compositing. The gap rows catch frames the screen missed.',
    'The graph is a canvas harness (src/kit/node-canvas.ts); the Flow view is small DOM until E6.', 'The page is the vite production build loaded in Electron, not a packaged app.',
    'Cold start does not drop the OS file cache; each round starts a fresh process.'],
}
const lines = [
  `editor-perf  ${verdict}${why.length ? ` (${why.join(', ')})` : ''}`,
  `${host} · ${report.cpu} · ${cores} cores · load ${report.loadAtStart} -> ${report.loadAtEnd} (limit ${loadLimit}) · refresh ${report.displayRefreshMs} ms`,
  `commit ${report.commit.slice(0, 12)} · build ${report.buildHash.slice(0, 12)} · fixture ${String(fixture.sourceHash).slice(0, 12)} · ${results.length} rounds`,
  '',
  ...metrics.map((m) => `${m.ok ? 'ok  ' : 'FAIL'} ${m.name.padEnd(56)} median ${String(m.median).padStart(8)} ${m.unit}  worst ${String(m.worst).padStart(8)}  line ${m.line}`),
  '',
  `jump stress (every page a miss), work p99 ${round2(median(per((o) => o.jump.work.p99)))} ms; zoomed pan, work p99 ${round2(median(per((o) => o.panZoom.work.p99)))} ms; page cache reads/hits in the fling ${results[0].scroll.reads}/${results[0].scroll.hits}`,
]
console.log('\n' + lines.join('\n'))
if (check) {
  fs.writeFileSync(path.join(here, '.ref', 'last-check.json'), JSON.stringify(report, null, 2) + '\n')
} else {
  const dir = path.join(here, 'results')
  fs.mkdirSync(dir, { recursive: true })
  let base = path.join(dir, `${host}-${stamp}${force ? '-forced' : ''}`), n = 1
  while (fs.existsSync(base + '.json')) base = path.join(dir, `${host}-${stamp}-${++n}`)
  fs.writeFileSync(base + '.json', JSON.stringify(report, null, 2) + '\n')
  fs.writeFileSync(base + '.txt', lines.join('\n') + '\n')
  console.log(`\nwrote ${path.relative(process.cwd(), base)}.json`)
}
process.exit(verdict === 'PASS' || verdict.startsWith('NOT') ? 0 : 1)
