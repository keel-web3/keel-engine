// Real CLI ROMs and T04 software testers for both Dolphin and Azahar models.
import { strict as assert } from 'node:assert'
import { mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture models ')), scope = join(root, 'scope')
mkdirSync(scope)
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', timeout: 300000, env: { ...process.env, TMPDIR: scope } })
  assert.notEqual(p.status, null, p.stderr)
  const j = JSON.parse(p.stdout)
  assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')), 'capture scratch remains')
  return { p, j }
}
try {
  const models = {}
  for (const [target, route, renderer, domain] of [
    ['gamecube', 'dolphin', 'dolphin-software-xfb', 'emulator-video-field'],
    ['wii', 'dolphin', 'dolphin-software-xfb', 'emulator-video-field'],
    ['3ds', 'azahar', 'azahar-software-screens', 'emulator-video-frame'],
    ['new3ds', 'azahar', 'azahar-software-screens', 'emulator-video-frame']
  ]) {
    const record = name => call('record', entry, '--target', target, '--from', '0', '--to', '2', '--fps', '10', '-o', join(root, target + name), '--json')
    const a = record('-a'), b = record('-b')
    assert.equal(a.p.status, 0, a.p.stderr + a.p.stdout); assert.equal(b.p.status, 0, b.p.stderr + b.p.stdout)
    assert.equal(a.j.route, route); assert.equal(a.j.renderer, renderer); assert.equal(a.j.tickDomain, domain)
    assert.deepEqual(a.j.frames.map(f => f.tick), [0, 1, 2]); assert.equal(a.j.exact, false)
    models[target] = a.j
    assert.equal(a.j.rom, b.j.rom); assert.deepEqual(readFileSync(a.j.clip), readFileSync(b.j.clip))
    if (route === 'azahar') { assert.equal(a.j.model, target); assert.equal(a.j.width, 400); assert.equal(a.j.height, 480) }
    else { assert.equal(a.j.boot, target === 'wii' ? 'dolphin-hle-ios' : 'dolphin-hle-ipl') }
    const summary = join(root, target + '.json'); writeFileSync(summary, JSON.stringify(a.j))
    const verify = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '0,1,2', '10', target], { encoding: 'utf8' })
    assert.equal(verify.status, 0, verify.stderr)
    const exact = call('shot', entry, '--target', target, '--exact', '-o', join(root, target + '-exact'), '--json')
    assert.notEqual(exact.p.status, 0); assert.match(exact.j.errors[0], /exact capture is not proven/)
    const many = call('shot', entry, '--target', target, '--at', Array.from({ length: 65 }, (_, i) => i).join(','), '-o', join(root, target + '-count'), '--json')
    assert.notEqual(many.p.status, 0); assert.match(many.j.errors[0], /at most 64/)
    const tape = join(root, target + '-wrong.json')
    writeFileSync(tape, JSON.stringify({ schema: 'keel-controller-tape@1', target: 'wrong', rom: a.j.rom, tickDomain: domain, frames: 3, inputs: [] }))
    const wrong = call('shot', entry, '--target', target, '--at', '2', '--tape', tape, '-o', join(root, target + '-wrong'), '--json')
    assert.notEqual(wrong.p.status, 0); assert.match(wrong.j.errors[0], /tape identity|controller tape identity/)
    if (target === 'wii' || target === 'new3ds') {
      const size = call('shot', entry, '--target', target, '--at', '0', '--size', '1x1', '-o', join(root, target + '-size'), '--json')
      assert.notEqual(size.p.status, 0); assert.match(size.j.errors[0], /requested size|native resolution/)
      const invalid = join(root, target + '-invalid.json')
      writeFileSync(invalid, JSON.stringify({ schema: 'keel-controller-tape@1', target, rom: a.j.rom, tickDomain: domain, frames: 3, inputs: [{ frame: 0, buttons: 0, [target === 'wii' ? 'wiimote' : 'touch']: 1 }] }))
      const rejected = call('shot', entry, '--target', target, '--at', '2', '--tape', invalid, '-o', join(root, target + '-invalid'), '--json')
      assert.notEqual(rejected.p.status, 0); assert.match(rejected.j.errors[0], target === 'wii' ? /unsupported controller tape input field wiimote/ : /unsupported controller tape input field touch/)
      writeFileSync(invalid, JSON.stringify({ schema: 'keel-controller-tape@1', target, rom: a.j.rom, tickDomain: domain, frames: 3, inputs: [{ frame: 0, buttons: 0, axis: 1 }] }))
      const axis = call('shot', entry, '--target', target, '--at', '2', '--tape', invalid, '-o', join(root, target + '-axis'), '--json')
      assert.notEqual(axis.p.status, 0); assert.match(axis.j.errors[0], /unsupported controller tape input field axis/)
    }
    console.log(`${target}: real model, native raster, repeat, APNG and refusals pass`)
  }
  const tape = join(root, '3ds-held.json')
  writeFileSync(tape, JSON.stringify({ schema: 'keel-controller-tape@1', target: '3ds', rom: models['3ds'].rom, tickDomain: 'emulator-video-frame', frames: 121, inputs: [{ frame: 0, buttons: 1 }] }))
  const idle = call('shot', entry, '--target', '3ds', '--at', '120', '-o', join(root, 'idle'), '--json')
  const held = call('shot', entry, '--target', '3ds', '--at', '120', '--tape', tape, '-o', join(root, 'held'), '--json')
  assert.equal(idle.p.status, 0, idle.p.stderr + idle.p.stdout); assert.equal(held.p.status, 0, held.p.stderr + held.p.stdout)
  assert.equal(held.j.tapeTickDomain, 'emulator-video-frame')
  assert.notDeepEqual(readFileSync(idle.j.frames[0].path), readFileSync(held.j.frames[0].path), 'real 3DS controller input must change pixels')
  console.log('3DS controller tape changes real framebuffer pixels')
} finally { rmSync(root, { recursive: true, force: true }) }
