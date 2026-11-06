// Capture only from an owned mobile simulator or emulator and its App readback.
import { createHash, randomBytes } from 'node:crypto'
import { spawn, spawnSync } from 'node:child_process'
import { closeSync, constants, copyFileSync, existsSync, linkSync, mkdirSync, mkdtempSync, openSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync, writeSync } from 'node:fs'
import { createConnection, createServer } from 'node:net'
import { basename, isAbsolute, join, resolve } from 'node:path'
import { runOwned } from '../capture/owned-child.mjs'

const [requestPath, summaryPath] = process.argv.slice(2)
if (!requestPath || !summaryPath || process.argv.length !== 4) process.exit(2)
const result = { schema: 'molten-capture@1', ok: false, frames: [], errors: [] }
let root, device, emulator, adbServer, adb, adbPort, reconnect, interrupted = false
const published = []
const nonce = randomBytes(12).toString('hex')
const name = `keel-capture-${nonce}`
const uuid = /^[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}$/i
const timeout = Number(process.env.KEEL_MOBILE_TIMEOUT_MS || 600000)
let deadline = Date.now() + timeout
const onSignal = () => { interrupted = true }
process.on('SIGTERM', onSignal); process.on('SIGINT', onSignal)
const parent = process.ppid
const parentWatch = setInterval(() => { if (process.ppid !== parent) process.kill(process.pid, 'SIGTERM') }, 500)
const pause = ms => new Promise(r => setTimeout(r, ms))
async function command(bin, args, limit = 120000) {
  if (interrupted) throw Error('mobile capture interrupted')
  const remaining = deadline - Date.now()
  if (remaining <= 0) throw Error('mobile capture timed out')
  const p = await runOwned(bin, args, Math.min(limit, remaining), 1500, { stdoutLimit: 1048576 })
  if (p.stderr) process.stderr.write(p.stderr)
  if (p.error || p.status !== 0) throw Error(`${basename(bin)} failed: ${p.error || `exit ${p.status}`}`)
  return p.stdout.trim()
}
async function stream(bin, args, output, input, maxBytes = 80 * 1024 * 1024) {
  if (interrupted) throw Error('mobile capture interrupted')
  const remaining = deadline - Date.now()
  if (remaining <= 0) throw Error('mobile capture timed out')
  if (input && statSync(input).size > 8 * 1024 * 1024) throw Error('mobile input exceeds 8 MiB')
  const fd = output ? openSync(output, 'wx') : null
  let child, timer, killTimer, term, reason, written = 0, error = '', owned = false
  try {
    child = spawn(bin, args, { detached: true, stdio: [input ? 'pipe' : 'ignore', 'pipe', 'pipe'] })
    const kill = signal => {
      if (!child.pid) return false
      try { process.kill(-child.pid, signal); return true } catch { return false }
    }
    const stop = why => { if (reason) return; reason = why; kill('SIGTERM'); killTimer = setTimeout(() => kill('SIGKILL'), 1500) }
    term = () => stop('mobile capture interrupted')
    process.once('SIGTERM', term); process.once('SIGINT', term)
    timer = setTimeout(() => stop('mobile capture timed out'), remaining)
    child.once('exit', () => {
      if (kill('SIGKILL') && !reason) reason = 'owned stream left descendants after launcher exit'
    })
    child.stdout.on('data', data => {
      written += data.length
      if (written > maxBytes) { stop('mobile output exceeds its byte limit'); return }
      if (fd !== null) {
        try { for (let at = 0; at < data.length;) at += writeSync(fd, data, at, data.length - at) }
        catch (e) { stop(`mobile output write failed: ${e.message}`) }
      }
    })
    child.stderr.on('data', data => { error = (error + data.toString()).slice(-8192) })
    if (input) { child.stdin.on('error', () => {}); child.stdin.end(readFileSync(input)) }
    const status = await new Promise((resolveStatus, reject) => { child.once('error', reject); child.once('close', resolveStatus) })
    if (error) process.stderr.write(error)
    if (reason || status !== 0) throw Error(reason || `adb stream failed: exit ${status}`)
    owned = true
  } finally {
    if (timer) clearTimeout(timer)
    if (killTimer) clearTimeout(killTimer)
    if (term) { process.removeListener('SIGTERM', term); process.removeListener('SIGINT', term) }
    if (fd !== null) closeSync(fd)
    if (output && !owned) rmSync(output, { force: true })
  }
}
async function port() {
  return await new Promise((resolvePort, reject) => {
    const s = createServer(); s.once('error', reject)
    s.listen(0, '127.0.0.1', () => { const p = s.address().port; s.close(() => resolvePort(p)) })
  })
}
async function waitForAdbServer(child, portNumber) {
  const until = Math.min(deadline, Date.now() + 15000)
  while (!interrupted && Date.now() < until) {
    if (child.exitCode !== null || child.signalCode !== null) throw Error('owned Android adb server exited during startup')
    const ready = await new Promise(resolveReady => {
      const socket = createConnection({ host: '127.0.0.1', port: portNumber })
      socket.setTimeout(200)
      socket.once('connect', () => { socket.destroy(); resolveReady(true) })
      socket.once('error', () => { socket.destroy(); resolveReady(false) })
      socket.once('timeout', () => { socket.destroy(); resolveReady(false) })
    })
    if (ready && child.exitCode === null && child.signalCode === null) return
    await pause(50)
  }
  throw Error(interrupted ? 'mobile capture interrupted' : 'owned Android adb server did not become ready')
}
async function freePair(portNumber) {
  const servers = []
  try {
    for (const number of [portNumber, portNumber + 1]) {
      const server = createServer(); servers.push(server)
      await new Promise((ok, fail) => { server.once('error', fail); server.listen(number, '127.0.0.1', ok) })
    }
    return true
  } catch { return false }
  finally { for (const server of servers) if (server.listening) await new Promise(r => server.close(r)) }
}
function androidImage(sdk) {
  const base = join(sdk, 'system-images')
  if (!existsSync(base)) return ''
  const apis = readdirSync(base).filter(x => /^android-\d+$/.test(x))
    .sort((a, b) => Number(b.slice(8)) - Number(a.slice(8)))
  for (const api of apis) {
    const tags = readdirSync(join(base, api)).sort()
    for (const tag of tags) {
      if (!/^[A-Za-z0-9_.-]+$/.test(tag)) continue
      const image = `system-images;${api};${tag};arm64-v8a`
      if (existsSync(join(base, api, tag, 'arm64-v8a', 'source.properties'))) return image
    }
  }
  return ''
}
function png(path, width, height) {
  const bytes = readFileSync(path)
  if (bytes.length < 45 || bytes.subarray(0, 8).toString('hex') !== '89504e470d0a1a0a' ||
      bytes.toString('ascii', 12, 16) !== 'IHDR' || bytes.readUInt32BE(16) !== width || bytes.readUInt32BE(20) !== height)
    throw Error('mobile App returned an invalid PNG or different raster')
  let pos = 8, image = false, end = false
  while (pos + 12 <= bytes.length) {
    const size = bytes.readUInt32BE(pos), stop = pos + 12 + size
    if (stop > bytes.length) throw Error('mobile App returned a truncated PNG')
    const type = bytes.toString('ascii', pos + 4, pos + 8)
    let crc = 0xffffffff
    for (let i = pos + 4; i < stop - 4; i++) {
      crc ^= bytes[i]
      for (let bit = 0; bit < 8; bit++) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0)
    }
    if (((crc ^ 0xffffffff) >>> 0) !== bytes.readUInt32BE(stop - 4)) throw Error('mobile App returned a PNG with invalid CRC')
    if (type === 'IDAT') image = true
    if (type === 'IEND') { end = true; pos = stop; break }
    pos = stop
  }
  if (!image || !end || pos !== bytes.length) throw Error('mobile App returned an incomplete PNG')
}
try {
  if (!Number.isSafeInteger(timeout) || timeout < 1000 || timeout > 1800000) throw Error('invalid mobile capture timeout')
  const req = JSON.parse(readFileSync(requestPath, 'utf8'))
  for (const key of ['entry', 'output', 'scratch', 'artifact']) if (typeof req[key] !== 'string' || !isAbsolute(req[key])) throw Error(`${key} must be absolute`)
  if (req.input !== undefined && (typeof req.input !== 'string' || !isAbsolute(req.input))) throw Error('input must be an absolute path')
  if (req.schema !== 'molten-capture-request@1' || !['ios', 'android'].includes(req.target)) throw Error('invalid mobile capture request')
  if (req.exact !== false || req.tape || req.camera || req.object || req.seed !== undefined) throw Error('unsupported mobile capture option')
  if (!Number.isInteger(req.width) || !Number.isInteger(req.height) || req.width < 1 || req.height < 1 || req.width > 4096 || req.height > 4096 ||
      !Array.isArray(req.at) || !req.at.length || req.at.length > 1000 || req.at.some((t, i) => !Number.isSafeInteger(t) || t < 0 || t > 1000000 || (i && t <= req.at[i - 1])) || req.width * req.height * req.at.length > 268435456) throw Error('invalid mobile capture bounds')
  if (req.input && statSync(req.input).size > 8 * 1024 * 1024) throw Error('mobile input exceeds 8 MiB')
  const hash = path => 'sha256:' + createHash('sha256').update(readFileSync(path)).digest('hex')
  Object.assign(result, { entry: req.entry, target: req.target, profile: req.target, exact: false, width: req.width, height: req.height,
    sourceIdentity: 'entry-sha256-only', entrySha256: hash(req.entry), inputIdentity: req.input ? 'scripted-replay' : 'app-default' })
  if (req.input) result.input = hash(req.input)
  mkdirSync(req.scratch, { recursive: true }); root = mkdtempSync(join(req.scratch, 'keel-mobile-'))
  let sandbox, report
  if (req.target === 'ios') {
    const runtimes = JSON.parse(await command('xcrun', ['simctl', 'list', 'runtimes', '--json']))
    const runtime = runtimes.runtimes.filter(r => r.isAvailable && r.platform === 'iOS').at(-1)
    if (!runtime) throw Error('no available iOS Simulator runtime is installed')
    const type = process.env.KEEL_MOBILE_IOS_DEVICE_TYPE || runtime.supportedDeviceTypes?.find(t => t.name.startsWith('iPhone'))?.identifier
    if (!type) throw Error('no iPhone Simulator device type is installed')
    const created = await command('xcrun', ['simctl', 'create', name, type, runtime.identifier])
    if (!uuid.test(created)) throw Error('simctl returned an invalid owned device identifier')
    device = created
    await command('xcrun', ['simctl', 'boot', device])
    await command('xcrun', ['simctl', 'bootstatus', device, '-b'], 300000)
    await command('xcrun', ['simctl', 'install', device, req.artifact], 300000)
    sandbox = await command('xcrun', ['simctl', 'get_app_container', device, 'io.onkeel.game', 'data'])
    const docs = join(sandbox, 'Documents'); mkdirSync(docs, { recursive: true })
    if (req.input) copyFileSync(req.input, join(docs, 'capture-input.json'), constants.COPYFILE_EXCL)
    Object.assign(process.env, { SIMCTL_CHILD_KEEL_MOBILE_CAPTURE: '1', SIMCTL_CHILD_KEEL_MOBILE_TICKS: req.at.join(','), SIMCTL_CHILD_KEEL_MOBILE_WIDTH: String(req.width), SIMCTL_CHILD_KEEL_MOBILE_HEIGHT: String(req.height) })
    delete process.env.SIMCTL_CHILD_KEEL_MOBILE_INPUT
    if (req.input) process.env.SIMCTL_CHILD_KEEL_MOBILE_INPUT = 'capture-input.json'
    await command('xcrun', ['simctl', 'launch', device, 'io.onkeel.game'])
    report = join(docs, 'capture.json')
    while (!existsSync(report)) { if (interrupted || Date.now() >= deadline) throw Error(interrupted ? 'mobile capture interrupted' : 'mobile capture timed out'); await pause(250) }
  } else {
    const sdk = process.env.ANDROID_HOME || join(process.env.HOME || '', 'Library/Android/sdk')
    adb = join(sdk, 'platform-tools/adb')
    const manager = join(sdk, 'cmdline-tools/latest/bin/avdmanager'), executable = join(sdk, 'emulator/emulator')
    const image = process.env.KEEL_MOBILE_ANDROID_IMAGE || androidImage(sdk)
    if (!image || !/^system-images;android-\d+;[A-Za-z0-9_.-]+;(arm64-v8a|x86_64)$/.test(image)) throw Error('no compatible Android system image is installed; set KEEL_MOBILE_ANDROID_IMAGE')
    if (!existsSync(join(sdk, ...image.split(';'), 'source.properties'))) throw Error('requested Android emulator system image is not installed')
    for (const p of [adb, manager, executable]) if (!existsSync(p)) throw Error(`Android emulator tool is missing: ${p}`)
    process.env.ANDROID_AVD_HOME = join(root, 'avd-home'); process.env.ANDROID_USER_HOME = join(root, 'android-user')
    process.env.ANDROID_EMULATOR_HOME = join(root, 'emulator-user')
    process.env.TMPDIR = join(root, 'tmp')
    for (const key of ['ADB_SERVER_SOCKET', 'ADB_VENDOR_KEYS', 'ANDROID_SDK_HOME', 'ANDROID_PREFS_ROOT']) delete process.env[key]
    mkdirSync(process.env.ANDROID_AVD_HOME); mkdirSync(process.env.ANDROID_USER_HOME); mkdirSync(process.env.ANDROID_EMULATOR_HOME); mkdirSync(process.env.TMPDIR)
    adbPort = await port(); process.env.ANDROID_ADB_SERVER_PORT = String(adbPort)
    const avdAnswer = join(root, 'avd-answer.txt'); writeFileSync(avdAnswer, 'no\n')
    await stream(manager, ['create', 'avd', '-n', name, '-k', image, '-p', join(root, 'device.avd')], null, avdAnswer, 1048576)
    adbServer = spawn(adb, ['-P', String(adbPort), 'nodaemon', 'server'], { detached: true, stdio: 'ignore' })
    adbServer.on('error', () => {})
    await waitForAdbServer(adbServer, adbPort)
    let emulatorPort = Number(process.env.KEEL_MOBILE_ANDROID_PORT || 0)
    if (!emulatorPort) {
      for (let i = 0; i < 16; i++) {
        const candidate = 5554 + 2 * ((process.pid + i) % 16)
        if (await freePair(candidate)) { emulatorPort = candidate; break }
      }
    }
    if (!Number.isInteger(emulatorPort) || emulatorPort < 5554 || emulatorPort > 5584 || emulatorPort % 2 || !(await freePair(emulatorPort))) throw Error('no free owned Android emulator port')
    device = `emulator-${emulatorPort}`
    emulator = spawn(executable, ['-avd', name, '-port', String(emulatorPort), '-no-window', '-no-audio', '-no-snapshot', '-no-boot-anim', '-gpu', 'swiftshader_indirect', '-camera-front', 'none', '-camera-back', 'none', '-crash-report-mode', 'disabled'], { detached: true, stdio: 'ignore' })
    emulator.on('error', () => {})
    const a = (...args) => command(adb, ['-P', String(adbPort), '-s', device, ...args], 300000)
    reconnect = async () => {
      if (emulator.exitCode !== null || emulator.signalCode !== null) throw Error('owned Android emulator exited during capture')
      await command(adb, ['-P', String(adbPort), '-s', device, 'wait-for-device'], 10000)
    }
    await a('wait-for-device')
    while ((await a('shell', 'getprop', 'sys.boot_completed')).trim() !== '1') { if (Date.now() >= deadline) throw Error('Android emulator boot timed out'); await pause(500) }
    const actualName = (await a('emu', 'avd', 'name')).split(/\r?\n/)[0].trim()
    if (actualName !== name || emulator.exitCode !== null || adbServer.exitCode !== null) throw Error('Android emulator identity does not match the owned AVD')
    await a('install', req.artifact)
    const packageName = 'io.keel.engine.game'
    await a('shell', 'run-as', packageName, 'mkdir', '-p', 'files')
    if (req.input) await stream(adb, ['-P', String(adbPort), '-s', device, 'shell', 'run-as', packageName, 'sh', '-c', "'cat > files/capture-input.json'"], null, req.input)
    const args = `--keel-capture --keel-ticks ${req.at.join(',')} --keel-width ${req.width} --keel-height ${req.height}` + (req.input ? ' --replay-file capture-input.json' : '')
    await a('shell', 'am', 'start', '-n', 'io.keel.engine.game/io.keel.engine.KeelActivity', '--es', 'args', `'${args}'`)
    while (true) {
      if (interrupted || Date.now() >= deadline) throw Error(interrupted ? 'mobile capture interrupted' : 'mobile capture timed out')
      try { await a('shell', 'run-as', packageName, 'test', '-f', 'files/capture.json'); break } catch { await pause(250) }
    }
    report = join(root, 'capture.json')
    for (let attempt = 0; ; attempt++) {
      try {
        await stream(adb, ['-P', String(adbPort), '-s', device, 'exec-out', 'run-as', packageName, 'cat', 'files/capture.json'], report, null, 1048576)
        JSON.parse(readFileSync(report, 'utf8'))
        break
      } catch (e) {
        rmSync(report, { force: true })
        if (attempt === 2 || interrupted || Date.now() >= deadline) throw e
        process.stderr.write(`retrying closed Android capture summary: ${e.message}\n`)
        await reconnect()
      }
    }
    sandbox = packageName
  }
  const actual = JSON.parse(readFileSync(report, 'utf8'))
  if (actual.schema !== 'keel-mobile-capture@1' || actual.target !== req.target || !actual.ok || !Array.isArray(actual.errors) || actual.errors.length || actual.width !== req.width || actual.height !== req.height || !Array.isArray(actual.frames) || actual.frames.length !== req.at.length)
    throw Error((Array.isArray(actual.errors) ? actual.errors : []).join('; ') || 'invalid mobile App capture summary')
  if (typeof actual.renderer !== 'string' || !(req.target === 'ios' ? /\bmetal\b/i : /\bvulkan\b/i).test(actual.renderer))
    throw Error(`mobile App did not identify the ${req.target === 'ios' ? 'Metal' : 'Vulkan'} renderer`)
  mkdirSync(req.output, { recursive: true })
  for (let i = 0; i < req.at.length; i++) {
    const frame = actual.frames[i], tick = req.at[i], file = `frame-${tick}.png`
    if (frame.tick !== tick || frame.file !== file || frame.camera !== null || frame.visibility !== 'unknown' || !Array.isArray(frame.objects) || frame.objects.length || !Array.isArray(frame.errors) || frame.errors.length)
      throw Error('mobile App returned an incorrect frame or visibility summary')
    const staged = join(root, file)
    if (req.target === 'ios') copyFileSync(join(sandbox, 'Documents', file), staged, constants.COPYFILE_EXCL)
    else {
      for (let attempt = 0; ; attempt++) {
        try {
          await stream(adb, ['-P', String(adbPort), '-s', device, 'exec-out', 'run-as', sandbox, 'cat', `files/${file}`], staged)
          png(staged, req.width, req.height)
          break
        } catch (e) {
          rmSync(staged, { force: true })
          if (attempt === 2 || interrupted || Date.now() >= deadline) throw e
          process.stderr.write(`retrying closed Android frame ${tick}: ${e.message}\n`)
          await reconnect()
        }
      }
    }
    if (req.target === 'ios') png(staged, req.width, req.height)
    const temp = join(req.output, `.keel-mobile-${nonce}-${i}.tmp`), out = join(req.output, file)
    copyFileSync(staged, temp, constants.COPYFILE_EXCL); published.push(temp); linkSync(temp, out); published.push(out)
    rmSync(temp); published.splice(published.length - 2, 1)
    result.frames.push({ tick, path: out, width: req.width, height: req.height, camera: null, objects: [], visibility: 'unknown', errors: [] })
  }
  Object.assign(result, { ok: true, route: req.target === 'ios' ? 'ios-simulator' : 'android-emulator', renderer: actual.renderer, tickDomain: 'app-simulation-tick' })
} catch (e) {
  for (const path of published) rmSync(path, { force: true })
  result.frames = []; result.errors.push(e.message)
} finally {
  clearInterval(parentWatch)
  if (device && result.target === 'ios') {
    spawnSync('xcrun', ['simctl', 'shutdown', device], { timeout: 30000, stdio: 'ignore' })
    const deleted = spawnSync('xcrun', ['simctl', 'delete', device], { timeout: 30000, stdio: 'ignore' })
    if (deleted.status !== 0) { result.ok = false; result.errors.push('could not delete owned iOS Simulator') }
  }
  if (!device && result.target === 'ios') {
    const list = spawnSync('xcrun', ['simctl', 'list', 'devices', '--json'], { timeout: 30000, encoding: 'utf8' })
    try {
      for (const group of Object.values(JSON.parse(list.stdout).devices)) for (const d of group)
        if (d.name === name && uuid.test(d.udid)) spawnSync('xcrun', ['simctl', 'delete', d.udid], { timeout: 30000, stdio: 'ignore' })
    } catch {}
  }
  const children = [emulator, adbServer].filter(p => p?.pid)
  const running = p => p.exitCode === null && p.signalCode === null
  const wait = (p, ms) => running(p) ? new Promise(r => {
    const done = () => { clearTimeout(timer); p.removeListener('close', done); r() }
    const timer = setTimeout(done, ms); p.once('close', done)
  }) : Promise.resolve()
  for (const p of children) if (running(p)) try { process.kill(-p.pid, 'SIGTERM') } catch {}
  await Promise.all(children.map(p => wait(p, 2000)))
  for (const p of children) if (running(p)) try { process.kill(-p.pid, 'SIGKILL') } catch {}
  await Promise.all(children.map(p => wait(p, 1000)))
  if (children.some(running)) { result.ok = false; result.errors.push('owned Android process did not stop') }
  if (root) rmSync(root, { recursive: true, force: true })
}
if (!result.ok) {
  for (const path of published) rmSync(path, { force: true })
  result.frames = []
}
const summary = resolve(summaryPath), summaryTemp = `${summary}.${nonce}.tmp`
let summaryOwned = false
try {
  const fd = openSync(summaryTemp, 'wx'); summaryOwned = true
  try { writeFileSync(fd, JSON.stringify(result) + '\n') } finally { closeSync(fd) }
  linkSync(summaryTemp, summary)
} catch (e) {
  for (const path of published) rmSync(path, { force: true })
  process.stderr.write(`cannot publish mobile summary: ${e.message}\n`)
  process.exitCode = 2
} finally { if (summaryOwned) rmSync(summaryTemp, { force: true }) }
if (!result.ok && !process.exitCode) process.exitCode = 1
