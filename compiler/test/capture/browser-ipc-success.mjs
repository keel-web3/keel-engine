// Real Chrome success with a long scoped TMPDIR, both standalone and caller-owned IPC roots.
import { strict as assert } from 'node:assert'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, readlinkSync, realpathSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { spawn, spawnSync } from 'node:child_process'
import { once } from 'node:events'
const [molten, fixture] = process.argv.slice(2).map(x => resolve(x))
const chrome = process.env.MOLTEN_BROWSER_EXECUTABLE && realpathSync(process.env.MOLTEN_BROWSER_EXECUTABLE)
assert.equal(process.platform, 'linux', 'this process check needs Linux ps')
assert.ok(chrome && existsSync(chrome), 'set MOLTEN_BROWSER_EXECUTABLE to a real Chrome')
const root = mkdtempSync(join(tmpdir(), 'capture ipc success '))
const pause = ms => new Promise(resolve => setTimeout(resolve, ms))
async function until(test, ms, message) {
  const end = Date.now() + ms
  while (Date.now() < end) { const value = test(); if (value) return value; await pause(100) }
  throw Error(message)
}
function processes() {
  const p = spawnSync('ps', ['-eo', 'pid=,pgid=,stat=,args='], { encoding: 'utf8' })
  assert.equal(p.status, 0, p.stderr)
  return p.stdout.split('\n').map(line => {
    const m = line.trim().match(/^(\d+)\s+(\d+)\s+(\S+)\s+(.*)$/)
    return m && { pid: Number(m[1]), group: Number(m[2]), state: m[3], args: m[4] }
  }).filter(Boolean)
}
try {
  const entry = join(root, 'game.mol')
  writeFileSync(entry, readFileSync(fixture))
  writeFileSync(join(root, 'game.host.js'), `export function attach(host, canvas) { [canvas.width,canvas.height]=new URLSearchParams(location.search).get('size').split('x').map(Number); const ctx=canvas.getContext('2d'); const paint=()=>{ctx.fillStyle='#6a9';ctx.fillRect(0,0,canvas.width,canvas.height)}; paint.ready=new Promise(r=>setTimeout(()=>r({gpu:'test-canvas'}),8000)); return paint }`)
  for (const mode of ['standalone', 'caller']) {
    const scope = join(root, 'long scoped directory with spaces '.repeat(5), mode), output = join(root, mode + '-out')
    mkdirSync(scope, { recursive: true }); mkdirSync(output)
    const env = { ...process.env, TMPDIR: scope, KEEL_ACTIVITY_DIR: join(scope, 'activity'), MOLTEN_BROWSER_EXECUTABLE: chrome }
    delete env.MOLTEN_CAPTURE_IPC_DIR
    delete env.MOLTEN_CAPTURE_TEST_TIMEOUT_MS
    let callerIpc
    if (mode === 'caller') { callerIpc = mkdtempSync('/tmp/mct-'); writeFileSync(join(callerIpc, 'owner-sentinel'), 'keep'); env.MOLTEN_CAPTURE_IPC_DIR = callerIpc + '/'.repeat(120) }
    const cli = spawn(molten, ['shot', entry, '--target', 'browser', '--size', '16x12', '-o', output, '--json'], { detached: true, stdio: ['ignore', 'pipe', 'pipe'], env })
    let stdout = '', stderr = '', chromeGroup
    cli.stdout.on('data', data => { stdout += data }); cli.stderr.on('data', data => { stderr += data })
    const exited = once(cli, 'close')
    try {
      const profile = await until(() => readdirSync(scope).find(x => x.startsWith('molten-capture-browser-')), 60000, 'profile was not created')
      const profilePath = join(scope, profile)
      const leader = await until(() => processes().find(p => p.args.startsWith(chrome + ' ') && p.args.includes('--user-data-dir=' + profilePath)), 60000, 'real Chrome did not start')
      chromeGroup = leader.group
      await until(() => processes().some(p => p.group === chromeGroup && p.args.includes('--type=renderer')), 60000, 'real renderer did not start')
      const socket = join(profilePath, 'SingletonSocket')
      await until(() => existsSync(socket), 60000, 'Chrome singleton socket was not created')
      const ipc = dirname(dirname(resolve(profilePath, readlinkSync(socket))))
      assert.ok(existsSync(ipc)); assert.ok(Buffer.byteLength(scope) > 108)
      if (callerIpc) assert.equal(ipc, callerIpc); else assert.ok(ipc.startsWith('/tmp/mci-'))
      const [status] = await exited
      assert.equal(status, 0, stderr + stdout)
      const j = JSON.parse(stdout); assert.equal(j.ok, true); assert.equal(j.frames.length, 1)
      const png = readFileSync(j.frames[0].path)
      assert.equal(png.readUInt32BE(16), 16); assert.equal(png.readUInt32BE(20), 12)
      await until(() => !existsSync(profilePath), 6500, 'profile remains after successful capture')
      if (callerIpc) assert.equal(readFileSync(join(callerIpc, 'owner-sentinel'), 'utf8'), 'keep')
      else await until(() => !existsSync(ipc), 6500, 'owned IPC root remains after successful capture')
      assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')))
      console.log(`${mode}: real Chrome renderer, PNG and scoped cleanup pass with ${Buffer.byteLength(scope)}-byte TMPDIR`)
    } finally {
      if (cli.exitCode === null && cli.signalCode === null) {
        try { process.kill(-cli.pid, 'SIGTERM') } catch {}
        await Promise.race([exited, pause(5500)])
      }
      if (chromeGroup && processes().some(p => p.group === chromeGroup && !p.state.startsWith('Z'))) {
        try { process.kill(-chromeGroup, 'SIGKILL') } catch {}
      }
      if (callerIpc) rmSync(callerIpc, { recursive: true, force: true })
    }
  }
} finally { rmSync(root, { recursive: true, force: true }) }
