// Machine art: each target's art from `molten art`, before and after its machine's rules, what the rules say and why,
// and where the target stands. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { launch, newProject, quit } from './launch.mjs'

let app, page, p
const shots = process.env.KEEL_ART_SHOTS // a folder to save the panel's pictures in, for a person to look at

test.beforeAll(async () => {
  p = newProject()
  // A public game with a `target gbc` block and no `target n64` one.
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ entry: 'gbc_game.mol', targets: ['browser'], default: 'browser' }))
  ;({ app, page } = await launch(p))
  await page.locator('.tab[data-view=targets]').click()
})
test.afterAll(async () => { await quit(app) })

const panel = () => page.getByTestId('machine-art')
const choose = async (id) => {
  await page.locator(`.tc[data-target=${id}]`).click()
  await expect(panel().getByTestId('art-target')).toHaveValue(id)
}
const shot = async (name) => { if (shots) await panel().screenshot({ path: path.join(shots, `${name}.png`) }) }

test('the targets grid lists the machines with pictures, each with its art', async () => {
  const grid = page.getByTestId('targets-grid')
  for (const id of ['gbc', 'nes', 'ps1', 'n64']) await expect(grid.locator(`.tc[data-target=${id}]`)).toBeVisible()
  await expect(grid.locator('.tc[data-target=browser]')).toHaveCount(0)
  await expect(grid.locator('.tc[data-target=gbc]')).toContainText('Own art rules', { timeout: 15000 })
  await page.getByTestId('targets-all').click()
  await expect(grid.locator('.tc[data-target=browser]')).toBeVisible()
  await page.getByTestId('targets-art').click()
})

test('GBC shows its sprites and backdrop before and after, and its rules in words with the hardware reason', async () => {
  await choose('gbc')
  await expect(panel().getByTestId('art-rules-state')).toHaveText('Has its own art rules')
  await expect(panel().getByTestId('art-before').locator('canvas')).toHaveCount(3)
  await expect(panel().getByTestId('art-after').getByTestId('art-pic-backdrop')).toBeVisible()
  await expect(panel().getByTestId('art-before').getByTestId('art-pic-backdrop')).toHaveCount(0)
  // The pictures are drawn: some pixels of a sprite aren't clear.
  const drawn = await panel().getByTestId('art-after').locator('canvas').nth(1).evaluate((c) => c.getContext('2d').getImageData(0, 0, c.width, c.height).data.some((v, i) => i % 4 === 3 && v > 0))
  expect(drawn).toBe(true)
  await expect(panel().getByTestId('art-rules')).toContainText('one-pixel dark outline')
  await expect(panel().getByTestId('art-rules')).toContainText('every tile')
  await expect(panel().getByTestId('art-why')).toContainText('Pan Docs')
  await expect(panel().getByTestId('art-example')).toHaveCount(0)
  // gbc_game.mol writes the old machine name for its class: the panel says what it's built from, and how to say it now.
  await expect(panel().getByTestId('art-sections')).toHaveText('Built from: target gbc')
  await expect(panel().getByTestId('art-section-note')).toContainText('`target tiles8`')
  await panel().getByTestId('art-compare-after').click()
  await expect(panel().getByTestId('art-before')).toHaveCount(0)
  await panel().getByTestId('art-compare-both').click()
  await shot('gbc')
})

test('NES picks its colours from its own table and colours 16-pixel blocks', async () => {
  await choose('nes')
  await expect(panel().getByTestId('art-rules')).toContainText('fixed table')
  await expect(panel().getByTestId('art-rules')).toContainText('every 16 by 16')
  await shot('nes')
})

test('a game with no 3D block shows the example game, says why, and turns a ship drawn as the machine drew it', async () => {
  await choose('ps1')
  // gbc_game.mol's modules have a `target n64` section, but nothing in it makes art.
  await expect(panel().getByTestId('art-example')).toContainText("Your game's `target n64` section has no `fix ship(...).art` line")
  await expect(panel().getByTestId('art-example')).toContainText('early3d_game.mol')
  await expect(panel().getByTestId('art-after').getByTestId('art-turn').first()).toBeVisible()
  await expect(panel().getByTestId('art-rules')).toContainText('swim')
  await expect(panel().getByTestId('art-why')).toContainText('PSX-SPX')
  // The ship is drawn over the space colour.
  await expect.poll(() => panel().getByTestId('art-after').getByTestId('art-turn').first().evaluate((c) => {
    const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data
    let lit = 0
    for (let i = 0; i < d.length; i += 4) if (d[i] + d[i + 1] + d[i + 2] > 120) lit += 1
    return lit
  }), { timeout: 5000 }).toBeGreaterThan(50)
  await shot('ps1')
  await choose('n64')
  await expect(panel().getByTestId('art-rules')).toContainText('filtered')
  await shot('n64')
})

test('a target that needs your own file asks for it by name and place, and a class with no pictures says so', async () => {
  await page.getByTestId('targets-all').click()
  await choose('ps2')
  await expect(panel().getByTestId('art-file-ps2/bios.bin')).toContainText('Only you can supply it')
  await expect(panel().getByTestId('art-file-ps2/bios.bin')).toContainText('ps2/bios.bin')
  await expect(panel().getByTestId('art-standing')).toContainText('Proven by KEEL\'s own test: replay on PCSX2')
  await expect(panel().getByTestId('art-rules-state')).toBeVisible({ timeout: 15000 })
  await shot('ps2')
  if (shots) await panel().getByTestId('art-standing').screenshot({ path: path.join(shots, 'ps2-tools-and-owner-files.png') })
  await choose('gba')
  await expect(panel().getByTestId('art-none')).toContainText('no picture here yet')
  await expect(panel().getByTestId('art-standing')).toContainText('KEEL builds for it')
  await shot('gba')
  await page.getByTestId('targets-art').click()
})

test('a card says what the game reaches apart from what KEEL has proven of the machine', async () => {
  const card = (id) => page.locator(`.tc[data-target=${id}]`)
  // gbc_game.mol has a section for the early 3D cut, so its N64 card says the game is cut for it.
  await expect(page.getByTestId('card-game-n64')).toHaveText('This game: cut for it')
  await expect(page.getByTestId('card-machine-n64')).toContainText('proven by KEEL\'s own test (replay on ares')
  // A game with no sections at all reaches no small machine, though KEEL still builds for and has proven each one.
  await page.evaluate(() => window.require('electron').ipcRenderer.invoke('game-open', 'flight.mol'))
  await expect(page.getByTestId('card-game-n64')).toHaveText('This game: not cut for early 3D machines yet')
  await expect(page.getByTestId('card-machine-n64')).toContainText('This machine: KEEL builds for it')
  await expect(card('n64')).not.toContainText('Builds on the PC')
  await choose('n64')
  await expect(panel().getByTestId('art-game')).toContainText('Add a `target early3d` section')
  await expect(panel().getByTestId('art-game')).toContainText('early3d_game.mol')
  await expect(panel().getByTestId('art-uncut')).toHaveText('No art for this machine until the game is cut for it.')
  await expect(panel().getByTestId('art-after')).toHaveCount(0)
  await expect(panel().getByTestId('art-standing')).toContainText('Proven by KEEL\'s own test: replay on ares')
  await shot('n64-not-cut')
  await page.evaluate(() => window.require('electron').ipcRenderer.invoke('game-open', 'gbc_game.mol'))
  await expect(page.getByTestId('card-game-n64')).toHaveText('This game: cut for it')
})
