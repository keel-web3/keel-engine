// Real Molten-built 3DS and New3DS ROMs: startup, repeated pixels and HID input.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const [root, runner, entry, rom3ds, romNew3ds, tester, oldTester] = process.argv.slice(2).map(x => resolve(x))
const scratch = join(root, 'scratch')
const hash = p => createHash('sha256').update(readFileSync(p)).digest('hex')
mkdirSync(scratch, { recursive: true })
function run(name, req, ok = true) {
  const request = join(root, name + '.request.json'), summary = join(root, name + '.summary.json')
  writeFileSync(request, JSON.stringify(req))
  const p = spawnSync(process.execPath, [runner, request, summary], { encoding: 'utf8', timeout: 150000 })
  const result = JSON.parse(readFileSync(summary))
  assert.equal(p.status === 0, ok, `${name}: ${p.stderr} ${JSON.stringify(result.errors)}`)
  assert.equal(result.ok, ok)
  assert.deepEqual(readdirSync(scratch), [], 'capture scratch remains')
  return result
}
for (const [model, rom] of [['3ds', rom3ds], ['new3ds', romNew3ds]]) {
  const base = { schema: 'molten-capture-request@1', entry, target: model, exact: false, rom,
    expectedRom: 'sha256:' + hash(rom), expectedSource: 'sha256:' + hash(entry), tester, scratch, at: [0, 1, 2, 60, 120] }
  let reference
  for (let i = 0; i < 3; i++) {
    const result = run(`${model}-repeat-${i}`, { ...base, output: join(root, `${model}-repeat-${i}`) })
    assert.equal(result.model, model)
    assert.equal(result.tickDomain, 'emulator-video-frame')
    assert(result.frames.every(f => f.width === 400 && f.height === 480))
    const pictures = result.frames.map(f => hash(f.path))
    if (reference) assert.deepEqual(pictures, reference, `${model}: repeated real frames differ`)
    else reference = pictures
  }
  const tape = join(root, model + '-a.json')
  writeFileSync(tape, JSON.stringify({ schema: 'keel-controller-tape@1', target: model, rom: base.expectedRom,
    tickDomain: 'emulator-video-frame', frames: 121, inputs: [{ frame: 0, buttons: 1 }] }))
  const held = run(`${model}-held`, { ...base, at: [120], tape, output: join(root, `${model}-held`) })
  assert.equal(held.tapeTickDomain, 'emulator-video-frame')
  assert.notEqual(hash(held.frames[0].path), reference[4], `${model}: A must change the real picture`)
  const old = run(`${model}-old`, { ...base, tester: oldTester, at: [0], output: join(root, `${model}-old`) }, false)
  assert.match(old.errors[0], /keel-azahar-capture@3/)
  const exact = run(`${model}-exact`, { ...base, exact: true, at: [0], output: join(root, `${model}-exact`) }, false)
  assert.match(exact.errors[0], /exact mode is not proven/)
  console.log(`${model}: repeated Molten frames and A input pass`, reference.join(' '), hash(held.frames[0].path))
}
