// Electron arm of the E0 look test. [private]
// Owns the window and the viewport process. Spike only: the renderer gets Node so it can map readback frames.
const { app, BrowserWindow, Menu, ipcMain, screen } = require('electron')
const { spawn } = require('node:child_process')
const net = require('node:net')
const os = require('node:os')
const path = require('node:path')
const fs = require('node:fs')

if (process.env.KEEL_E0_NO_SANDBOX === '1') app.commandLine.appendSwitch('no-sandbox') // containers only
const startedAt = Date.now()
const env = process.env
const root = path.join(__dirname, '..', 'e0') // viewport, native add-on and cursors come from the E0 build
const exe = process.platform === 'win32' ? 'keel-e0-viewport.exe' : 'keel-e0-viewport'
const viewportExe = env.KEEL_E0_VIEWPORT || path.join(root, 'build', 'viewport', process.platform === 'win32' ? 'Release' : '', exe)
const hidden = env.KEEL_E0_HIDE === '1'
// Linux runs the fallback path only, as E0 says.
const mode = env.KEEL_E0_VP_MODE || (process.platform === 'darwin' ? 'surface' : process.platform === 'win32' ? 'child' : 'readback')
let port = Number(env.KEEL_E0_PORT || 47100 + (process.pid % 2000) * 2)
const shm = path.join(os.tmpdir(), `keel-e0-frames-${process.pid}`)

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
const useCursor = (name, x, y) => { if (present) present.cursor(cursorFile(`${name}@3x.png`), x, y) }

function startViewport() {
  const args = ['--port', String(port), '--mode', mode]
  if (mode === 'readback') args.push('--shm', shm, '--size', '960x540')
  if (mode === 'child') args.push('--parent', handle(vpHost || win), '--cursor', cursorFile('cross.cur'))
  if (env.KEEL_E0_PLANT_BUG === '1') args.push('--plant-bug')
  vp = spawn(viewportExe, args, { stdio: 'inherit' })
  vp.on('exit', () => {
    vp = null
    sock = null
    if (!app.isQuitting) { killedAt = Date.now(); setTimeout(startViewport, 30) }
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
    }
  })
  s.on('error', () => {})
  const ms = killedAt ? Date.now() - killedAt : 0
  killedAt = 0
  // The shell holds the scene, so a new viewport just gets it replayed.
  connected = { mode, reconnectMs: ms, shm: mode === 'readback' ? shm : null }
  win.webContents.send('vp-connected', connected)
})

function menu() {
  const mac = process.platform === 'darwin'
  const act = (name) => () => win.webContents.send('command', name)
  Menu.setApplicationMenu(Menu.buildFromTemplate([
    ...(mac ? [{ label: 'KEEL', submenu: [{ role: 'about' }, { type: 'separator' }, { label: 'Settings…', accelerator: 'Cmd+,', click: act('settings') }, { type: 'separator' }, { role: 'quit' }] }] : []),
    { label: 'File', submenu: mac ? [{ role: 'close' }] : [{ label: 'Settings', accelerator: 'Ctrl+,', click: act('settings') }, { role: 'quit' }] },
    { label: 'Edit', submenu: [
      { label: 'Undo', accelerator: 'CmdOrCtrl+Z', click: act('undo') },
      { label: 'Redo', accelerator: mac ? 'Cmd+Shift+Z' : 'Ctrl+Y', click: act('redo') },
    ] },
    { label: 'Scene', submenu: [{ label: 'Toggle overlay', accelerator: 'CmdOrCtrl+O', click: act('overlay') }] },
    { label: 'Build', submenu: [{ label: 'Play', click: act('play') }, { label: 'Run affected tests', click: act('tests') }] },
    { label: 'Agents', submenu: [{ label: 'Open agents', click: act('agents') }] },
    { label: 'Window', submenu: [{ role: 'minimize' }, { role: 'togglefullscreen' }] },
    { label: 'Help', submenu: [{ label: 'Plan', click: act('plan') }] },
  ]))
}

app.whenReady().then(() => {
  menu()
  win = new BrowserWindow({
    width: 1440, height: 900, show: false, backgroundColor: '#0c0d10', title: 'KEEL Editor',
    ...(process.platform === 'darwin' ? { titleBarStyle: 'hiddenInset', trafficLightPosition: { x: 10, y: 8 } } : process.platform === 'win32' ? { titleBarStyle: 'hidden', titleBarOverlay: { color: '#08090b', symbolColor: '#a0a6b1', height: 28 } } : {}),
    webPreferences: { nodeIntegration: true, contextIsolation: false, backgroundThrottling: false },
  })
  // Torn-off panels are real windows on this same page, so they keep their state.
  win.webContents.setWindowOpenHandler(() => ({
    action: 'allow',
    overrideBrowserWindowOptions: { parent: win, frame: false, backgroundColor: '#15171b', minWidth: 220, minHeight: 160, webPreferences: { nodeIntegration: true, contextIsolation: false, backgroundThrottling: false } },
  }))
  win.webContents.on('did-create-window', (w, d) => {
    floats.set(d.frameName, w)
    w.on('closed', () => {
      floats.delete(d.frameName)
      if (vpHost === w) vpHost = win
    })
  })
  win.loadFile(path.join(__dirname, 'dist', 'index.html'))
  win.once('ready-to-show', () => { if (!hidden) env.KEEL_E0_NOFOCUS === '1' ? win.showInactive() : win.show() })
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

ipcMain.handle('vp', (_e, msg) => ask(msg))
// Systems without a menu bar get these from the buttons in the window's own top bar.
ipcMain.on('menu-open', (_e, m) => {
  Menu.getApplicationMenu().items.find((i) => i.label === m.label)?.submenu.popup({ window: win, x: Math.round(m.x), y: Math.round(m.y) })
})
ipcMain.on('vp-send', (_e, msg) => send(msg))
ipcMain.on('vp-rect', (_e, r) => {
  if (present) present.rect(r.x, r.y, r.w, r.h)
  if (mode === 'child') send({ cmd: 'view.rect', ...r, scale: screen.getDisplayMatching((vpHost || win).getBounds()).scaleFactor })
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
  popup.on('closed', () => { popup = null; win.webContents.send('popup-closed') })
})
ipcMain.on('popup-pick', (_e, value) => { win.webContents.send('popup-pick', value); popup?.close() })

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

app.on('window-all-closed', () => { if (process.platform !== 'darwin' || hidden) app.quit() })
app.on('before-quit', () => {
  app.isQuitting = true
  vp?.kill()
  try { fs.rmSync(shm, { force: true }) } catch {}
})
