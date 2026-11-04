// The KEEL Editor's Electron process. [private]
// Owns the window, the viewport process and the Core process. The renderer has Node so it can map readback frames.
const { app, BrowserWindow, Menu, dialog, ipcMain, screen, shell } = require('electron')
const { execFile, spawn } = require('node:child_process')
const run = require('node:util').promisify(execFile)
const net = require('node:net')
const os = require('node:os')
const path = require('node:path')
const fs = require('node:fs')
const { makePlay } = require('./play.cjs')
const { makeSetup, gameList } = require('./setup.cjs')
const { makeConfig } = require('./config.cjs')
const { makeProjects, nameOf } = require('./projects.cjs')
const { makeWork, defaultNotes } = require('./work.cjs')
const { makeLsp } = require('./lsp.cjs')

if (process.env.KEEL_E0_NO_SANDBOX === '1') app.commandLine.appendSwitch('no-sandbox') // containers only
const startedAt = Date.now()
const env = process.env
const root = path.join(__dirname, '..', 'e0') // viewport, native add-on and cursors come from the E0 build
const exe = process.platform === 'win32' ? 'keel-viewport.exe' : 'keel-viewport'
const viewportExe = env.KEEL_E0_VIEWPORT || path.join(__dirname, '..', 'viewport', 'build', process.platform === 'win32' ? 'Release' : '', exe)
const hidden = env.KEEL_E0_HIDE === '1'
// Linux runs the fallback path only, as E0 says.
const mode = env.KEEL_E0_VP_MODE || (process.platform === 'darwin' ? 'surface' : process.platform === 'win32' ? 'child' : 'readback')
let port = Number(env.KEEL_E0_PORT || 47100 + (process.pid % 2000) * 2)
const shm = path.join(os.tmpdir(), `keel-e0-frames-${process.pid}`)
if (env.KEEL_USER_DATA) app.setPath('userData', env.KEEL_USER_DATA) // tests get their own

let win, vpHost, popup, overlay, overlayAt, vp, sock, present, connected, killedAt = 0, buffer = ''
const waiting = new Map()
let rid = 0

const send = (msg) => { if (sock) sock.write(JSON.stringify(msg) + '\n') }
const ask = (msg) => new Promise((resolve) => {
  const id = ++rid
  waiting.set(id, resolve)
  send({ ...msg, rid: id })
})

const handle = (w) => String(w.getNativeWindowHandle().readBigUInt64LE())
const cursorFile = (name) => path.join(root, 'shared', 'cursors', name)
const floats = new Map() // torn-off windows by name
const useCursor = (name, x, y) => { if (present && settings.customCursors !== false) present.cursor(cursorFile(`${name}@3x.png`), x, y) }
const toUi = (channel, msg) => { if (win && !win.isDestroyed()) win.webContents.send(channel, msg) }

// Per-user settings. Project settings live in the project.
const settingsFile = () => path.join(app.getPath('userData'), 'settings.json')
let settings = {}
const loadSettings = () => { try { settings = JSON.parse(fs.readFileSync(settingsFile(), 'utf8')) } catch { settings = {} } }
function saveSettings(change) {
  settings = { ...settings, ...change }
  fs.mkdirSync(path.dirname(settingsFile()), { recursive: true })
  fs.writeFileSync(settingsFile(), JSON.stringify(settings, null, 2) + '\n')
}

// A system cursor over the native picture. The add-on can set an image but not clear one, so turning the
// setting off in a running app shows the system's own cross. A fresh start never sets one at all.
function applyCursors() {
  if (present) {
    if (settings.customCursors !== false) useCursor('cross', 16, 16)
    else present.cursor('', 0, 0)
  }
  if (mode === 'child' && vp) vp.kill() // the cursor is a start argument, and it comes straight back
}

function startViewport() {
  const args = ['--port', String(port), '--mode', mode]
  if (mode === 'readback') args.push('--shm', shm, '--size', '960x540')
  if (mode === 'child') {
    args.push('--parent', handle(vpHost || win))
    if (settings.customCursors !== false) args.push('--cursor', cursorFile('cross.cur'))
  }
  vp = spawn(viewportExe, args, { stdio: 'inherit' })
  vp.on('exit', () => {
    vp = null
    sock = null
    if (!app.isQuitting && (win || mode !== 'child')) { killedAt = Date.now(); setTimeout(startViewport, 30) }
  })
}

const server = net.createServer((s) => {
  sock = s
  s.setNoDelay(true)
  s.on('data', (d) => {
    buffer += d
    let at
    while ((at = buffer.indexOf('\n')) >= 0) {
      const line = buffer.slice(0, at)
      buffer = buffer.slice(at + 1)
      const msg = JSON.parse(line)
      if (msg.rid && waiting.has(msg.rid)) { waiting.get(msg.rid)(msg.result ?? { error: msg.error }); waiting.delete(msg.rid) }
      else if (msg.evt === 'hello' && present) present.bind(msg.surfaces, msg.width, msg.height)
      else if (msg.evt === 'pick') toUi('vp-pick', msg)
      else if (msg.evt === 'moved') moved(msg)
    }
  })
  s.on('error', () => {})
  loaded.clear()
  const ms = killedAt ? Date.now() - killedAt : 0
  killedAt = 0
  // The shell holds the scene, so a new viewport just gets it replayed.
  connected = { mode, reconnectMs: ms, shm: mode === 'readback' ? shm : null }
  toUi('vp-connected', connected)
})

// Molten's geometry. Each object with `art` names a recipe: `molten parts` builds it, and the viewport reads the files.
const moltenExe = env.KEEL_MOLTEN || path.join(__dirname, '..', '..', 'compiler', 'build', process.platform === 'win32' ? 'molten.exe' : 'molten')
const moltenFile = (name) => [path.join(core.project, name), path.join(__dirname, '..', '..', 'compiler', 'examples', name)].find((f) => fs.existsSync(f)) // the fixture borrows the compiler's ship
/** Runs a command in a process group of its own, and stops the whole group after `ms`, or when the app quits, so the
 *  compilers `molten parts` starts are never left behind. */
const groups = new Set()
function runGroup(exe, args, ms) {
  return new Promise((resolve, reject) => {
    const child = spawn(exe, args, { detached: process.platform !== 'win32', stdio: ['ignore', 'pipe', 'pipe'], windowsHide: true })
    let out = '', err = ''
    const stop = () => { try { if (process.platform === 'win32') child.kill(); else process.kill(-child.pid, 'SIGKILL') } catch {} }
    groups.add(stop)
    const late = setTimeout(() => { stop(); reject(new Error(`${path.basename(exe)} ${args[0]} took over ${ms / 1000} s and was stopped`)) }, ms)
    child.stdout.on('data', (d) => { out += d })
    child.stderr.on('data', (d) => { err += d })
    child.on('error', (e) => { clearTimeout(late); groups.delete(stop); reject(e) })
    child.on('exit', (code) => {
      clearTimeout(late)
      groups.delete(stop)
      if (code === 0) resolve(out)
      else reject(new Error(err.trim().split('\n')[0] || `${path.basename(exe)} ${args[0]} failed`))
    })
  })
}
app.on('will-quit', () => { for (const stop of groups) stop() })
const loaded = new Set()
const loading = new Map() // key -> the one load under way, so a reconnect waits for it rather than starting another
function loadAsset(art) {
  const args = Object.entries(art).filter(([k]) => k !== 'file' && k !== 'recipe')
  const prefix = `${art.recipe}(${args.map(([k, v]) => `${k}: ${v}`).join(', ')})`
  const key = prefix.replace(/[^a-z0-9]+/gi, '-')
  if (loaded.has(key)) return Promise.resolve(key)
  if (!loading.has(key)) loading.set(key, buildAsset(art, args, prefix, key).finally(() => loading.delete(key)))
  return loading.get(key)
}
async function buildAsset(art, args, prefix, key) {
  const dir = path.join(core.project, '.keel', 'local', 'assets'), bin = path.join(dir, `${key}.art`), list = path.join(dir, `${key}.txt`)
  fs.mkdirSync(dir, { recursive: true })
  // `molten parts` needs a C++ compiler at hand. Where there's none, use what the project baked on a machine that has one.
  const baked = path.join(core.project, 'baked', key)
  let parts
  if (fs.existsSync(moltenExe) && process.platform === 'darwin') {
    const file = moltenFile(art.file)
    if (!file) throw new Error(`no Molten file ${art.file}`)
    const stdout = await runGroup(moltenExe, ['parts', art.recipe, file, ...args.flatMap(([k, v]) => [`--${k}`, String(v)]), '--json', '--art', bin], 60000)
    parts = JSON.parse(stdout)
  } else {
    if (!fs.existsSync(`${baked}.art`)) throw new Error(`${key} isn't baked for this machine`)
    fs.copyFileSync(`${baked}.art`, bin)
    parts = JSON.parse(fs.readFileSync(`${baked}.json`, 'utf8'))
  }
  const lines = [['asset', key, prefix, bin], ...(parts.colours ? [['colours', ...parts.colours]] : []), ...parts.parts.map((r) => ['part', r.number, r.path])]
  fs.writeFileSync(list, lines.map((l) => l.join('\t')).join('\n') + '\n')
  const r = await ask({ cmd: 'asset.load', file: list })
  if (r?.error) throw new Error(r.error)
  loaded.add(key)
  return key
}
/** A shape node (packages/shapes' model), meshed by the viewport's own keel_shapes: nothing to prepare on disk. */
async function loadShape(node) {
  const key = `shape-${require('node:crypto').createHash('sha256').update(JSON.stringify(node)).digest('hex').slice(0, 16)}`
  if (loaded.has(key)) return key
  const r = await ask({ cmd: 'asset.shape', key, node })
  if (r?.error) throw new Error(r.error)
  loaded.add(key)
  return key
}
// The scene as the viewport sees it. A group's members are `id[n]`, one for each of its places.
ipcMain.handle('vp-scene', async (_e, objects) => {
  if (!sock) return null
  try {
    send({ cmd: 'object.clear' })
    const failed = []
    for (const [id, o] of Object.entries(objects)) {
      if (!o.art && !o.shape) continue
      let key
      try { key = o.shape ? await loadShape(o.shape) : await loadAsset(o.art) } catch (e) { if (!o.shape) throw e; failed.push(`${id}: ${e.message}`); continue } // one bad shape leaves the rest drawn
      const places = o.places ?? [o.pos ?? [0, 0, 0]]
      places.forEach((p, i) => send({ cmd: 'object.set', id: o.places ? `${id}[${i}]` : id, key, x: p[0], y: p[1], z: p[2], yaw: o.yaw ?? 0, scale: o.scale ?? 1 }))
    }
    return failed.length ? { error: failed.join('; ') } : true
  } catch (e) { return { error: e.message } }
})
// A handle was dragged: an edit like any other, so it can be undone.
function moved({ id, pos }) {
  const m = /^(.*)\[(\d+)\]$/.exec(id)
  coreCall('op.set', { path: m ? `objects/${m[1]}/places/${m[2]}` : `objects/${id}/pos`, value: pos, label: `Move ${id}` }).catch((e) => toUi('vp-error', e.message))
}

// Core. One per open project, reached over local TCP. See docs/editor/PROTOCOL.md.
const repo = path.join(__dirname, '..')
const coreExe = env.KEEL_CORE || path.join(repo, 'core', 'build', process.platform === 'win32' ? 'Release' : '', process.platform === 'win32' ? 'keel-core.exe' : 'keel-core')
const core = { project: '', child: null, owned: false, sock: null, up: false, head: 0, error: '', fails: 0, run: 0, id: 0, text: '' }
const calls = new Map()

const coreView = () => ({ up: core.up, project: core.project, ...(core.project ? nameOf(core.project) : { name: '', title: '', molten: false }), head: core.head, error: core.error })
function coreChanged() {
  const v = coreView()
  if (win && !win.isDestroyed()) win.setTitle(v.title ? `${v.title} — KEEL Editor` : 'KEEL Editor')
  toUi('core-state', v)
}
const alive = (pid) => { try { process.kill(pid, 0); return true } catch (e) { return e.code === 'EPERM' } }
const coreFile = (dir) => { try { return JSON.parse(fs.readFileSync(path.join(dir, '.keel', 'local', 'core.json'), 'utf8')) } catch { return null } }

/** The project to start in: the one asked for, else the last one. None leaves the start screen up. */
function firstProject() {
  if (env.KEEL_PROJECT) return path.resolve(env.KEEL_PROJECT)
  if (settings.lastProject && fs.existsSync(settings.lastProject)) return settings.lastProject
  return ''
}

function coreCall(method, params = {}) {
  return new Promise((resolve, reject) => {
    if (!core.sock) { reject(Object.assign(new Error('Core is not running'), { code: 'core_down' })); return }
    const id = ++core.id
    calls.set(id, { resolve, reject })
    core.sock.write(JSON.stringify({ jsonrpc: '2.0', id, method, params }) + '\n')
  })
}

function coreLine(line) {
  const m = JSON.parse(line)
  if (m.method) { toUi('core-event', { method: m.method, params: m.params }); return }
  const c = calls.get(m.id)
  if (!c) return
  calls.delete(m.id)
  if (m.error) c.reject(Object.assign(new Error(m.error.message), { code: m.error.data?.code ?? 'core_error' }))
  else c.resolve(m.result)
}

function connectCore(info, run) {
  return new Promise((resolve, reject) => {
    const s = net.connect(info.port, '127.0.0.1')
    let said = false
    s.setNoDelay(true)
    s.once('error', (e) => { if (!said) reject(e) })
    s.once('connect', () => {
      core.sock = s
      core.text = ''
      s.on('data', (d) => {
        core.text += d
        let at
        while ((at = core.text.indexOf('\n')) >= 0) {
          const line = core.text.slice(0, at)
          core.text = core.text.slice(at + 1)
          coreLine(line)
        }
      })
      s.on('close', () => { if (core.sock === s) { core.sock = null; coreLost(run) } })
      s.on('error', () => {})
      coreCall('session.hello', { token: info.token, actor: 'you', client: 'shell' }).then((r) => {
        said = true
        core.head = r.head
        resolve()
      }, reject)
    })
  })
}

/** A game with no scene of its own opens playing its replay in the viewport, so it shows what it is. */
const watchOnOpen = (dir) => !!dir && env.KEEL_WATCH_ON_OPEN !== '0' && !fs.existsSync(path.join(dir, 'scene.json')) && !!play.defaultReplay()

async function openCore(dir) {
  const run = ++core.run
  core.project = dir
  play.targets().then((r) => toUi('play-list', r), () => {}) // Targets reads the new project's game
  if (watchOnOpen(dir)) play.watch().then((r) => { if (r?.error && core.project === dir) toUi('play-state', { id: '', state: 'failed', message: r.error }) }, () => {})
  if (!dir) { core.up = false; core.error = ''; coreChanged(); return }
  core.up = false
  core.error = ''
  coreChanged()
  try {
    const was = coreFile(dir)
    let attached = false
    // A Core may already be serving this project, such as one a CLI user started.
    if (was && alive(was.pid)) { try { await connectCore(was, run); attached = true } catch { core.sock?.destroy() } }
    if (!attached) {
      if (!fs.existsSync(coreExe)) throw new Error(`Core isn't built: ${coreExe}`)
      if (!fs.existsSync(dir)) throw new Error(`No project at ${dir}`)
      const child = spawn(coreExe, ['--project', dir], { stdio: ['ignore', 'ignore', 'inherit'], detached: true, windowsHide: true }) // outlives a crash of this window
      core.child = child
      core.owned = true
      child.on('error', () => {})
      child.on('exit', () => {
        if (core.child === child) core.child = null
        coreLost(run)
      })
      const end = Date.now() + 8000
      let info
      while (!((info = coreFile(dir)) && info.pid === child.pid)) {
        if (run !== core.run) return
        if (Date.now() > end || child.exitCode !== null) throw new Error('Core did not start')
        await new Promise((r) => setTimeout(r, 15))
      }
      await connectCore(info, run)
    } else core.owned = false
    if (run !== core.run) return
    core.up = true
    core.fails = 0
    coreChanged()
  } catch (e) {
    if (run !== core.run) return
    core.error = e.message
    coreLost(run)
  }
}

/** Core died or never came up. The UI stays, and Core comes back. */
function coreLost(run) {
  if (run !== core.run || app.isQuitting) return
  core.run++ // only one restart per loss
  core.up = false
  for (const c of calls.values()) c.reject(Object.assign(new Error('Core stopped'), { code: 'core_down' }))
  calls.clear()
  core.sock?.destroy()
  core.sock = null
  core.child?.kill()
  coreChanged()
  const wait = Math.min(2000, 60 * 2 ** core.fails++)
  const next = core.run
  setTimeout(() => { if (next === core.run && !app.isQuitting) openCore(core.project) }, wait)
}

/** Stops only a Core this app started: one that was already running stays for whoever started it. */
async function stopCore() {
  core.run++
  core.up = false
  const child = core.owned ? core.child : null
  if (child) {
    const gone = new Promise((r) => child.once('exit', r))
    coreCall('core.shutdown').catch(() => {})
    const late = setTimeout(() => child.kill(), 1500)
    await gone
    clearTimeout(late)
  }
  core.sock?.destroy()
  core.sock = null
  core.child = null
}

ipcMain.handle('core', async (_e, method, params) => {
  try { return { result: await coreCall(method, params) } }
  catch (e) { return { error: { code: e.code ?? 'core_error', message: e.message } } }
})
ipcMain.handle('core-state', () => coreView())

// Live play: the Play button and its target list.
const play = makePlay({
  BrowserWindow, moltenExe, examples: path.join(__dirname, '..', '..', 'compiler', 'examples'), userData: app.getPath('userData'),
  project: () => core.project, tell: (m) => toUi('play-state', m), log: (m) => toUi('play-log', { ...m, t: Date.now() }),
})
const setup = makeSetup({ play, userData: app.getPath('userData') })
const config = makeConfig({ play })
const projects = makeProjects({ play, settings: () => settings, saveSettings })
// The code view's language server: Molten's own diagnostics, hover, outline and definitions.
const lsp = makeLsp({ exe: () => play.moltenExe, env: () => play.moltenEnv(), modulePaths: () => play.moltenEnv().MOLTEN_PATH.split(path.delimiter), tell: (d) => toUi('lsp-diagnostics', d) })
const lspFile = (file) => setup.source(file).file ? file : null // the game's own files only
ipcMain.handle('lsp-check', async (_e, file) => { try { return lspFile(file) ? { diagnostics: await lsp.check(file) } : { error: 'Not a file of this game' } } catch (e) { return { error: e.message } } })
ipcMain.handle('lsp-hover', async (_e, file, line, col) => { try { return lspFile(file) ? await lsp.hover(file, line, col) : null } catch { return null } })
ipcMain.handle('lsp-symbols', async (_e, file) => { try { return lspFile(file) ? await lsp.symbols(file) : [] } catch { return [] } })
ipcMain.handle('lsp-definition', async (_e, file, line, col) => { try { return lspFile(file) ? await lsp.definition(file, line, col) : null } catch { return null } })
app.on('will-quit', () => lsp.stop())
// The Work view reads KEEL's own repo and the sessions' notes. Developer mode only.
const work = makeWork({ repo: env.KEEL_WORK_REPO || path.join(__dirname, '..', '..'), notesRoot: () => settings.notesDir || defaultNotes() })
ipcMain.handle('work-branches', () => work.branches())
ipcMain.handle('work-branch', (_e, name) => work.branch(name))
ipcMain.handle('work-stills', (_e, folder) => work.stills(folder))
ipcMain.handle('work-notes-pick', async () => {
  const r = await dialog.showOpenDialog(win, { title: 'Where are the notes?', properties: ['openDirectory'] })
  if (r.canceled) return null
  saveSettings({ notesDir: r.filePaths[0] })
  return r.filePaths[0]
})
ipcMain.on('work-open', (_e, file) => { if (/\.(md|png|jpe?g|gif|webp)$/i.test(file ?? '') && path.resolve(file).startsWith(path.resolve(settings.notesDir || defaultNotes()))) shell.openPath(file) })
ipcMain.handle('play-targets', () => play.targets())
// The game this project plays, and the ones it could.
ipcMain.handle('game-list', async () => ({ ...(await gameList({ play, projects, recent: settings.recentGames })), current: (await play.targets()).entry ?? null }))
ipcMain.handle('game-open', async (_e, entry) => {
  if (!entry.startsWith('@')) saveSettings({ recentGames: [entry, ...(settings.recentGames ?? []).filter((e) => e !== entry)].slice(0, 8) })
  const r = await play.openGame(entry)
  toUi('play-list', r)
  return r
})
ipcMain.handle('game-pick-file', async () => {
  const r = await dialog.showOpenDialog(win, { title: 'Open a game', filters: [{ name: 'Molten', extensions: ['mol'] }], properties: ['openFile'] })
  return r.canceled ? null : r.filePaths[0]
})
ipcMain.handle('game-private-pick', async () => {
  const r = await dialog.showOpenDialog(win, { title: 'Where is the private repo?', properties: ['openDirectory'] })
  if (r.canceled) return null
  saveSettings({ privateDir: r.filePaths[0] })
  play.setPrivate(r.filePaths[0])
  return r.filePaths[0]
})
// Target setup: each layer, an edit tried on a copy, then written.
ipcMain.handle('setup-layers', (_e, id) => setup.layers(id))
ipcMain.handle('setup-preview', (_e, id, change) => setup.preview(id, change))
ipcMain.handle('setup-apply', async (_e, token) => { const r = setup.apply(token); if (r.ok) toUi('play-list', await play.targets()); return r })
ipcMain.handle('setup-fit', (_e, id, token) => setup.fit(id, token))
ipcMain.handle('setup-covers', (_e, scope, id) => setup.covers(scope, id))
ipcMain.handle('setup-pipelines', () => setup.pipelines())
// The game's own settings: deterministic or not, and the weight a piece with no word takes, for the game and per target.
ipcMain.handle('game-config', () => config.read())
ipcMain.handle('game-config-set', async (_e, change) => {
  const r = await config.set(change)
  if (!r.refused && !r.error) toUi('play-list', await play.targets())
  return r
})
ipcMain.handle('setup-source', (_e, file) => setup.source(file))
ipcMain.on('setup-reveal', (_e, file) => { if (/\.(json|mol)$/.test(file ?? '')) shell.showItemInFolder(file) })
ipcMain.handle('play-set', async (_e, change) => { const r = await play.set(change); toUi('play-list', r); return r })
ipcMain.handle('play-start', (_e, id, how) => play.start(id, how))
ipcMain.handle('play-watch', () => play.watch())
ipcMain.handle('play-live', () => play.live())
ipcMain.handle('game-snapshot', (_e, frame) => play.snapshot(frame))
ipcMain.handle('game-support', () => play.support())
ipcMain.on('play-input', (_e, line) => play.input(line))
ipcMain.handle('play-stop', () => play.stop())
ipcMain.handle('play-apply', () => play.apply())
ipcMain.handle('play-devices', (_e, fresh) => play.devices(fresh))
ipcMain.handle('play-install', async (_e, id) => { const r = await play.install(id); toUi('play-list', await play.targets()); return r })
ipcMain.handle('art-get', (_e, id) => play.art(id))
// Opens the folder a target's owner files go in: the one Molten names, made if it isn't there yet.
ipcMain.handle('tester-folder-open', async (_e, id, file) => {
  const t = (await play.targets()).targets?.find((x) => x.id === id)
  if (!t?.testerFolder || !t.testerFiles.some((f) => f.file === file)) return false
  const folder = path.dirname(path.join(t.testerFolder, file))
  fs.mkdirSync(folder, { recursive: true })
  return shell.openPath(folder)
})
ipcMain.handle('play-tapes', () => play.tapes())
ipcMain.handle('play-tape-save', () => play.saveTape())
ipcMain.handle('play-tape-open', (_e, name) => play.openTape(name))
ipcMain.handle('play-moments', () => play.moments())
ipcMain.handle('play-moment-keep', () => play.keepMoment())
ipcMain.handle('play-moment-open', (_e, name) => play.openMoment(name))
ipcMain.handle('core-pid', () => coreFile(core.project)?.pid)
// Chooses a project folder with the system's own dialog.
ipcMain.handle('project-pick', async () => {
  const r = await dialog.showOpenDialog(win, { title: 'Open project', properties: ['openDirectory', 'createDirectory'] })
  if (r.canceled || !r.filePaths[0]) return null
  return { dir: r.filePaths[0], scene: fs.existsSync(path.join(r.filePaths[0], 'scene.json')), molten: fs.existsSync(path.join(r.filePaths[0], 'molten.json')) }
})
// The start screen: projects opened lately, and the examples to start from.
ipcMain.handle('project-recent', () => projects.recent())
ipcMain.handle('project-examples', () => projects.examples())
ipcMain.handle('project-info', () => projects.info(core.project))
// Where a new project goes, with the system's own dialog.
ipcMain.handle('project-new-pick', async (_e, name) => {
  const r = await dialog.showSaveDialog(win, { title: 'New project', buttonLabel: 'Create', defaultPath: path.join(app.getPath('documents'), 'KEEL', name || 'my-game'), properties: ['createDirectory', 'showOverwriteConfirmation'] })
  return r.canceled || !r.filePath ? null : r.filePath
})
// Makes the project, then opens it.
ipcMain.handle('project-new', async (_e, want) => {
  const r = await projects.make(want)
  if (r.error) return r
  await stopCore()
  projects.remember(r.dir)
  await openCore(r.dir)
  return r
})
// Back to the start screen. The next launch starts there too.
ipcMain.handle('project-close', async () => {
  await stopCore()
  saveSettings({ lastProject: '' })
  await openCore('')
})
// Saves a copy with the system's own dialog and carries on in it. Core's own files stay behind, so the copy starts a fresh log.
ipcMain.handle('project-save-as', async () => {
  if (!core.project) return null
  const r = await dialog.showSaveDialog(win, { title: 'Save project as', defaultPath: `${core.project} copy`, properties: ['createDirectory', 'showOverwriteConfirmation'] })
  if (r.canceled || !r.filePath) return null
  if (fs.existsSync(r.filePath)) return { error: `${path.basename(r.filePath)} already exists. Pick a new name.` }
  const from = core.project, local = path.join(from, '.keel', 'local')
  await stopCore()
  try { fs.cpSync(from, r.filePath, { recursive: true, filter: (f) => f !== local }) }
  catch (e) { await openCore(from); return { error: e.message } }
  projects.remember(r.filePath)
  await openCore(r.filePath)
  return { dir: r.filePath }
})
ipcMain.handle('project-open', async (_e, dir) => {
  await stopCore()
  projects.remember(dir)
  await openCore(dir)
})
ipcMain.on('project-reveal', () => {
  if (!core.project) return
  const scene = path.join(core.project, 'scene.json')
  if (fs.existsSync(scene)) shell.showItemInFolder(scene)
  else shell.openPath(core.project)
})
// KEEL_DEVELOPER=1 or 0 overrides the setting, for tests and for whoever works on the engine.
ipcMain.on('settings-get', (e) => { e.returnValue = { ...settings, developer: env.KEEL_DEVELOPER ? env.KEEL_DEVELOPER === '1' : settings.developer === true } })
ipcMain.on('settings-set', (_e, change) => {
  const cursors = 'customCursors' in change && change.customCursors !== (settings.customCursors !== false)
  saveSettings(change)
  if (cursors) applyCursors()
})

// A bare menu until the renderer sends its action table, so the system's own items work from the first moment.
const startMenu = () => Menu.setApplicationMenu(Menu.buildFromTemplate([{ role: process.platform === 'darwin' ? 'appMenu' : 'fileMenu' }, { role: 'editMenu' }, { role: 'windowMenu' }]))
const command = (id) => { if (win) toUi('command', id); else createWindow() }
// The menus are built from the action table in src/actions.ts, which also feeds tooltips and the palette.
ipcMain.on('menu-set', (_e, template) => {
  const wire = (i) => ({ ...i, ...(i.id && !i.role ? { click: () => command(i.id) } : {}), ...(i.submenu ? { submenu: i.submenu.map(wire) } : {}) })
  Menu.setApplicationMenu(Menu.buildFromTemplate(template.map(wire)))
})

function createWindow() {
  const reopened = !!present
  const opts = { nodeIntegration: true, contextIsolation: false, backgroundThrottling: false }
  win = new BrowserWindow({
    width: 1440, height: 900, show: false, backgroundColor: '#0c0d10', title: 'KEEL Editor',
    // Mac and Windows draw their own controls over our top bar. Linux keeps the desktop's title bar, since users can move those controls.
    ...(process.platform === 'darwin' ? { titleBarStyle: 'hiddenInset', trafficLightPosition: { x: 10, y: 8 } } : process.platform === 'win32' ? { titleBarStyle: 'hidden', titleBarOverlay: { color: '#08090b', symbolColor: '#a0a6b1', height: 28 } } : {}),
    webPreferences: opts,
  })
  // Torn-off panels are real windows on this same page, so they keep their state.
  win.webContents.setWindowOpenHandler((d) => ({
    action: 'allow',
    overrideBrowserWindowOptions: d.frameName.startsWith('popover')
      ? { parent: win, frame: false, resizable: false, skipTaskbar: true, backgroundColor: '#15171b', webPreferences: opts }
      : { parent: win, frame: false, backgroundColor: '#15171b', minWidth: 220, minHeight: 160, webPreferences: opts },
  }))
  win.webContents.on('did-create-window', (w, d) => {
    floats.set(d.frameName, w)
    w.on('closed', () => {
      floats.delete(d.frameName)
      if (vpHost === w) vpHost = win
    })
  })
  win.on('closed', () => {
    win = null
    vpHost = null
    popup = null
    overlay = null
  })
  win.loadFile(path.join(__dirname, 'dist', 'index.html'))
  win.once('ready-to-show', () => {
    if (!hidden) env.KEEL_E0_NOFOCUS === '1' ? win.showInactive() : win.show()
    if (present && reopened) present.host(win.getNativeWindowHandle())
  })
}

app.whenReady().then(() => {
  loadSettings()
  play.setPrivate(settings.privateDir)
  startMenu()
  openCore(firstProject())
  createWindow()
  ipcMain.once('ui-ready', (e, at) => {
    if (env.KEEL_E0_STARTLOG) fs.appendFileSync(env.KEEL_E0_STARTLOG, JSON.stringify({ ms: Date.now() - Number(env.KEEL_E0_T0 || startedAt) }) + '\n')
    if (env.KEEL_E0_QUIT_AFTER_READY === '1') { app.isQuitting = true; app.quit() }
  })
  // Windows reserves whole port ranges for Hyper-V and WSL, so a busy or refused port means try the next pair.
  server.on('error', () => { port += 2; server.listen(port, '127.0.0.1') })
  server.on('listening', () => {
    if (mode === 'surface') {
      present = require(path.join(root, 'build', 'electron', 'e0_present.node'))
      present.start(win.getNativeWindowHandle(), port + 1)
      useCursor('cross', 16, 16)
    }
    startViewport()
  })
  server.listen(port, '127.0.0.1')
})
// Mac keeps the app when its last window closes, and the Dock icon brings a window back.
app.on('activate', () => { if (!win && app.isReady()) createWindow() })

ipcMain.handle('vp', (_e, msg) => ask(msg))
// Systems without a menu bar get these from the buttons in the window's own top bar.
ipcMain.on('menu-open', (_e, m) => {
  Menu.getApplicationMenu().items.find((i) => i.label === m.label)?.submenu.popup({ window: win, x: Math.round(m.x), y: Math.round(m.y) })
})
ipcMain.on('vp-send', (_e, msg) => send(msg))
ipcMain.on('vp-rect', (_e, r) => {
  if (env.KEEL_VP_PROBE) console.log('vp-rect', r.x, r.y, r.w, r.h) // where the lag gate looks
  if (present) present.rect(r.x, r.y, r.w, r.h)
  const on = vpHost || win
  if (on) send({ cmd: 'view.rect', ...r, scale: screen.getDisplayMatching(on.getBounds()).scaleFactor })
})
// The picture follows its panel into a torn-off window.
ipcMain.on('vp-host', (_e, name) => {
  vpHost = (name && floats.get(name)) || win
  if (present) present.host(vpHost.getNativeWindowHandle())
  if (mode === 'child') send({ cmd: 'view.parent', hwnd: handle(vpHost) })
})
ipcMain.on('float-move', (_e, m) => floats.get(m.name)?.setPosition(Math.round(m.x), Math.round(m.y)))
ipcMain.handle('vp-rect-sync', (_e, r) => { if (present) present.rect(r.x, r.y, r.w, r.h); return true })
ipcMain.handle('vp-pid', () => vp?.pid)
ipcMain.handle('vp-state', () => (sock ? connected : null))
ipcMain.handle('frame-intervals', () => (present ? present.drain() : []))
ipcMain.handle('memory', () => app.getAppMetrics().map((m) => ({ type: m.type, kb: m.memory.workingSetSize })))

// Menus that cross the viewport are small windows, because HTML can't sit above a live surface.
ipcMain.on('popup-open', (_e, at) => {
  if (popup) { popup.close(); return }
  popup = new BrowserWindow({
    parent: win, x: Math.round(win.getContentBounds().x + at.x), y: Math.round(win.getContentBounds().y + at.y), width: 140, height: 76,
    frame: false, resizable: false, show: false, hasShadow: true, skipTaskbar: true,
    webPreferences: { nodeIntegration: true, contextIsolation: false },
  })
  popup.loadFile(path.join(__dirname, 'popup.html'))
  popup.once('ready-to-show', () => popup.showInactive())
  popup.on('blur', () => popup?.close())
  popup.on('closed', () => { popup = null; toUi('popup-closed') })
})
ipcMain.on('popup-pick', (_e, value) => { toUi('popup-pick', value); popup?.close() })

// Drop zones must show over the viewport, so they're drawn in a clear window that lets the mouse through.
function dockOverlay() {
  overlay = new BrowserWindow({
    parent: win, frame: false, transparent: true, hasShadow: false, focusable: false, resizable: false, show: false, skipTaskbar: true, enableLargerThanScreen: true,
    webPreferences: { nodeIntegration: true, contextIsolation: false },
  })
  overlay.setIgnoreMouseEvents(true)
  overlay.loadFile(path.join(__dirname, 'overlay.html'))
  overlay.on('closed', () => { overlay = null })
}
ipcMain.on('dock-drag-start', (e) => {
  const c = win.getContentBounds()
  e.returnValue = { x: c.x, y: c.y }
  useCursor('dock', 15, 14)
  if (hidden) return
  if (!overlay) dockOverlay()
  overlayAt = screen.getDisplayNearestPoint(screen.getCursorScreenPoint()).bounds
  overlay.setBounds(overlayAt)
  overlay.showInactive()
  overlay.moveTop()
  // Coordinates arrive relative to the main window, the overlay covers the screen.
  overlayAt = { x: c.x - overlayAt.x, y: c.y - overlayAt.y }
})
ipcMain.on('dock-drag', (_e, m) => {
  if (!overlay || hidden) return
  const o = overlayAt
  overlay.webContents.send('dock-paint', { label: m.label, loose: m.loose, x: m.x + o.x, y: m.y + o.y, rect: m.rect && { ...m.rect, x: m.rect.x + o.x, y: m.rect.y + o.y } })
})
ipcMain.on('dock-drag-end', () => {
  useCursor('cross', 16, 16)
  if (!overlay) return
  overlay.webContents.send('dock-clear')
  overlay.hide()
})

// Tests can ask for Mac's rule while hidden with KEEL_KEEP_RUNNING.
app.on('window-all-closed', () => { if (process.platform !== 'darwin' || (hidden && env.KEEL_KEEP_RUNNING !== '1')) app.quit() })

/** Saves what the renderer hasn't yet, then stops Core so it flushes before the app goes. */
let finished = false
async function finish() {
  if (win && !win.isDestroyed()) {
    await Promise.race([new Promise((r) => { ipcMain.once('flushed', r); toUi('flush') }), new Promise((r) => setTimeout(r, 500))])
  }
  await stopCore()
}
app.on('before-quit', (e) => {
  app.isQuitting = true
  vp?.kill()
  play.stop()
  try { fs.rmSync(shm, { force: true }) } catch {}
  if (finished) return
  e.preventDefault()
  finish().finally(() => {
    finished = true
    app.quit()
    setTimeout(() => app.exit(0), 3000).unref() // everything's saved by now, so nothing may hold the quit up
  })
})
