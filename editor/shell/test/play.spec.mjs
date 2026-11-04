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
  // The fixture plays the space game, which needs the private repo; these checks use a public game and the browser.
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ entry: 'flight.mol', targets: ['browser', 'gbc'], default: 'browser' }))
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
  await expect(menu.locator('.pm-row[data-target=browser]')).toContainText('Default')
  await expect(menu.locator('.pm-row[data-target=gbc]')).toBeVisible()
  await expect(menu.locator('.pm-add[data-target=steam-linux]')).toBeDisabled()
  await expect(menu.locator('.pm-add[data-target=steam-linux]')).toContainText('No builder yet')
  await expect(menu.locator('.pm-add[data-target=ps5]')).toContainText('private pack')
  // A target that's on but can't play says why under it, offers what KEEL can fetch, and names what it plays in.
  const gbc = (await stateOf()).targets.find((t) => t.id === 'gbc')
  await expect(menu.getByTestId('note-gbc')).toContainText('isn\'t cut for 8-bit tile machines yet: add a `target tiles8` section')
  // Nothing of the game reaches it, so what would play it isn't named.
  await expect(menu.getByTestId('play-where-gbc')).toHaveCount(0)
  if (gbc.need.length) await expect(menu.getByTestId('install-gbc')).toContainText(/Install GBDK-2020 · .* MB/)
  else await expect(menu.getByTestId('install-gbc')).toHaveCount(0)
  // One with a builder can be turned on to see what it lacks; one without stays off.
  await expect(menu.locator('.pm-add[data-target=n64]')).toBeEnabled()
  // A click lands on every control: nothing covers them, and no style elsewhere turns their clicks off.
  const blocked = await menu.evaluate((root) => [...root.querySelectorAll('button, select, input')].filter((el) => el.getClientRects().length).flatMap((el) => {
    el.scrollIntoView({ block: 'nearest' })
    const r = el.getBoundingClientRect(), hit = el.ownerDocument.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2)
    return hit === el || el.contains(hit) ? [] : [`${el.className || el.tagName} ${el.dataset.target ?? ""} under ${hit?.className || hit?.tagName} in ${hit?.parentElement?.className} ${hit?.parentElement?.dataset?.target ?? ""}`]
  }))
  expect(blocked).toEqual([])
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
  await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'true', { timeout: 30000 })
  const frame = async () => Number((await game.locator('#tell').textContent()).match(/frame (\d+)/)?.[1] ?? 0)
  await expect.poll(frame, { timeout: 15000 }).toBeGreaterThan(10)
  // Not checked yet: that it keeps running in real time. The browser page plays its input tape as fast as it can.
  expect((await stateOf()).playing).toBe('browser')
  const closed = game.waitForEvent('close')
  await page.getByTestId('play').click()
  await closed
  await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'false')
  expect((await stateOf()).playing).toBe(null)
})

test('a game that can\'t reach a target says why, in plain words', async () => {
  const r = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-start', 'gbc'))
  expect(r.error).toMatch(/no `target tiles8` section \(or `target gbc` for Game Boy Color alone\)/)
  await expect(page.locator('.bar.status')).toContainText('Play failed')
  await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'false')
  // The Console opens by itself with the whole story: what was built, the error with where it is, and what to do.
  const list = page.getByTestId('console-list')
  await expect(list).toBeVisible()
  await expect(list.locator('.con-info').first()).toContainText('Building to play Game Boy Color')
  await expect(list.locator('.con-error').first()).toContainText('MOL0516')
  await expect(list.locator('.con-error').first()).toContainText('no `target tiles8` section')
  await expect(list.locator('.con-hint').first()).toBeVisible()
  await expect(list.locator('.con-error').last()).toContainText('Build failed after')
  await expect(page.getByTestId('console-errors')).toContainText('2')
  await page.locator('.console-kind[data-kind=game]').click()
  await expect(list.locator('.con-line')).toHaveCount(0)
  await page.locator('.console-kind[data-kind=all]').click()
  await page.getByTestId('console-clear').click()
  await expect(list.locator('.con-line')).toHaveCount(0)
})

test('a console target builds its ROM and opens it in the emulator', async () => {
  test.skip(process.platform === 'win32' || !fs.existsSync(gbdk), 'needs GBDK, and a shell script for the stand-in emulator')
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ ...settings(), entry: 'gbc_game.mol' }))
  const r = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-start', 'gbc'))
  expect(r.ok).toBe(true)
  expect(r.rom).toMatch(/\.gbc$/)
  await expect.poll(() => fs.existsSync(`${fakeEmu}.rom`) && fs.readFileSync(`${fakeEmu}.rom`, 'utf8').trim(), { timeout: 10000 }).toBe(r.rom)
  await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'true')
  await page.getByTestId('play').click()
  await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'false')
})

// Downloads SameBoy (about 5 MB) into a temporary tools folder, so it runs only when asked: KEEL_TEST_PLAYER=1.
test('Play gets Molten\'s player the first time, then opens the ROM in it', async () => {
  test.skip(process.env.KEEL_TEST_PLAYER !== '1' || process.platform !== 'darwin' || !fs.existsSync(gbdk), 'downloads a player; needs GBDK and a Mac')
  const tools = fs.mkdtempSync(path.join(os.tmpdir(), 'keel-player-'))
  await quit(app)
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ entry: 'gbc_game.mol', targets: ['gbc'], default: 'gbc' }))
  ;({ app, page } = await launch(p, { KEEL_TOOLS_DIR: tools, KEEL_PLAY_GBC: '' }))
  try {
    const gbc = (await stateOf()).targets.find((t) => t.id === 'gbc')
    expect(gbc.emulator.fetch?.name).toMatch(/SameBoy/)
    const r = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-start', 'gbc'))
    expect(r.ok).toBe(true)
    const list = page.getByTestId('console-list')
    await expect(list).toContainText('Installed SameBoy')
    await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'true')
    expect((await stateOf()).targets.find((t) => t.id === 'gbc').emulator.exe).toContain(tools)
    if (process.env.KEEL_SHOTS) await new Promise((ok) => setTimeout(ok, 4000)) // for a screenshot of SameBoy's window
    await page.getByTestId('play').click()
    await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'false')
  } finally { fs.rmSync(tools, { recursive: true, force: true }) }
})

// The tester builds itself live the first time (a minute or so) and downloads nothing when it's installed.
test('a Game Boy Color game plays inside the viewport, at its own resolution, and takes the pad', async () => {
  test.skip(process.platform !== 'darwin' || !fs.existsSync(gbdk), 'needs GBDK and a Mac')
  test.setTimeout(300000)
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ entry: 'gbc_game.mol', targets: ['gbc'], default: 'gbc' }))
  await quit(app) // without the stand-in emulator, which would keep it in a window
  ;({ app, page } = await launch(p, { KEEL_PLAY_GBC: '' }))
  const gbc = (await stateOf()).targets.find((t) => t.id === 'gbc')
  test.skip(!gbc.viewport, `gbc doesn't play in the viewport here: ${gbc.viewportWhy}`)
  const r = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-start', 'gbc'))
  expect(r.ok).toBe(true)
  expect(r.inEditor).toBe(true)
  await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'true')
  const canvas = page.getByTestId('game-picture')
  await expect.poll(() => canvas.evaluate((c) => `${c.width}x${c.height}`), { timeout: 240000 }).toBe('160x144')
  expect(await canvas.evaluate((c) => c.style.imageRendering)).toBe('pixelated')
  const css = await canvas.evaluate((c) => [parseFloat(c.style.width) * devicePixelRatio / 160, parseFloat(c.style.height) * devicePixelRatio / 144])
  expect(css[0]).toBe(Math.round(css[0])) // a whole-number scale
  expect(css[0]).toBe(css[1])
  // The game draws: more than the boot screen's one colour.
  const colours = () => canvas.evaluate((c) => { const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data, seen = new Set(); for (let i = 0; i < d.length; i += 4) seen.add((d[i] << 16) | (d[i + 1] << 8) | d[i + 2]); return seen.size })
  await expect.poll(colours, { timeout: 60000 }).toBeGreaterThan(1)
  await page.evaluate(() => window.require('electron').ipcRenderer.send('play-input', 'k 1 Right'))
  await page.evaluate(() => window.require('electron').ipcRenderer.send('play-input', 'k 0 Right'))
  // A tape saved here is a molten replay, in the game's replays folder, where the gate finds it.
  const saved = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-tape-save'))
  const file = path.join(p.project, 'replays', `${saved.name}.replay.json`)
  await expect.poll(() => fs.existsSync(file), { timeout: 10000 }).toBe(true)
  expect(JSON.parse(fs.readFileSync(file, 'utf8')).schema).toMatch(/^molten-replay/)
  if (process.env.KEEL_SHOTS) await new Promise((ok) => setTimeout(ok, 8000)) // past the boot logo, into the game
  if (process.env.KEEL_SHOTS) await page.getByTestId('Viewport').screenshot({ path: path.join(process.env.KEEL_SHOTS, 'gbc-play-viewport.png') }).catch(() => {})
  await page.getByTestId('play').click()
  await expect(page.getByTestId('play')).toHaveAttribute('aria-pressed', 'false')
})
