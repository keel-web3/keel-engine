// Exercise the real Molten Wii U builder and Cemu GX2 capture path.
import { strict as assert } from 'node:assert'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { inflateSync } from 'node:zlib'

const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const keep = process.env.T02_CEMU_EVIDENCE
const root = keep ? resolve(keep) : mkdtempSync(join(tmpdir(), 'capture cemu '))
const scope = join(root, 'scope'), old = join(root, 'old tester')
mkdirSync(scope, { recursive: true }); mkdirSync(old, { recursive: true })
symlinkSync('/bin/true', join(old, 'cemu_capture'))
const hash = p => createHash('sha256').update(readFileSync(p)).digest('hex')
function call(name, command, args, env = {}) {
  const p = spawnSync('timeout', ['--signal=TERM', '--kill-after=10s', '300s', molten, command, entry, '--target', 'wiiu', '-o', join(root, name), '--json', ...args], {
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
  assert.equal(result.route, 'cemu'); assert.equal(result.renderer, 'cemu-opengl-egl-latte-texture')
  assert.equal(result.tickDomain, 'emulator-tv-presentation'); assert.equal(result.clock, 'cemu-host-system-time')
  assert.equal(result.width, 1920); assert.equal(result.height, 1080); assert.equal(result.sizeSource, 'tester-native')
  assert.equal(result.exact, false); assert.equal(result.sourceIdentity, 'entry-sha256-only')
  assert.ok(result.frames.every(f => f.width === 1920 && f.height === 1080))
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
  const a = success('shot-a', 'shot', ['--at', '0,60,120'])
  const b = success('shot-b', 'shot', ['--at', '0,60,120'])
  assert.deepEqual(a.frames.map(f => f.tick), [0, 60, 120])
  assert.ok(nonblank(a.frames[2].path), 'GX2 frame is blank')
  assert.deepEqual(a.frames.map(f => hash(f.path)), b.frames.map(f => hash(f.path)), 'same-PC GX2 frames differ')
  const record = success('record', 'record', ['--from', '0', '--to', '2', '--fps', '10'])
  const verify = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), join(root, 'record.json'), '0,1,2', '10', 'wiiu'], { encoding: 'utf8', timeout: 120000 })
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
  const replay = JSON.parse(readFileSync(resolve('compiler/examples/early3d_play.replay.json'), 'utf8'))
  replay.target = 'wiiu'
  const input = join(root, 'input.json'), tape = join(root, 'tape.json')
  writeFileSync(input, JSON.stringify(replay)); writeFileSync(tape, '{}')
  for (const [name, flag, path] of [['input', '--input', input], ['tape', '--tape', tape]]) {
    const { p, result } = call(name, 'shot', [flag, path])
    assert.notEqual(p.status, 0); assert.equal(result.code, 'MOL1501')
    assert.match(result.errors[0], new RegExp(`unsupported Cemu request field: ${name}`))
  }
  const runner = resolve('compiler/testers/capture/run.mjs')
  for (const key of ['input', 'inputReceipt', 'tape', 'unknownField']) {
    const request = join(root, `runner-${key}.json`), summary = join(root, `runner-${key}-summary.json`)
    writeFileSync(request, JSON.stringify({ schema: 'molten-capture-request@1', target: 'wiiu', exact: false, entry, output: root, scratch: scope, rom: entry, tester: entry, [key]: entry }))
    const before = readdirSync(scope).sort()
    const p = spawnSync('timeout', ['30s', 'node', runner, request, summary], { encoding: 'utf8' })
    assert.notEqual(p.status, 0); assert.match(JSON.parse(readFileSync(summary, 'utf8')).errors[0], new RegExp(`unsupported Cemu request field: ${key}`))
    assert.deepEqual(readdirSync(scope).sort(), before)
  }
  console.log('Real Cemu CLI GX2 shots, decoded APNG, refusals and scratch cleanup pass')
  console.log(JSON.stringify({ roms: [a.rom, b.rom, record.rom], frames: a.frames.map(f => hash(f.path)), apng: hash(record.clip) }))
} finally { if (!keep) rmSync(root, { recursive: true, force: true }) }
