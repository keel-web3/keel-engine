// End-to-end NES ROM and ares capture; the tester's own raw frame size is explicit.
import { strict as assert } from 'node:assert'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry, replayPath] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'ares capture ')), out = join(root, 'output space')
const replay = JSON.parse(readFileSync(replayPath, 'utf8'))
replay.entry = entry; replay.target = 'nes'; delete replay.rom
const input = join(root, 'input.json'); writeFileSync(input, JSON.stringify(replay))
function invoke(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', env: process.env, timeout: 180000 })
  assert.notEqual(p.status, null, p.stderr)
  let json
  try { json = JSON.parse(p.stdout) } catch { throw Error(`invalid JSON: ${p.stdout}\n${p.stderr}`) }
  return { p, json }
}
try {
  const base = invoke('shot', entry, '--target', 'nes', '--at', '100,300', '--size', '283x242', '-o', out, '--json')
  assert.equal(base.p.status, 0, base.p.stderr + base.p.stdout)
  assert.equal(base.json.route, 'ares'); assert.equal(base.json.tickDomain, 'emulator-video-frame')
  assert.deepEqual(base.json.frames.map(f => f.tick), [100, 300])
  assert.ok(base.json.frames.every(f => f.tickDomain === 'emulator-video-frame'))
  const recorded = invoke('record', entry, '--target', 'nes', '--input', input, '--from', '300', '--to', '302', '--fps', '10', '--size', '283x242', '-o', out, '--json')
  assert.equal(recorded.p.status, 0, recorded.p.stderr + recorded.p.stdout)
  assert.deepEqual(recorded.json.frames.map(f => f.tick), [300, 301, 302])
  assert.notEqual(recorded.json.rom, base.json.rom)
  const summary = join(root, 'summary.json'); writeFileSync(summary, JSON.stringify(recorded.json))
  const checked = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '300,301,302', '10', 'nes'], { encoding: 'utf8' })
  assert.equal(checked.status, 0, checked.stderr)
  const playedFrame = readFileSync(recorded.json.frames[0].path)
  replay.inputs = replay.inputs.map(event => ({ ...event, value: 0 }))
  writeFileSync(input, JSON.stringify(replay))
  const idle = invoke('shot', entry, '--target', 'nes', '--input', input, '--at', '300', '--size', '283x242', '-o', out, '--json')
  assert.equal(idle.p.status, 0, idle.p.stderr + idle.p.stdout)
  assert.notEqual(idle.json.rom, recorded.json.rom)
  assert.notDeepEqual(readFileSync(idle.json.frames[0].path), playedFrame)
  const size = invoke('shot', entry, '--target', 'nes', '--at', '1', '--size', '256x240', '-o', out, '--json')
  assert.notEqual(size.p.status, 0); assert.equal(size.json.code, 'CAPTURE_HOST_ERROR'); assert.match(size.json.errors[0], /ares returned 283x242/)
  const zero = invoke('shot', entry, '--target', 'nes', '--at', '0', '--size', '283x242', '-o', out, '--json')
  assert.notEqual(zero.p.status, 0); assert.equal(zero.json.code, 'CAPTURE_ERROR'); assert.match(zero.json.errors[0], /video frame 1/)
  replay.rom = 'sha256:' + '0'.repeat(64); writeFileSync(input, JSON.stringify(replay))
  const wrong = invoke('shot', entry, '--target', 'nes', '--input', input, '--at', '1', '--size', '283x242', '-o', out, '--json')
  assert.notEqual(wrong.p.status, 0); assert.equal(wrong.json.code, 'CAPTURE_HOST_ERROR'); assert.match(wrong.json.errors[0], /ROM identity/)
  console.log('ares NES: real ROM, video stops, input replay, ROM identity and decoded APNG passed')
} finally { rmSync(root, { recursive: true, force: true }) }
