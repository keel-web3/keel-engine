// Invalid caller IPC paths must fail with one structured error before Chrome starts.
import { strict as assert } from 'node:assert'
import { mkdirSync, mkdtempSync, readdirSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, fixture] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture ipc validation ')), unicodeRoot = mkdtempSync('/tmp/miv-')
try {
  const long = join(root, 'long path with spaces '.repeat(5)), unicode = join(unicodeRoot, 'é'.repeat(23)), file = join(root, 'file')
  mkdirSync(long); mkdirSync(unicode); writeFileSync(file, 'not a directory')
  const alias = join(unicodeRoot, 'long-alias'); symlinkSync(long, alias, 'dir')
  const unicodeSocket = join(unicode, 'org.chromium.Chromium.XXXXXX', 'SingletonSocket')
  assert.ok(unicodeSocket.length <= 103 && Buffer.byteLength(unicodeSocket) > 103, 'Unicode case must cross the byte limit only')
  for (const [ipc, expected] of [['', /absolute/], ['relative', /absolute/], [long, /too long/], [unicode, /too long/], [alias, /too long/], [file, /directory/], [join(root, 'missing'), /IPC setup failed/]]) {
    const scope = join(root, 'scope'); mkdirSync(scope, { recursive: true })
    const p = spawnSync(molten, ['shot', fixture, '--target', 'browser', '-o', join(root, 'out'), '--json'], {
      encoding: 'utf8', timeout: 30000, env: { ...process.env, TMPDIR: scope, MOLTEN_CAPTURE_IPC_DIR: ipc }
    })
    assert.notEqual(p.status, 0)
    const j = JSON.parse(p.stdout)
    assert.equal(j.code, 'MOL1501'); assert.equal(j.stage, 'host'); assert.match(j.errors[0], expected)
    assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')))
  }
  console.log('invalid caller IPC roots return structured errors and leave no capture scratch')
} finally { rmSync(root, { recursive: true, force: true }); rmSync(unicodeRoot, { recursive: true, force: true }) }
