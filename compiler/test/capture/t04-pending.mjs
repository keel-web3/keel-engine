// Pending console routes must fail honestly until their real testers are delivered.
import { strict as assert } from 'node:assert'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'

const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture pending '))
const scope = join(root, 'scope'), testers = join(root, 'testers')
mkdirSync(scope); mkdirSync(testers)
const env = { ...process.env, TMPDIR: scope, KEEL_CAPTURE_TESTERS_DIR: testers }
function call(target, ...args) {
  const p = spawnSync(molten, ['shot', entry, '--target', target, '-o', join(root, target), '--json', ...args], { env, encoding: 'utf8', timeout: 30000 })
  assert.notEqual(p.status, null, p.stderr)
  assert.notEqual(p.status, 0, p.stdout)
  const result = JSON.parse(p.stdout)
  assert.equal(result.code, 'MOL1501')
  assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')))
  return result
}
try {
  for (const [target, family, backend] of [['wiiu', 'cemu', /Cemu/], ['ps3', 'rpcs3', /RPCS3/], ['ps2', 'pcsx2', /unsupported tester target/], ['xbox', 'xemu', /unsupported tester target/], ['xbox360', 'xenia', /unsupported tester target/]]) {
    const setup = call(target)
    assert.equal(setup.stage, 'host')
    assert.match(setup.errors[0], new RegExp(`could not set up ${family} capture tester`))
    assert.match(setup.errors[0], /usage: node setup\.mjs/)
    for (const [option, detail] of [['--exact', /exact capture/], ['--seed', /seed override/], ['--camera', /camera and object/], ['--object', /camera and object/]]) {
      const args = option === '--exact' ? [option] : [option, '1']
      assert.match(call(target, ...args).errors[0], detail)
    }
    const ticks = Array.from({ length: 65 }, (_, i) => i).join(',')
    assert.match(call(target, '--at', ticks).errors[0], /at most 64/)

    const request = join(root, `${target}.json`), summary = join(root, `${target}-summary.json`)
    writeFileSync(request, JSON.stringify({ schema: 'molten-capture-request@1', target, exact: false, entry, output: root, scratch: scope, rom: entry, tester: entry }))
    const runner = spawnSync('node', [resolve('compiler/testers/capture/run.mjs'), request, summary], { env, encoding: 'utf8', timeout: 30000 })
    assert.notEqual(runner.status, 0)
    const refusal = JSON.parse(readFileSync(summary, 'utf8'))
    assert.equal(refusal.ok, false); assert.match(refusal.errors[0], backend)
  }
  console.log('Pending console setup, runner and bounded-option refusals pass (no framebuffer claimed)')
} finally { rmSync(root, { recursive: true, force: true }) }
