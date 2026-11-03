// The E3 lag gate's native window on Windows: the viewport in its own top-level window, with no shell. [private]
//   node bare.mjs <viewport exe> <asset list> <key>
import { spawn } from 'node:child_process'
import net from 'node:net'

const [exe, list, key] = process.argv.slice(2)
const server = net.createServer((s) => {
  s.setNoDelay(true)
  s.on('error', () => {})
  const say = (m) => s.write(JSON.stringify(m) + '\n')
  say({ rid: 1, cmd: 'asset.load', file: list })
  for (let i = 0; i < 4; i++) say({ rid: 2, cmd: 'object.set', id: `o${i}`, key, x: i * 6, y: 0, z: 0, yaw: 0, scale: 1 })
})
server.listen(47391, '127.0.0.1', () => {
  const vp = spawn(exe, ['--port', '47391', '--mode', 'child', '--size', '1100x720'], { stdio: 'inherit' })
  vp.on('exit', () => process.exit(0))
})
