// Run the existing Windows Xenia capture route from WSL without a window.
import { spawn, spawnSync } from 'node:child_process'
import { randomBytes } from 'node:crypto'
import { closeSync, constants, copyFileSync, existsSync, linkSync, mkdirSync, openSync, readFileSync, renameSync, rmSync, unlinkSync, utimesSync, writeFileSync } from 'node:fs'
import { isAbsolute, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const [requestPath, summaryPath] = process.argv.slice(2)
if (!requestPath || !summaryPath || process.argv.length !== 4) process.exit(2)
const failure = { schema: 'molten-capture@1', ok: false, target: 'xbox360', exact: false, frames: [], errors: [] }
const parentPid = process.ppid
let root, child, childDone, heartbeat, beat, timeout, interrupted = false, ownsRoot = false
const created = []
function wslpath(flag, value) {
  const p = spawnSync('wslpath', [flag, value], { encoding: 'utf8', timeout: 5000 })
  if (p.status !== 0 || !p.stdout.trim()) throw Error(`cannot convert path: ${value}`)
  return p.stdout.trim()
}
function envPath(name) {
  const value = process.env[name]
  if (!value || !/^[A-Za-z]:[\\/]/.test(value)) throw Error(`${name} must be an absolute Windows path`)
  return value
}
function atomicSummary(summary) {
  const path = resolve(summaryPath), temp = `${path}.${randomBytes(16).toString('hex')}.tmp`
  let owned = false
  try {
    const fd = openSync(temp, 'wx')
    owned = true
    try { writeFileSync(fd, JSON.stringify(summary) + '\n') } finally { closeSync(fd) }
    linkSync(temp, path)
  } finally { if (owned) rmSync(temp, { force: true }) }
}
function stop() {
  interrupted = true
  if (beat) clearInterval(beat)
  if (heartbeat) rmSync(heartbeat, { force: true })
}
process.on('SIGTERM', stop); process.on('SIGINT', stop)
try {
  const req = JSON.parse(readFileSync(requestPath, 'utf8'))
  if (req.schema !== 'molten-capture-request@1' || req.target !== 'xbox360') throw Error('expected an xbox360 capture request')
  for (const name of ['entry', 'rom', 'output', 'scratch'])
    if (typeof req[name] !== 'string' || !isAbsolute(req[name])) throw Error(`${name} must be an absolute Linux path`)
  const stage = process.env.KEEL_CAPTURE_XENIA_WINDOWS_STAGE
  if (!stage || !isAbsolute(stage) || !resolve(stage).startsWith('/mnt/c/')) throw Error('KEEL_CAPTURE_XENIA_WINDOWS_STAGE must be an existing absolute /mnt/c/ directory')
  const node = envPath('KEEL_CAPTURE_XENIA_WINDOWS_NODE'), python = envPath('KEEL_CAPTURE_XENIA_WINDOWS_PYTHON')
  const limit = Number(process.env.KEEL_CAPTURE_XENIA_BRIDGE_TIMEOUT_MS || 180000)
  if (!Number.isSafeInteger(limit) || limit < 1 || limit > 180000) throw Error('invalid Xenia bridge timeout')
  const core = wslpath('-u', envPath('KEEL_CAPTURE_XENIA_WINDOWS_CORE'))
  const engine = process.env.KEEL_ENGINE
  if (!engine || !isAbsolute(engine)) throw Error('KEEL_ENGINE must name the selected engine source')
  root = join(stage, `keel-xenia-bridge-${randomBytes(16).toString('hex')}`)
  heartbeat = join(root, 'heartbeat')
  const supervisor = wslpath('-w', fileURLToPath(new URL('./supervisor.py', import.meta.url)))
  child = spawn(wslpath('-u', python), [supervisor, wslpath('-w', root)], { stdio: ['ignore', 'pipe', 'pipe'] })
  let errors = ''
  child.stderr.setEncoding('utf8'); child.stderr.on('data', s => { errors = (errors + s).slice(-65536) })
  childDone = new Promise((resolve, reject) => { child.once('error', reject); child.once('close', resolve) })
  timeout = setTimeout(stop, limit)
  await Promise.race([
    new Promise((resolve, reject) => { child.stdout.once('data', resolve); child.stdout.once('error', reject) }),
    childDone.then(code => { throw Error(`Windows supervisor failed to start (exit ${code}): ${errors}`) })
  ])
  ownsRoot = true
  if (interrupted) throw Error('Xenia bridge interrupted or timed out')
  beat = setInterval(() => {
    if (process.ppid !== parentPid) { stop(); return }
    try { const now = new Date(); utimesSync(heartbeat, now, now) } catch {}
  }, 1000)
  const capture = join(root, 'capture')
  mkdirSync(join(capture, 'xenia'), { recursive: true })
  for (const name of ['run.mjs', 'owned-child.mjs', 'owned-process.py'])
    copyFileSync(join(engine, 'compiler/testers/capture', name), join(capture, name), constants.COPYFILE_EXCL)
  copyFileSync(join(engine, 'compiler/testers/capture/xenia/run.py'), join(capture, 'xenia/run.py'), constants.COPYFILE_EXCL)
  copyFileSync(req.entry, join(root, 'entry.mol'), constants.COPYFILE_EXCL)
  copyFileSync(req.rom, join(root, 'game.xex'), constants.COPYFILE_EXCL)
  copyFileSync(core, join(root, 'tester'), constants.COPYFILE_EXCL)
  copyFileSync(core, join(root, 'tester.exe'), constants.COPYFILE_EXCL)
  copyFileSync(core + '.json', join(root, 'tester.exe.json'), constants.COPYFILE_EXCL)
  for (const name of ['output', 'scratch', 'temp']) mkdirSync(join(root, name))
  const mapped = { ...req, entry: wslpath('-w', join(root, 'entry.mol')), rom: wslpath('-w', join(root, 'game.xex')),
    tester: wslpath('-w', join(root, 'tester')), output: wslpath('-w', join(root, 'output')), scratch: wslpath('-w', join(root, 'scratch')) }
  writeFileSync(join(root, 'request.json'), JSON.stringify(mapped), { flag: 'wx' })
  writeFileSync(join(root, 'config.tmp'), JSON.stringify({ node }), { flag: 'wx' })
  renameSync(join(root, 'config.tmp'), join(root, 'config.json'))
  const status = await childDone
  clearTimeout(timeout); clearInterval(beat); beat = undefined
  if (interrupted) throw Error('Xenia bridge interrupted or timed out')
  if (errors) process.stderr.write(errors)
  const log = join(root, 'diagnostics.log')
  if (existsSync(log)) process.stderr.write(readFileSync(log))
  const summaryFile = join(root, 'summary.json')
  if (!existsSync(summaryFile)) throw Error(`Windows capture did not produce a summary (exit ${status})`)
  const result = JSON.parse(readFileSync(summaryFile, 'utf8'))
  result.entry = req.entry
  if (!result.ok || status !== 0) {
    if (status !== 0) {
      result.ok = false
      result.frames = []
      if (!Array.isArray(result.errors) || !result.errors.length) result.errors = [`Windows capture exited ${status}`]
    }
    atomicSummary(result); process.exitCode = 1
  }
  else {
    if (result.schema !== 'molten-capture@1' || result.route !== 'xenia' || result.tickDomain !== 'xenia-d3d12-guest-presentation' || !Array.isArray(result.frames) || result.frames.length !== req.at.length) throw Error('Windows capture returned an invalid summary')
    mkdirSync(req.output, { recursive: true })
    for (let i = 0; i < result.frames.length; i++) {
      const frame = result.frames[i], tick = req.at[i]
      if (frame.tick !== tick || !Number.isSafeInteger(tick)) throw Error('Windows capture returned an incorrect frame')
      const src = join(root, 'output', `frame-${tick}.png`), dst = join(req.output, `frame-${tick}.png`)
      const temp = join(req.output, `.keel-xenia-${process.pid}-${i}.tmp`)
      copyFileSync(src, temp, constants.COPYFILE_EXCL); created.push(temp)
      linkSync(temp, dst); created.push(dst); unlinkSync(temp)
      frame.path = dst
    }
    atomicSummary(result); created.length = 0
  }
} catch (error) {
  if (childDone && child && child.exitCode === null) {
    stop()
    try { await childDone } catch {}
  }
  for (const path of created) rmSync(path, { force: true })
  failure.errors.push(error.message)
  try { atomicSummary(failure) } catch (e) { process.stderr.write(`cannot write capture summary: ${e.message}\n`) }
  process.exitCode = 1
} finally {
  if (timeout) clearTimeout(timeout)
  if (beat) clearInterval(beat)
  if (ownsRoot) rmSync(root, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 })
}
