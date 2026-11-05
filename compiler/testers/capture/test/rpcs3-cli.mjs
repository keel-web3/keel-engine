// Exercise the real Molten PS3 builder and RPCS3 RSX capture path.
import { strict as assert } from 'node:assert'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { inflateSync } from 'node:zlib'

const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const keep = process.env.T04_RPCS3_EVIDENCE
const root = keep ? resolve(keep) : mkdtempSync(join(tmpdir(), 'capture rpcs3 '))
const scope = join(root, 'scope'), old = join(root, 'old tester')
mkdirSync(scope, { recursive: true }); mkdirSync(old, { recursive: true })
symlinkSync('/bin/true', join(old, 'rpcs3_capture'))
const hash = p => createHash('sha256').update(readFileSync(p)).digest('hex')
function call(name, command, args, env = {}) {
  const p = spawnSync('timeout', ['--signal=TERM', '--kill-after=10s', '300s', molten, command, entry, '--target', 'ps3', '-o', join(root, name), '--json', ...args], {
    encoding: 'utf8', timeout: 320000, env: { ...process.env, TMPDIR: scope, ...env }
  })
  assert.notEqual(p.status, null, `${name}: ${p.stderr}`)
  assert.notEqual(p.status, 124, `${name}: timed out`)
  const result = JSON.parse(p.stdout)
  writeFileSync(join(root, name + '.json'), p.stdout)
  writeFileSync(join(root, name + '.stderr'), p.stderr)
  assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')), `${name}: scratch remains`)
  return { p, result }
}
function success(name, command, args) {
  const { p, result } = call(name, command, args)
  assert.equal(p.status, 0, p.stderr + p.stdout)
  assert.equal(result.route, 'rpcs3'); assert.equal(result.renderer, 'rpcs3-opengl-egl-rsx-texture')
  assert.equal(result.tickDomain, 'rpcs3-rsx-presentation'); assert.equal(result.clock, 'rpcs3-default-host-clock')
  assert.equal(result.width, 1280); assert.equal(result.height, 720); assert.equal(result.sizeSource, 'tester-native')
  assert.equal(result.exact, false); assert.equal(result.sourceIdentity, 'entry-sha256-only')
  assert.ok(result.frames.every(f => f.width === 1280 && f.height === 720))
  return result
}
function nonblank(path) {
  const png = readFileSync(path), chunks = []; let pos = 8
  while (pos < png.length) {
    const n = png.readUInt32BE(pos), type = png.toString('ascii', pos + 4, pos + 8)
    if (type === 'IDAT') chunks.push(png.subarray(pos + 8, pos + 8 + n))
    pos += n + 12
  }
  const pixels = inflateSync(Buffer.concat(chunks)), width = png.readUInt32BE(16), height = png.readUInt32BE(20)
  let first
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
    const rgb = pixels.readUIntBE(y * (width * 4 + 1) + 1 + x * 4, 3)
    if (first === undefined) first = rgb
    else if (rgb !== first) return true
  }
  return false
}
try {
  const testerDir = process.env.KEEL_CAPTURE_TESTERS_DIR
  assert.ok(testerDir && readdirSync(testerDir).length === 0, 'automatic setup needs an empty tester directory')
  const a = success('shot-a', 'shot', ['--at', '0,30,60'])
  assert.deepEqual(readdirSync(testerDir), [], 'automatic setup unexpectedly installed a persistent tester')
  const setup = spawnSync('node', [resolve(process.env.KEEL_ENGINE, 'compiler/testers/capture/setup.mjs'), 'rpcs3', join(testerDir, 'rpcs3_capture')], { encoding:'utf8', timeout:300000 })
  writeFileSync(join(root, 'setup.json'), setup.stdout)
  assert.equal(setup.status, 0, setup.stderr + setup.stdout)
  assert.equal(JSON.parse(setup.stdout).version, 'keel-rpcs3-capture@1')
  const b = success('shot-b', 'shot', ['--at', '0,30,60'])
  assert.deepEqual(a.frames.map(f => f.tick), [0, 30, 60])
  assert.ok(nonblank(a.frames[2].path), 'RSX frame is blank')
  assert.deepEqual(a.frames.map(f => hash(f.path)), b.frames.map(f => hash(f.path)), 'same-PC RSX frames differ')
  const record = success('record', 'record', ['--from', '0', '--to', '2', '--fps', '10'])
  const verify = spawnSync('python3', [resolve(process.env.T04_APNG_VERIFY), join(root, 'record.json'), '0,1,2', '10', 'ps3'], { encoding: 'utf8', timeout: 120000 })
  assert.equal(verify.status, 0, verify.stderr); writeFileSync(join(root, 'verify.log'), verify.stdout)
  for (const [name, args, pattern] of [
    ['exact', ['--exact'], /exact capture/], ['seed', ['--seed', '1'], /seed override/],
    ['camera', ['--camera', '1'], /camera and object/], ['object', ['--object', '1'], /camera and object/],
    ['unknown', ['--no-such-option'], /unknown option/],
    ['bounds', ['--at', Array.from({ length: 65 }, (_, i) => i).join(',')], /at most 64/],
    ['size', ['--size', '1x1'], /requested size/]
  ]) {
    const { p, result } = call(name, 'shot', args)
    assert.notEqual(p.status, 0); assert.equal(result.code, 'MOL1501'); assert.match(result.errors[0], pattern)
  }
  const outdated = call('old', 'shot', [], { KEEL_CAPTURE_TESTERS_DIR: old })
  assert.notEqual(outdated.p.status, 0); assert.equal(outdated.result.code, 'MOL1501')
  assert.match(outdated.result.errors[0], /capture extension/)
  const replay = JSON.parse(readFileSync(resolve(process.env.KEEL_ENGINE, 'compiler/examples/early3d_play.replay.json'), 'utf8'))
  replay.target = 'ps3'
  const input = join(root, 'input.json'), tape = join(root, 'tape.json')
  writeFileSync(input, JSON.stringify(replay)); writeFileSync(tape, '{}')
  for (const [name, flag, path] of [['input', '--input', input], ['tape', '--tape', tape]]) {
    const { p, result } = call(name, 'shot', [flag, path])
    assert.notEqual(p.status, 0); assert.equal(result.code, 'MOL1501')
    assert.match(result.errors[0], new RegExp(`unsupported RPCS3 request field: ${name}`))
  }
  const runner = resolve(process.env.KEEL_ENGINE, 'compiler/testers/capture/run.mjs')
  for (const key of ['input', 'inputReceipt', 'tape', 'unknownField']) {
    const request = join(root, `runner-${key}.json`), summary = join(root, `runner-${key}-summary.json`)
    writeFileSync(request, JSON.stringify({ schema: 'molten-capture-request@1', target: 'ps3', exact: false, entry, output: root, scratch: scope, rom: entry, tester: entry, [key]: entry }))
    const before = readdirSync(scope).sort()
    const p = spawnSync('timeout', ['30s', 'node', runner, request, summary], { encoding: 'utf8' })
    assert.notEqual(p.status, 0); assert.match(JSON.parse(readFileSync(summary, 'utf8')).errors[0], new RegExp(`unsupported RPCS3 request field: ${key}`))
    assert.deepEqual(readdirSync(scope).sort(), before)
  }
  console.log('Real RPCS3 CLI RSX shots, decoded APNG, refusals and scratch cleanup pass')
  console.log(JSON.stringify({ roms: [a.rom, b.rom, record.rom], frames: a.frames.map(f => hash(f.path)), apng: hash(record.clip) }))
} finally { if (!keep) rmSync(root, { recursive: true, force: true }) }
