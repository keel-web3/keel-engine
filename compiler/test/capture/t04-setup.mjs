// Real setup of a missing mGBA capture binary into the CLI's owned scratch.
import { strict as assert } from 'node:assert'
import { existsSync, mkdtempSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture setup '))
try {
  const missing = join(root, 'not-installed')
  const p = spawnSync(molten, ['shot', entry, '--target', 'gba', '--at', '0', '-o', join(root, 'out'), '--json'], {
    encoding: 'utf8', timeout: 300000, env: { ...process.env, KEEL_CAPTURE_TESTERS_DIR: missing }
  })
  assert.notEqual(p.status, null, p.stderr)
  const summary = JSON.parse(p.stdout)
  assert.equal(p.status, 0, p.stderr + p.stdout)
  assert.equal(summary.route, 'mgba'); assert.equal(summary.width, 240); assert.equal(summary.height, 160)
  assert.equal(existsSync(missing), false)
  console.log('missing tester is set up in capture scratch and produces a real GBA frame')
} finally { rmSync(root, { recursive: true, force: true }) }
