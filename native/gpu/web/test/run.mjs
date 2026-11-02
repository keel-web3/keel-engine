#!/usr/bin/env node
// Runs test/index.html in Chrome, headless on the real GPU with WebGPU on, and compares what WebGL2 and WebGPU drew.
//   node native/gpu/web/test/run.mjs OUT_DIR    (OUT_DIR/scene.json from scene-data.mjs first)
// Writes webgl2.png, webgpu.png, diff.png (differing pixels white, the rest dimmed) and result.json; stops the one Chrome it started.
import { spawn } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { tmpdir } from 'node:os'
import { dirname, extname, join, normalize } from 'node:path'
import { fileURLToPath } from 'node:url'
import { deflateSync } from 'node:zlib'

const web = join(dirname(fileURLToPath(import.meta.url)), '..')
const out = process.argv[2]
const chrome = [process.env.CHROME, '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/usr/bin/google-chrome'].find((p) => p && existsSync(p))
if (!out || !chrome) { console.error('usage: run.mjs OUT_DIR (and a Chrome)'); process.exit(2) }
const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json' }
const profile = mkdtempSync(join(tmpdir(), 'keel-gpu-web-'))
const raw = {}
let child

function png(width, height, rgba) {
  const crc_table = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0 })
  const crc = (b) => { let c = 0xffffffff; for (const x of b) c = crc_table[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0 }
  const chunk = (type, data) => {
    const b = Buffer.alloc(12 + data.length)
    b.writeUInt32BE(data.length, 0), b.write(type, 4), data.copy(b, 8)
    b.writeUInt32BE(crc(b.subarray(4, 8 + data.length)), 8 + data.length)
    return b
  }
  const head = Buffer.alloc(13)
  head.writeUInt32BE(width, 0), head.writeUInt32BE(height, 4), (head[8] = 8), (head[9] = 6)
  const rows = Buffer.alloc((width * 4 + 1) * height)
  for (let y = 0; y < height; y++) Buffer.from(rgba.buffer, rgba.byteOffset + y * width * 4, width * 4).copy(rows, y * (width * 4 + 1) + 1)
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(rows)), chunk('IEND', Buffer.alloc(0))])
}

function finish(code, text) {
  if (text) console.log(text)
  if (child?.pid) try { child.kill() } catch {}
  setTimeout(() => { try { rmSync(profile, { recursive: true, force: true }) } catch {} ; process.exit(code) }, 800)
}

function compare(result) {
  const { width, height } = result
  for (const [name, b] of Object.entries(raw)) writeFileSync(join(out, `${name}.png`), png(width, height, b))
  const a = raw.webgl2, b = raw.webgpu
  if (!a || !b) return
  let differing = 0, worst = 0, over2 = 0
  const diff = new Uint8Array(a.length)
  for (let i = 0; i < a.length; i += 4) {
    let d = 0
    for (let c = 0; c < 4; c++) d = Math.max(d, Math.abs(a[i + c] - b[i + c]))
    if (d) differing++
    if (d > 2) over2++
    worst = Math.max(worst, d)
    const v = d ? 255 : a[i] >> 2
    diff[i] = v, (diff[i + 1] = d ? Math.min(255, 64 + d * 8) : a[i + 1] >> 2), (diff[i + 2] = d ? 64 : a[i + 2] >> 2), (diff[i + 3] = 255)
  }
  writeFileSync(join(out, 'diff.png'), png(width, height, diff))
  result.agreement = { pixels: a.length / 4, differing, differing_by_more_than_2: over2, worst_channel: worst }
}

const server = createServer((req, res) => {
  const url = new URL(req.url, 'http://x')
  if (req.method === 'POST') {
    const parts = []
    req.on('data', (b) => parts.push(b))
    req.on('end', () => {
      const body = Buffer.concat(parts)
      res.end('ok')
      if (url.pathname.startsWith('/raw/')) raw[url.pathname.slice(5)] = new Uint8Array(body)
      if (url.pathname === '/programs') writeFileSync(join(out, 'programs.json'), body)
      if (url.pathname === '/done') {
        const result = JSON.parse(body.toString())
        compare(result)
        writeFileSync(join(out, 'result.json'), JSON.stringify(result, null, 2))
        finish(0, JSON.stringify(result, null, 2))
      }
      if (url.pathname === '/fail') finish(1, 'the page failed: ' + body)
    })
    return
  }
  const path = normalize(url.pathname.slice(1))
  const file = path === 'test/scene.json' ? join(out, 'scene.json') : join(web, path)
  if (path.startsWith('..') || !existsSync(file)) { res.statusCode = 404; res.end(); return }
  res.setHeader('content-type', types[extname(file)] ?? 'application/octet-stream')
  res.end(readFileSync(file))
})
server.listen(0, '127.0.0.1', () => {
  const page = `http://127.0.0.1:${server.address().port}/test/index.html?report=1`
  // (Headless with the real GPU: WebGPU on, the blocklist off, no software fallback.)
  const args = [
    '--headless=new', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--disable-background-timer-throttling',
    '--enable-unsafe-webgpu', '--enable-gpu', '--ignore-gpu-blocklist', '--use-angle=metal', '--disable-software-rasterizer', '--window-size=1400,900', page,
  ]
  child = spawn(chrome, args, { stdio: 'ignore' })
  console.log(`chrome ${child.pid}: ${page}`)
  setTimeout(() => finish(1, 'the page never finished'), Number(process.env.RUN_LIMIT ?? 300) * 1000)
})
