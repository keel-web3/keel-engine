// Real N64 capture: startup changes raster, so shot reports both and record refuses.
import { strict as assert } from 'node:assert'
import { mkdtempSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'capture variable '))
function call(...args) {
  const p = spawnSync(molten, args, { encoding: 'utf8', timeout: 240000, env: process.env })
  assert.notEqual(p.status, null, p.stderr)
  return { p, j: JSON.parse(p.stdout) }
}
try {
  const shot = call('shot', entry, '--target', 'n64', '--at', '0,30', '-o', join(root, 'shot'), '--json')
  assert.equal(shot.p.status, 0, shot.p.stderr + shot.p.stdout)
  assert.equal(shot.j.sizeVaries, true)
  assert.notDeepEqual([shot.j.frames[0].width, shot.j.frames[0].height], [shot.j.frames[1].width, shot.j.frames[1].height])
  const record = call('record', entry, '--target', 'n64', '--from', '0', '--to', '30', '--every', '30', '-o', join(root, 'record'), '--json')
  assert.notEqual(record.p.status, 0); assert.equal(record.j.code, 'MOL1501'); assert.match(record.j.errors[0], /different native sizes/)
  assert.equal(record.j.frames.length, 2); assert.equal(record.j.sizeVaries, true)
  const sized = call('shot', entry, '--target', 'n64', '--at', '0,30', '--size', '640x240', '-o', join(root, 'sized'), '--json')
  assert.notEqual(sized.p.status, 0); assert.equal(sized.j.code, 'MOL1501'); assert.match(sized.j.errors[0], /requested size does not match/)
  const exact = call('shot', entry, '--target', 'n64', '--exact', '-o', join(root, 'exact'), '--json')
  assert.notEqual(exact.p.status, 0); assert.match(exact.j.errors[0], /exact capture is not proven/)
  console.log('N64 real CLI: variable raster, record, explicit-size and exact refusals passed')
} finally { rmSync(root, { recursive: true, force: true }) }
