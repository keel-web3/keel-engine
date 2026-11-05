// Actual GameCube and 3DS ROMs through the published no-window software testers.
import { strict as assert } from 'node:assert'
import { mkdtempSync, mkdirSync, readdirSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture software ')), scope = join(root, 'scope')
mkdirSync(scope)
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', timeout: 300000, env: { ...process.env, TMPDIR: scope } })
  assert.notEqual(p.status, null, p.stderr)
  const j = JSON.parse(p.stdout)
  assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')), 'capture scratch remains')
  return { p, j }
}
try {
  for (const [target, route, renderer, domain] of [
    ['gamecube', 'dolphin', 'dolphin-software-xfb', 'emulator-video-field'],
    ['3ds', 'azahar', 'azahar-software-screens', 'emulator-video-frame']
  ]) {
    const r = call('shot', entry, '--target', target, '--at', '0,2', '-o', join(root, target), '--json')
    assert.equal(r.p.status, 0, r.p.stderr + r.p.stdout)
    assert.equal(r.j.route, route); assert.equal(r.j.renderer, renderer); assert.equal(r.j.tickDomain, domain)
    assert.deepEqual(r.j.frames.map(f => f.tick), [0, 2]); assert.equal(r.j.exact, false)
    if (target === '3ds') {
      assert.equal(r.j.width, 400); assert.equal(r.j.height, 480)
      assert.equal(r.j.screenLayout, 'top-400x240-bottom-320x240-centered')
      const tape = call('shot', entry, '--target', target, '--tape', 'missing', '-o', join(root, 'bad-tape'), '--json')
      assert.notEqual(tape.p.status, 0); assert.match(tape.j.errors[0], /controller tape is not supported/)
    }
    const exact = call('shot', entry, '--target', target, '--exact', '-o', join(root, 'bad-exact'), '--json')
    assert.notEqual(exact.p.status, 0); assert.match(exact.j.errors[0], /exact capture is not proven/)
    const many = call('shot', entry, '--target', target, '--at', Array.from({ length: 65 }, (_, i) => i).join(','), '-o', join(root, 'bad-count'), '--json')
    assert.notEqual(many.p.status, 0); assert.match(many.j.errors[0], /at most 64/)
  }
  console.log('GameCube and 3DS real CLI shots, timing, refusals and scoped cleanup pass')
} finally { rmSync(root, { recursive: true, force: true }) }
