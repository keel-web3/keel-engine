// Headless browser transport for the opt-in capture page. Its canvas writes PNGs; no screen capture is used.
import { spawn } from 'node:child_process'
import { randomBytes } from 'node:crypto'
import { createServer } from 'node:http'
import { accessSync, closeSync, constants, existsSync, mkdtempSync, openSync, readFileSync, realpathSync, renameSync, rmSync, statSync, unlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, extname, isAbsolute, join, resolve, sep } from 'node:path'

function atomicWrite(path, bytes) {
  const temporary = `${path}.tmp-${randomBytes(12).toString('hex')}`
  try { writeFileSync(temporary, bytes, { flag: 'wx' }); renameSync(temporary, path) }
  finally { try { unlinkSync(temporary) } catch (e) { if (e.code !== 'ENOENT') throw e } }
}
const [pageDir, requestPath, summaryPath] = process.argv.slice(2).map(x => resolve(x))
const request = JSON.parse(readFileSync(requestPath, 'utf8'))
const summary = { schema: 'molten-capture@1', ok: false, entry: request.entry, target: request.target, exact: request.exact, width: request.width, height: request.height, frames: [], errors: [] }
if (request.input) request.inputData = JSON.parse(readFileSync(request.input, 'utf8'))
const chrome = [process.env.MOLTEN_BROWSER_EXECUTABLE, process.env.CHROME, '/usr/bin/google-chrome', '/usr/bin/chromium', '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'].find(p => p && existsSync(p))
if (!chrome || (chrome.toLowerCase().endsWith('.exe') && process.platform !== 'win32')) { summary.errors.push('no native headless Chrome executable found'); writeFileSync(summaryPath, JSON.stringify(summary)); process.exit(1) }
// Chromium creates a Unix socket under TMPDIR; leave room for its generated directory and socket name.
let profile, ipc, ownedIpc = false
try {
  const supplied = process.env.MOLTEN_CAPTURE_IPC_DIR
  if (supplied !== undefined) {
    if (!isAbsolute(supplied)) throw Error('MOLTEN_CAPTURE_IPC_DIR must be an absolute directory')
    ipc = realpathSync(supplied)
  } else {
    ipc = mkdtempSync('/tmp/mci-')
    ownedIpc = true
  }
  if (!statSync(ipc).isDirectory()) throw Error('MOLTEN_CAPTURE_IPC_DIR must be a directory')
  accessSync(ipc, constants.W_OK | constants.X_OK)
  const socketPath = path => join(path, 'org.chromium.Chromium.XXXXXX', 'SingletonSocket')
  if (Math.max(Buffer.byteLength(socketPath(ipc)), Buffer.byteLength(socketPath(realpathSync(ipc)))) > 103)
    throw Error('MOLTEN_CAPTURE_IPC_DIR is too long for a Chromium Unix socket')
  profile = mkdtempSync(join(tmpdir(), 'molten-capture-browser-'))
} catch (e) {
  if (ownedIpc) { try { rmSync(ipc, { recursive: true, force: true }) } catch (cleanupError) { console.error(cleanupError) } }
  summary.errors.push(`browser IPC setup failed: ${e.message}`)
  writeFileSync(summaryPath, JSON.stringify(summary))
  process.exit(1)
}
let child, finished = false, timer
const finish = (error) => {
  if (finished) return
  finished = true
  if (error) {
    summary.errors.push(String(error))
    try { const log = readFileSync(join(pageDir, 'capture-browser.log'), 'utf8'); if (log) console.error(log.slice(-4000)) } catch {}
  }
  try { writeFileSync(summaryPath, JSON.stringify(summary)) } catch (e) { console.error(e); process.exitCode = 1 }
  clearTimeout(timer)
  const cleanup = (attempt = 0) => {
    try {
      rmSync(profile, { recursive: true, force: true })
      if (ownedIpc) rmSync(ipc, { recursive: true, force: true })
      process.exitCode = summary.ok ? 0 : 1
    } catch (e) {
      if (attempt < 4) setTimeout(() => cleanup(attempt + 1), 250)
      else { console.error('cannot remove browser profile:', e.message); process.exitCode = 1 }
    }
  }
  server.close()
  if (error) server.closeAllConnections?.()
  if (child?.pid && child.exitCode === null && child.signalCode === null) {
    const signal = name => {
      try { if (process.platform !== 'win32') process.kill(-child.pid, name); else child.kill(name) } catch {}
    }
    child.once('exit', () => { signal('SIGKILL'); cleanup() })
    signal('SIGTERM')
    const stop = setTimeout(() => { if (child.exitCode === null && child.signalCode === null) signal('SIGKILL') }, 4000)
    stop.unref()
  } else cleanup()
}
process.on('SIGTERM', () => finish('browser capture interrupted by SIGTERM'))
process.on('SIGINT', () => finish('browser capture interrupted by SIGINT'))
const server = createServer((req, res) => {
  const url = new URL(req.url, 'http://localhost')
  if (url.pathname === '/capture-request') { res.end(JSON.stringify(request)); return }
  if (req.method === 'POST' && (url.pathname === '/capture-result' || url.pathname === '/fail')) {
    const parts = []; let size = 0
    req.on('data', b => { size += b.length; if (size > 256 * 1024 * 1024) req.destroy(); else parts.push(b) })
    req.on('end', () => {
      res.end('ok')
      try {
        const text = Buffer.concat(parts).toString()
        if (url.pathname === '/fail') return finish(text)
        const data = JSON.parse(text)
        if (!data.ok || !Array.isArray(data.frames) || data.frames.length !== request.at.length) throw new Error('browser returned invalid frame data')
        summary.frames = data.frames.map((f, i) => {
          if (f.tick !== request.at[i] || !f.image.startsWith('data:image/png;base64,')) throw new Error('browser returned an invalid frame')
          const path = join(request.output, `frame-${f.tick}.png`)
          atomicWrite(path, Buffer.from(f.image.slice(22), 'base64'))
          const { image, ...rest } = f
          return { ...rest, path, tickDomain: 'simulation-frame' }
        })
        summary.ok = true; summary.route = 'browser'; summary.backend = data.backend ?? { gpu: 'unknown' }; finish()
      } catch (e) { finish(e.message) }
    })
    return
  }
  const path = resolve(pageDir, url.pathname === '/' ? 'index.html' : '.' + url.pathname)
  if (!(path === pageDir || path.startsWith(pageDir + sep)) || !existsSync(path)) { res.statusCode = 404; res.end(); return }
  const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.wasm': 'application/wasm' }
  res.setHeader('content-type', types[extname(path)] ?? 'application/octet-stream')
  try { res.end(readFileSync(path)) } catch { res.statusCode = 500; res.end() }
})
server.listen(0, '127.0.0.1', () => {
  const browserLog = openSync(join(pageDir, 'capture-browser.log'), 'w')
  child = spawn(chrome, ['--headless=new', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--no-sandbox', '--no-proxy-server', '--disable-background-networking', '--disable-extensions', '--disable-crash-reporter', '--disable-breakpad', '--enable-logging=stderr', '--enable-unsafe-swiftshader', '--use-gl=angle', '--use-angle=swiftshader', `http://127.0.0.1:${server.address().port}/?report=1&capture_request=1&gpu=webgl2&size=${request.width}x${request.height}`], { stdio: ['ignore', 'ignore', browserLog], detached: process.platform !== 'win32', env: { ...process.env, XDG_CONFIG_HOME: profile, TMPDIR: ipc } })
  closeSync(browserLog)
  child.on('error', e => finish(e.message))
  child.on('exit', code => { if (!finished) finish(`browser exited before capture (${code})`) })
  const testTimeout = Number(process.env.MOLTEN_CAPTURE_TEST_TIMEOUT_MS)
  const timeout = Number.isInteger(testTimeout) && testTimeout >= 100 && testTimeout <= 120000 ? testTimeout : 120000
  timer = setTimeout(() => finish('browser capture timed out'), timeout)
})
