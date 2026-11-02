// The tape: a game playing inside the editor records every tick, and the Replay panel scrubs back and forth on it. [private]
// It plays the space game, so it needs the private repo (KEEL_PRIVATE_DIR) and a Mac. KEEL_DESKTOP_BUILD reuses a warm build.
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { launch, newProject, quit } from './launch.mjs'

const priv = process.env.KEEL_PRIVATE_DIR || ''
test.skip(process.platform !== 'darwin' || !fs.existsSync(path.join(priv, 'native/space/molten/game.mol')), 'needs a Mac and the space game')
test.setTimeout(8 * 60_000)

let app, page
const tick = async () => Number((await page.getByTestId('tape-time').locator('xpath=following-sibling::span[1]').textContent()).replace(/\D/g, ''))
test.beforeAll(async () => {
  const p = newProject()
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
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toHaveCount(0)
})
