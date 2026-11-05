// Real CLI, ROM builder and T04 mGBA process; requires the installed target toolchain and tester.
import { strict as assert } from 'node:assert'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture controller '))
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', timeout: 240000, env: process.env })
  assert.notEqual(p.status, null, p.stderr)
  return { p, j: JSON.parse(p.stdout) }
}
try {
  const run = (dir, ...extra) => call('record', entry, '--target', 'gba', '--from', '0', '--to', '2', '--fps', '10', '-o', join(root, dir), '--json', ...extra)
  const a = run('one'), b = run('two')
  assert.equal(a.p.status, 0, a.p.stderr + a.p.stdout); assert.equal(b.p.status, 0, b.p.stderr + b.p.stdout)
  assert.equal(a.j.rom, b.j.rom); assert.deepEqual(readFileSync(a.j.clip), readFileSync(b.j.clip))
  const summary = join(root, 'summary.json'); writeFileSync(summary, JSON.stringify(a.j))
  const verify = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '0,1,2', '10', 'gba'], { encoding: 'utf8' })
  assert.equal(verify.status, 0, verify.stderr)
  const tape = join(root, 'pad.json')
  writeFileSync(tape, JSON.stringify({ schema: 'keel-controller-tape@1', target: 'gba', rom: a.j.rom, tickDomain: 'emulator-video-frame', frames: 181, inputs: [{ frame: 0, buttons: 64 }] }))
  const idle = call('shot', entry, '--target', 'gba', '--at', '180', '-o', join(root, 'idle'), '--json')
  const held = call('shot', entry, '--target', 'gba', '--at', '180', '--tape', tape, '-o', join(root, 'held'), '--json')
  assert.equal(idle.p.status, 0, idle.p.stderr + idle.p.stdout); assert.equal(held.p.status, 0, held.p.stderr + held.p.stdout)
  assert.equal(held.j.inputIdentity, 'rom-sha256-and-video-frame-controller-tape')
  assert.notDeepEqual(readFileSync(idle.j.frames[0].path), readFileSync(held.j.frames[0].path))
  const scripted = join(root, 'input.json')
  writeFileSync(scripted, JSON.stringify({ schema: 'molten-replay@1', entry, target: 'gba', seed: 7, frames: 120, inputs: [{ frame: 0, set: 'input.pad', value: 4 }] }))
  const embedded = call('shot', entry, '--target', 'gba', '--at', '60', '--input', scripted, '-o', join(root, 'embedded'), '--json')
  assert.equal(embedded.p.status, 0, embedded.p.stderr + embedded.p.stdout)
  assert.equal(embedded.j.inputIdentity, 'caller-supplied-builder-receipt'); assert.notEqual(embedded.j.rom, a.j.rom)
  console.log('GBA real CLI: repeated APNG decodes and controller tape changes pixels')
} finally { rmSync(root, { recursive: true, force: true }) }
