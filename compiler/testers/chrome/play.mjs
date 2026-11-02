// A real browser plays a page and reports back. Usage: node play.mjs DIR OUT_DIR NAME QUERY [chrome|firefox|safari]
// Serves DIR, opens the page, keeps what it posts, and stops the one browser it started. Chrome runs headless on the real GPU,
// with WebGPU on. Safari can't be driven headless, so it's opened as a user would (`open -a Safari`) and its new PID is the one stopped.
import { execFileSync, spawn } from 'node:child_process'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { tmpdir } from 'node:os'
import { extname, join, normalize } from 'node:path'

const [dir, out, name, query = '', browser = 'chrome'] = process.argv.slice(2)
const places = {
  chrome: [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe', '/usr/bin/google-chrome'],
  firefox: [process.env.FIREFOX, '/Applications/Firefox.app/Contents/MacOS/firefox', 'C:\\Program Files\\Mozilla Firefox\\firefox.exe', '/usr/bin/firefox'],
  safari: ['/Applications/Safari.app'],
}
const safaris = () => { try { return execFileSync('pgrep', ['-x', 'Safari'], { encoding: 'utf8' }).trim().split('\n').filter(Boolean) } catch { return [] } }
const before = browser === 'safari' ? safaris() : []
let safari = ''
const program = places[browser].find((p) => p && existsSync(p))
if (!program) { console.error(`no ${browser} here`); process.exit(2) }
const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.bin': 'application/octet-stream' }
mkdirSync(out, { recursive: true })
const profile = mkdtempSync(join(tmpdir(), 'molten-browser-'))
// A fresh Firefox profile would otherwise update the installed browser while it runs.
if (browser === 'firefox') writeFileSync(join(profile, 'user.js'), 'user_pref("app.update.disabledForTesting", true);\nuser_pref("app.update.auto", false);\nuser_pref("app.update.staging.enabled", false);\nuser_pref("browser.shell.checkDefaultBrowser", false);\n')
let child
const finish = (code, text) => {
  if (text) console.log(text)
  if (child?.pid) try { child.kill() } catch {}
  if (safari) try { process.kill(Number(safari)) } catch {}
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
      // A paced run posts /perf, then /done if it played the replay to its end; a bench posts /perf only.
      if (url.pathname === '/perf') { writeFileSync(join(out, `${name}-perf.json`), body); if (!query.includes('pace=live') || query.includes('seconds=')) finish(0) }
      if (url.pathname === '/capture') writeFileSync(join(out, `${name}-programs.json`), body)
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
  const page = `http://127.0.0.1:${server.address().port}/?report=1${query.includes('pace=') ? '' : '&fast=1'}${query ? '&' + query : ''}`
  if (browser === 'safari') {
    execFileSync('open', ['-n', '-a', 'Safari', page])
    for (let n = 0; n < 50 && safari === ''; n += 1) { execFileSync('sleep', ['0.2']); safari = safaris().find((p) => !before.includes(p)) ?? '' }
    console.log(`safari ${safari}: ${page}`)
  } else {
    // On Windows the new headless mode finds no WebGPU adapter and both modes take the integrated GPU, so it gets the old mode and
    // the discrete GPU (measured on the PC, Chrome 156: Intel UHD 770 and no WebGPU without these, RTX 3080 Ti with both).
    const gpu = ['--enable-unsafe-webgpu', '--enable-gpu', '--ignore-gpu-blocklist', '--disable-software-rasterizer', '--force_high_performance_gpu', ...(process.platform === 'darwin' ? ['--use-angle=metal'] : [])]
    const headless = process.platform === 'win32' ? '--headless=old' : '--headless=new'
    const args = browser === 'firefox' ? [...(process.env.PLAY_HEADED ? [] : ['--headless']), '--no-remote', '--profile', profile, page] : [headless, `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--disable-background-timer-throttling', ...gpu, '--window-size=1400,900', ...(process.env.PLAY_CHROME_FLAGS ?? '').split(' ').filter(Boolean), page]
    child = spawn(program, args, { stdio: 'ignore' })
    console.log(`${browser} ${child.pid}: ${page}`)
  }
  setTimeout(() => finish(1, 'the page never finished'), Number(process.env.PLAY_LIMIT ?? 600) * 1000)
})
