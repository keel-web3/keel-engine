// Phones and their stand-ins on this computer: iOS Simulators, Android emulators, and phones plugged in. [private]
// Play and Build send an iOS or Android build to the one the project picked. The tools can be named by env, so tests can stand in for them:
//   KEEL_PLAY_XCRUN, KEEL_PLAY_ADB, KEEL_PLAY_EMULATOR, KEEL_PLAY_AAPT
const { execFile, spawn } = require('node:child_process')
const fs = require('node:fs')
const path = require('node:path')

const sdk = () => process.env.ANDROID_HOME || path.join(process.env.HOME || '', 'Library', 'Android', 'sdk')
const tools = {
  xcrun: () => process.env.KEEL_PLAY_XCRUN || 'xcrun',
  adb: () => process.env.KEEL_PLAY_ADB || path.join(sdk(), 'platform-tools', 'adb'),
  emulator: () => process.env.KEEL_PLAY_EMULATOR || path.join(sdk(), 'emulator', 'emulator'),
  aapt: () => {
    if (process.env.KEEL_PLAY_AAPT) return process.env.KEEL_PLAY_AAPT
    const dir = path.join(sdk(), 'build-tools')
    const newest = fs.existsSync(dir) ? fs.readdirSync(dir).sort().pop() : ''
    return newest ? path.join(dir, newest, 'aapt2') : 'aapt2'
  },
}
/** Runs a tool and gives its output, or null if it isn't there or fails. */
const run = (exe, args, ms = 15000) => new Promise((resolve) => {
  execFile(exe, args, { timeout: ms, maxBuffer: 1 << 24 }, (e, out) => resolve(e ? null : String(out)))
})
const wait = (ms) => new Promise((r) => setTimeout(r, ms))

/** iOS: the Simulators that can run, newest iOS first, and phones plugged in (which need signing, not here yet). */
async function iosDevices() {
  const out = []
  const sims = await run(tools.xcrun(), ['simctl', 'list', 'devices', 'available', '-j'])
  if (sims) {
    const all = JSON.parse(sims).devices
    for (const runtime of Object.keys(all).sort().reverse()) {
      const os = runtime.replace(/^.*SimRuntime\./, '').replace(/^iOS-/, 'iOS ').replace(/-/g, '.')
      if (!os.startsWith('iOS')) continue
      for (const d of all[runtime]) out.push({ id: d.udid, label: d.name, detail: `${os} Simulator`, kind: 'simulator', on: d.state === 'Booted', ready: true })
    }
  }
  const phones = await run(tools.xcrun(), ['devicectl', 'list', 'devices', '--json-output', '/dev/stdout'], 8000)
  try {
    for (const d of JSON.parse(phones ?? '{}').result?.devices ?? []) {
      if (d.hardwareProperties?.platform !== 'iOS') continue
      out.push({ id: d.identifier, label: d.deviceProperties?.name ?? 'iPhone', detail: 'phone', kind: 'phone', on: true, ready: false, why: 'A phone needs the app signed with your Apple account: not set up yet' })
    }
  } catch {}
  return out
}

/** Android: what adb sees (phones, and emulators already running), then the emulators that could start. */
async function androidDevices() {
  const out = []
  const running = new Set()
  const listed = await run(tools.adb(), ['devices', '-l'])
  for (const line of (listed ?? '').split('\n').slice(1)) {
    const [serial, state, ...rest] = line.trim().split(/\s+/)
    if (!serial || !state) continue
    const model = rest.find((r) => r.startsWith('model:'))?.slice(6).replace(/_/g, ' ')
    const emu = serial.startsWith('emulator-')
    if (emu) {
      const name = (await run(tools.adb(), ['-s', serial, 'emu', 'avd', 'name'], 5000))?.split('\n')[0].trim()
      if (name) running.add(name)
      out.push({ id: `serial:${serial}`, label: name || serial, detail: 'emulator, running', kind: 'emulator', on: true, ready: state === 'device', why: state })
    } else {
      out.push({ id: `serial:${serial}`, label: model || serial, detail: 'phone', kind: 'phone', on: true, ready: state === 'device', why: state === 'unauthorized' ? 'Allow USB debugging on the phone' : state })
    }
  }
  for (const avd of ((await run(tools.emulator(), ['-list-avds'])) ?? '').split('\n').map((s) => s.trim()).filter(Boolean)) {
    if (!running.has(avd)) out.push({ id: `avd:${avd}`, label: avd, detail: 'emulator', kind: 'emulator', on: false, ready: true })
  }
  return out
}

let cache = { at: 0, list: null }
/** Every device by target builder kind, looked up at most every few seconds. */
async function devices(fresh = false) {
  if (!fresh && cache.list && Date.now() - cache.at < 8000) return cache.list
  const [ios, android] = await Promise.all([iosDevices(), androidDevices()])
  cache = { at: Date.now(), list: { ios, android } }
  return cache.list
}

/** Which device list a target's builder sends to. */
const kindOf = (builder) => (builder.startsWith('Xcode, iOS') ? 'ios' : builder.startsWith('Android') ? 'android' : '')

/** Boots the Simulator if it must, shows it, installs the app and starts it. */
async function onSimulator(app, udid, log) {
  const plist = path.join(app, 'Info.plist')
  const id = (await run('/usr/libexec/PlistBuddy', ['-c', 'Print CFBundleIdentifier', plist]))?.trim()
  if (!id) return { error: `Can't read the app's id from ${plist}` }
  log('Starting the Simulator')
  await run(tools.xcrun(), ['simctl', 'boot', udid], 120000) // already booted is fine
  if (!process.env.KEEL_PLAY_XCRUN) spawn('open', ['-a', 'Simulator', '--args', '-CurrentDeviceUDID', udid], { stdio: 'ignore', detached: true }).unref()
  await run(tools.xcrun(), ['simctl', 'bootstatus', udid, '-b'], 180000)
  log('Installing')
  if ((await run(tools.xcrun(), ['simctl', 'install', udid, app], 120000)) === null) return { error: 'The Simulator wouldn\'t install the app' }
  log(`Starting ${id}`)
  if ((await run(tools.xcrun(), ['simctl', 'launch', '--terminate-running-process', udid, id], 60000)) === null) return { error: 'The Simulator wouldn\'t start the app' }
  return { stop: () => { run(tools.xcrun(), ['simctl', 'terminate', udid, id]) } }
}

/** Starts the emulator if it must and waits for it, installs the APK and starts it. */
async function onAndroid(apk, device, log) {
  const pkg = ((await run(tools.aapt(), ['dump', 'packagename', apk])) ?? '').trim()
  if (!pkg) return { error: `Can't read the package name from ${apk}` }
  let serial = device.startsWith('serial:') ? device.slice(7) : ''
  if (device.startsWith('avd:')) {
    const avd = device.slice(4)
    log(`Starting the emulator ${avd}`)
    const before = new Set(((await run(tools.adb(), ['devices'])) ?? '').split('\n').map((l) => l.split(/\s+/)[0]))
    spawn(tools.emulator(), ['-avd', avd, '-no-snapshot-save'], { stdio: 'ignore', detached: true }).unref()
    for (let i = 0; i < 90 && !serial; i++) {
      await wait(2000)
      serial = ((await run(tools.adb(), ['devices'])) ?? '').split('\n').map((l) => l.split(/\s+/)[0]).find((s) => s.startsWith('emulator-') && !before.has(s)) ?? ''
    }
    if (!serial) return { error: `The emulator ${avd} didn't come up` }
    log('Waiting for Android to start')
    for (let i = 0; i < 120; i++) {
      if (((await run(tools.adb(), ['-s', serial, 'shell', 'getprop', 'sys.boot_completed'], 5000)) ?? '').trim() === '1') break
      await wait(2000)
    }
    // Booted isn't settled: a game started while the home screen is still coming up is sent behind it and quits.
    for (let i = 0; i < 30; i++) {
      if (((await run(tools.adb(), ['-s', serial, 'shell', 'getprop', 'init.svc.bootanim'], 5000)) ?? '').trim() === 'stopped') break
      await wait(1000)
    }
    if (!process.env.KEEL_PLAY_ADB) await wait(5000)
  }
  if (!serial) return { error: 'Pick a phone or emulator for Android' }
  log('Installing')
  if ((await run(tools.adb(), ['-s', serial, 'install', '-r', apk], 180000)) === null) return { error: 'The device wouldn\'t install the app' }
  log(`Starting ${pkg}`)
  await run(tools.adb(), ['-s', serial, 'shell', 'monkey', '-p', pkg, '-c', 'android.intent.category.LAUNCHER', '1'])
  return { stop: () => { run(tools.adb(), ['-s', serial, 'shell', 'am', 'force-stop', pkg]) } }
}

module.exports = { devices, kindOf, onSimulator, onAndroid }
