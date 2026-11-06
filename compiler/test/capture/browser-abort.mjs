// Abort the CLI process group while a real Chrome is waiting on the capture page.
import { strict as assert } from 'node:assert'
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, readlinkSync, realpathSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { spawn, spawnSync } from 'node:child_process'
import { once } from 'node:events'

const [molten, fixture] = process.argv.slice(2).map(x => resolve(x))
const chrome = process.env.MOLTEN_BROWSER_EXECUTABLE && realpathSync(process.env.MOLTEN_BROWSER_EXECUTABLE)
assert.equal(process.platform, 'linux', 'this process-group check needs Linux ps')
assert.ok(chrome && existsSync(chrome), 'set MOLTEN_BROWSER_EXECUTABLE to a real Chrome')
const root = mkdtempSync(join(tmpdir(), 'capture abort '))
const pause = ms => new Promise(resolve => setTimeout(resolve, ms))
function processes() {
  const p = spawnSync('ps', ['-eo', 'pid=,ppid=,pgid=,stat=,args='], { encoding: 'utf8' })
  assert.equal(p.status, 0, p.stderr)
  return p.stdout.split('\n').map(line => {
    const m = line.trim().match(/^(\d+)\s+(\d+)\s+(\d+)\s+(\S+)\s+(.*)$/)
    return m && { pid: Number(m[1]), parent: Number(m[2]), group: Number(m[3]), state: m[4], args: m[5] }
  }).filter(Boolean)
}
async function until(test, ms, message) {
  const end = Date.now() + ms
  while (Date.now() < end) { const value = test(); if (value) return value; await pause(100) }
  throw Error(message)
}
try {
  const entry = join(root, 'game.mol')
  writeFileSync(entry, readFileSync(fixture))
  writeFileSync(join(root, 'game.host.js'), `export function attach() { const paint=()=>{}; paint.ready=new Promise(()=>{}); return paint }`)
  for (const signal of ['SIGTERM', 'SIGINT', 'timeout']) {
    const scope = join(root, 'long scoped directory with spaces '.repeat(5), signal), output = join(root, signal + '-out')
    mkdirSync(scope, { recursive: true }); mkdirSync(output)
    const env = { ...process.env, TMPDIR: scope, KEEL_ACTIVITY_DIR: join(scope, 'activity'), MOLTEN_BROWSER_EXECUTABLE: chrome }
    delete env.MOLTEN_CAPTURE_IPC_DIR
    delete env.MOLTEN_CAPTURE_TEST_TIMEOUT_MS
    let callerIpc
    if (signal === 'SIGINT') { callerIpc = mkdtempSync('/tmp/mct-'); writeFileSync(join(callerIpc, 'owner-sentinel'), 'keep'); env.MOLTEN_CAPTURE_IPC_DIR = callerIpc }
    if (signal === 'timeout') env.MOLTEN_CAPTURE_TEST_TIMEOUT_MS = '5000'
    const cli = spawn(molten, ['shot', entry, '--target', 'browser', '--size', '16x12', '-o', output, '--json'], { detached: true, stdio: 'ignore', env })
    let chromeGroup
    try {
      assert.ok(cli.pid, 'CLI did not start')
      const profile = await until(() => readdirSync(scope).find(x => x.startsWith('molten-capture-browser-')), 60000, 'browser profile was not created')
      const profilePath = join(scope, profile)
      const leader = await until(() => processes().find(p => p.args.startsWith(chrome + ' ') && p.args.includes('--user-data-dir=' + profilePath)), 60000, 'real Chrome did not start')
      chromeGroup = leader.group
      assert.equal(leader.pid, chromeGroup, 'Chrome must own its process group')
      await until(() => processes().some(p => p.group === chromeGroup && p.args.includes('--type=renderer')), 60000, 'Chrome renderer did not start')
      assert.ok(readdirSync(scope).some(x => x.startsWith('molten-capture-') && !x.startsWith('molten-capture-browser-')), 'CLI scratch was not scoped')
      const socket = join(profilePath, 'SingletonSocket')
      await until(() => existsSync(socket), 60000, 'Chrome singleton socket was not created')
      const ipc = dirname(dirname(resolve(profilePath, readlinkSync(socket))))
      assert.ok(existsSync(ipc), 'Chrome did not use an IPC root')
      if (callerIpc) assert.equal(ipc, callerIpc); else assert.ok(ipc.startsWith('/tmp/mci-'))
      assert.ok(Buffer.byteLength(scope) > 108, 'test TMPDIR must exceed socket limit')
      const before = processes(), owned = new Set(before.filter(p => p.group === chromeGroup || p.args.includes(profilePath)).map(p => p.pid))
      for (let changed = true; changed;) {
        changed = false
        for (const p of before) if (owned.has(p.parent) && !owned.has(p.pid)) { owned.add(p.pid); changed = true }
      }
      const started = Date.now(), exited = once(cli, 'exit')
      if (signal !== 'timeout') process.kill(-cli.pid, signal)
      await exited
      await until(() => !processes().some(p => (p.group === chromeGroup || owned.has(p.pid)) && !p.state.startsWith('Z')), 6500, 'owned Chrome process is still running')
      await until(() => !existsSync(profilePath), 6500, 'browser profile remains after signal')
      if (callerIpc) assert.equal(readFileSync(join(callerIpc, 'owner-sentinel'), 'utf8'), 'keep')
      else await until(() => !existsSync(ipc), 6500, 'owned browser IPC root remains')
      // The SDK owns and removes the per-call TMPDIR after the process group has stopped.
      rmSync(scope, { recursive: true, force: true })
      assert.equal(existsSync(scope), false)
      console.log(`${signal}: real Chrome pid=${leader.pid} group=${chromeGroup} processes=${owned.size} stopped in ${Date.now()-started}ms; profile removed, ${callerIpc ? 'caller IPC preserved' : 'owned IPC removed'}, SDK-scoped temp removed`)
    } finally {
      if (cli.exitCode === null && cli.signalCode === null) {
        try { process.kill(-cli.pid, 'SIGTERM') } catch {}
        await Promise.race([once(cli, 'exit'), pause(5500)])
      }
      if (chromeGroup && processes().some(p => p.group === chromeGroup && !p.state.startsWith('Z'))) {
        try { process.kill(-chromeGroup, 'SIGKILL') } catch {}
      }
      rmSync(scope, { recursive: true, force: true })
      if (callerIpc) rmSync(callerIpc, { recursive: true, force: true })
    }
  }
} finally { rmSync(root, { recursive: true, force: true }) }
