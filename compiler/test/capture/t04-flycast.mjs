// Real Molten-built Dreamcast ROM and T04's no-window Flycast renderer.
import { strict as assert } from 'node:assert'
import { createHash } from 'node:crypto'
import { mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture dreamcast ')), scope = join(root, 'scope')
mkdirSync(scope)
const hash = path => createHash('sha256').update(readFileSync(path)).digest('hex')
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', timeout: 300000, env: { ...process.env, TMPDIR: scope } })
  assert.notEqual(p.status, null, p.stderr)
  const j = JSON.parse(p.stdout)
  assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')), 'capture scratch remains')
  return { p, j }
}
try {
  const record = name => call('record', entry, '--target', 'dreamcast', '--from', '0', '--to', '2', '--fps', '10', '-o', join(root, name), '--json')
  const a = record('record-a'), b = record('record-b')
  assert.equal(a.p.status, 0, a.p.stderr + a.p.stdout); assert.equal(b.p.status, 0, b.p.stderr + b.p.stdout)
  assert.equal(a.j.route, 'flycast'); assert.equal(a.j.renderer, 'flycast-opengl-egl-pbuffer')
  assert.equal(a.j.tickDomain, 'emulator-render-presentation'); assert.equal(a.j.boot, 'flycast-hle-reios')
  assert.equal(a.j.romBuild, 'capture-debug-prefix-mapped'); assert.equal(a.j.sizeSource, 'tester-native'); assert.ok(a.j.width > 0 && a.j.height > 0); assert.equal(a.j.exact, false)
  assert.equal(a.j.rom, b.j.rom); assert.deepEqual(readFileSync(a.j.clip), readFileSync(b.j.clip))
  const summary = join(root, 'summary.json'); writeFileSync(summary, JSON.stringify(a.j))
  const verify = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '0,1,2', '10', 'dreamcast'], { encoding: 'utf8' })
  assert.equal(verify.status, 0, verify.stderr)
  const idle = call('shot', entry, '--target', 'dreamcast', '--at', '120', '-o', join(root, 'idle'), '--json')
  assert.equal(idle.p.status, 0, idle.p.stderr + idle.p.stdout)
  const tape = join(root, 'pad.json'), input = { schema: 'keel-controller-tape@1', target: 'dreamcast', rom: idle.j.rom, tickDomain: 'emulator-render-presentation', frames: 121, inputs: [{ frame: 0, buttons: 4 }] }
  writeFileSync(tape, JSON.stringify(input))
  const held = call('shot', entry, '--target', 'dreamcast', '--at', '120', '--tape', tape, '-o', join(root, 'held'), '--json')
  assert.equal(held.p.status, 0, held.p.stderr + held.p.stdout); assert.equal(held.j.tapeTickDomain, input.tickDomain)
  assert.notEqual(hash(idle.j.frames[0].path), hash(held.j.frames[0].path), 'digital controller must change actual pixels')
  input.inputs[0].axis = 1; writeFileSync(tape, JSON.stringify(input))
  const axis = call('shot', entry, '--target', 'dreamcast', '--at', '2', '--tape', tape, '-o', join(root, 'axis'), '--json')
  assert.notEqual(axis.p.status, 0); assert.match(axis.j.errors[0], /unsupported controller tape input field axis/)
  delete input.inputs[0].axis; input.target = 'wii'; writeFileSync(tape, JSON.stringify(input))
  const wrong = call('shot', entry, '--target', 'dreamcast', '--at', '2', '--tape', tape, '-o', join(root, 'wrong'), '--json')
  assert.notEqual(wrong.p.status, 0); assert.match(wrong.j.errors[0], /controller tape identity/)
  const exact = call('shot', entry, '--target', 'dreamcast', '--exact', '-o', join(root, 'exact'), '--json')
  assert.notEqual(exact.p.status, 0); assert.match(exact.j.errors[0], /exact capture is not proven/)
  const many = call('shot', entry, '--target', 'dreamcast', '--at', Array.from({ length: 65 }, (_, i) => i).join(','), '-o', join(root, 'many'), '--json')
  assert.notEqual(many.p.status, 0); assert.match(many.j.errors[0], /at most 64/)
  const size = call('shot', entry, '--target', 'dreamcast', '--at', '0', '--size', '1x1', '-o', join(root, 'size'), '--json')
  assert.notEqual(size.p.status, 0); assert.match(size.j.errors[0], /requested size/)
  for (const [target, backend] of [['wiiu', /Cemu/], ['ps3', /RPCS3/]]) {
    const unavailable = call('shot', entry, '--target', target, '-o', join(root, target), '--json')
    assert.notEqual(unavailable.p.status, 0); assert.match(unavailable.j.errors[0], backend)
  }
  console.log('Dreamcast real CLI: native raster, repeat, decoded APNG, input pixels, refusals and scratch cleanup pass')
} finally { rmSync(root, { recursive: true, force: true }) }
