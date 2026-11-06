import { strict as assert } from 'node:assert'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const dir = mkdtempSync(join(tmpdir(), 'ares auto '))
try {
  const call = (...args) => {
    const p = spawnSync(molten, args, { encoding: 'utf8', env: process.env, timeout: 180000 })
    const j = JSON.parse(p.stdout); return { p, j }
  }
  let r = call('record', entry, '--target', 'nes', '--from', '1', '--to', '2', '--fps', '10', '-o', dir, '--json')
  assert.equal(r.p.status, 0, r.p.stderr + r.p.stdout)
  assert.equal(r.j.width, 283); assert.equal(r.j.height, 242); assert.equal(r.j.sizeSource, 'tester-native')
  assert.deepEqual(r.j.frames.map(f => f.tick), [1, 2])
  const summary = join(dir, 'summary.json'); writeFileSync(summary, JSON.stringify(r.j))
  const checked = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '1,2', '10', 'nes'], { encoding: 'utf8' })
  assert.equal(checked.status, 0, checked.stderr)
  r = call('shot', entry, '--target', 'nes', '--at', '1', '--size', '256x240', '-o', dir, '--json')
  assert.notEqual(r.p.status, 0); assert.match(r.j.errors[0], /ares returned 283x242/)
  console.log('ares native-size discovery and incompatible-size refusal passed')
} finally { rmSync(dir, { recursive: true, force: true }) }
