// Plays a page by hand in Chrome, through the DevTools protocol: real key and mouse events, not calls into the page. Holds keys for a
// while, clicks a point, and prints what the game says before and after, so a tester can see the keys reached the game.
//   node keys.mjs DIR 'QUERY' 'KeyW,ArrowRight,Space' SECONDS [X,Y]     prints one JSON line
import { spawn } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { createServer } from 'node:http'
import { tmpdir } from 'node:os'
import { extname, join, normalize } from 'node:path'

const [dir, query, keyList, seconds = '3', click = ''] = process.argv.slice(2)
const chrome = [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe'].find((p) => p && existsSync(p))
const types = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json' }
const server = createServer((req, res) => {
  const path = normalize(new URL(req.url, 'http://x').pathname.slice(1) || 'index.html')
  const file = join(dir, path)
  if (req.method !== 'GET' || path.startsWith('..') || !existsSync(file)) { res.statusCode = 404; res.end(); return }
  res.setHeader('content-type', types[extname(file)] ?? 'application/octet-stream')
  res.end(readFileSync(file))
})
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
// A page's storage belongs to its origin, port included: KEYS_PORT keeps one origin across runs that share a profile.
await new Promise((r) => server.listen(Number(process.env.KEYS_PORT ?? 0), '127.0.0.1', r))
// KEYS_PROFILE keeps the browser's profile (and so its saves) between runs; the caller removes it.
const profile = process.env.KEYS_PROFILE ?? mkdtempSync(join(tmpdir(), 'molten-keys-'))
const page = `http://127.0.0.1:${server.address().port}/?${query}`
const child = spawn(chrome, ['--headless=new', `--user-data-dir=${profile}`, '--no-first-run', '--remote-debugging-port=0', '--enable-unsafe-webgpu', '--enable-gpu', '--ignore-gpu-blocklist', '--window-size=1280,720', page], { stdio: ['ignore', 'ignore', 'pipe'] })
let port = null
child.stderr.on('data', (b) => { const m = /DevTools listening on ws:\/\/[^:]+:(\d+)/.exec(String(b)); if (m) port = m[1] })
const stop = (code, text) => { if (text) console.log(text); try { child.kill() } catch {} ; server.close(); setTimeout(() => { if (!process.env.KEYS_PROFILE) rmSync(profile, { recursive: true, force: true }); process.exit(code) }, 500) }
for (let n = 0; n < 100 && port === null; n += 1) await sleep(100)
if (port === null) stop(1, 'no DevTools port')
const targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json()
const ws = new WebSocket(targets.find((t) => t.type === 'page').webSocketDebuggerUrl)
await new Promise((r) => ws.addEventListener('open', r))
let id = 0
const waiting = new Map()
ws.addEventListener('message', (e) => { const m = JSON.parse(e.data); if (waiting.has(m.id)) { waiting.get(m.id)(m); waiting.delete(m.id) } })
const send = (method, params = {}) => new Promise((r) => { id += 1; waiting.set(id, r); ws.send(JSON.stringify({ id, method, params })) })
const read = async (expr) => (await send('Runtime.evaluate', { expression: expr, returnByValue: true })).result?.result?.value
for (let n = 0; n < 200 && !(await read('!!window.molten_play')); n += 1) await sleep(100)
const look = `(() => { const s = JSON.parse(window.molten_play.snapshot()); const t = (n) => s.tables.find((x) => x.name === n); return { frame: s.frame, ledger: t('game')?.columns?.ledger?.[0] ?? null, tables: Object.fromEntries(s.tables.map((x) => [x.name, x.count])), ship: t('Ship') ? Object.fromEntries(Object.entries(t('Ship').columns).map(([k, v]) => [k, v[0]])) : null } })()`
// WAIT_FRAME: let the page play (a replay, say) up to this frame before any key goes down.
for (let n = 0; n < 1200 && (await read('window.molten_play.g.frame')) < Number(process.env.WAIT_FRAME ?? 0); n += 1) await sleep(100)
await read("window.__keys_seen = []; addEventListener('keydown', (e) => window.__keys_seen.push(e.code)); true")
const before = await read(look)
const codes = keyList.split(',').filter(Boolean)
const key = (type, code) => send('Input.dispatchKeyEvent', { type, code, key: code === 'Space' ? ' ' : code.replace(/^Key/, '').toLowerCase(), windowsVirtualKeyCode: { KeyW: 87, KeyS: 83, Space: 32, ArrowRight: 39, ArrowLeft: 37, ArrowUp: 38, ArrowDown: 40, KeyT: 84, KeyG: 71, KeyC: 67, KeyF: 70, KeyQ: 81, KeyE: 69, Tab: 9 }[code] ?? 0 })
for (const c of codes) await key('rawKeyDown', c)
const during = []
for (let t = 0; t < Number(seconds) * 4; t += 1) { await sleep(250); during.push(await read(look)) }
for (const c of codes) await key('keyUp', c)
let button = null
if (click) {
  const [x, y] = click.split(',').map(Number)
  button = await read(`JSON.stringify(window.molten_play.button_at(${x}, ${y}))`)
  await send('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button: 'left', clickCount: 1 })
  await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x, y, button: 'left', clickCount: 1 })
  await sleep(500)
}
const after = await read(look)
stop(0, JSON.stringify({ button, seen: [...new Set(await read('window.__keys_seen'))], before, mid: during[Math.floor(during.length / 2)], after }))
