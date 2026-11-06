// Exercises real mobile device creation and cleanup, without an OS screenshot.
import { strict as assert } from 'node:assert'
import { spawn, spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'

const [target, artifact, output] = process.argv.slice(2)
assert.ok(['ios', 'android'].includes(target) && artifact && output)
const root = resolve(output), runner = resolve('compiler/testers/mobile/capture.mjs')
const entry = resolve('compiler/test/fixtures/MOL0115.pass.mol')
mkdirSync(root, { recursive: true })
const list = () => {
  const p = spawnSync('xcrun', ['simctl', 'list', 'devices', '--json'], { encoding: 'utf8', timeout: 15000 })
  assert.equal(p.status, 0, p.stderr)
  return Object.values(JSON.parse(p.stdout).devices).flat().filter(d => d.name.startsWith('keel-capture-'))
}
const pause = ms => new Promise(r => setTimeout(r, ms))
const children = parent => {
  const p = spawnSync('ps', ['-axo', 'pid=,ppid=,command='], { encoding: 'utf8', timeout: 15000 })
  assert.equal(p.status, 0, p.stderr)
  const rows = p.stdout.split('\n').map(line => /^\s*(\d+)\s+(\d+)\s+(.+)$/.exec(line)).filter(Boolean)
  const direct = rows.filter(m => Number(m[2]) === parent && /\/android-sdk\/(platform-tools\/adb|emulator\/)/.test(m[3]))
  const pids = direct.map(m => Number(m[1]))
  for (let i = 0; i < pids.length; i++) for (const row of rows)
    if (Number(row[2]) === pids[i]) pids.push(Number(row[1]))
  return { direct: direct.length, pids }
}
async function check(mode) {
  const dir = join(root, mode), scratch = join(dir, 'scratch')
  mkdirSync(scratch, { recursive: true })
  const request = join(dir, 'request.json'), summary = join(dir, 'summary.json')
  writeFileSync(request, JSON.stringify({ schema: 'molten-capture-request@1', target, entry, artifact: resolve(artifact), output: join(dir, 'out'), scratch, exact: false, width: 640, height: 360, at: [0] }))
  const before = target === 'ios' ? new Set(list().map(d => d.udid)) : new Set()
  const child = spawn(process.execPath, [runner, request, summary], { env: { ...process.env, KEEL_MOBILE_TIMEOUT_MS: mode === 'timeout' ? '1000' : '600000' }, stdio: ['ignore', 'ignore', 'pipe'] })
  let error = ''; child.stderr.on('data', d => { error = (error + d).slice(-8192) })
  const exit = new Promise((ok, fail) => { child.once('error', fail); child.once('exit', (code, signal) => ok({code, signal})) })
  let owned = [], pids = [], start = 0
  try {
    if (mode === 'signal') {
      const deadline = Date.now() + 60000
      while (Date.now() < deadline && child.exitCode === null) {
        if (target === 'ios') owned = list().filter(d => !before.has(d.udid))
        else { const found = children(child.pid); pids = found.direct >= 2 ? found.pids : [] }
        if (target === 'ios' ? owned.length : pids.length) break
        await pause(100)
      }
      if (target === 'ios') assert.equal(owned.length, 1, `owned simulator did not appear: ${error}`)
      else assert.ok(pids.length >= 2, `owned emulator and adb did not appear: ${error}`)
      start = Date.now(); child.kill('SIGTERM')
    }
    if (mode === 'timeout' && target === 'android') {
      while (child.exitCode === null && child.signalCode === null) {
        for (const pid of children(child.pid).pids) if (!pids.includes(pid)) pids.push(pid)
        await pause(50)
      }
    }
    const result = await exit, elapsed = start ? Date.now() - start : null
    assert.equal(result.code, 1, error)
    const body = JSON.parse(readFileSync(summary, 'utf8'))
    assert.equal(body.ok, false); assert.ok(body.errors.length); assert.deepEqual(body.frames, [])
    if (mode === 'signal') assert.ok(elapsed < 6500, `signal cleanup took ${elapsed}ms`)
    if (target === 'ios') {
      const after = list()
      assert.ok(owned.every(d => !after.some(x => x.udid === d.udid)), 'owned Simulator remains')
      assert.ok(after.every(d => before.has(d.udid)), 'new capture Simulator remains')
    } else {
      const alive = pid => { try { process.kill(pid, 0); return true } catch (e) { if (e.code === 'ESRCH') return false; throw e } }
      const until = Date.now() + 1000
      while (pids.some(alive) && Date.now() < until) await pause(25)
      assert.deepEqual(pids.filter(alive), [], 'owned Android descendants remain')
      if (mode === 'signal') assert.ok(Date.now() - start < 6500, 'Android descendants exceeded SDK grace')
    }
    assert.deepEqual(readdirSync(scratch), [], 'owned scratch remains')
    console.log(JSON.stringify({ target, mode, elapsedMs: elapsed, owned: owned.map(d => d.udid), pids, errors: body.errors }))
  } finally {
    if (child.exitCode === null && child.signalCode === null) {
      child.kill('SIGTERM')
      await exit
    }
  }
}
try { await check('signal'); await check('timeout') }
finally { rmSync(root, { recursive: true, force: true }) }
