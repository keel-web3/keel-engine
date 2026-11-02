// A save's round trip through a real browser. Usage: node trip.mjs DIR OUT.json QUERY [chrome|firefox|safari] [SAVE_IN]
// Serves DIR (a `--target browser` build with replay.json), answers GET /save/in with SAVE_IN's bytes, keeps what the page POSTs
// to /save/out, and stops the one browser it started. Safari is opened as the user would (`open -a Safari`), since its
// WebDriver needs a setting changed. It's opened as a new instance, and only the PID that wasn't there before is stopped.
import { execFileSync, spawn } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { tmpdir } from 'node:os'
import { extname, join, normalize } from 'node:path'

const [dir, out, query, browser = 'chrome', saveIn] = process.argv.slice(2)
const places = {
  chrome: [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe'],
  firefox: [process.env.FIREFOX, '/Applications/Firefox.app/Contents/MacOS/firefox', 'C:\\Program Files\\Mozilla Firefox\\firefox.exe'],
  safari: ['/Applications/Safari.app'],
}
const program = places[browser].find((p) => p && existsSync(p))
if (!program) { console.error(`no ${browser} here`); process.exit(2) }
const safaris = () => { try { return execFileSync('pgrep', ['-x', 'Safari'], { encoding: 'utf8' }).trim().split('\n').filter(Boolean) } catch { return [] } }
const before = browser === 'safari' ? safaris() : []
const types = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json' }
const profile = mkdtempSync(join(tmpdir(), 'molten-trip-'))
if (browser === 'firefox') writeFileSync(join(profile, 'user.js'), 'user_pref("app.update.disabledForTesting", true);\nuser_pref("app.update.auto", false);\nuser_pref("browser.shell.checkDefaultBrowser", false);\n')
let child, pid = ''
const finish = (code, text) => {
  if (text) console.log(text)
  if (child?.pid && browser !== 'safari') try { child.kill() } catch {}
  if (pid) try { process.kill(Number(pid)) } catch {}
  setTimeout(() => { try { rmSync(profile, { recursive: true, force: true }) } catch {} ; process.exit(code) }, 800)
}
const server = createServer((req, res) => {
  const url = new URL(req.url, 'http://x')
  if (req.method === 'POST') {
    const parts = []
    req.on('data', (b) => parts.push(b))
    req.on('end', () => {
      res.end('ok')
      const body = Buffer.concat(parts).toString()
      if (url.pathname === '/save/out') { writeFileSync(out, body); finish(JSON.parse(body).fail ? 1 : 0, body.slice(0, 2000)) }
      if (url.pathname === '/fail') finish(1, 'the page failed: ' + body)
    })
    return
  }
  if (url.pathname === '/save/in') {
    if (!saveIn) { res.statusCode = 404; res.end(); return }
    res.setHeader('content-type', 'application/octet-stream')
    res.end(readFileSync(saveIn))
    return
  }
  const path = normalize(url.pathname === '/' ? 'index.html' : url.pathname.slice(1))
  const file = join(dir, path)
  if (path.startsWith('..') || !existsSync(file)) { res.statusCode = 404; res.end(); return }
  res.setHeader('content-type', types[extname(file)] ?? 'application/octet-stream')
  res.setHeader('cache-control', 'no-store')
  res.end(readFileSync(file))
})
server.listen(0, '127.0.0.1', () => {
  const page = `http://127.0.0.1:${server.address().port}/?${query}`
  if (browser === 'safari') {
    execFileSync('open', ['-n', '-a', 'Safari', page])
    for (let n = 0; n < 50 && pid === ''; n += 1) { execFileSync('sleep', ['0.2']); pid = safaris().find((p) => !before.includes(p)) ?? '' }
    console.log(`safari ${pid}: ${page}`)
  } else {
    const args = browser === 'firefox' ? ['--headless', '--no-remote', '--profile', profile, page] : ['--headless=new', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', page]
    child = spawn(program, args, { stdio: 'ignore' })
    console.log(`${browser} ${child.pid}: ${page}`)
  }
  setTimeout(() => finish(1, 'the page never finished'), Number(process.env.TRIP_LIMIT ?? 300) * 1000)
})
