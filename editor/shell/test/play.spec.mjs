// Live play: the Play button builds the project's game and runs it on the chosen target. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { launch, newProject, quit } from './launch.mjs'

let app, page, p
const settings = () => JSON.parse(fs.readFileSync(path.join(p.project, 'play.json'), 'utf8'))
const stateOf = () => page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-targets'))
const gbdk = process.env.GBDK_HOME || path.join(os.homedir(), '.cache', 'gbdk-4.5.0')
const fakeEmu = path.join(os.tmpdir(), `keel-fake-emu-${process.pid}`)

test.beforeAll(async () => {
  p = newProject()
  // A stand-in emulator: it notes the ROM it was handed, then waits like a real one.
  fs.writeFileSync(fakeEmu, `#!/bin/sh\necho "$1" > "${fakeEmu}.rom"\nexec sleep 60\n`, { mode: 0o755 })
  ;({ app, page } = await launch(p, { KEEL_PLAY_GBC: fakeEmu }))
})
test.afterAll(async () => { await quit(app); fs.rmSync(fakeEmu, { force: true }); fs.rmSync(`${fakeEmu}.rom`, { force: true }) })

test('the target menu lists what the project has on, and why the rest can\'t play', async () => {
  await expect(page.getByTestId('play-target')).toContainText('Browser')
  // Over the viewport the menu is a small window of its own, since HTML can't sit above the picture.
  const popped = app.waitForEvent('window', { timeout: 5000 }).catch(() => null)
  await page.getByTestId('play-target').click()
  const own = await popped
  const menu = (own ?? page).getByTestId('play-targets')
  await expect(menu.locator('.pt-row[data-target=browser]')).toContainText('Default')
  await expect(menu.locator('.pt-row[data-target=gbc]')).toBeVisible()
  await expect(menu.locator('.pt-add[data-target=steam-mac]')).toBeDisabled()
  await expect(menu.locator('.pt-add[data-target=steam-mac]')).toContainText('No builder yet')
  await expect(menu.locator('.pt-add[data-target=ps5]')).toContainText('private pack')
  if (own) await own.close()
  else await page.mouse.click(5, 300)
})

test('turning targets on and off, and the default, land in play.json', async () => {
  const set = (change) => page.evaluate((c) => window.require('electron').ipcRenderer.invoke('play-set', c), change)
  await set({ id: 'gbc', default: true })
  expect(settings().default).toBe('gbc')
  expect(await page.getByTestId('play-target').count()).toBe(1)
  await expect(page.getByTestId('play-target')).toContainText('Game Boy Color')
  await set({ id: 'gbc', on: false })
  expect(settings().targets).toEqual(['browser'])
  expect(settings().default).toBe('browser') // the default can't be a target that's off
  await set({ id: 'gbc', on: true })
  expect(settings().targets).toEqual(['browser', 'gbc'])
})

test('Play builds the game and runs it in a window of its own, and Stop closes it', async () => {
  const opened = app.waitForEvent('window', { timeout: 30000 })
  await page.getByTestId('play').click()
  const game = await opened
  await expect(page.getByTestId('play')).toContainText('Stop', { timeout: 30000 })
  const frame = async () => Number((await game.locator('#tell').textContent()).match(/frame (\d+)/)?.[1] ?? 0)
  await expect.poll(frame, { timeout: 15000 }).toBeGreaterThan(10)
  const a = await frame()
  await expect.poll(frame).toBeGreaterThan(a) // it keeps running
  expect((await stateOf()).playing).toBe('browser')
  const closed = game.waitForEvent('close')
  await page.getByTestId('play').click()
  await closed
  await expect(page.getByTestId('play')).toContainText('Play')
  expect((await stateOf()).playing).toBe(null)
})

test('a game that can\'t reach a target says why, in plain words', async () => {
  const r = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-start', 'gbc'))
  expect(r.error).toMatch(/no `target gbc` block/)
  await expect(page.locator('.bar.status')).toContainText('Play failed')
  await expect(page.getByTestId('play')).toContainText('Play')
})

test('a console target builds its ROM and opens it in the emulator', async () => {
  test.skip(process.platform === 'win32' || !fs.existsSync(gbdk), 'needs GBDK, and a shell script for the stand-in emulator')
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ ...settings(), entry: 'gbc_game.mol' }))
  const r = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-start', 'gbc'))
  expect(r.ok).toBe(true)
  expect(r.rom).toMatch(/\.gbc$/)
  await expect.poll(() => fs.existsSync(`${fakeEmu}.rom`) && fs.readFileSync(`${fakeEmu}.rom`, 'utf8').trim(), { timeout: 10000 }).toBe(r.rom)
  await expect(page.getByTestId('play')).toContainText('Stop')
  await page.getByTestId('play').click()
  await expect(page.getByTestId('play')).toContainText('Play')
})
