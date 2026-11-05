// Real PSP ROM builder and PPSSPP software display-frame capture.
import { strict as assert } from 'node:assert'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture psp '))
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', timeout: 300000, env: process.env })
  assert.notEqual(p.status, null, p.stderr)
  return { p, j: JSON.parse(p.stdout) }
}
try {
  const r = call('record', entry, '--target', 'psp', '--from', '0', '--to', '2', '--fps', '10', '-o', join(root, 'record'), '--json')
  assert.equal(r.p.status, 0, r.p.stderr + r.p.stdout)
  assert.equal(r.j.route, 'ppsspp'); assert.equal(r.j.renderer, 'ppsspp-software')
  assert.equal(r.j.tickDomain, 'emulator-display-flip'); assert.equal(r.j.width, 480); assert.equal(r.j.height, 272)
  assert.deepEqual(r.j.frames.map(f => f.tick), [0, 1, 2]); assert.equal(r.j.exact, false)
  const summary = join(root, 'summary.json'); writeFileSync(summary, JSON.stringify(r.j))
  const checked = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '0,1,2', '10', 'psp'], { encoding: 'utf8' })
  assert.equal(checked.status, 0, checked.stderr)
  const tape = join(root, 'controller.json')
  writeFileSync(tape, JSON.stringify({ schema: 'keel-controller-tape@1', target: 'psp', rom: r.j.rom, tickDomain: 'emulator-display-flip', frames: 3, inputs: [{ frame: 0, buttons: 0x4000 }] }))
  const taped = call('shot', entry, '--target', 'psp', '--at', '2', '--tape', tape, '-o', join(root, 'taped'), '--json')
  assert.equal(taped.p.status, 0, taped.p.stderr + taped.p.stdout)
  assert.equal(taped.j.tapeTickDomain, 'emulator-display-flip'); assert.equal(taped.j.inputIdentity, 'rom-sha256-and-controller-tape')
  const bad = call('shot', entry, '--target', 'psp', '--exact', '-o', join(root, 'bad'), '--json')
  assert.notEqual(bad.p.status, 0); assert.match(bad.j.errors[0], /exact capture is not proven/)
  console.log('PSP real CLI: software display flips, controller tape and decoded APNG pass; exact refuses')
} finally { rmSync(root, { recursive: true, force: true }) }
