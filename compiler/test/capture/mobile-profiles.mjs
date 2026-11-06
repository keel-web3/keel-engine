// Inventory and target-cut checks. The capture host here is a plumbing stub.
import { strict as assert } from 'node:assert'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture profiles '))
const stub = resolve('compiler/test/capture/stub.mjs'), inspect = join(root, 'inspect.mjs')
writeFileSync(inspect, `#!/usr/bin/env node\nimport {readFileSync,readdirSync,writeFileSync} from 'node:fs'; import {dirname,join} from 'node:path'; const req=JSON.parse(readFileSync(process.argv[2]));const dir=join(dirname(process.argv[2]),'source');writeFileSync(join(req.output,'slice.txt'),readdirSync(dir).filter(x=>x.endsWith('.hpp')).sort().map(x=>readFileSync(join(dir,x),'utf8')).join('\\n'));await import(${JSON.stringify(pathToFileURL(stub).href)});\n`, { mode: 0o755 })
let sequence = 0
function call(target, source = entry, extra = []) {
  const output = join(root, `${target}-${sequence++}`); mkdirSync(output)
  const p = spawnSync(molten, ['shot', source, '--target', target, '-o', output, '--json', ...extra], { encoding: 'utf8', env: { ...process.env, MOLTEN_CAPTURE_TEST_HOST: inspect }, timeout: 120000 })
  assert.notEqual(p.status, null, p.stderr)
  return { p, j: JSON.parse(p.stdout), output }
}
try {
  const targets = resolve('recipes/targets')
  const testers = new Set(['ios-simulator', 'android-emulator', 'native', 'mac-app', 'windows-pc'])
  const profiles = readdirSync(targets).filter(x => x.endsWith('.json')).map(x => JSON.parse(readFileSync(join(targets, x))))
    .filter(p => p.builder === 'cmake-native' && p.facts?.draws === 'gpu-modern' && testers.has(p.tester))
  assert.ok(profiles.length >= 6, 'mobile and desktop drawable profile inventory is incomplete')
  for (const profile of profiles) {
    const { j } = call(profile.id, entry, ['--exact'])
    assert.notEqual(j.errors?.[0]?.includes('unsupported capture target'), true, profile.id)
  }
  for (const target of ['mac', 'steam-linux']) {
    const { p, j } = call(target)
    assert.notEqual(p.status, 0); assert.equal(j.code, 'MOL1501'); assert.equal(j.stage, 'build')
    assert.match(j.errors[0], /profile is not installed|no build backend/)
  }
  for (const target of ['ios', 'android']) {
    for (const [args, reason] of [
      [['--exact'], /exact capture is not supported/],
      [['--camera', 'chase'], /camera and object capture are not supported/],
      [['--seed', '7'], /does not support a seed override/],
      [['--at', '1000001'], /ticks must be integers/],
      [['--size', '4097x1'], /size must be/],
    ]) {
      const { p, j } = call(target, entry, args)
      assert.notEqual(p.status, 0); assert.equal(j.code, 'MOL1501'); assert.equal(j.stage, 'input')
      assert.match(j.errors[0], reason); assert.equal(j.diagnostics[0].code, 'MOL1501')
    }
  }
  {
    const out = join(root, 'bad-jobs'); mkdirSync(out)
    const p = spawnSync(molten, ['shot', entry, '--target', 'ios', '-o', out, '--json'], { encoding: 'utf8', env: { ...process.env, KEEL_JOBS: '0' }, timeout: 30000 })
    const j = JSON.parse(p.stdout)
    assert.notEqual(p.status, 0); assert.equal(j.code, 'MOL1501'); assert.match(j.errors[0], /invalid KEEL_JOBS/)
  }
  const fixture = join(root, 'cut.mol')
  writeFileSync(fixture, `module cut\nevent begin { seed: u32 }\nkind A {\n  tier core\n  key id: u32\n  var heat: i32 = 0\n  rule cool {\n    heat = heat - 1\n  }\n}\nstate game {\n  on begin(e) {\n    spawn A { id: 0 }\n  }\n}\ntarget where bits >= 64 {\n  fix A.rule.cool = heat - 2\n}\n`)
  const native = call('native', fixture), windows = call('steam-mac', fixture)
  assert.equal(native.p.status, 0, native.p.stderr + native.p.stdout)
  assert.equal(windows.p.status, 0, windows.p.stderr + windows.p.stdout)
  assert.equal(windows.j.route, 'desktop-app-reference'); assert.equal(windows.j.profile, 'steam-mac')
  const shared = readFileSync(join(native.output, 'slice.txt'), 'utf8'), cut = readFileSync(join(windows.output, 'slice.txt'), 'utf8')
  assert.notEqual(cut, shared, 'the selected desktop profile must change the generated slice')
  assert.match(cut, /mol::sub\(t\.heat\[r\], 2\)/)
  assert.match(shared, /mol::sub\(t\.heat\[r\], 1\)/)
  console.log(`drawable profile inventory ${profiles.length}, desktop profile cut and stub transport pass`)
} finally { rmSync(root, { recursive: true, force: true }) }
