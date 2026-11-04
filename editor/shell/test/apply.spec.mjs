// A change to the game while it plays inside the editor comes back at the same tick with the digest a fresh build of the
// changed game has there. A changed number reaches the running game with no build; anything else is built again beside
// it. A change that doesn't build leaves the game playing and says why. It plays a copy of the space game, so it needs the private repo (KEEL_PRIVATE_DIR) and a Mac. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { launch, newProject, quit } from './launch.mjs'

const priv = process.env.KEEL_PRIVATE_DIR || ''
test.skip(process.platform !== 'darwin' || !fs.existsSync(path.join(priv, 'games/space/src/game.mol')), 'needs a Mac and the space game')
test.setTimeout(15 * 60_000)

let app, page, game, ship
test.beforeAll(async () => {
  const p = newProject()
  game = path.join(p.dir, 'space')
  fs.cpSync(path.join(priv, 'games/space'), game, { recursive: true, filter: (f) => !/[/\\](\.keel|tapes)$/.test(f) })
  ship = path.join(game, 'src', 'ship.mol')
  ;({ app, page } = await launch(p))
  await page.evaluate((e) => window.require('electron').ipcRenderer.invoke('game-open', e), path.join(game, 'src', 'game.mol'))
})
test.afterAll(async () => { await quit(app) })

const note = () => page.getByTestId('play-note')
const tick = async () => Number((await page.getByTestId('tape-time').locator('xpath=following-sibling::span[1]').textContent()).replace(/\D/g, ''))
/** The game's own state check, printed into the Console by `d`: its tick and digest. */
const digest = async () => {
  await page.locator('.dtab', { hasText: /^Console$/ }).click()
  const lines = page.getByTestId('console-list').locator('.con-game')
  const before = await lines.count()
  await page.evaluate(() => window.require('electron').ipcRenderer.send('play-input', 'd'))
  await expect.poll(() => lines.count()).toBeGreaterThan(before)
  const text = await lines.last().textContent()
  return { tick: Number(text.match(/tick (\d+)/)[1]), digest: text.match(/"digest":"([^"]+)"/)[1] }
}
const edit = (from, to) => fs.writeFileSync(ship, fs.readFileSync(ship, 'utf8').replace(from, to))

test('a changed number reaches the playing game with no build, at the same tick, with a fresh build\'s digest', async () => {
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toBeVisible({ timeout: 10 * 60_000 })
  await expect.poll(tick, { timeout: 20000 }).toBeGreaterThan(120)
  await page.getByTestId('pause').click()
  const before = await digest()
  // The first wave comes in before this tick instead of after it, so the state here changes with it.
  edit('const FIRST_WAVE: i64 = 960', 'const FIRST_WAVE: i64 = 100')
  await expect(note()).toContainText(`Changed FIRST_WAVE · back at tick ${before.tick}`, { timeout: 30000 })
  console.log(`number: ${await note().textContent()}`) // how long it took, for the E4 results
  await expect(page.getByTestId('console-list')).not.toContainText('building it again')
  const after = await digest()
  expect(after.tick).toBe(before.tick)
  expect(after.digest).not.toBe(before.digest)
  await expect(page.getByTestId('pause')).toHaveAttribute('aria-pressed', 'true') // paused, as it was
  // A fresh run of the changed game, on the same tape to the same tick, lands on the same state.
  await page.locator('.dtab', { hasText: /^Replay$/ }).click()
  await page.getByTestId('tape-save').click()
  await expect.poll(() => (fs.existsSync(path.join(game, '..', 'orbit-run', 'tapes')) ? fs.readdirSync(path.join(game, '..', 'orbit-run', 'tapes')) : []).length).toBe(1)
  const name = fs.readdirSync(path.join(game, '..', 'orbit-run', 'tapes'))[0].slice(0, -5)
  await page.getByTestId('play').click() // stop
  await expect(page.getByTestId('game-tape')).toHaveCount(0)
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toBeVisible({ timeout: 10 * 60_000 })
  await page.getByTestId('pause').click()
  await page.getByTestId('tape-open').selectOption(name)
  await expect.poll(tick).toBe(0)
  await page.evaluate((t) => window.require('electron').ipcRenderer.send('play-input', `g ${t}`), before.tick)
  await expect.poll(tick).toBe(before.tick)
  expect(await digest()).toEqual(after)
})

test('a change that isn\'t only numbers builds the game again, back at the same tick', async () => {
  await page.getByTestId('pause').click() // it plays on a little
  await page.waitForTimeout(500)
  await page.getByTestId('pause').click()
  const before = await digest()
  fs.appendFileSync(ship, '\n// A line more: the game is built again, and plays the same.\n')
  await expect(note()).toContainText('Applying the change', { timeout: 10000 })
  await expect(note()).toContainText(`Changed · back at tick ${before.tick}`, { timeout: 5 * 60_000 })
  console.log(`rebuild: ${await note().textContent()}`)
  expect(await digest()).toEqual(before)
})

test('a change that doesn\'t build leaves the game playing and says why', async () => {
  const at = await tick()
  edit('const FIRST_WAVE: i64 = 100', 'const FIRST_WAVE: i64 = ')
  await expect(note()).toContainText('Change not applied', { timeout: 5 * 60_000 })
  await expect(page.getByTestId('console-list')).toContainText('Can\'t apply the change, so the game plays on as it was')
  expect((await digest()).tick).toBe(at) // the same game, still paused where it was
  edit('const FIRST_WAVE: i64 = ', 'const FIRST_WAVE: i64 = 960')
  await expect(note()).toContainText(`back at tick ${at}`, { timeout: 5 * 60_000 })
  await page.getByTestId('play').click()
  await expect(page.getByTestId('game-tape')).toHaveCount(0)
})
