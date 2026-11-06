// Real GBA integration with T04's separately supplied dispatcher and opt-in mGBA tester.
import { strict as assert } from 'node:assert'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 't04 gba '))
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', env: process.env, timeout: 180000 })
  assert.notEqual(p.status, null, p.stderr)
  return { p, j: JSON.parse(p.stdout) }
}
try {
  const out = join(root, 'native frames')
  let r = call('record', entry, '--target', 'gba', '--from', '0', '--to', '2', '--fps', '10', '-o', out, '--json')
  assert.equal(r.p.status, 0, r.p.stderr + r.p.stdout)
  assert.equal(r.j.route, 'mgba'); assert.equal(r.j.tickDomain, 'emulator-video-frame')
  assert.equal(r.j.sourceIdentity, 'entry-sha256-only'); assert.match(r.j.entrySha256, /^sha256:[0-9a-f]{64}$/)
  assert.equal(r.j.width, 240); assert.equal(r.j.height, 160); assert.equal(r.j.sizeSource, 'tester-native')
  assert.deepEqual(r.j.frames.map(f => f.tick), [0, 1, 2])
  assert.match(r.j.rom, /^sha256:[0-9a-f]{64}$/); assert.match(r.j.tester, /^sha256:[0-9a-f]{64}$/)
  const summary = join(root, 'summary.json'); writeFileSync(summary, JSON.stringify(r.j))
  const checked = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '0,1,2', '10', 'gba'], { encoding: 'utf8' })
  assert.equal(checked.status, 0, checked.stderr)
  r = call('shot', entry, '--target', 'gba', '--at', '0', '--size', '320x240', '-o', join(root, 'wrong-size'), '--json')
  assert.notEqual(r.p.status, 0); assert.match(r.j.errors[0], /native resolution is 240x160/)
  r = call('shot', entry, '--target', 'gba', '--input', 'missing', '-o', root, '--json')
  assert.notEqual(r.p.status, 0); assert.match(r.j.errors[0], /--input must be/)
  r = call('shot', entry, '--target', 'gba', '--tape', 'missing', '-o', root, '--json')
  assert.notEqual(r.p.status, 0); assert.match(r.j.errors[0], /tape.*does not exist|does not exist.*tape|tape.*file|file.*tape/)
  console.log('T04 GBA: real mGBA, native-size discovery, frame-zero record and refusals passed')
} finally { rmSync(root, { recursive: true, force: true }) }
