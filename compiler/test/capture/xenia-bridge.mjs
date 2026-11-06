// WSL bridge regression against a retained real Molten XEX and Windows D3D12 core.
import { strict as assert } from 'node:assert'
import { createHash } from 'node:crypto'
import { spawn, spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'

const [bridge, entry, rom] = process.argv.slice(2).map(x => resolve(x))
const keep = process.env.T02_XENIA_EVIDENCE
const root = keep ? resolve(keep) : mkdtempSync(join(tmpdir(), 'xenia bridge '))
const stage = process.env.KEEL_CAPTURE_XENIA_WINDOWS_STAGE
mkdirSync(root, { recursive: true }); mkdirSync(join(root, 'scratch'), { recursive: true })
const hash = p => createHash('sha256').update(readFileSync(p)).digest('hex')
const base = { schema: 'molten-capture-request@1', target: 'xbox360', exact: false, entry, rom,
  tester: '/unused', scratch: join(root, 'scratch'), at: [0, 10, 11], expectedSource: hash(entry), expectedRom: hash(rom) }
const delay = ms => new Promise(r => setTimeout(r, ms))
async function summaryCollision(name, forced) {
  const fifo = join(root, `${name}.fifo`), summary = join(root, `${name}.summary.json`)
  assert.equal(spawnSync('mkfifo', [fifo]).status, 0)
  const env = { ...process.env }
  if (forced) {
    const hook = join(root, 'fixed-random.cjs')
    writeFileSync(hook, "const c=require('node:crypto');c.randomBytes=n=>Buffer.alloc(n,0x42);require('node:module').syncBuiltinESMExports()\n")
    env.NODE_OPTIONS = `--require="${hook}"`
  }
  const child = spawn(process.execPath, [bridge, fifo, summary], { env, stdio: 'ignore' })
  const guard = forced ? `${summary}.${'42'.repeat(16)}.tmp` : `${summary}.${child.pid}.tmp`
  writeFileSync(guard, 'other owner', { flag: 'wx' })
  writeFileSync(fifo, JSON.stringify({ schema: 'invalid' }))
  const code = await new Promise(r => child.once('close', r))
  assert.notEqual(code, 0)
  assert.equal(readFileSync(guard, 'utf8'), 'other owner', `${name}: another owner's file was removed`)
  if (!forced) assert.equal(JSON.parse(readFileSync(summary, 'utf8')).ok, false)
}
async function failedTransport(name, errors) {
  // Lifecycle fixture: this supervisor does not launch or claim a renderer.
  const fixture = join(root, `transport-${name}`)
  mkdirSync(fixture)
  const fakeBridge = join(fixture, 'bridge.mjs')
  copyFileSync(bridge, fakeBridge)
  writeFileSync(join(fixture, 'supervisor.py'), `import json, pathlib, sys, time\nr=pathlib.Path(sys.argv[1]); r.mkdir(); (r/'heartbeat').write_text('alive'); print('ready',flush=True)\nwhile not (r/'config.json').exists(): time.sleep(.05)\nq=json.loads((r/'request.json').read_text()); s={'schema':'molten-capture@1','ok':True,'entry':q['entry'],'target':'xbox360','route':'xenia','tickDomain':'xenia-d3d12-guest-presentation','renderer':'xenia-d3d12-guest-texture','width':1280,'height':720,'frames':[{'tick':0,'path':'C:\\\\owned\\\\frame.png','width':1280,'height':720}],'errors':json.loads(${JSON.stringify(JSON.stringify(errors))})}\n(r/'summary.json').write_text(json.dumps(s)); sys.exit(7)\n`)
  const { path, summary } = request(`transport-${name}`, { at: [0] })
  const child = spawn(process.execPath, [fakeBridge, path, summary], { env: process.env, stdio: 'ignore' })
  const code = await new Promise(r => child.once('close', r))
  assert.notEqual(code, 0)
  const result = JSON.parse(readFileSync(summary, 'utf8'))
  assert.equal(result.ok, false); assert.deepEqual(result.frames, [])
  if (errors.length) assert.deepEqual(result.errors, errors)
  else assert.match(result.errors[0], /Windows capture exited 7/)
  assert.deepEqual(readdirSync(stage), [])
}
async function assertGone(pid, name) {
  let output = ''
  for (let i = 0; i < 30; i++) {
    const task = spawnSync('/mnt/c/Windows/System32/tasklist.exe', ['/FI', `PID eq ${pid}`, '/FO', 'CSV', '/NH'], { encoding: 'utf8', timeout: 10000 })
    assert.equal(task.status, 0, task.stderr)
    output = task.stdout
    if (!new RegExp(`"${pid}"`).test(output)) return
    await delay(100)
  }
  assert.doesNotMatch(output, new RegExp(`"${pid}"`), `${name}: owned Windows PID ${pid} remains`)
}
function request(name, patch = {}) {
  const path = join(root, name + '.request.json'), summary = join(root, name + '.summary.json')
  writeFileSync(path, JSON.stringify({ ...base, output: join(root, name), ...patch }))
  return { path, summary }
}
async function run(name, patch = {}, env = {}) {
  const { path, summary } = request(name, patch)
  const child = spawn(process.execPath, [bridge, path, summary], { env: { ...process.env, ...env }, stdio: ['ignore', 'ignore', 'pipe'] })
  let stderr = ''; child.stderr.on('data', data => { stderr = (stderr + data).slice(-65536) })
  const status = await new Promise((r, reject) => { child.once('error', reject); child.once('close', r) })
  writeFileSync(join(root, name + '.stderr'), stderr)
  const result = JSON.parse(readFileSync(summary, 'utf8'))
  assert.deepEqual(readdirSync(stage), [], `${name}: Windows stage remains`)
  return { status, result }
}
async function interrupted(name, signal, patch = {}) {
  const { path, summary } = request(name, { at: [1000000], ...patch })
  const child = spawn(process.execPath, [bridge, path, summary], { stdio: 'ignore' })
  let pids = [], supervisor
  for (let i = 0; i < 300; i++) {
    await delay(100)
    for (const dir of readdirSync(stage)) {
      const file = join(stage, dir, 'job-pids.json')
      try { pids = JSON.parse(readFileSync(file, 'utf8')) } catch {}
      try { supervisor = JSON.parse(readFileSync(join(stage, dir, 'ready.json'), 'utf8')).supervisorPid } catch {}
    }
    if (pids.length >= 3 && supervisor) break
  }
  assert.ok(pids.length >= 3 && supervisor, `${name}: actual Windows process tree did not start`)
  child.kill(signal)
  await new Promise(r => child.once('close', r))
  for (let i = 0; i < 200 && readdirSync(stage).length; i++) await delay(100)
  assert.deepEqual(readdirSync(stage), [], `${name}: Windows staging remains`)
  for (const pid of [...pids, supervisor]) await assertGone(pid, name)
  if (signal !== 'SIGKILL') assert.equal(JSON.parse(readFileSync(summary, 'utf8')).ok, false)
  writeFileSync(join(root, name + '.pids.json'), JSON.stringify({ job: pids, supervisor }))
}
async function earlyKill() {
  const { path, summary } = request('early-killed', { at: [1000000] })
  const child = spawn(process.execPath, [bridge, path, summary], { stdio: 'ignore' })
  let seen = false
  for (let i = 0; i < 500; i++) {
    await delay(10)
    if (readdirSync(stage).length) { seen = true; break }
  }
  assert.ok(seen, 'startup stage did not appear')
  child.kill('SIGKILL')
  await new Promise(r => child.once('close', r))
  for (let i = 0; i < 200 && readdirSync(stage).length; i++) await delay(100)
  assert.deepEqual(readdirSync(stage), [], 'startup stage remains after caller death')
}
async function outerKill() {
  const { path, summary } = request('outer-killed', { at: [1000000] })
  const pidFile = join(root, 'outer-bridge.pid')
  const script = "const {spawn}=require('child_process'); const fs=require('fs'); const p=spawn(process.execPath,process.argv.slice(1,4),{stdio:'ignore'}); fs.writeFileSync(process.argv[4],String(p.pid)); setInterval(()=>{},1000)"
  const outer = spawn(process.execPath, ['-e', script, bridge, path, summary, pidFile], { stdio: 'ignore' })
  let pids = [], supervisor
  for (let i = 0; i < 300; i++) {
    await delay(100)
    for (const dir of readdirSync(stage)) {
      try { pids = JSON.parse(readFileSync(join(stage, dir, 'job-pids.json'), 'utf8')) } catch {}
      try { supervisor = JSON.parse(readFileSync(join(stage, dir, 'ready.json'), 'utf8')).supervisorPid } catch {}
    }
    if (pids.length >= 3 && supervisor) break
  }
  assert.ok(pids.length >= 3 && supervisor, 'outer-killed: actual Windows process tree did not start')
  outer.kill('SIGKILL')
  await new Promise(r => outer.once('close', r))
  for (let i = 0; i < 200 && readdirSync(stage).length; i++) await delay(100)
  assert.deepEqual(readdirSync(stage), [], 'outer-killed: Windows staging remains')
  for (const pid of [...pids, supervisor]) await assertGone(pid, 'outer-killed')
  writeFileSync(join(root, 'outer-killed.pids.json'), JSON.stringify({ job: pids, supervisor }))
}
try {
  assert.deepEqual(readdirSync(stage), [])
  await summaryCollision('pid-collision', false)
  await summaryCollision('random-collision', true)
  await failedTransport('existing-error', ['underlying transport error'])
  await failedTransport('no-error', [])
  const real = await run('real')
  assert.equal(real.status, 0, JSON.stringify(real.result.errors)); assert.equal(real.result.ok, true)
  assert.equal(real.result.renderer, 'xenia-d3d12-guest-texture'); assert.equal(real.result.tickDomain, 'xenia-d3d12-guest-presentation')
  assert.deepEqual(real.result.frames.map(f => f.tick), [0, 10, 11])
  for (const frame of real.result.frames) {
    assert.equal(frame.width, 1280); assert.equal(frame.height, 720)
    assert.equal(readFileSync(frame.path).subarray(0, 8).toString('hex'), '89504e470d0a1a0a')
  }
  assert.equal(hash(real.result.frames[1].path), 'baf5ac4f8e115b42167215ac13d6f1d9ab65f83148e6f9f4ed2eeb30cfbc1906', 'real frame differs from the inspected Molten XEX fixture')
  for (const [name, patch, detail] of [
    ['source', { expectedSource: 'bad' }, /source identity/], ['rom', { expectedRom: 'bad' }, /ROM identity/],
    ['exact', { exact: true }, /exact/], ['input', { input: '/bad' }, /unsupported xenia request field/],
    ['tape', { tape: '/bad' }, /unsupported xenia request field/], ['camera', { camera: 'x' }, /unsupported xenia request field/],
    ['seed', { seed: 1 }, /unsupported xenia request field/], ['size', { width: 1, height: 1 }, /requested/]
  ]) {
    const result = await run(name, patch)
    assert.notEqual(result.status, 0, name); assert.equal(result.result.ok, false); assert.match(result.result.errors[0], detail)
  }
  const original = hash(real.result.frames[0].path)
  const collision = await run('collision', { output: join(root, 'real'), at: [0] })
  assert.notEqual(collision.status, 0); assert.match(collision.result.errors[0], /already exists/)
  assert.equal(hash(real.result.frames[0].path), original)
  const fake = mkdtempSync(join(dirname(stage), 'keel-xenia-test-'))
  try {
    const core = join(fake, 'bad.exe'); writeFileSync(core, 'not a Windows executable')
    writeFileSync(core + '.json', JSON.stringify({ schema: 'keel-xenia-capture@1', source: '93694643967809a787c450a8683ff51e4085f033', sha256: hash(core) }))
    const win = spawnSync('wslpath', ['-w', core], { encoding: 'utf8' })
    assert.equal(win.status, 0)
    const failed = await run('child-failure', { at: [0] }, { KEEL_CAPTURE_XENIA_WINDOWS_CORE: win.stdout.trim() })
    assert.notEqual(failed.status, 0); assert.equal(failed.result.ok, false); assert.match(failed.result.errors[0], /xenia capture failed/)
  } finally { rmSync(fake, { recursive: true, force: true }) }
  const timeout = await run('timeout', { at: [1000000] }, { KEEL_CAPTURE_XENIA_BRIDGE_TIMEOUT_MS: '1000' })
  assert.notEqual(timeout.status, 0); assert.match(timeout.result.errors[0], /timed out/)
  await interrupted('term', 'SIGTERM')
  await interrupted('killed', 'SIGKILL')
  await earlyKill()
  await outerKill()
  console.log('Real Xenia bridge, structured refusals, timeout and owned Windows job cleanup pass')
  console.log(JSON.stringify({ rom: real.result.rom, tester: real.result.tester, frames: real.result.frames.map(f => hash(f.path)) }))
} finally { if (!keep) rmSync(root, { recursive: true, force: true }) }
