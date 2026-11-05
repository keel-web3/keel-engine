// Real headless browser against the generated browser program and its host API.
import { strict as assert } from 'node:assert'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
const [molten, fixture] = process.argv.slice(2).map(x => resolve(x))
const root = mkdtempSync(join(tmpdir(), 'browser capture '))
try {
  const entry = join(root, 'game.mol'), out = join(root, 'output space'), input = join(root, 'input.json')
  let source = readFileSync(fixture, 'utf8')
  source = source.replace('kind A {', 'use stubs\nkind A {')
  writeFileSync(join(root, 'stubs.mol'), 'module stubs\nstub const input.pad: u8\n')
  source = source.replace('heat = heat - 1', 'heat = heat - 1 + i32(input.pad, wrap)')
  writeFileSync(entry, source)
  writeFileSync(join(root, 'game.host.js'), `export function attach(host, canvas) { [canvas.width,canvas.height]=new URLSearchParams(location.search).get('size').split('x').map(Number); const c=canvas.getContext('2d'); const paint=g=>{ c.fillStyle='rgb('+g.seed+','+(host['input.pad'] ?? 0)+','+g.frame+')'; c.fillRect(0,0,canvas.width,canvas.height) }; paint.ready=Promise.resolve({gpu:'webgpu',fell_back:'fixture webgl2 failure'}); return paint }`)
  writeFileSync(input, JSON.stringify({ schema: 'molten-replay@1', seed: 19, frames: 2, inputs: [{frame: 0, set: 'input.pad', value: 42}] }))
  function run(...args) {
    const p = spawnSync(molten, args, { encoding: 'utf8', env: process.env, timeout: 180000 })
    assert.notEqual(p.status, null, p.stderr)
    let json
    try { json = JSON.parse(p.stdout) } catch { throw Error(`invalid JSON: ${p.stdout}\n${p.stderr}`) }
    assert.equal(p.status, 0, `${p.stderr}\n${p.stdout}`)
    assert.equal(json.target, 'browser')
    assert.equal(json.route, 'browser')
    return json
  }
  const a = run('shot', entry, '--target', 'browser', '--at', '0,2', '--size', '16x12', '-o', out, '--json')
  assert.deepEqual(a.frames.map(f => f.tick), [0, 2])
  assert.equal(a.backend.requested, 'webgl2'); assert.equal(a.backend.gpu, 'webgpu'); assert.equal(a.backend.fell_back, 'fixture webgl2 failure')
  assert.ok(a.frames.every(f => f.renderWidth === 16 && f.renderHeight === 12 && f.tickDomain === 'simulation-frame' && f.scaled === false))
  const png = readFileSync(a.frames[0].path)
  assert.deepEqual([...png.subarray(0, 8)], [137,80,78,71,13,10,26,10])
  assert.equal(png.readUInt32BE(16), 16); assert.equal(png.readUInt32BE(20), 12)
  const base = run('shot', entry, '--target', 'browser', '--seed', '19', '--at', '1', '--size', '16x12', '-o', out, '--json')
  const withoutInput = readFileSync(base.frames[0].path)
  const b = run('record', entry, '--target', 'browser', '--input', input, '--from', '0', '--to', '2', '--fps', '10', '--size', '16x12', '-o', out, '--json')
  assert.deepEqual(b.frames.map(f => f.tick), [0, 1, 2])
  assert.notDeepEqual(png, readFileSync(b.frames[0].path))
  assert.notDeepEqual(withoutInput, readFileSync(b.frames[1].path))
  // The shared verifier takes a file. Leave the summary in the owned output directory.
  const summary = join(out, 'summary.json'); writeFileSync(summary, JSON.stringify(b))
  const checked = spawnSync('python3', [resolve('compiler/test/capture/verify_apng.py'), summary, '0,1,2', '10', 'browser'], { encoding: 'utf8' })
  assert.equal(checked.status, 0, checked.stderr)
  writeFileSync(join(root, 'game.host.js'), `export function attach(host, canvas) { canvas.width=32; canvas.height=24; return () => {} }`)
  const fixed = spawnSync(molten, ['shot', entry, '--target', 'browser', '--size', '16x12', '-o', out, '--json'], { encoding: 'utf8', env: process.env, timeout: 180000 })
  const fixedError = JSON.parse(fixed.stdout)
  assert.notEqual(fixed.status, 0); assert.equal(fixedError.code, 'CAPTURE_HOST_ERROR')
  assert.match(fixedError.errors[0], /no sized capture API/)
  const bad = join(root, 'bad.mol')
  writeFileSync(bad, 'module invalid\nstub const input.pad: u8\n')
  const failed = spawnSync(molten, ['shot', bad, '--target', 'browser', '-o', out, '--json'], { encoding: 'utf8', env: process.env })
  const error = JSON.parse(failed.stdout)
  assert.notEqual(failed.status, 0)
  assert.equal(error.code, 'CAPTURE_BUILD_ERROR')
  assert.ok(error.diagnostics.some(d => d.code === 'MOL0209'))
  console.log('browser capture: frame zero, input seed, sizes and decoded APNG passed')
} finally { rmSync(root, { recursive: true, force: true }) }
