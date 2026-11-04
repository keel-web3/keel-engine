// Live play: build the project's game for a target, then run it there. [private]
// A project's `play.json` says which game, which targets are on, and which one the Play button uses:
//   { "entry": "@private/games/space/src/game.mol", "targets": ["steam-mac", "browser"], "default": "steam-mac" }
// An entry starting @private/ is under KEEL_PRIVATE_DIR, so the space game is played from where it lives and never copied.
const { execFile, spawn } = require('node:child_process')
const fs = require('node:fs')
const http = require('node:http')
const path = require('node:path')
const phones = require('./devices.cjs')

const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.wasm': 'application/wasm', '.png': 'image/png' }
const quiet = { targets: ['browser'], default: 'browser' }
let privateFolder = '' // the private repo, as the person chose it in the Game menu
// The private repo: named, chosen in the Game menu, or the one ~/.keel/private points at, as molten finds it.
const keelPrivate = () => { const d = path.join(process.env.HOME || '', '.keel', 'private'); return fs.existsSync(path.join(d, 'plugin.json')) ? fs.realpathSync(d) : '' }
const privateDir = () => process.env.KEEL_PRIVATE_DIR || privateFolder || keelPrivate()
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

// Emulators to play a console build in on this computer, by the target's tester. The testers themselves run headless on the PC
// for the replay gate; these are the same emulators' own apps, with a window and keys. An env var names one directly.
const mac = (app, bin = app) => [`/Applications/${app}.app/Contents/MacOS/${bin}`, `${process.env.HOME}/Applications/${app}.app/Contents/MacOS/${bin}`]
const emulators = {
  sameboy: { env: 'KEEL_PLAY_GBC', name: 'SameBoy', darwin: mac('SameBoy'), win32: [`${process.env.LOCALAPPDATA}\\Programs\\SameBoy\\SameBoy.exe`], linux: ['/usr/bin/sameboy'] },
  ares: { name: 'ares', darwin: mac('ares'), linux: ['/usr/bin/ares'] },
  'ares-n64': { name: 'ares', darwin: [...mac('ares'), '/opt/homebrew/bin/mupen64plus'], linux: ['/usr/bin/ares'] },
  ares16: { name: 'ares', darwin: mac('ares'), linux: ['/usr/bin/ares'] },
  azahar: { name: 'Azahar', darwin: mac('Azahar') },
  'azahar-new3ds': { name: 'Azahar', darwin: mac('Azahar') },
  mgba: { name: 'mGBA', darwin: mac('mGBA'), linux: ['/usr/bin/mgba-qt'] },
  melonds: { name: 'melonDS', darwin: mac('melonDS') },
  'pcsx-redux': { name: 'PCSX-Redux', darwin: mac('PCSX-Redux') },
  dolphin: { name: 'Dolphin', darwin: mac('Dolphin') },
  ppsspp: { name: 'PPSSPP', darwin: mac('PPSSPPSDL') },
  flycast: { name: 'Flycast', darwin: mac('Flycast') },
  cemu: { name: 'Cemu', darwin: mac('Cemu') },
  xemu: { name: 'xemu', darwin: mac('xemu') },
  rpcs3: { name: 'RPCS3', darwin: mac('RPCS3', 'rpcs3') },
  pcsx2: { name: 'PCSX2', darwin: mac('PCSX2') },
}
/** The emulator for a tester on this computer: { name, exe } with exe empty when it isn't installed. */
function emulatorFor(tester) {
  const e = emulators[tester]
  if (!e) return null
  const exe = (e.env && process.env[e.env]) || (e[process.platform] || []).find((p) => fs.existsSync(p)) || ''
  return { name: exe.endsWith('mupen64plus') ? 'mupen64plus' : e.name, exe }
}
/** What plays a console target's build here: Molten's own player when it has one, else the tester's emulator app.
 *  `fetch` is set when Molten can install the player, so Play gets it first. */
function playerFor(t) {
  const p = (t.tools ?? []).find((x) => x.role === 'player')
  const named = emulators[t.tester]?.env && process.env[emulators[t.tester].env] // an env var naming one wins
  if (named) return emulatorFor(t.tester)
  if (p?.state === 'installed' && p.exe && fs.existsSync(p.exe)) return { name: p.name, exe: p.exe }
  const e = emulatorFor(t.tester)
  if (e?.exe) return e
  if (p && (p.state === 'missing' || p.state === 'stale' || p.state === 'installed')) return { name: p.name, exe: '', fetch: { name: `${p.name} ${p.version ?? ''}`.trim(), bytes: p.bytes ?? 0 } }
  if (p) return { name: p.name, exe: '', why: p.why || `${p.name} doesn't run on this computer` }
  return e ? { ...e, why: `No player for ${t.label} on this computer yet` } : null
}
// Targets whose game must say how it reaches them, in a `target ID { }` block. Bigger machines take the game as it is.
const needsBlock = (cls) => cls !== 'modern-gpu' && cls !== 'browser'
// KEEL's own games with each class's section, shown when the project's game doesn't have one yet.
const exampleFor = { tiles8: 'gbc_game.mol', tiles16: 'gbc_game.mol', early3d: 'early3d_game.mol', fixedgpu: 'early3d_game.mol', earlyshaders: 'early3d_game.mol' }
// Each cut's machines in a few words, for "not cut for … yet".
const eraOf = { tiles8: '8-bit tile', tiles16: '16-bit tile', early3d: 'early 3D', fixedgpu: 'fixed-GPU 3D', earlyshaders: 'early shader' }

function makePlay({ BrowserWindow, moltenExe, examples, userData, project, tell, log = () => {} }) {
  let list = null // `molten targets ENTRY`, read again when the game's files change
  let listKey = ''
  let kinds = { classes: [], profiles: '' } // each class in words, and where the machine profiles are
  let running = null // { id, stop }
  let run = 0 // a newer start makes an older build's result moot

  const file = () => path.join(project(), 'play.json')
  /** The project's molten.json, when it's a Molten project. */
  const manifest = () => { try { return JSON.parse(fs.readFileSync(path.join(project(), 'molten.json'), 'utf8')) } catch { return null } }
  /** play.json, with the game molten.json names when play.json names none. */
  const read = () => {
    if (!project()) return { ...quiet }
    let s
    try { s = { ...quiet, ...JSON.parse(fs.readFileSync(file(), 'utf8')) } } catch { s = { ...quiet } }
    if (!s.entry && manifest()?.entry) s = { ...s, entry: manifest().entry, own: true }
    return s
  }
  /** Leaves molten.json's game to molten.json, so it can change there. */
  const write = ({ own, ...s }) => fs.writeFileSync(file(), JSON.stringify(own ? { ...s, entry: undefined } : s, null, 2) + '\n')
  // The kept build trees are per Molten: each builds from its own engine copy, and a tree set up for one won't take another.
  // The private repo goes in too: CMake keeps the one it was first configured with.
  const mine = () => require('node:crypto').createHash('sha1').update((() => { try { return fs.realpathSync.native(moltenExe) } catch { return moltenExe } })()).update(`\n${privateDir()}`).digest('hex').slice(0, 10)
  const moltenEnv = () => ({ ...process.env, MOLTEN_PATH: [project(), examples].join(path.delimiter), KEEL_DESKTOP_BUILD: process.env.KEEL_DESKTOP_BUILD || path.join(userData, 'play-tree', mine()), KEEL_IOS_BUILD: process.env.KEEL_IOS_BUILD || path.join(userData, 'play-ios-tree', mine()), KEEL_SDL_SOURCE: sdlSource(), ...(privateDir() ? { KEEL_PRIVATE_DIR: privateDir() } : {}) })
  const molten = (args, from) => new Promise((resolve) => {
    const child = execFile(moltenExe, [...args, '--json'], { env: moltenEnv(), maxBuffer: 1 << 24 }, (_e, stdout) => {
      try { resolve(JSON.parse(stdout)) } catch { resolve({ ok: false, diagnostics: [{ message: `molten gave no answer: ${String(stdout).slice(0, 300)}` }] }) }
    })
    if (from) lines(child.stderr, (text) => log({ from, kind: 'build', text }))
  })
  const why = (r) => r.diagnostics?.[0]?.message || 'the build failed'

  /** The project's game file on disk, or null. An entry is @private/ under the private folder, @examples/ in KEEL's own
   *  examples, a path of its own, or a name beside the project (then in the examples). */
  function entryFile(s) {
    if (!s.entry) return null
    if (s.entry.startsWith('@private/')) return privateDir() ? [path.join(privateDir(), s.entry.slice(9))].find((f) => fs.existsSync(f)) ?? null : null
    if (s.entry.startsWith('@examples/')) return [path.join(examples, s.entry.slice(10))].find((f) => fs.existsSync(f)) ?? null
    return [path.resolve(project(), s.entry), path.join(examples, s.entry)].find((f) => fs.existsSync(f)) ?? null
  }
  /** The replay a build of this game takes: its Molten project's, for this target or the game's own, else the one beside it. */
  function replayOf(entry, id) {
    for (const dir of [path.dirname(entry), path.dirname(path.dirname(entry))]) {
      let p
      try { p = JSON.parse(fs.readFileSync(path.join(dir, 'molten.json'), 'utf8')) } catch { continue }
      if (path.resolve(dir, p.entry ?? '') !== entry) continue
      const own = (p.targets ?? []).find((t) => typeof t === 'object' && t.target === id)?.replay ?? p.replay
      if (own) return path.join(dir, own)
    }
    return entry.replace(/\.mol$/, '.replay.json')
  }
  /** The game and when its folder's files last changed: Molten's sections are read again when this does. */
  function keyOf(entry) {
    if (!entry) return ''
    const dir = path.dirname(entry)
    let newest = 0
    for (const f of fs.readdirSync(dir).filter((f) => f.endsWith('.mol'))) newest = Math.max(newest, fs.statSync(path.join(dir, f)).mtimeMs)
    return `${entry}@${newest}`
  }

  async function targets() {
    const s = read()
    const entry = entryFile(s)
    const key = keyOf(entry)
    if (!list || key !== listKey) {
      if (!fs.existsSync(moltenExe)) return { error: 'The Molten compiler isn\'t built' }
      // With the game, Molten also says which of its sections each target's build takes.
      const r = await molten(entry ? ['targets', entry] : ['targets'])
      if (!r.targets) return { error: why(r) }
      list = r.targets
      kinds = { classes: r.classes ?? [], profiles: r.profiles ?? '' }
      listKey = key
    }
    return {
      entry: s.entry ?? null,
      file: entry,
      ...kinds,
      default: s.default,
      playing: running?.id ?? null,
      targets: list.map((t) => ({
        id: t.id,
        label: t.label,
        devices: phones.kindOf(t.builder) || null,
        device: s.devices?.[t.id] ?? null,
        on: s.targets.includes(t.id),
        cls: t.class,
        proven: t.proven ?? [],
        tester: t.tester || null,
        testerFiles: t.testerFiles ?? [],
        testerFolder: t.testerFolder ?? null,
        locked: !!t.locked,
        section: t.section ?? null,
        sections: t.sections ?? null,
        sectionNote: t.sectionNote ?? null,
        era: t.section ? eraOf[t.section] ?? t.section : null,
        example: exampleFor[t.section] ?? null,
        viewport: !!t.viewport && !(emulators[t.tester]?.env && process.env[emulators[t.tester].env]), // a named emulator means its window
        viewportWhy: t.viewportWhy ?? null,
        deterministic: t.deterministic !== false, // false: a replay of it is a smoke run, not a proof
        ...state(t),
      })),
    }
  }

  // Where a target stands for this game on this computer: whether it can play, why not, what to install, where it runs.
  function state(t) {
    const tools = t.tools ?? []
    // What Play needs fetched: the toolchain, when the builder can't find one of its own (testers serve the replay gate, not Play).
    const need = t.present === 'missing' ? tools.filter((x) => x.role === 'toolchain' && (x.state === 'missing' || x.state === 'stale')) : []
    const elsewhere = !!t.present?.startsWith('on the PC')
    const emu = needsBlock(t.class) ? playerFor(t) : null
    const out = { need: need.map((x) => ({ name: `${x.name} ${x.version}`, bytes: x.bytes, role: x.role })), elsewhere, emulator: emu, noBlock: !!t.section && !t.sections?.length }
    if (t.locked) return { ...out, ready: false, why: 'Needs its private pack' }
    if (t.builder === 'none') return { ...out, ready: false, why: 'No builder yet' }
    if (out.noBlock) return { ...out, ready: false, why: `This game isn't cut for ${eraOf[t.section] ?? t.section} machines yet: add a \`target ${t.section}\` section (or \`target ${t.id}\` for ${t.label} alone)` }
    if (need.length) return { ...out, ready: false, why: `Needs ${need.map((x) => x.name).join(' and ')} installed` }
    if (t.present === 'missing') {
      const manual = tools.find((x) => x.state === 'unpinned')
      return { ...out, ready: false, why: manual ? `${manual.name} isn't set up here: ${manual.why}` : `Its tools aren't all here (${t.toolchain})` }
    }
    return { ...out, ready: true, why: elsewhere ? 'Builds on the PC' : t.present === 'here' ? 'Builds on this computer' : t.present }
  }

  /** A target's art as its build would ship it, before and after its art rules. A game with no block for the target's
   *  cut says what to add; with samples on, it shows KEEL's example game that has one, and says so. */
  async function art(id) {
    const all = await targets()
    if (all.error) return all
    const t = all.targets.find((x) => x.id === id)
    if (!t) return { error: `No target called ${id}` }
    const own = entryFile(read())
    let r = own ? await molten(['art', own, '--target', id]) : null
    if (r?.schema) return { ...r, entry: path.basename(own), example: false }
    const missing = !own || r.diagnostics?.[0]?.code === 'MOL0516'
    const example = exampleFor[t.section]
    if (!missing || !example) return { error: why(r) }
    const reason = !own ? 'This project has no game yet.' : t.noBlock ? `Your game has no section for ${t.label} yet. Add a \`target ${t.section}\` section, or \`target ${t.id}\` for ${t.label} alone.` : `Your game's ${t.sections.map((x) => `\`target ${x}\``).join(' and ')} ${t.sections.length > 1 ? 'sections have' : 'section has'} no \`fix ship(...).art\` line, so it makes no art for ${t.label}.`
    if (process.env.KEEL_SAMPLES !== '1') return { error: reason, empty: true } // a real project never shows KEEL's game as its own
    r = await molten(['art', path.join(examples, example), '--target', id])
    return r.schema ? { ...r, entry: example, example: true, reason } : { error: why(r) }
  }

  /** Installs what a target needs with `molten tools install`, saying how far it's got in the Console. */
  function install(id, role) {
    return new Promise((resolve) => {
      const child = spawn(moltenExe, ['tools', 'install', id, ...(role ? ['--role', role] : []), '--json'], { env: { ...process.env, MOLTEN_PATH: [project(), examples].join(path.delimiter) } })
      let error = ''
      const shown = new Map()
      let names = []
      lines(child.stdout, (line) => {
        let e
        try { e = JSON.parse(line) } catch { log({ from: id, kind: 'build', text: line }); return }
        if (e.event === 'plan') { names = (e.tools ?? []).map((x) => x.name ?? x.tool); log({ from: id, kind: 'info', text: `Installing for ${id}: ${names.join(', ') || 'nothing to do'}` }) }
        else if (e.event === 'progress' && e.total) {
          const tenth = Math.floor((e.done / e.total) * 10)
          if (shown.get(e.tool) !== tenth) { shown.set(e.tool, tenth); log({ from: id, kind: 'build', text: `${e.tool} ${e.version}: ${(e.done / 1e6).toFixed(1)} of ${(e.total / 1e6).toFixed(1)} MB` }) }
        } else if (e.event === 'done') log({ from: id, kind: 'info', text: `Installed ${e.tool ?? (names.join(' and ') || 'the tools')}${e.version ? ` ${e.version}` : ''}` })
        else if (e.event === 'needs-file') { error = e.message ?? `${id} needs a file of yours`; log({ from: id, kind: 'warn', text: error }) }
        else if (e.event === 'error') { error = e.message; log({ from: id, kind: 'error', text: e.message }) }
      })
      lines(child.stderr, (text) => log({ from: id, kind: 'build', text }))
      child.on('exit', (code) => {
        list = null // what's installed changed
        resolve(code === 0 ? { ok: true } : { error: error || `Installing for ${id} stopped` })
      })
    })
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
    watcher?.close()
    watcher = null
    const was = running
    running = null
    was?.stop()
    if (was) tell({ id: was.id, state: 'stopped' })
    return true
  }

  // What a running game prints goes to the Console: stdout as it is, stderr as warnings, and how it ended.
  function talk(child, id, hear) {
    lines(child.stdout, (text) => { hear?.(text); log({ from: id, kind: 'game', text }) })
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

  function inEmulator(id, e, rom) {
    const exe = e?.exe
    if (!exe) return { error: `${e?.why || `Nothing plays this target here yet`}. The build is at ${rom}` }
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
  /** `watching` plays the replay the build took instead of a fresh game. */
  function inEditor(id, app, watching = false) {
    if (!app.endsWith('.app')) return { error: 'This target can\'t play inside the editor yet: use Build' }
    const bin = path.join(app, 'Contents', 'MacOS')
    const exe = path.join(bin, fs.readdirSync(bin)[0])
    const frames = path.join(userData, 'play', `frames-${process.pid}`)
    fs.writeFileSync(frames, Buffer.alloc(64))
    // A fresh game every Play, with saves of its own, so the player's real saves are left alone and the tape replays exactly.
    const saves = path.join(userData, 'play', `saves-${id}`)
    fs.rmSync(saves, { recursive: true, force: true })
    const child = spawn(exe, [], { stdio: ['pipe', 'pipe', 'pipe'], env: { ...process.env, ...(watching ? {} : { KEEL_NO_REPLAY: '1' }), KEEL_PACE: 'live', KEEL_EDITOR_FRAMES: frames, KEEL_SAVE_DIR: saves } })
    child.stdin.on('error', () => {})
    const ears = []
    talk(child, id, (text) => { for (const e of ears.splice(0)) e(text) })
    const me = {
      id, frames, app, paused: false,
      send: (line) => { if (/^p [01]$/.test(line)) me.paused = line === 'p 1'; if (!child.stdin.destroyed) child.stdin.write(line + '\n') },
      /** The game's first line on stdout that matches, or '' after `ms`. */
      until: (re, ms = 5000) => new Promise((ok) => {
        const done = setTimeout(() => ok(''), ms)
        const ear = (text) => { if (re.test(text)) { clearTimeout(done); ok(text) } else ears.push(ear) }
        ears.push(ear)
      }),
      exited: new Promise((ok) => child.on('exit', ok)),
      stop: () => { child.stdin.end(); child.kill() },
    }
    child.on('exit', () => { if (running === me) { running = null; tell({ id, state: 'stopped' }) } })
    return me
  }

  // A console in the viewport: Molten's own tester, live, drawing at the machine's resolution into the file the Game panel
  // reads and taking the pad on stdin. Its tapes are replays the gate proves.
  function inViewport(id, rom, entry) {
    const frames = path.join(userData, 'play', `frames-${process.pid}`)
    fs.writeFileSync(frames, Buffer.alloc(64))
    const child = spawn(moltenExe, ['play', id, rom, '--frames', frames, '--entry', entry], { stdio: ['pipe', 'pipe', 'pipe'], env: moltenEnv() })
    child.stdin.on('error', () => {})
    talk(child, id)
    const me = { id, frames, pixel: true, send: (line) => { if (!child.stdin.destroyed) child.stdin.write(line + '\n') }, stop: () => { child.stdin.end(); child.kill() } }
    child.on('exit', () => { if (running === me) { running = null; tell({ id, state: 'stopped' }) } })
    child.on('error', (err) => { if (running === me) { running = null; tell({ id, state: 'failed', message: `The player wouldn't start: ${err.message}` }) } })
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
  async function start(id, { build = false, replay: watching = false } = {}) {
    stop()
    const mine = run
    const s = read()
    id ||= s.default
    const all = await targets()
    if (all.error) return all
    const t = all.targets.find((x) => x.id === id)
    if (!t) return { error: `No target called ${id}` }
    // A missing `target` block goes on to the compiler, which says where and how to add one.
    if (!t.ready && !t.noBlock) return { error: `${t.label}: ${t.why}` }
    if (!s.entry) return { error: 'This project has no game to play yet. Name one as "entry" in play.json.' }
    if (s.entry.startsWith('@private/') && !privateDir()) return { error: `${s.entry} is in the private repo: choose its folder in the Game menu` }
    const entry = entryFile(s)
    if (!entry) return { error: `Can't find ${s.entry}` }
    // The entry's own replay lets a build see every shader the game uses. It isn't played: the game starts fresh.
    const replay = replayOf(entry, id)
    // A console that plays in the viewport takes the pad, so its ROM is built without the replay that would drive it.
    const inView = !build && !!t.viewport
    tell({ id, state: 'building' })
    const began = Date.now()
    log({ from: id, kind: 'info', text: `${build ? 'Building' : 'Building to play'} ${t.label} from ${path.basename(entry)}` })
    const dir = path.join(userData, 'play', id)
    fs.rmSync(dir, { recursive: true, force: true })
    fs.mkdirSync(dir, { recursive: true })
    const builder = list.find((x) => x.id === id).builder
    // Played inside the editor, a game is built to take a changed number as it runs (`v`); shipping builds never are.
    const tunable = !build && !watching && builder.startsWith('desktop') && process.platform === 'darwin'
    const r = await molten(['build', '--target', id, entry, '-o', dir, ...(!inView && fs.existsSync(replay) ? ['--replay', replay] : []), ...(tunable ? ['--play'] : [])], id)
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
    let got
    if (builder === 'browser') {
      // No input tape yet: the game runs on its own for an hour of ticks.
      if (!fs.existsSync(path.join(dir, 'replay.json'))) fs.writeFileSync(path.join(dir, 'replay.json'), JSON.stringify({ seed: 1, frames: 120 * 3600, inputs: [] }))
      got = inWindow(id, t.label, dir)
    } else if (builder.startsWith('desktop')) got = !build && process.platform === 'darwin' ? inEditor(id, r.rom, watching) : onThisComputer(id, r.rom)
    else if (phones.kindOf(builder)) got = await onDevice(id, builder, r.rom, s.devices?.[id])
    else if (inView) got = inViewport(id, r.rom, entry)
    else {
      let e = t.emulator
      // Play fetches Molten's player the first time, with its progress in the Console.
      if (!e?.exe && e?.fetch) {
        tell({ id, state: 'building', message: `Getting ${e.fetch.name}` })
        const fetched = await install(id, 'player')
        if (mine !== run) return { error: 'Stopped' }
        if (fetched.error) { tell({ id, state: 'failed', message: fetched.error }); return fetched }
        const now = await targets()
        e = now.targets?.find((x) => x.id === id)?.emulator ?? e
      }
      got = inEmulator(id, e, r.rom)
    }
    if (mine !== run) { got.stop?.(); return { error: 'Stopped' } }
    if (got.error) { log({ from: id, kind: 'error', text: got.error }); tell({ id, state: 'failed', message: got.error }); return got }
    running = got
    tell({ id, state: 'playing', frames: got.frames ?? null, replay: watching, pixel: !!got.pixel })
    if (got.app && !watching) { got.tune = tunablesOf(r, entry); watchGame(id, entry) }
    return { ok: true, id, rom: r.rom, inEditor: !!got.frames }
  }

  // A change to the game while it plays inside the editor reaches it with no restart by hand: the game is built again
  // beside the running one, and the new build starts on the same tape at the same tick, paused or not as it was. A build
  // that fails leaves the old game playing and says why.
  let watcher = null
  let applying = null
  function watchGame(id, entry) {
    watcher?.close()
    let wait = null
    try {
      watcher = fs.watch(path.dirname(entry), { recursive: true }, (_kind, name) => {
        if (!name || !/\.mol$/.test(name)) return
        clearTimeout(wait)
        wait = setTimeout(() => apply(id, entry), 300) // an editor's save is often a few writes
      })
    } catch { watcher = null }
  }
  /** The tick the game shows, from its frame header. */
  function tickOf(frames) {
    try {
      const fd = fs.openSync(frames, 'r'), head = Buffer.alloc(20)
      fs.readSync(fd, head, 0, 20, 0)
      fs.closeSync(fd)
      return head.readUInt32LE(12)
    } catch { return 0 }
  }
  // A number patch: when all that changed in the game's source is the value of numbers the build left tunable, the playing
  // game takes the new values (`v`) and goes back to the same tick (`g`), with no build. Anything else builds again.
  const molsIn = (dir, into = {}) => {
    for (const e of ls(dir)) {
      const f = path.join(dir, e)
      if (e.endsWith('.mol')) into[f] = fs.readFileSync(f, 'utf8')
      else if (!e.startsWith('.') && e !== 'node_modules' && fs.statSync(f).isDirectory()) molsIn(f, into)
    }
    return into
  }
  /** What the build says can change as it runs, and the source as it was built, to tell a number patch from the rest. */
  function tunablesOf(r, entry) {
    let t
    try { t = JSON.parse(fs.readFileSync(r.tunables, 'utf8')) } catch { return null }
    const root = path.dirname(entry), at = new Map()
    for (const x of t.tunables ?? []) at.set(`${path.resolve(root, x.file)}:${x.line}`, { ...x })
    const texts = molsIn(root)
    for (const f of new Set([...at.values()].map((x) => path.resolve(root, x.file)))) if (!(f in texts)) try { texts[f] = fs.readFileSync(f, 'utf8') } catch {}
    return { root, at, texts }
  }
  /** The numbers whose values changed, if nothing else did: [{ key, value }], [] for no change, null for more than numbers. */
  function numbersOnly(t) {
    const now = molsIn(t.root)
    for (const f of Object.keys(t.texts)) if (!(f in now)) try { now[f] = fs.readFileSync(f, 'utf8') } catch { return null }
    if (Object.keys(now).length !== Object.keys(t.texts).length) return null
    const out = []
    for (const [f, text] of Object.entries(now)) {
      if (text === t.texts[f]) continue
      const a = t.texts[f]?.split('\n'), b = text.split('\n')
      if (!a || a.length !== b.length) return null
      for (let i = 0; i < a.length; i += 1) {
        if (a[i] === b[i]) continue
        const x = t.at.get(`${f}:${i + 1}`)
        const at = x ? a[i].indexOf(x.written, a[i].indexOf('=') + 1) : -1
        if (at < 0) return null
        const head = a[i].slice(0, at), tail = a[i].slice(at + x.written.length)
        if (!b[i].startsWith(head) || !b[i].endsWith(tail) || b[i].length < head.length + tail.length) return null
        const value = b[i].slice(head.length, b[i].length - tail.length).trim()
        if (!/^-?(0x[0-9a-fA-F_]+|[0-9][0-9_]*(\.[0-9_]+)?([eE][-+]?[0-9]+)?)$/.test(value)) return null
        out.push({ key: x.key, name: x.name, value, x })
      }
    }
    t.next = now
    return out
  }
  async function retune(was, numbers, began) {
    const id = was.id
    for (const n of numbers) {
      const said = was.until(/^(Tuned|Refused v) /)
      was.send(`v ${n.key} ${n.value}`)
      const text = await said
      if (!/^Tuned/.test(text)) {
        log({ from: id, kind: 'info', text: `${n.name} can't change as the game runs${text ? ` (${text.replace(/^Refused v \S+ \S+: /, '')})` : ''}, so it's built again` })
        return { error: 'refused' }
      }
    }
    const tick = tickOf(was.frames)
    const there = was.until(/^tick \d+ /)
    was.send(`g ${tick}`)
    was.send('d') // answered once the jump is done, in the same frame
    await there
    for (const n of numbers) n.x.written = n.value
    was.tune.texts = was.tune.next
    const took = (Date.now() - began) / 1000
    log({ from: id, kind: 'info', text: `Changed ${numbers.map((n) => `${n.name} to ${n.value}`).join(', ')} in ${Math.round(took * 1000)} ms: back at tick ${tick}` })
    tell({ id, state: 'playing', frames: was.frames, applied: { tick, took, tuned: numbers.map((n) => n.name) } })
    return { ok: true, tick, took, tuned: true }
  }
  async function apply(id, entry) {
    if (applying) { applying.again = true; return applying.done }
    const was = running
    if (!was?.app || was.id !== id) return { error: 'Only a game playing inside the editor takes changes as it runs' }
    const job = { again: false }
    applying = job
    job.done = (async () => {
      const mine = run, began = Date.now()
      const numbers = was.tune && numbersOnly(was.tune)
      if (numbers && !numbers.length) return { ok: true } // saved, but nothing in it changed
      if (numbers) {
        const tuned = await retune(was, numbers, began)
        if (tuned.ok || mine !== run || running !== was) return tuned
      }
      tell({ id, state: 'playing', frames: was.frames, applying: true })
      log({ from: id, kind: 'info', text: `The game changed: building it again while it plays` })
      const next = path.join(userData, 'play', `${id}-next`)
      fs.rmSync(next, { recursive: true, force: true })
      fs.mkdirSync(next, { recursive: true })
      const replay = replayOf(entry, id)
      const r = await molten(['build', '--target', id, entry, '-o', next, ...(fs.existsSync(replay) ? ['--replay', replay] : []), '--play'], id)
      if (mine !== run || running !== was) return { error: 'Stopped' }
      if (!r.ok) {
        for (const d of r.diagnostics ?? [{ message: why(r) }]) log({ from: id, kind: 'error', text: d.message, code: d.code, at: d.file ? `${path.basename(d.file)}${d.span?.line ? `:${d.span.line}` : ''}` : '' })
        log({ from: id, kind: 'error', text: 'Can\'t apply the change, so the game plays on as it was' })
        tell({ id, state: 'playing', frames: was.frames, applied: { error: why(r) } })
        return { error: why(r) }
      }
      // What's been played, and where: the new build takes the same tape to the same tick.
      const tape = path.join(userData, 'play', `${id}-resume.tape`)
      fs.rmSync(tape, { force: true })
      const saved = was.until(/^(Saved|Couldn't save) the tape/)
      was.send(`w ${tape}`)
      if (!/^Saved the tape/.test(await saved)) {
        log({ from: id, kind: 'error', text: 'Can\'t apply the change: the game didn\'t save its tape' })
        tell({ id, state: 'playing', frames: was.frames, applied: { error: 'the game didn\'t save its tape' } })
        return { error: 'no tape' }
      }
      const tick = tickOf(was.frames) // read once the tape is saved: a game that's playing has gone on meanwhile
      if (mine !== run || running !== was) return { error: 'Stopped' }
      running = null // the old game's exit isn't a stop
      was.stop()
      await was.exited
      const dir = path.join(userData, 'play', id)
      fs.rmSync(dir, { recursive: true, force: true })
      fs.renameSync(next, dir)
      const now = inEditor(id, path.join(dir, path.relative(next, r.rom)))
      if (now.error) { tell({ id, state: 'failed', message: now.error }); return now }
      now.tune = tunablesOf({ tunables: r.tunables && path.join(dir, path.relative(next, r.tunables)) }, entry)
      running = now
      // One at a time: the game reads a seek before a tape in the same frame, so it goes to the tick once the tape is in.
      // Paused first: a game that plays on records over the tape it just opened.
      const opened = now.until(/^(Opened|Couldn't open) the tape/, 30000)
      now.send('p 1')
      now.send(`l ${tape}`)
      if (!/^Opened/.test(await opened)) {
        log({ from: id, kind: 'error', text: 'The changed game started, but didn\'t take the tape: it plays from the start' })
        tell({ id, state: 'playing', frames: now.frames, applied: { error: 'the changed game didn\'t take the tape' } })
        return { error: 'no tape' }
      }
      now.send(`g ${tick}`)
      now.send(was.paused ? 'p 1' : 'p 0')
      const took = (Date.now() - began) / 1000
      log({ from: id, kind: 'info', text: `Applied the change in ${took.toFixed(1)} s: back at tick ${tick}` })
      tell({ id, state: 'playing', frames: now.frames, applied: { tick, took } })
      return { ok: true, tick, took }
    })()
    try { return await job.done } finally {
      applying = null
      if (job.again && running?.app) apply(id, entry) // changed again while building: once more, with the newest
    }
  }

  // Tapes of play, kept with the project so a run can be played again: a bug, a speedrun, a test.
  const tapeDir = () => path.join(project(), 'tapes')
  // A console's tapes are molten replays: they go where the game keeps its replays, so the gate proves them too.
  const replayDir = () => {
    try { const r = JSON.parse(fs.readFileSync(path.join(project(), 'molten.json'), 'utf8')).replays; if (typeof r === 'string') return path.join(project(), r) } catch {}
    return path.join(project(), 'replays')
  }
  const tapeFiles = () => [
    ...ls(tapeDir()).filter((f) => f.endsWith('.tape')).map((f) => ({ name: f.slice(0, -5), file: path.join(tapeDir(), f) })),
    ...ls(replayDir()).filter((f) => f.endsWith('.replay.json')).map((f) => ({ name: f.slice(0, -12), file: path.join(replayDir(), f) })),
  ]
  const ls = (dir) => { try { return fs.readdirSync(dir) } catch { return [] } }
  function tapes() {
    return tapeFiles().map((t) => ({ name: t.name, at: fs.statSync(t.file).mtimeMs })).sort((a, b) => b.at - a.at)
  }
  function saveTape() {
    if (!running?.send) return { error: 'Play inside the editor first' }
    const dir = running.pixel ? replayDir() : tapeDir()
    fs.mkdirSync(dir, { recursive: true })
    const d = new Date(), two = (n) => String(n).padStart(2, '0')
    const name = `${running.id} ${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())} ${two(d.getHours())}.${two(d.getMinutes())}.${two(d.getSeconds())}`
    running.send(`w ${path.join(dir, `${name}${running.pixel ? '.replay.json' : '.tape'}`)}`)
    return { ok: true, name }
  }
  function openTape(name) {
    if (!running?.send) return { error: 'Play inside the editor first' }
    const t = tapeFiles().find((x) => x.name === path.basename(name) && x.file.endsWith(running.pixel ? '.replay.json' : '.tape'))
    if (!t) return { error: `No tape called ${name} for this target` }
    running.send(`l ${t.file}`)
    return { ok: true }
  }

  // A moment worth coming back to: a saved tape and a tick on it, kept in tapes/moments.json by name.
  const momentsFile = () => path.join(tapeDir(), 'moments.json')
  const moments = () => { try { return JSON.parse(fs.readFileSync(momentsFile(), 'utf8')) } catch { return [] } }
  async function keepMoment() {
    if (!running?.until) return { error: 'Play inside the editor first' }
    const tick = tickOf(running.frames)
    const saved = running.until(/^(Saved|Couldn't save) the tape/)
    const s = saveTape()
    if (s.error) return s
    if (!/^Saved the tape/.test(await saved)) return { error: 'the game didn\'t save its tape' }
    const name = `${s.name} at tick ${tick}`
    fs.writeFileSync(momentsFile(), JSON.stringify([...moments().filter((m) => m.name !== name), { name, tape: s.name, tick }], null, 2) + '\n')
    return { ok: true, name }
  }
  /** Opens the moment's tape, paused, then goes to its tick once the tape is in. */
  async function openMoment(name) {
    const m = moments().find((x) => x.name === name)
    if (!m) return { error: `No moment called ${name}` }
    if (!running?.until) return { error: 'Play inside the editor first' }
    const opened = running.until(/^(Opened|Couldn't open) the tape/, 30000)
    running.send('p 1')
    const r = openTape(m.tape)
    if (r.error) return r
    if (!/^Opened/.test(await opened)) return { error: `the game didn't take the tape ${m.tape}` }
    running.send(`g ${m.tick}`)
    return { ok: true, tick: m.tick }
  }

  /** The target that plays inside the editor: the project's default if it can, else the first desktop one. */
  async function inEditorTarget() {
    if (process.platform !== 'darwin') return null
    const all = await targets()
    if (all.error) return null
    const fits = (t) => t.builder?.startsWith('desktop') && (t.ready || t.noBlock)
    return list.find((t) => t.id === read().default && fits({ ...t, ...all.targets.find((x) => x.id === t.id) })) ?? list.find((t) => fits({ ...t, ...all.targets.find((x) => x.id === t.id) })) ?? null
  }
  /** Plays the game's own replay in the viewport. */
  async function watch() {
    const t = await inEditorTarget()
    if (!t) return { error: 'No target here plays inside the editor. Press Play to run the game in its own window.' }
    return start(t.id, { replay: true })
  }
  /** Plays the game fresh in the viewport. */
  async function live() {
    const t = await inEditorTarget()
    if (!t) return { error: 'No target here plays inside the editor. Press Play to run the game in its own window.' }
    return start(t.id)
  }
  /** The project's default replay. */
  function defaultReplay() {
    const entry = entryFile(read())
    if (!entry) return null
    const f = replayOf(entry, read().default)
    return fs.existsSync(f) ? f : null
  }
  /** Every table and let at a frame of the game's replay, by `molten snapshot`. Near its end, unless a frame is asked for. */
  /** Each piece of the game against each machine, from `molten support`. */
  async function support() {
    const entry = entryFile(read())
    if (!entry) return { error: 'This project has no game yet.' }
    const r = await molten(['support', entry])
    if (!r.schema) return { error: why(r) }
    // Files come relative to the game; Source opens them by their whole path.
    const whole = (f) => (f && !path.isAbsolute(f) ? path.join(path.dirname(entry), f) : f)
    for (const row of r.rows ?? []) { row.file = whole(row.file); for (const c of Object.values(row.cells ?? {})) if (c.file) c.file = whole(c.file) }
    return r
  }
  async function snapshot(frame) {
    const replay = defaultReplay()
    if (!replay) return { error: 'This game has no replay yet. Play it and save a run to see what\'s in it.' }
    let at = frame
    if (at == null) { try { at = Math.min(Number(JSON.parse(fs.readFileSync(replay, 'utf8')).frames) || 60, 600) } catch { at = 60 } }
    const r = await molten(['snapshot', '--replay', replay, '--frame', String(at)])
    return r.tables ? { frame: r.frame, tick: r.tick, digest: r.digest, replay: path.basename(replay), tables: r.tables, lets: r.lets ?? {} } : { error: why(r) }
  }

  /** Points the project at another game, and forgets what the last one's sections said. */
  function openGame(entry) {
    write({ ...read(), own: false, entry })
    list = null
    return targets()
  }
  const forget = () => { list = null }
  const setPrivate = (dir) => { privateFolder = dir || ''; list = null }

  return { targets, art, set, start, stop, apply: () => (running?.app ? apply(running.id, entryFile(read())) : { error: 'Only a game playing inside the editor takes changes as it runs' }), watch, live, snapshot, support, defaultReplay, install, openGame, forget, setPrivate, privateDir, molten, moltenExe, manifest, moltenEnv, entryFile: () => entryFile(read()), keyOf, examples, devices: (fresh) => phones.devices(fresh), tapes, saveTape, openTape, moments, keepMoment, openMoment, input: (line) => running?.send?.(line), window: () => running?.window ?? null }
}

module.exports = { makePlay }
