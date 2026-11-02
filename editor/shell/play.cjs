// Live play: build the project's game for a target, then run it there. [private]
// A project's `play.json` says which game, which targets are on, and which one the Play button uses:
//   { "entry": "flight.mol", "targets": ["browser", "gbc"], "default": "browser" }
const { execFile, spawn } = require('node:child_process')
const fs = require('node:fs')
const http = require('node:http')
const path = require('node:path')

const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.wasm': 'application/wasm', '.png': 'image/png' }
const quiet = { targets: ['browser'], default: 'browser' }

// Emulators by builder. An env var names one directly; otherwise the usual places.
const emulators = {
  GBDK: {
    env: 'KEEL_PLAY_GBC',
    name: 'SameBoy',
    paths: {
      darwin: ['/Applications/SameBoy.app/Contents/MacOS/SameBoy', `${process.env.HOME}/Applications/SameBoy.app/Contents/MacOS/SameBoy`],
      win32: [`${process.env.LOCALAPPDATA}\\Programs\\SameBoy\\SameBoy.exe`, 'C:\\Program Files\\SameBoy\\SameBoy.exe'],
      linux: ['/usr/bin/sameboy', '/usr/local/bin/sameboy'],
    },
  },
}

function makePlay({ BrowserWindow, moltenExe, examples, userData, project, tell }) {
  let list = null // `molten targets`, read once
  let running = null // { id, stop }
  let run = 0 // a newer start makes an older build's result moot

  const file = () => path.join(project(), 'play.json')
  const read = () => { try { return { ...quiet, ...JSON.parse(fs.readFileSync(file(), 'utf8')) } } catch { return { ...quiet } } }
  const write = (s) => fs.writeFileSync(file(), JSON.stringify(s, null, 2) + '\n')
  const molten = (args) => new Promise((resolve) => {
    const env = { ...process.env, MOLTEN_PATH: [project(), examples].join(path.delimiter) }
    execFile(moltenExe, [...args, '--json'], { env, maxBuffer: 1 << 24 }, (_e, stdout) => {
      try { resolve(JSON.parse(stdout)) } catch { resolve({ ok: false, diagnostics: [{ message: `molten gave no answer: ${String(stdout).slice(0, 300)}` }] }) }
    })
  })
  const why = (r) => r.diagnostics?.[0]?.message || 'the build failed'

  async function targets() {
    if (!list) {
      if (!fs.existsSync(moltenExe)) return { error: 'The Molten compiler isn\'t built' }
      const r = await molten(['targets'])
      if (!r.targets) return { error: why(r) }
      list = r.targets
    }
    const s = read()
    return {
      entry: s.entry ?? null,
      default: s.default,
      playing: running?.id ?? null,
      targets: list.map((t) => ({
        id: t.id,
        label: t.label,
        on: s.targets.includes(t.id),
        ready: t.builder !== 'none' && !t.locked,
        why: t.locked ? 'Needs its private pack' : t.builder === 'none' ? 'No builder yet' : t.present,
      })),
    }
  }

  function set(change) {
    const s = read()
    if (change.on !== undefined) s.targets = change.on ? [...new Set([...s.targets, change.id])] : s.targets.filter((t) => t !== change.id)
    if (change.default) { s.default = change.id; if (!s.targets.includes(change.id)) s.targets.push(change.id) }
    if (!s.targets.includes(s.default)) s.default = s.targets[0] ?? ''
    write(s)
    return targets()
  }

  function stop() {
    run += 1
    const was = running
    running = null
    was?.stop()
    if (was) tell({ id: was.id, state: 'stopped' })
    return true
  }

  // A browser build plays in a window of its own, served over loopback because modules don't load from files.
  function inWindow(id, label, dir) {
    const server = http.createServer((req, res) => {
      const want = path.join(dir, decodeURIComponent(new URL(req.url, 'http://x').pathname))
      if (!want.startsWith(dir) || !fs.existsSync(want) || fs.statSync(want).isDirectory()) { res.writeHead(404); res.end(); return }
      res.writeHead(200, { 'content-type': types[path.extname(want)] || 'application/octet-stream' })
      fs.createReadStream(want).pipe(res)
    })
    const w = new BrowserWindow({ width: 1280, height: 720, title: `Playing on ${label}`, backgroundColor: '#05070c', show: process.env.KEEL_E0_HIDE !== '1', webPreferences: { contextIsolation: true } })
    w.setMenuBarVisibility(false)
    server.listen(0, '127.0.0.1', () => w.loadURL(`http://127.0.0.1:${server.address().port}/index.html`))
    w.on('page-title-updated', (e) => e.preventDefault())
    w.on('closed', () => { server.close(); if (running?.window === w) { running = null; tell({ id, state: 'stopped' }) } })
    return { id, window: w, stop: () => { if (!w.isDestroyed()) w.close(); server.close() } }
  }

  function inEmulator(id, builder, rom) {
    const e = emulators[builder]
    const exe = (e && (process.env[e.env] || (e.paths[process.platform] || []).find((p) => fs.existsSync(p))))
    if (!exe) return { error: `No ${e?.name ?? 'emulator'} found for this target. Install it, or pick another target.` }
    const child = spawn(exe, [rom], { stdio: 'ignore' })
    const me = { id, stop: () => child.kill() }
    child.on('exit', () => { if (running === me) { running = null; tell({ id, state: 'stopped' }) } })
    child.on('error', (err) => { if (running === me) { running = null; tell({ id, state: 'failed', message: `${e.name} wouldn't start: ${err.message}` }) } })
    return me
  }

  async function start(id) {
    stop()
    const mine = run
    const s = read()
    id ||= s.default
    const all = await targets()
    if (all.error) return all
    const t = all.targets.find((x) => x.id === id)
    if (!t) return { error: `No target called ${id}` }
    if (!t.ready) return { error: `${t.label}: ${t.why}` }
    if (!s.entry) return { error: 'This project has no game to play yet. Name one as "entry" in play.json.' }
    const entry = [path.join(project(), s.entry), path.join(examples, s.entry)].find((f) => fs.existsSync(f))
    if (!entry) return { error: `Can't find ${s.entry}` }
    tell({ id, state: 'building' })
    const dir = path.join(userData, 'play', id)
    fs.rmSync(dir, { recursive: true, force: true })
    fs.mkdirSync(dir, { recursive: true })
    const r = await molten(['build', '--target', id, entry, '-o', dir])
    if (mine !== run) return { error: 'Stopped' }
    if (!r.ok) { tell({ id, state: 'failed', message: why(r) }); return { error: why(r) } }
    const builder = list.find((x) => x.id === id).builder
    let got
    if (builder === 'browser') {
      // No input tape yet: the game runs on its own for an hour of ticks.
      if (!fs.existsSync(path.join(dir, 'replay.json'))) fs.writeFileSync(path.join(dir, 'replay.json'), JSON.stringify({ seed: 1, frames: 120 * 3600, inputs: [] }))
      got = inWindow(id, t.label, dir)
    } else got = inEmulator(id, builder, r.rom)
    if (got.error) { tell({ id, state: 'failed', message: got.error }); return got }
    running = got
    tell({ id, state: 'playing' })
    return { ok: true, id, rom: r.rom }
  }

  return { targets, set, start, stop, window: () => running?.window ?? null }
}

module.exports = { makePlay }
