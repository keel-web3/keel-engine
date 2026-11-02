// Gate 12: what an agent gets from the viewport with no shell: scene JSON and a captured frame. [private]
//   node gates/agent-eye.mjs <out-dir> [--plant-bug]
import { spawn } from 'node:child_process'
import { writeFileSync } from 'node:fs'
import { createServer } from 'node:net'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { objects } from '../shared/fixture.mjs'

const root = fileURLToPath(new URL('..', import.meta.url))
const out = process.argv[2], port = 49300
const exe = process.env.KEEL_E0_VIEWPORT || join(root, process.platform === 'win32' ? 'build/viewport/Release/keel-e0-viewport.exe' : 'build/viewport/keel-e0-viewport')
const present = createServer((s) => s.on('error', () => {}).resume()).listen(port + 1, '127.0.0.1')
const server = createServer((s) => {
  let buf = '', rid = 0
  const wait = new Map()
  const ask = (m) => new Promise((r) => { wait.set(++rid, r); s.write(JSON.stringify({ ...m, rid }) + '\n') })
  s.on('data', (d) => {
    buf += d
    for (let at; (at = buf.indexOf('\n')) >= 0; buf = buf.slice(at + 1)) {
      const m = JSON.parse(buf.slice(0, at))
      if (m.rid) wait.get(m.rid)?.(m.result)
      if (m.evt === 'capture') done()
    }
  })
  let done
  ;(async () => {
    for (const o of objects) await ask({ cmd: 'scene.set', id: o.id, x: o.x, y: o.y, w: o.w, h: o.h, rot: o.rot, color: o.color, visible: o.visible })
    await new Promise((r) => setTimeout(r, 200))
    writeFileSync(join(out, 'scene.json'), JSON.stringify(await ask({ cmd: 'scene.get' }), null, 1))
    await new Promise((r) => { done = r; ask({ cmd: 'capture.frame', path: join(out, 'capture.png') }) })
    vp.kill(); process.exit(0)
  })()
})
let vp
server.listen(port, '127.0.0.1', () => { vp = spawn(exe, ['--port', String(port), '--mode', process.platform === 'win32' ? 'bare' : 'surface', ...process.argv.slice(3)], { stdio: 'inherit' }) })
