// The tape: a game playing inside the editor records every tick, and the Replay panel scrubs back and forth on it. [private]
// It plays the space game, so it needs the private repo (KEEL_PRIVATE_DIR) and a Mac. KEEL_DESKTOP_BUILD reuses a warm build.
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { launch, newProject, quit } from './launch.mjs'

const priv = process.env.KEEL_PRIVATE_DIR || ''
test.skip(process.platform !== 'darwin' || !fs.existsSync(path.join(priv, 'games/space/src/game.mol')), 'needs a Mac and the space game')
test.setTimeout(8 * 60_000)

let app, page, proj
const tick = async () => Number((await page.getByTestId('tape-time').locator('xpath=following-sibling::span[1]').textContent()).replace(/\D/g, ''))
test.beforeAll(async () => {
  const p = newProject()
  proj = p.project
  ;({ app, page } = await launch(p))
})
test.afterAll(async () => { await quit(app) })

test('playing records a tape, and dragging on it goes back and pauses there', async () => {
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toBeVisible({ timeout: 7 * 60_000 })
  await expect(page.getByTestId('tape-rec')).toBeVisible()
  await expect.poll(tick, { timeout: 15000 }).toBeGreaterThan(120)
  // Steer a little so there's something on the tape.
  await page.getByTestId('game-picture').focus()
  await page.keyboard.down('ArrowLeft')
  await page.waitForTimeout(500)
  await page.keyboard.up('ArrowLeft')
  const track = page.getByTestId('tape-track')
  const box = await track.boundingBox()
  await page.mouse.click(box.x + box.width / 2, box.y + box.height / 2)
  await expect(page.getByTestId('pause')).toHaveAttribute('aria-pressed', 'true')
  await expect(page.getByTestId('tape-rec')).toHaveCount(0)
  await expect(page.getByTestId('tape-cut')).toBeVisible()
  const mid = await tick()
  await page.getByTestId('tape-start').click()
  await expect.poll(tick).toBe(0)
  await page.getByTestId('tape-on').click()
  await expect.poll(tick).toBe(1)
  await page.getByTestId('tape-end').click()
  await expect.poll(tick).toBeGreaterThan(mid)
  // Playing on from the middle cuts the tape there and records again.
  await page.mouse.click(box.x + box.width / 4, box.y + box.height / 2)
  const cut = await tick()
  await page.getByTestId('pause').click()
  await expect(page.getByTestId('tape-rec')).toBeVisible()
  await expect.poll(async () => (await page.getByTestId('tape-time').textContent()).split('/')[1].trim()).not.toBe('')
  await expect.poll(tick, { timeout: 10000 }).toBeGreaterThan(cut + 30)
})

// The game's own state check, printed into the Console by `d`.
const digest = async () => {
  const lines = page.getByTestId('console-list').locator('.con-game')
  const before = await lines.count()
  await page.evaluate(() => window.require('electron').ipcRenderer.send('play-input', 'd'))
  await expect.poll(() => lines.count()).toBeGreaterThan(before)
  const text = await lines.last().textContent()
  return `${text.match(/tick (\d+)/)[1]} ${text.match(/"digest":"([^"]+)"/)[1]}`
}

test('a saved tape opens again and plays back to the same state', async () => {
  await page.getByTestId('pause').click()
  await page.getByTestId('tape-end').click()
  await page.locator('.dtab', { hasText: /^Console$/ }).click()
  const end = await digest()
  await page.locator('.dtab', { hasText: /^Replay$/ }).click()
  await page.getByTestId('tape-save').click()
  await expect.poll(() => (fs.existsSync(path.join(proj, 'tapes')) ? fs.readdirSync(path.join(proj, 'tapes')) : []).length).toBe(1)
  const name = fs.readdirSync(path.join(proj, 'tapes'))[0].slice(0, -5)
  expect(fs.readFileSync(path.join(proj, 'tapes', `${name}.tape`), 'utf8')).toMatch(/^keel-tape 1 \d+\nr \d+/)
  // Play on to change the story, then open the saved one.
  await page.getByTestId('tape-start').click()
  await page.getByTestId('pause').click()
  await page.waitForTimeout(800)
  await page.getByTestId('pause').click()
  await page.getByTestId('tape-open').selectOption(name)
  await expect.poll(tick).toBe(0)
  await page.getByTestId('tape-end').click()
  await page.locator('.dtab', { hasText: /^Console$/ }).click()
  await expect(page.getByTestId('console-list')).toContainText('Opened the tape')
  expect(await digest()).toBe(end)
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toHaveCount(0)
})

test('a kept moment opens on its tick, in the same state', async () => {
  await page.locator('.dtab', { hasText: /^Replay$/ }).click()
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toBeVisible({ timeout: 7 * 60_000 })
  await expect.poll(tick, { timeout: 15000 }).toBeGreaterThan(240)
  await page.getByTestId('pause').click()
  await page.evaluate(() => window.require('electron').ipcRenderer.send('play-input', 'g 200'))
  await expect.poll(tick).toBe(200)
  await page.locator('.dtab', { hasText: /^Console$/ }).click()
  const there = await digest()
  await page.locator('.dtab', { hasText: /^Replay$/ }).click()
  await page.getByTestId('tape-keep').click()
  const file = path.join(proj, 'tapes', 'moments.json')
  await expect.poll(() => fs.existsSync(file)).toBe(true)
  const kept = JSON.parse(fs.readFileSync(path.join(proj, 'tapes', 'moments.json'), 'utf8')).at(-1)
  expect(kept).toMatchObject({ tick: 200 })
  expect(fs.existsSync(path.join(proj, 'tapes', `${kept.tape}.tape`))).toBe(true)
  // Play on to change the story, then come back to the moment.
  await page.getByTestId('tape-start').click()
  await page.getByTestId('pause').click()
  await page.waitForTimeout(800)
  await page.getByTestId('tape-open').focus()
  await expect(page.getByTestId('tape-open').locator('option', { hasText: kept.name })).toHaveCount(1)
  await page.getByTestId('tape-open').selectOption(`moment:${kept.name}`)
  await expect.poll(tick).toBe(200)
  await expect(page.getByTestId('pause')).toHaveAttribute('aria-pressed', 'true')
  await page.locator('.dtab', { hasText: /^Console$/ }).click()
  expect(await digest()).toBe(there)
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toHaveCount(0)
})

test('Maximize on Play fills the window with the game, and Stop puts the layout back', async () => {
  const tree = page.getByTestId('scene-tree')
  await expect(tree).toBeVisible()
  // Turned on from the Play menu, before anything plays. Over the viewport the menu is a window of its own.
  const popped = app.waitForEvent('window', { timeout: 5000 }).catch(() => null)
  await page.getByTestId('play-target').click()
  const own = await popped
  await (own ?? page).getByTestId('max-on-play').check()
  if (own) await own.close()
  else await page.keyboard.press('Escape')
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-stats')).toBeVisible({ timeout: 7 * 60_000 })
  await expect(page.getByTestId('game-max-on-play')).toHaveAttribute('aria-pressed', 'true')
  await expect(tree).toBeHidden()
  const game = await page.getByTestId('game').boundingBox()
  const window = page.viewportSize() ?? await page.evaluate(() => ({ width: innerWidth, height: innerHeight }))
  expect(game.width).toBeGreaterThan(window.width * 0.95)
  await page.getByTestId('game-max').click()
  await expect(tree).toBeVisible()
  await page.getByTestId('game-max').click()
  await expect(tree).toBeHidden()
  await page.getByTestId('play').click()
  await expect(tree).toBeVisible()
})
