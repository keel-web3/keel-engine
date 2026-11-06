// Real 3DS/New 3DS controller and refusal checks, independent of the repeat gate.
import { strict as assert } from 'node:assert'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture model input '))
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', timeout: 300000, env: process.env })
  assert.notEqual(p.status, null, p.stderr)
  return { p, j: JSON.parse(p.stdout) }
}
try {
  const idle = call('shot', entry, '--target', '3ds', '--at', '120', '-o', join(root, 'idle'), '--json')
  assert.equal(idle.p.status, 0, idle.p.stderr + idle.p.stdout)
  const tape = join(root, 'tape.json')
  writeFileSync(tape, JSON.stringify({ schema: 'keel-controller-tape@1', target: '3ds', rom: idle.j.rom, tickDomain: 'emulator-video-frame', frames: 121, inputs: [{ frame: 0, buttons: 1 }] }))
  const held = call('shot', entry, '--target', '3ds', '--at', '120', '--tape', tape, '-o', join(root, 'held'), '--json')
  assert.equal(held.p.status, 0, held.p.stderr + held.p.stdout)
  assert.equal(held.j.tapeTickDomain, 'emulator-video-frame')
  assert.notDeepEqual(readFileSync(idle.j.frames[0].path), readFileSync(held.j.frames[0].path), 'controller must change real pixels')
  const base = call('shot', entry, '--target', 'new3ds', '--at', '2', '-o', join(root, 'new'), '--json')
  assert.equal(base.p.status, 0, base.p.stderr + base.p.stdout); assert.equal(base.j.model, 'new3ds')
  const input = { schema: 'keel-controller-tape@1', target: 'new3ds', rom: base.j.rom, tickDomain: 'emulator-video-frame', frames: 3, inputs: [{ frame: 0, buttons: 1 }] }
  writeFileSync(tape, JSON.stringify(input))
  const valid = call('shot', entry, '--target', 'new3ds', '--at', '2', '--tape', tape, '-o', join(root, 'valid'), '--json')
  assert.equal(valid.p.status, 0, valid.p.stderr + valid.p.stdout); assert.equal(valid.j.tapeTickDomain, 'emulator-video-frame')
  input.target = '3ds'; writeFileSync(tape, JSON.stringify(input))
  const wrong = call('shot', entry, '--target', 'new3ds', '--at', '2', '--tape', tape, '-o', join(root, 'wrong'), '--json')
  assert.notEqual(wrong.p.status, 0); assert.match(wrong.j.errors[0], /controller tape identity/)
  input.target = 'new3ds'
  input.inputs[0].touch = 1; writeFileSync(tape, JSON.stringify(input))
  const touch = call('shot', entry, '--target', 'new3ds', '--at', '2', '--tape', tape, '-o', join(root, 'touch'), '--json')
  assert.notEqual(touch.p.status, 0); assert.match(touch.j.errors[0], /unsupported controller tape input field touch/)
  delete input.inputs[0].touch; input.axis = 1; writeFileSync(tape, JSON.stringify(input))
  const axis = call('shot', entry, '--target', 'new3ds', '--at', '2', '--tape', tape, '-o', join(root, 'axis'), '--json')
  assert.notEqual(axis.p.status, 0); assert.match(axis.j.errors[0], /unsupported controller tape field axis/)
  console.log('3DS pixels respond to digital input; New 3DS tape, touch and axis checks pass')
} finally { rmSync(root, { recursive: true, force: true }) }
