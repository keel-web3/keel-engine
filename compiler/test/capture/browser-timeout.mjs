import { strict as assert } from 'node:assert'
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture timeout '))
try {
  const chrome = join(root, 'fake-chrome'), pidfile = join(root, 'pid'), childfile = join(root, 'child'), ipcfile = join(root, 'ipc')
  writeFileSync(chrome, `#!/bin/sh\necho $$ > '${pidfile}'\necho "$TMPDIR" > '${ipcfile}'\nsleep 60 &\necho $! > '${childfile}'\nwait\n`, { mode: 0o755 })
  const env = { ...process.env, MOLTEN_BROWSER_EXECUTABLE: chrome, MOLTEN_CAPTURE_TEST_TIMEOUT_MS: '300', TMPDIR: root }
  delete env.MOLTEN_CAPTURE_IPC_DIR
  const p = spawnSync(molten, ['shot', entry, '--target', 'browser', '--size', '16x12', '-o', root, '--json'], { encoding: 'utf8', env, timeout: 20000 })
  const j = JSON.parse(p.stdout)
  assert.notEqual(p.status, 0); assert.equal(j.code, 'MOL1501'); assert.match(j.errors[0], /timed out/)
  const ipc = readFileSync(ipcfile, 'utf8').trim()
  assert.ok(ipc.startsWith('/tmp/mci-')); assert.equal(existsSync(ipc), false)
  const pid = Number(readFileSync(pidfile, 'utf8'))
  assert.throws(() => process.kill(pid, 0), { code: 'ESRCH' })
  const child = Number(readFileSync(childfile, 'utf8'))
  try {
    process.kill(child, 0)
    const stat = readFileSync(`/proc/${child}/stat`, 'utf8')
    assert.equal(stat.split(' ')[2], 'Z', 'owned child is still running')
  } catch (e) { if (e.code !== 'ESRCH' && e.code !== 'ENOENT') throw e }
  assert.equal(spawnSync('find', [root, '-maxdepth', '1', '-name', 'molten-capture-browser-*'], { encoding: 'utf8' }).stdout, '')
  console.log('browser timeout kills its owned process group and removes the profile')
} finally { rmSync(root, { recursive: true, force: true }) }
