// Live play: build the project's game for a target, then run it there. [private]
// A project's `play.json` says which game, which targets are on, and which one the Play button uses:
//   { "entry": "@private/native/space/molten/game.mol", "targets": ["steam-mac", "browser"], "default": "steam-mac" }
// An entry starting @private/ is under KEEL_PRIVATE_DIR, so the space game is played from where it lives and never copied.
const { execFile, spawn } = require('node:child_process')
const fs = require('node:fs')
const http = require('node:http')
const path = require('node:path')
const phones = require('./devices.cjs')

const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.wasm': 'application/wasm', '.png': 'image/png' }
const quiet = { targets: ['browser'], default: 'browser' }
const privateDir = () => process.env.KEEL_PRIVATE_DIR || ''
// Android plays its debug APK for now: the release one stops on start (the engine line is fixing it).
// The SDL source the iOS builder compiles from: the one the Android toolchain fetch leaves, unless one is named.
const sdlSource = () => {
  if (process.env.KEEL_SDL_SOURCE || process.env.SDL3_SOURCE_DIR) return process.env.KEEL_SDL_SOURCE || process.env.SDL3_SOURCE_DIR
  const cache = path.join(process.env.HOME || '', '.cache', 'keel-toolchains')
  const found = fs.existsSync(cache) ? fs.readdirSync(cache).filter((d) => /^SDL3-3\.4\.\d+$/.test(d)).sort().pop() : ''
  return found ? path.join(cache, found) : ''
}
/** Calls `each` with every whole line a stream gives, then whatever is left when it ends. */
function lines(stream, each) {
  if (!stream) return
  let rest = ''
  stream.setEncoding('utf8')
  stream.on('data', (d) => { const all = (rest + d).split(/\r?\n/); rest = all.pop(); for (const l of all) if (l.trim()) each(l) })
  stream.on('end', () => { if (rest.trim()) each(rest); rest = '' })
}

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

function makePlay({ BrowserWindow, moltenExe, examples, userData, project, tell, log = () => {} }) {
  let list = null // `molten targets`, read once
  let running = null // { id, stop }
  let run = 0 // a newer start makes an older build's result moot

  const file = () => path.join(project(), 'play.json')
  const read = () => { try { return { ...quiet, ...JSON.parse(fs.readFileSync(file(), 'utf8')) } } catch { return { ...quiet } } }
  const write = (s) => fs.writeFileSync(file(), JSON.stringify(s, null, 2) + '\n')
  const molten = (args, from) => new Promise((resolve) => {
    const env = { ...process.env, MOLTEN_PATH: [project(), examples].join(path.delimiter), KEEL_DESKTOP_BUILD: process.env.KEEL_DESKTOP_BUILD || path.join(userData, 'play-tree'), KEEL_IOS_BUILD: process.env.KEEL_IOS_BUILD || path.join(userData, 'play-ios-tree'), KEEL_SDL_SOURCE: sdlSource(), KEEL_APK_DEBUG: process.env.KEEL_APK_DEBUG ?? '1' }
    const child = execFile(moltenExe, [...args, '--json'], { env, maxBuffer: 1 << 24 }, (_e, stdout) => {
      try { resolve(JSON.parse(stdout)) } catch { resolve({ ok: false, diagnostics: [{ message: `molten gave no answer: ${String(stdout).slice(0, 300)}` }] }) }
    })
    if (from) lines(child.stderr, (text) => log({ from, kind: 'build', text }))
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
        devices: phones.kindOf(t.builder) || null,
        device: s.devices?.[t.id] ?? null,
        on: s.targets.includes(t.id),
        ready: t.builder !== 'none' && !t.locked && t.present !== 'missing',
        why: t.locked ? 'Needs its private pack' : t.builder === 'none' ? 'No builder yet' : t.present === 'missing' ? `Its tools aren't all here (${t.toolchain})` : t.present,
      })),
    }
  }

  function set(change) {
    const s = read()
    if (change.on !== undefined) s.targets = change.on ? [...new Set([...s.targets, change.id])] : s.targets.filter((t) => t !== change.id)
    if (change.device !== undefined) s.devices = { ...s.devices, [change.id]: change.device }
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

  // What a running game prints goes to the Console: stdout as it is, stderr as warnings, and how it ended.
  function talk(child, id) {
    lines(child.stdout, (text) => log({ from: id, kind: 'game', text }))
    lines(child.stderr, (text) => log({ from: id, kind: 'warn', text }))
    child.on('exit', (code, signal) => {
      if (signal === 'SIGTERM' || signal === 'SIGKILL') log({ from: id, kind: 'info', text: 'Stopped' })
      else log({ from: id, kind: code ? 'error' : 'info', text: signal ? `The game crashed (${signal})` : code ? `The game quit with code ${code}` : 'The game quit' })
    })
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
    w.webContents.on('console-message', (e) => log({ from: id, kind: e.level === 'error' ? 'error' : e.level === 'warning' ? 'warn' : 'game', text: e.message }))
    w.on('closed', () => { server.close(); if (running?.window === w) { running = null; tell({ id, state: 'stopped' }) } })
    return { id, window: w, stop: () => { if (!w.isDestroyed()) w.close(); server.close() } }
  }

  function inEmulator(id, builder, rom) {
    const e = emulators[builder]
    const exe = (e && (process.env[e.env] || (e.paths[process.platform] || []).find((p) => fs.existsSync(p))))
    if (!exe) return { error: `No ${e?.name ?? 'emulator'} found for this target. Install it, or pick another target.` }
    const child = spawn(exe, [rom], { stdio: ['ignore', 'pipe', 'pipe'] })
    talk(child, id)
    const me = { id, stop: () => child.kill() }
    child.on('exit', () => { if (running === me) { running = null; tell({ id, state: 'stopped' }) } })
    child.on('error', (err) => { if (running === me) { running = null; tell({ id, state: 'failed', message: `${e.name} wouldn't start: ${err.message}` }) } })
    return me
  }

  // A desktop build is the game's own app, started fresh and in real time rather than on the replay the build used.
  function onThisComputer(id, app) {
    if (!app.endsWith('.app')) return { error: 'The desktop build for this target runs on the PC, not here yet' }
    const bin = path.join(app, 'Contents', 'MacOS')
    const exe = path.join(bin, fs.readdirSync(bin)[0])
    const child = spawn(exe, [], { stdio: ['ignore', 'pipe', 'pipe'], env: { ...process.env, KEEL_NO_REPLAY: '1', KEEL_PACE: 'live' } })
    talk(child, id)
    const me = { id, stop: () => child.kill() }
    child.on('exit', () => { if (running === me) { running = null; tell({ id, state: 'stopped' }) } })
    return me
  }

  // Play inside the editor: the app draws into a file the Game panel reads, and takes keys and clicks on stdin.
  function inEditor(id, app) {
    if (!app.endsWith('.app')) return { error: 'This target can\'t play inside the editor yet: use Build' }
    const bin = path.join(app, 'Contents', 'MacOS')
    const exe = path.join(bin, fs.readdirSync(bin)[0])
    const frames = path.join(userData, 'play', `frames-${process.pid}`)
    fs.writeFileSync(frames, Buffer.alloc(64))
    // A fresh game every Play, with saves of its own, so the player's real saves are left alone and the tape replays exactly.
    const saves = path.join(userData, 'play', `saves-${id}`)
    fs.rmSync(saves, { recursive: true, force: true })
    const child = spawn(exe, [], { stdio: ['pipe', 'pipe', 'pipe'], env: { ...process.env, KEEL_NO_REPLAY: '1', KEEL_PACE: 'live', KEEL_EDITOR_FRAMES: frames, KEEL_SAVE_DIR: saves } })
    child.stdin.on('error', () => {})
    talk(child, id)
    const me = { id, frames, send: (line) => { if (!child.stdin.destroyed) child.stdin.write(line + '\n') }, stop: () => { child.stdin.end(); child.kill() } }
    child.on('exit', () => { if (running === me) { running = null; tell({ id, state: 'stopped' }) } })
    return me
  }

  // A phone build goes to the device the project picked, or the first one that can take it: one already on, else any.
  async function onDevice(id, builder, rom, chosen) {
    const kind = phones.kindOf(builder)
    const all = (await phones.devices())[kind]
    const d = all.find((x) => x.id === chosen) ?? all.find((x) => x.ready && x.on) ?? all.find((x) => x.ready)
    if (!d) return { error: kind === 'ios' ? 'No iOS Simulator here: add one in Xcode' : 'No Android emulator or phone here: make one in Android Studio, or plug a phone in' }
    if (!d.ready) return { error: `${d.label}: ${d.why}` }
    const say = (text) => log({ from: id, kind: 'info', text })
    say(`Sending to ${d.label} (${d.detail})`)
    const r = kind === 'ios' ? await phones.onSimulator(rom, d.id, say) : await phones.onAndroid(rom, d.id, say)
    if (r.error) return r
    say(`Running on ${d.label}`)
    return { id, device: d.label, stop: r.stop }
  }

  /** Play runs inside the editor where the target can; Build (`build: true`) always makes the target's own build and opens it. */
  async function start(id, { build = false } = {}) {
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
    const priv = s.entry.startsWith('@private/')
    if (priv && !privateDir()) return { error: `${s.entry} is in the private repo: set KEEL_PRIVATE_DIR to it` }
    const entry = priv ? [path.join(privateDir(), s.entry.slice(9))].find((f) => fs.existsSync(f)) : [path.join(project(), s.entry), path.join(examples, s.entry)].find((f) => fs.existsSync(f))
    if (!entry) return { error: `Can't find ${s.entry}` }
    // The entry's own replay lets a build see every shader the game uses. It isn't played: the game starts fresh.
    const replay = entry.replace(/\.mol$/, '.replay.json')
    tell({ id, state: 'building' })
    const began = Date.now()
    log({ from: id, kind: 'info', text: `${build ? 'Building' : 'Building to play'} ${t.label} from ${path.basename(entry)}` })
    // The Android packaging script can't take a space in its path yet, and on a Mac the editor's own folder has one.
    const builder0 = list.find((x) => x.id === id).builder
    const dir = phones.kindOf(builder0) === 'android' && userData.includes(' ') ? path.join(require('node:os').tmpdir(), 'keel-play', id) : path.join(userData, 'play', id)
    fs.rmSync(dir, { recursive: true, force: true })
    fs.mkdirSync(dir, { recursive: true })
    const r = await molten(['build', '--target', id, entry, '-o', dir, ...(fs.existsSync(replay) ? ['--replay', replay] : [])], id)
    if (mine !== run) { log({ from: id, kind: 'info', text: 'Build stopped' }); return { error: 'Stopped' } }
    const took = ((Date.now() - began) / 1000).toFixed(1)
    if (!r.ok) {
      for (const d of r.diagnostics ?? [{ message: why(r) }]) {
        log({ from: id, kind: 'error', text: d.message, code: d.code, at: d.file ? `${path.basename(d.file)}${d.span?.line ? `:${d.span.line}` : ''}` : '' })
        if (d.fix) log({ from: id, kind: 'hint', text: d.fix })
      }
      log({ from: id, kind: 'error', text: `Build failed after ${took} s` })
      tell({ id, state: 'failed', message: why(r) })
      return { error: why(r) }
    }
    log({ from: id, kind: 'info', text: `Built in ${took} s: ${r.rom}` })
    const builder = list.find((x) => x.id === id).builder
    let got
    if (builder === 'browser') {
      // No input tape yet: the game runs on its own for an hour of ticks.
      if (!fs.existsSync(path.join(dir, 'replay.json'))) fs.writeFileSync(path.join(dir, 'replay.json'), JSON.stringify({ seed: 1, frames: 120 * 3600, inputs: [] }))
      got = inWindow(id, t.label, dir)
    } else if (builder.startsWith('desktop')) got = !build && process.platform === 'darwin' ? inEditor(id, r.rom) : onThisComputer(id, r.rom)
    else if (phones.kindOf(builder)) got = await onDevice(id, builder, r.rom, s.devices?.[id])
    else got = inEmulator(id, builder, r.rom)
    if (mine !== run) { got.stop?.(); return { error: 'Stopped' } }
    if (got.error) { log({ from: id, kind: 'error', text: got.error }); tell({ id, state: 'failed', message: got.error }); return got }
    running = got
    tell({ id, state: 'playing', frames: got.frames ?? null })
    return { ok: true, id, rom: r.rom, inEditor: !!got.frames }
  }

  // Tapes of play, kept with the project so a run can be played again: a bug, a speedrun, a test.
  const tapeDir = () => path.join(project(), 'tapes')
  function tapes() {
    try { return fs.readdirSync(tapeDir()).filter((f) => f.endsWith('.tape')).map((f) => ({ name: f.slice(0, -5), at: fs.statSync(path.join(tapeDir(), f)).mtimeMs })).sort((a, b) => b.at - a.at) } catch { return [] }
  }
  function saveTape() {
    if (!running?.send) return { error: 'Play inside the editor first' }
    fs.mkdirSync(tapeDir(), { recursive: true })
    const d = new Date(), two = (n) => String(n).padStart(2, '0')
    const name = `${running.id} ${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())} ${two(d.getHours())}.${two(d.getMinutes())}.${two(d.getSeconds())}`
    running.send(`w ${path.join(tapeDir(), `${name}.tape`)}`)
    return { ok: true, name }
  }
  function openTape(name) {
    if (!running?.send) return { error: 'Play inside the editor first' }
    const file = path.join(tapeDir(), `${path.basename(name)}.tape`)
    if (!fs.existsSync(file)) return { error: `No tape called ${name}` }
    running.send(`l ${file}`)
    return { ok: true }
  }

  return { targets, set, start, stop, devices: (fresh) => phones.devices(fresh), tapes, saveTape, openTape, input: (line) => running?.send?.(line), window: () => running?.window ?? null }
}

module.exports = { makePlay }
