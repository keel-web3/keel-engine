// Going back and forth on a 10-minute tape: every jump lands on the exact tick, and how long each takes is printed for
// the E4 results. It plays the space game, so it needs the private repo (KEEL_PRIVATE_DIR) and a Mac. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { launch, newProject, quit } from './launch.mjs'

const priv = process.env.KEEL_PRIVATE_DIR || ''
test.skip(process.platform !== 'darwin' || !fs.existsSync(path.join(priv, 'games/space/src/game.mol')), 'needs a Mac and the space game')
test.setTimeout(20 * 60_000)

let app, page, proj
test.beforeAll(async () => {
  const p = newProject()
  proj = p.project
  ;({ app, page } = await launch(p))
})
test.afterAll(async () => { await quit(app) })

const tick = async () => Number((await page.getByTestId('tape-time').locator('xpath=following-sibling::span[1]').textContent()).replace(/\D/g, ''))
const send = (line) => page.evaluate((l) => window.require('electron').ipcRenderer.send('play-input', l), line)
const lines = () => page.getByTestId('console-list').locator('.con-game')
/** Jump, then ask the game where it is: `d` is answered after the jump in the same frame, so the reply's time is the jump's. */
const jump = async (to) => {
  const before = await lines().count()
  await send(`g ${to}`)
  await send('d')
  await expect.poll(() => lines().count(), { timeout: 5 * 60_000, intervals: [20] }).toBeGreaterThan(before)
  return Number((await lines().last().textContent()).match(/tick (\d+)/)?.[1] ?? -1)
}

test('a 10-minute tape: a jump to any tick lands on it exactly', async () => {
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toBeVisible({ timeout: 10 * 60_000 })
  await page.getByTestId('pause').click()
  await page.locator('.dtab', { hasText: /^Console$/ }).click()
  // Ten minutes at 60 ticks a second, turning and firing in turns, with a tap now and then.
  const ticks = 36000, text = ['keel-tape 1 1']
  for (let t = 0; t < ticks; t += 600) text.push(`r 600 ${(t / 600) % 3 === 0 ? 1 : 0} ${((t / 600) % 5) / 5 - 0.4} 0.2 0 0`)
  fs.mkdirSync(path.join(proj, 'tapes'), { recursive: true })
  fs.writeFileSync(path.join(proj, 'tapes', 'ten-minutes.tape'), text.join('\n') + '\n')
  expect(await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-tape-open', 'ten-minutes'))).toEqual({ ok: true })
  await expect.poll(tick).toBe(0)
  await expect(page.getByTestId('console-list')).toContainText('Opened the tape')
  console.log((await lines().allTextContents()).slice(-3).join('\n'))
  const times = []
  for (const to of (process.env.KEEL_SCRUB || '36000,18000,35990,600,36000').split(',').map(Number)) {
    const began = Date.now()
    const got = await jump(to)
    if (got !== to) console.log((await lines().allTextContents()).slice(-5).join('\n'))
    expect(got).toBe(to)
    await expect.poll(tick).toBe(to)
    times.push([to, Date.now() - began])
    console.log(`scrub ${to}: ${Date.now() - began} ms`)
  }
  console.log(`scrub, ms to land: ${times.map(([to, ms]) => `${to}: ${ms}`).join(', ')}`)
  await page.getByTestId('play').click()
})
