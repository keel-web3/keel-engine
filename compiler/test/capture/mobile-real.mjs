// Real mobile CLI proof; requires the selected platform toolchain and owned device capacity.
import { strict as assert } from 'node:assert'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { inflateSync } from 'node:zlib'
import { runOwned } from '../../testers/capture/owned-child.mjs'

const [molten, target, out, reuse] = process.argv.slice(2)
assert.ok(molten && ['ios', 'android'].includes(target) && out)
assert.ok(reuse === undefined || reuse === '--reuse-standalone')
const root = resolve(out), exe = resolve(molten), standalone = resolve('compiler/test/fixtures/MOL0115.pass.mol'), field = resolve('compiler/test/capture/mobile-field.mol')
mkdirSync(root, { recursive: true })
const hash = p => createHash('sha256').update(readFileSync(p)).digest('hex')
async function capture(name, command, entry, args) {
  const output = join(root, name)
  const p = await runOwned(exe, [command, entry, '--target', target, '-o', output, '--json', ...args], 1800000, 5000, { stdoutLimit: 1048576 })
  writeFileSync(join(root, `${name}.stderr`), p.stderr || '')
  writeFileSync(join(root, `${name}.stdout`), p.stdout || '')
  writeFileSync(join(root, `${name}.rc`), String(p.status) + '\n')
  assert.equal(p.error, undefined, p.error); assert.equal(p.status, 0, p.stderr + p.stdout)
  const j = JSON.parse(p.stdout)
  assert.equal(j.ok, true); assert.equal(j.target, target); assert.equal(j.route, target === 'ios' ? 'ios-simulator' : 'android-emulator')
  assert.match(j.renderer, target === 'ios' ? /metal/i : /vulkan/i)
  assert.equal(j.tickDomain, 'app-simulation-tick')
  assert.ok(j.frames.every(f => f.camera === null && f.visibility === 'unknown' && f.objects.length === 0))
  writeFileSync(join(root, `${name}.json`), JSON.stringify(j))
  return j
}
function colourCount(path) {
  const data = readFileSync(path), parts = []; let pos = 8
  const width = data.readUInt32BE(16), height = data.readUInt32BE(20)
  while (pos < data.length) { const size = data.readUInt32BE(pos); if (data.toString('ascii', pos+4, pos+8) === 'IDAT') parts.push(data.subarray(pos+8, pos+8+size)); pos += size + 12 }
  const raw = inflateSync(Buffer.concat(parts)), colours = new Set(), stride = width * 4 + 1
  assert.equal(raw.length, stride * height)
  for (let y = 0; y < height; y++) {
    assert.equal(raw[y * stride], 0, 'unexpected PNG filter')
    for (let x = 0; x < width; x++) colours.add(raw.readUInt32BE(y * stride + 1 + x * 4))
  }
  return colours.size
}
const opening = reuse ? JSON.parse(readFileSync(join(root, 'standalone.json'), 'utf8'))
  : await capture('standalone', 'shot', standalone, ['--at', '0'])
assert.equal(opening.entrySha256, 'sha256:' + hash(standalone))
assert.equal(opening.target, target)
assert.equal(opening.width, 640); assert.equal(opening.height, 360); assert.equal(opening.frames[0].tick, 0)
const shot = await capture('field-shot', 'shot', field, ['--at', '0,2', '--size', '320x180'])
assert.deepEqual(shot.frames.map(f => f.tick), [0,2])
const colours = shot.frames.map(f => colourCount(f.path))
assert.ok(colours.every(n => n > 2), `field did not show scene geometry: ${colours}`)
assert.notEqual(hash(shot.frames[0].path), hash(shot.frames[1].path), 'field did not change across ticks')
const record = await capture('field-record', 'record', field, ['--from', '0', '--to', '2', '--fps', '10', '--size', '320x180'])
const verify = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), join(root, 'field-record.json'), '0,1,2', '10', target], { encoding:'utf8', timeout:120000 })
writeFileSync(join(root, 'verify.log'), (verify.stdout || '') + (verify.stderr || ''))
assert.equal(verify.status, 0, verify.stderr)
console.log(JSON.stringify({ target, renderer: shot.renderer, colours, standalone: hash(opening.frames[0].path), frames: shot.frames.map(f=>hash(f.path)), clip: hash(record.clip) }))
