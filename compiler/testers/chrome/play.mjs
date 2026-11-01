// A real browser plays a page and reports back. Usage: node play.mjs DIR OUT_DIR NAME QUERY [chrome|firefox]
// Serves DIR, opens the page, keeps what it posts, and stops the one browser it started.
import { spawn } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { tmpdir } from 'node:os'
import { extname, join, normalize } from 'node:path'

const [dir, out, name, query = '', browser = 'chrome'] = process.argv.slice(2)
const places = {
  chrome: [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe', '/usr/bin/google-chrome'],
  firefox: [process.env.FIREFOX, '/Applications/Firefox.app/Contents/MacOS/firefox', 'C:\\Program Files\\Mozilla Firefox\\firefox.exe', '/usr/bin/firefox'],
}
const program = places[browser].find((p) => p && existsSync(p))
if (!program) { console.error(`no ${browser} here`); process.exit(2) }
const types = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.bin': 'application/octet-stream' }
mkdirSync(out, { recursive: true })
const profile = mkdtempSync(join(tmpdir(), 'molten-browser-'))
// A fresh Firefox profile would otherwise update the installed browser while it runs.
if (browser === 'firefox') writeFileSync(join(profile, 'user.js'), 'user_pref("app.update.disabledForTesting", true);\nuser_pref("app.update.auto", false);\nuser_pref("app.update.staging.enabled", false);\nuser_pref("browser.shell.checkDefaultBrowser", false);\n')
let child
const finish = (code, text) => {
  if (text) console.log(text)
  if (child?.pid) try { child.kill() } catch {}
  setTimeout(() => { try { rmSync(profile, { recursive: true, force: true }) } catch {} ; process.exit(code) }, 800)
}
const server = createServer((req, res) => {
  const url = new URL(req.url, 'http://x')
  if (process.env.PLAY_LOG) console.log(req.method, req.url)
  if (req.method === 'POST') {
    const parts = []
    req.on('data', (b) => parts.push(b))
    req.on('end', () => {
      const body = Buffer.concat(parts).toString()
      res.end('ok')
      if (url.pathname.startsWith('/shot/')) writeFileSync(join(out, `${name}-${url.pathname.slice(6)}.png`), Buffer.from(body.replace(/^data:image\/png;base64,/, ''), 'base64'))
      if (url.pathname === '/done') { writeFileSync(join(out, `${name}.json`), body); finish(0) }
      if (url.pathname === '/fail') finish(1, 'the page failed: ' + body)
    })
    return
  }
  const path = normalize(url.pathname === '/' ? 'index.html' : url.pathname.slice(1))
  const file = join(dir, path)
  if (path.startsWith('..') || !existsSync(file)) { res.statusCode = 404; res.end(); return }
  res.setHeader('content-type', types[extname(file)] ?? 'application/octet-stream')
  res.end(readFileSync(file))
})
server.listen(0, '127.0.0.1', () => {
  const page = `http://127.0.0.1:${server.address().port}/?report=1&fast=1${query ? '&' + query : ''}`
  const args = browser === 'firefox' ? ['--headless', '--no-remote', '--profile', profile, page] : ['--headless=new', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--disable-background-timer-throttling', page]
  child = spawn(program, args, { stdio: 'ignore' })
  console.log(`${browser} ${child.pid}: ${page}`)
  setTimeout(() => finish(1, 'the page never finished'), Number(process.env.PLAY_LIMIT ?? 600) * 1000)
})
