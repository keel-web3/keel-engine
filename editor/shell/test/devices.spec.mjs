// Phones and their stand-ins: the Play menu lists them under the iOS and Android targets, and a build goes to the one picked. [private]
// The device tools are stand-ins that note what they were asked, so this runs anywhere without a Simulator, an emulator or a phone.
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { createRequire } from 'node:module'
import { launch, newProject, quit } from './launch.mjs'

const require = createRequire(import.meta.url)
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'keel-devices-'))
const said = path.join(dir, 'said.log')
const asked = () => fs.readFileSync(said, 'utf8').trim().split('\n')
const tool = (name, body) => { fs.writeFileSync(path.join(dir, name), `#!/bin/sh\necho "${name} $*" >> "${said}"\n${body}\n`, { mode: 0o755 }) }
const sims = { devices: { 'com.apple.CoreSimulator.SimRuntime.iOS-26-2': [{ udid: 'SIM-A', name: 'iPhone 17 Pro', state: 'Shutdown' }, { udid: 'SIM-B', name: 'iPad Air', state: 'Booted' }] } }
tool('xcrun', `case "$1 $2" in "simctl list") echo '${JSON.stringify(sims)}';; "devicectl list") exit 1;; esac`)
tool('adb', `case "$1" in devices) printf 'List of devices attached\\nR58M123 device usb:1 model:Galaxy_S24\\n';; -s) [ "$3 $4" = "shell getprop" ] \&\& echo 1; true;; esac`)
tool('emulator', `[ "$1" = "-list-avds" ] && printf 'pixel8\\n'`)
tool('aapt2', `echo io.keel.engine.space`)
const env = { KEEL_PLAY_XCRUN: path.join(dir, 'xcrun'), KEEL_PLAY_ADB: path.join(dir, 'adb'), KEEL_PLAY_EMULATOR: path.join(dir, 'emulator'), KEEL_PLAY_AAPT: path.join(dir, 'aapt2') }

let app, page, p
test.beforeAll(async () => {
  p = newProject()
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ entry: 'flight.mol', targets: ['browser', 'ios', 'android'], default: 'browser' }))
  ;({ app, page } = await launch(p, env))
})
test.afterAll(async () => { await quit(app); fs.rmSync(dir, { recursive: true, force: true }) })

test('the Play menu lists Simulators, emulators and phones under their targets, and keeps the pick', async () => {
  // The picker shows only under a target this computer can build, which takes Xcode and the Android NDK.
  const { targets } = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-targets'))
  const unready = targets.filter((t) => ['ios', 'android'].includes(t.id) && !t.ready).map((t) => `${t.label}: ${t.why}`)
  test.skip(unready.length > 0, `can't build here (${unready.join('; ')})`)
  const popped = app.waitForEvent('window', { timeout: 5000 }).catch(() => null)
  await page.getByTestId('play-target').click()
  const menu = (await popped) ?? page
  const ios = menu.getByTestId('device-ios'), android = menu.getByTestId('device-android')
  await expect(ios.locator('option')).toHaveText(['Automatic', 'iPad Air · iOS 26.2 Simulator', 'iPhone 17 Pro · iOS 26.2 Simulator'])
  await expect(android.locator('optgroup[label=Phones] option')).toHaveText(['Galaxy S24 · phone'])
  await expect(android.locator('optgroup[label=Emulators] option')).toHaveText(['pixel8 · emulator'])
  await expect(menu.getByTestId('device-browser')).toHaveCount(0)
  await ios.selectOption('SIM-A')
  await expect.poll(() => JSON.parse(fs.readFileSync(path.join(p.project, 'play.json'), 'utf8')).devices?.ios).toBe('SIM-A')
  if (menu !== page) await menu.close()
})

test('an iOS build boots the picked Simulator, installs the app and starts it', async () => {
  const { onSimulator } = require('../devices.cjs')
  Object.assign(process.env, env)
  const app = path.join(dir, 'KEEL.app')
  fs.mkdirSync(app, { recursive: true })
  fs.writeFileSync(path.join(app, 'Info.plist'), '<?xml version="1.0"?><plist version="1.0"><dict><key>CFBundleIdentifier</key><string>io.keel.space</string></dict></plist>')
  fs.writeFileSync(said, '')
  const r = await onSimulator(app, 'SIM-A', () => {})
  expect(r.error).toBeUndefined()
  expect(asked()).toEqual([`xcrun simctl boot SIM-A`, `xcrun simctl bootstatus SIM-A -b`, `xcrun simctl install SIM-A ${app}`, `xcrun simctl launch --terminate-running-process SIM-A io.keel.space`])
})

test('an Android build goes to a plugged-in phone, or starts the emulator first', async () => {
  const { onAndroid } = require('../devices.cjs')
  Object.assign(process.env, env)
  fs.writeFileSync(said, '')
  expect((await onAndroid('/x/game.apk', 'serial:R58M123', () => {})).error).toBeUndefined()
  expect(asked()).toContain('adb -s R58M123 install -r /x/game.apk')
  expect(asked()).toContain('adb -s R58M123 shell monkey -p io.keel.engine.space -c android.intent.category.LAUNCHER 1')
  // An emulator that isn't running is started, waited for until Android is up, then sent the app.
  fs.writeFileSync(said, '')
  tool('adb', `case "$1" in devices) [ -f "${dir}/up" ] && printf 'List of devices attached\\nemulator-5554 device\\n' || printf 'List of devices attached\\n';; -s) [ "$3 $4" = "shell getprop" ] \&\& echo 1; true;; esac`)
  tool('emulator', `[ "$1" = "-list-avds" ] && printf 'pixel8\\n' || touch "${dir}/up"`)
  const r = await onAndroid('/x/game.apk', 'avd:pixel8', () => {})
  expect(r.error).toBeUndefined()
  expect(asked()).toContain('emulator -avd pixel8 -no-snapshot-save')
  expect(asked()).toContain('adb -s emulator-5554 install -r /x/game.apk')
})
