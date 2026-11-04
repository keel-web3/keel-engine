// Target setup: open a real game, see each target by layer (what the machine forces, the game's class section, its
// machine section, what the build uses), change a fix without typing code, see its diff, art and budgets first, and
// compare targets side by side. Every game here is a copy, so KEEL's examples never change. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { launch, newProject, quit } from './launch.mjs'

const examples = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..', '..', 'compiler', 'examples')
const shots = process.env.KEEL_SETUP_SHOTS // a folder to save the panels' pictures in, for a person to look at
let app, page, p, early, tiles, scoped

test.beforeAll(async () => {
  p = newProject()
  early = path.join(p.project, 'early3d_game.mol')
  tiles = path.join(p.project, 'gbc_game.mol')
  fs.copyFileSync(path.join(examples, 'early3d_game.mol'), early)
  fs.copyFileSync(path.join(examples, 'gbc_game.mol'), tiles)
  scoped = path.join(p.project, 'scope_game.mol')
  fs.copyFileSync(path.join(examples, 'scope_game.mol'), scoped)
  fs.writeFileSync(path.join(p.project, 'play.json'), JSON.stringify({ entry: 'flight.mol', targets: ['browser'], default: 'browser' }))
  ;({ app, page } = await launch(p, { KEEL_EXAMPLES: path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..', 'fixtures', 'examples') }))
  await page.locator('.tab[data-view=targets]').click()
})
test.afterAll(async () => { await quit(app) })

const setup = () => page.getByTestId('target-setup')
const shot = async (name, el = setup()) => { if (shots) await el.screenshot({ path: path.join(shots, `${name}.png`) }) }
const open = (entry) => page.evaluate((e) => window.require('electron').ipcRenderer.invoke('game-open', e), entry)
const choose = async (id) => {
  if (!(await setup().isVisible())) await page.locator('.dtab', { hasText: /^Setup$/ }).click()
  await setup().getByTestId('setup-target').selectOption(id)
  await expect(setup().getByTestId('setup-machine')).toBeVisible({ timeout: 15000 })
}

test('the Game menu offers the examples Molten lists and KEEL\'s test games, and opening one points Play and Targets at it', async () => {
  const popped = app.waitForEvent('window', { timeout: 3000 }).catch(() => null)
  await page.getByTestId('game-pick').click()
  const menu = ((await popped) ?? page).getByTestId('game-menu')
  for (const name of ['gbc_game.mol', 'early3d_game.mol', 'scope_game.mol', 'ship.mol', 'dock.mol']) await expect(menu.getByTestId(`game-@examples/${name}`)).toBeEnabled()
  // An example from an examples.json, by its title.
  await expect(menu.locator('.gm-row', { hasText: 'Tiny counter' })).toBeEnabled()
  await expect(menu.getByTestId('game-pick-file')).toBeVisible()
  await expect(menu.getByTestId('game-private')).toBeVisible()
  if (shots) await menu.screenshot({ path: path.join(shots, 'game-menu.png') })
  await menu.getByTestId('game-@examples/early3d_game.mol').click()
  await expect(page.getByTestId('game-pick')).toContainText('early3d_game')
  expect(JSON.parse(fs.readFileSync(path.join(p.project, 'play.json'), 'utf8')).entry).toBe('@examples/early3d_game.mol')
})

test('a target shows what its machine forces, the game\'s class section, its own section, and what the build uses', async () => {
  // A copy of the early 3D example, so changes stay in this project.
  await open(early)
  await expect(page.getByTestId('game-pick')).toContainText('early3d_game')
  await choose('ps1')
  const machine = setup().getByTestId('setup-machine')
  await expect(machine).toContainText('Early 3D')
  await expect(machine).toContainText('textured polygons')
  await expect(machine.getByTestId('setup-budgets')).toContainText('2,500 triangles a frame')
  await expect(machine).toContainText('PSn00bSDK')
  const cls = setup().getByTestId('setup-game-class')
  await expect(cls.getByTestId('setup-section-early3d')).toContainText('fighter')
  // ship.mol names no class, so its `target n64` is the whole early 3D cut, and it's shared with other games.
  await expect(cls.getByTestId('setup-section-n64').first()).toContainText('shared module')
  await expect(cls.getByTestId('setup-section-n64').first()).toContainText('stands for every Early 3D')
  // The station is set for the PS1 alone, over the class's line, which is struck through there.
  await expect(setup().getByTestId('setup-game-machine').getByTestId('setup-section-ps1')).toContainText('wins over target early3d')
  await expect(cls.locator('.su-fix.lost')).toContainText('freighter')
  const final = setup().getByTestId('setup-final')
  await expect(final.getByTestId('setup-built-from')).toHaveText('early3d + n64 + ps1')
  await expect(final.getByTestId('setup-fix-station')).toContainText('from target ps1, over target early3d')
  await expect(final.getByTestId('setup-fix-player')).toContainText('from target early3d')
  await shot('ps1-layers')
  // Each value goes to its line of Molten.
  await final.getByTestId('setup-fix-station').locator('.su-where').click()
  const src = page.getByTestId('source')
  await expect(src).toHaveAttribute('data-file', fs.realpathSync(early))
  await expect(src.locator('.cl.hit')).toContainText('fix ship(seed: 21, role: freighter).art mesh: 200')
  if (shots) await page.locator('[data-panel=Source]').screenshot({ path: path.join(shots, 'source.png') })
})

test('a fix changed for one machine is tried on a copy first, with its diff, its check and its art, then written', async () => {
  await open(early)
  await choose('ps1')
  const before = fs.readFileSync(early, 'utf8')
  const row = setup().getByTestId('setup-final').getByTestId('setup-fix-player')
  await row.getByTestId('setup-change').click()
  const edit = row.getByTestId('setup-edit')
  await expect(edit.getByTestId('setup-scope-all')).toBeChecked() // every target is the default
  await edit.getByTestId('setup-scope-machine').check()
  await expect(edit.getByTestId('scope-reach')).toHaveText('Reaches 1: PlayStation')
  // A rule the compiler holds: far away keeps no more than up close.
  await edit.getByTestId('setup-edit-far').fill('999')
  await expect(edit.getByTestId('setup-problem')).toContainText('Far away')
  await edit.getByTestId('setup-edit-far').fill('48')
  await edit.getByTestId('setup-edit-mesh').fill('180')
  await edit.getByTestId('setup-try').click()
  const pv = row.getByTestId('setup-preview')
  await expect(pv).toContainText('Adds a line to target ps1', { timeout: 20000 })
  await expect(pv.getByTestId('setup-diff').locator('.su-d.add')).toContainText('fix ship(seed: 7, role: fighter).art mesh: 180 far: 48')
  await expect(pv.getByTestId('setup-checked')).toBeVisible()
  await expect(pv.getByTestId('setup-art').getByTestId('art-turn').first()).toBeVisible()
  expect(fs.readFileSync(early, 'utf8')).toBe(before) // nothing written yet
  await pv.getByTestId('setup-diff').scrollIntoViewIfNeeded()
  await shot('ps1-preview')
  await pv.getByTestId('setup-apply').click()
  await expect.poll(() => fs.readFileSync(early, 'utf8')).toContain('target ps1 {\n  fix ship(seed: 21, role: freighter).art mesh: 200 far: 64 view: eight size: 32 colours: 15 as: station\n  fix ship(seed: 7, role: fighter).art mesh: 180 far: 48')
  // The layers read the game again: the player is now PS1's own, over the class's.
  await expect(setup().getByTestId('setup-final').getByTestId('setup-fix-player')).toContainText('from target ps1, over target early3d', { timeout: 15000 })
  await expect(page.getByTestId('source').locator('.cl.hit')).toContainText('mesh: 180 far: 48')
  // The class's line is untouched, so N64 keeps it.
  await choose('n64')
  await expect(setup().getByTestId('setup-final').getByTestId('setup-fix-player')).toContainText('mesh 240')
})

test('a scope wider than a class: a group section, the targets it reaches, and the scope remembered', async () => {
  await open(early)
  await choose('ps1')
  const row = setup().getByTestId('setup-final').getByTestId('setup-fix-player')
  await row.getByTestId('setup-change').click()
  const edit = row.getByTestId('setup-edit')
  await edit.getByTestId('setup-scope-3d').check()
  await expect(edit.getByTestId('scope-reach')).toContainText('Nintendo 64')
  await expect(edit.getByTestId('scope-reach')).not.toContainText('Game Boy')
  await edit.getByTestId('setup-scope-where').check()
  await edit.getByTestId('scope-filter').fill('bits <= 8 and height <= 240')
  await edit.getByTestId('scope-filter').press('Enter')
  await expect(edit.getByTestId('scope-reach')).toContainText('Game Boy')
  await expect(edit.getByTestId('scope-reach')).not.toContainText('PlayStation')
  await edit.getByTestId('scope-filter').fill('bogus <= 8')
  await edit.getByTestId('scope-filter').press('Enter')
  await expect(edit.getByTestId('scope-reach')).toContainText('bogus')
  await edit.getByTestId('setup-scope-3d').check()
  await edit.getByTestId('setup-edit-mesh').fill('180')
  await edit.getByTestId('setup-try').click()
  const pv = row.getByTestId('setup-preview')
  await expect(pv).toContainText('Adds a target 3d section', { timeout: 30000 })
  await expect(pv.getByTestId('setup-diff').locator('.su-d.add').first()).toContainText('target 3d {')
  await expect(pv.getByTestId('setup-covers')).toContainText('Nintendo 64')
  await shot('scope-3d-preview')
  await pv.getByRole('button', { name: 'Back' }).click()
  await row.getByRole('button', { name: 'Cancel' }).click()
  await row.getByTestId('setup-change').click()
  await expect(row.getByTestId('setup-scope-3d')).toBeChecked()
})

test('a game that writes old section names is offered a rename before a class section goes beside them', async () => {
  await open(tiles)
  await choose('ps1')
  const row = setup().getByTestId('setup-final')
  // gbc_game.mol has no early 3D fixes at all: nothing reaches PS1.
  await expect(row).toContainText('No fix lines reach PlayStation')
  await choose('nes')
  await expect(setup().getByTestId('setup-final').getByTestId('setup-built-from')).toHaveText('gbc')
  await expect(setup().getByTestId('setup-section-gbc').first()).toContainText('stands for every 8-bit tiles, 16-bit tiles machine')
  // For every 8-bit tiles machine, the old `target gbc` line changes in place.
  const player = setup().getByTestId('setup-final').getByTestId('setup-fix-player')
  await player.getByTestId('setup-change').click()
  await player.getByTestId('setup-scope-class').check()
  await player.getByTestId('setup-edit-view').selectOption('four')
  await player.getByTestId('setup-try').click()
  await expect(player.getByTestId('setup-preview')).toContainText('Changes the line in target gbc', { timeout: 20000 })
  await expect(player.getByTestId('setup-diff').locator('.su-d.del')).toContainText('view: eight size: 16 colours: 3 as: player')
  await expect(player.getByTestId('setup-diff').locator('.su-d.add')).toContainText('view: four size: 16 colours: 3 as: player')
  await player.getByRole('button', { name: 'Back' }).click()
  // For NES alone: a `target nes` section, which a file of old names can hold.
  await player.getByTestId('setup-scope-machine').check()
  await player.getByTestId('setup-try').click()
  await expect(player.getByTestId('setup-preview')).toContainText('Adds a target nes section for NES alone', { timeout: 20000 })
  await player.getByTestId('setup-apply').click()
  await expect.poll(() => fs.readFileSync(tiles, 'utf8')).toMatch(/target nes \{\n {2}fix ship\(seed: 7, role: fighter\)\.art view: four size: 16 colours: 3 as: player\n\}\n$/)
  await expect(setup().getByTestId('setup-final').getByTestId('setup-built-from')).toHaveText('gbc + nes', { timeout: 15000 })
  // GBC itself is as it was.
  await choose('gbc')
  await expect(setup().getByTestId('setup-final').getByTestId('setup-fix-player')).toContainText('view eight')
})

test('budgets are measured on request, as meters', async () => {
  test.skip(!process.env.GBDK_HOME && !fs.existsSync(path.join(process.env.HOME, '.cache', 'gbdk-4.5.0')), 'needs GBDK to build for the Game Boy Color')
  await open(tiles)
  await choose('gbc')
  const fit = setup().getByTestId('setup-final').getByTestId('setup-fit')
  await fit.getByTestId('setup-fit-check').click()
  await expect(fit.getByTestId('meter-sprites')).toContainText('of 40', { timeout: 60000 })
  await expect(fit.getByTestId('meter-rom')).toBeVisible()
  await expect(fit.getByTestId('meter-lines')).toHaveClass(/unknown/)
  await shot('gbc-budgets', fit)
})

test('targets compare side by side, with what differs marked', async () => {
  await open(early)
  await page.locator('.dtab', { hasText: /^Compare$/ }).click()
  const cmp = page.getByTestId('compare')
  for (const id of ['gbc', 'nes', 'ps1', 'n64']) await expect(cmp.getByTestId(`compare-${id}`)).toHaveAttribute('aria-pressed', 'true')
  const table = cmp.getByTestId('compare-table')
  await expect(table.locator('thead tr').first().locator('th')).toHaveCount(5, { timeout: 15000 })
  await expect(table.getByTestId('compare-row-Class').locator('td.cmp-diff')).toHaveCount(2) // PS1 and N64 differ from GBC
  await expect(table.getByTestId('compare-row-station')).toContainText('(own)') // PS1's own station
  await cmp.getByTestId('compare-gbc').click()
  await cmp.getByTestId('compare-nes').click()
  await expect(table.locator('thead tr').first().locator('th')).toHaveCount(3)
  await expect(table.getByTestId('compare-row-Class').locator('td.cmp-diff')).toHaveCount(0)
  await cmp.getByTestId('compare-only').check()
  await expect(table.getByTestId('compare-row-station')).toBeVisible()
  await expect(table.getByTestId('compare-row-Class')).toHaveCount(0)
  await shot('compare-ps1-n64', cmp)
  await cmp.getByTestId('compare-only').uncheck()
  await cmp.getByTestId('compare-gbc').click()
  await cmp.getByTestId('compare-nes').click()
  // The pictures come in once each has been on screen a moment.
  await expect.poll(() => table.locator('.cmp-art canvas').evaluateAll((cs) => cs.filter((c) => c.width !== 300).length), { timeout: 15000 }).toBe(4)
  await shot('compare-four', cmp)
})

test('the space game opens from the private repo, by layer, and nothing of it is written', async () => {
  test.skip(!process.env.KEEL_PRIVATE_DIR, 'needs the private repo')
  const game = path.join(process.env.KEEL_PRIVATE_DIR, 'games', 'space', 'src', 'game.mol')
  const before = fs.readFileSync(game, 'utf8')
  const popped = app.waitForEvent('window', { timeout: 3000 }).catch(() => null)
  await page.getByTestId('game-pick').click()
  const menu = ((await popped) ?? page).getByTestId('game-menu')
  // The private repo's examples.json lists it, and the menu reads that.
  await menu.locator('.gm-row', { hasText: /space/i }).first().click()
  await expect.poll(() => JSON.parse(fs.readFileSync(path.join(p.project, 'play.json'), 'utf8')).entry).toBe(game)
  await choose('gbc')
  await expect(setup().getByTestId('setup-final').getByTestId('setup-built-from')).toHaveText('gbc')
  await expect(setup().getByTestId('setup-final').getByTestId('setup-fix-player')).toContainText('from target gbc')
  await shot('space-gbc')
  await choose('ps1')
  await expect(setup().getByTestId('setup-game-class')).toBeVisible()
  await shot('space-ps1')
  expect(fs.readFileSync(game, 'utf8')).toBe(before)
})

test('Pipelines: every target against what each section sets, a scope picked there, and Setup taking it', async () => {
  await open(scoped)
  await page.locator('.dtab', { hasText: /^Pipelines$/ }).click()
  const pl = page.getByTestId('pipelines')
  const speed = (id) => pl.getByTestId(`pl-const SCOUT_SPEED-${id}`)
  await expect(pl.getByTestId('pl-scope-all')).toBeVisible()
  await pl.getByTestId('pl-scope-all').click()
  await expect(speed('ps1')).toHaveText('ps1', { timeout: 20000 }) // its own section wins over target 3d
  await expect(speed('n64')).toHaveText('3d')
  await expect(speed('gbc')).toHaveText('where')
  await expect(speed('snes')).toHaveText('—')
  await expect(pl.getByTestId('pl-require hud_colour-snes')).toHaveText('required')
  await expect(speed('ps1')).toHaveAttribute('title', /scope_game\.mol:71/)
  await shot('pipelines-all', pl)
  // A group: only its targets show.
  await pl.getByTestId('pl-scope-3d').click()
  await expect(pl.getByTestId('pl-reach')).toContainText('targets')
  await expect(pl.getByTestId('pl-col-ps1')).toBeVisible()
  await expect(pl.getByTestId('pl-col-gbc')).toHaveCount(0)
  // A filter on the facts.
  await pl.getByTestId('pl-filter').fill('bits <= 8 and height <= 240')
  await pl.getByTestId('pl-filter').press('Enter')
  await expect(pl.getByTestId('pl-reach')).toContainText('5 targets')
  await expect(pl.getByTestId('pl-col-gbc')).toBeVisible()
  await expect(pl.getByTestId('pl-col-ps1')).toHaveCount(0)
  await shot('pipelines-filter', pl)
  // A cell opens its line.
  await speed('gbc').click()
  await expect(page.getByTestId('source').locator('.cl.hit')).toContainText('const SCOUT_SPEED: i32 = 2')
  // molten lsp: the outline, what a name is, and a problem once the file has one.
  const src = page.getByTestId('source')
  await expect(page.getByTestId('source-outline').locator('option', { hasText: 'SCOUT_SPEED' }).first()).toBeAttached({ timeout: 15000 })
  await src.locator('[data-l="45"] > span').click({ position: { x: 60, y: 6 } })
  await expect(page.getByTestId('source-hover')).toContainText('SCOUT_SPEED')
  fs.writeFileSync(scoped, fs.readFileSync(scoped, 'utf8') + '\nconst BROKEN: i32 = nothing_here\n')
  await page.evaluate(() => window.require('electron').ipcRenderer.emit('play-list', null, {}))
  await expect(page.getByTestId('source-problems')).toContainText('nothing_here', { timeout: 15000 })
  await shot('source-lsp', page.getByTestId('source'))
  fs.writeFileSync(scoped, fs.readFileSync(scoped, 'utf8').replace('\nconst BROKEN: i32 = nothing_here\n', ''))
  // The scope goes to Setup for the next change.
  await pl.getByTestId('pl-use').click()
  await choose('gbc')
  const row = setup().getByTestId('setup-final').getByTestId('setup-fix-player')
  if (await row.count()) {
    await row.getByTestId('setup-change').click()
    await expect(row.getByTestId('setup-scope-where')).toBeChecked()
  }
})

test('Support: each piece of the game against each machine, from molten support, and a cell opens its line', async () => {
  await open(path.join(examples, 'gbc_game.mol')) // in place, beside the modules it uses: Support only reads it
  await page.locator('.dtab', { hasText: /^Support$/ }).click()
  const sg = page.getByTestId('support')
  await expect(sg.getByTestId('support-grid')).toBeVisible({ timeout: 20000 })
  const cell = sg.getByTestId('support-cell-Ship-gbc')
  await expect(cell).toHaveText('◐')
  await expect(cell).toHaveAttribute('title', /target gbc/)
  // Only what changes is on: a piece that runs as written everywhere isn't listed until it's off.
  // Off, every piece is listed; on, only those that change somewhere. The head says how many of how many.
  await sg.getByTestId('support-differ').uncheck()
  const total = Number((await sg.locator('thead .sg-piece').textContent()).match(/of (\d+)/)[1])
  await expect(sg.locator('tbody tr')).toHaveCount(total)
  await sg.getByTestId('support-differ').check()
  const listed = Number((await sg.locator('thead .sg-piece').textContent()).match(/^(\d+)/)[1])
  await expect(sg.locator('tbody tr')).toHaveCount(listed)
  expect(listed).toBeLessThanOrEqual(total)
  await shot('support-grid', sg)
  await cell.click()
  await expect(sg.getByTestId('support-why')).toContainText('Its own version')
  await expect(page.getByTestId('source').locator('.cl.hit')).toBeVisible()
})

test('the game\'s settings: deterministic and the default weight in Setup, per target in Pipelines, written into molten.json as it was laid out', async () => {
  const dir = path.join(p.dir, 'm8')
  fs.cpSync(path.join(examples, '..', 'test', 'weights', 'm8'), dir, { recursive: true })
  const file = path.join(dir, 'molten.json'), was = fs.readFileSync(file, 'utf8')
  const kept = (now) => was.split('\n').filter((l) => !/^\s*"gbc",?$|^\s*\]$|^\s*\}$/.test(l)).every((l) => now.includes(l)) // every line the owner wrote is still there
  await open(path.join(dir, 'main.mol'))
  await choose('gbc')
  const s = setup().getByTestId('setup-game-settings')
  await expect(s.getByTestId('setup-deterministic')).toBeChecked({ timeout: 15000 })
  await expect(s.getByTestId('setup-weight-core')).toHaveAttribute('aria-checked', 'true')
  // Close would leave m8's faithful pieces reading close ones (MOL0526): Molten refuses it, and the file stays.
  await s.getByTestId('setup-weight-close').click()
  await expect(s.getByTestId('settings-refused')).toContainText('MOL0526', { timeout: 15000 })
  await expect(s.getByTestId('setup-weight-core')).toHaveAttribute('aria-checked', 'true')
  expect(fs.readFileSync(file, 'utf8')).toBe(was)
  await s.getByTestId('setup-weight-faithful').click()
  await expect(s.getByTestId('setup-weight-faithful')).toHaveAttribute('aria-checked', 'true')
  await expect(s.getByTestId('settings-refused')).toHaveCount(0)
  expect(JSON.parse(fs.readFileSync(file, 'utf8')).weight).toBe('faithful')
  await s.getByTestId('setup-deterministic').uncheck()
  await expect(s).toContainText('a replay is a smoke run, not a proof')
  expect(JSON.parse(fs.readFileSync(file, 'utf8')).deterministic).toBe(false)
  expect(kept(fs.readFileSync(file, 'utf8'))).toBe(true)
  await expect(s.getByTestId('setup-target-settings')).toContainText('Not deterministic, from the game · weight faithful, from the game')
  await shot('settings-setup', s)
  // Per target: GBC's own weight goes on its entry, which becomes an object, and back to a name when cleared.
  await page.locator('.dtab', { hasText: /^Pipelines$/ }).click()
  const pl = page.getByTestId('pipelines')
  await pl.getByTestId('pl-scope-all').click() // every target, not the scope the last test left
  await expect(pl.getByTestId('pl-weight-gbc')).toBeVisible({ timeout: 20000 })
  // Extra on GBC is refused (MOL0526), and the box goes back; core is kept.
  await pl.getByTestId('pl-weight-gbc').selectOption('extra')
  await expect(pl.getByTestId('settings-refused')).toContainText('MOL0526', { timeout: 15000 })
  await expect(pl.getByTestId('settings-refused')).toContainText('Setting gbc\'s "weight": "extra" was refused')
  await expect(pl.getByTestId('pl-weight-gbc')).toHaveValue('')
  await pl.getByTestId('pl-weight-gbc').selectOption('core')
  await expect.poll(() => fs.readFileSync(file, 'utf8')).toContain('{ "target": "gbc", "weight": "core" }')
  await expect(pl.getByTestId('pl-weight-gbc')).toHaveClass(/own/)
  await expect(pl.getByTestId('pl-weight-web')).toHaveValue('')
  await pl.getByTestId('pl-det-web').selectOption('yes')
  await expect.poll(() => JSON.parse(fs.readFileSync(file, 'utf8')).targets).toContainEqual({ target: 'web', deterministic: true })
  await shot('settings-pipelines', pl)
  await pl.getByTestId('pl-weight-gbc').selectOption('')
  await expect.poll(() => fs.readFileSync(file, 'utf8')).toMatch(/^\s*"gbc"\s*$/m)
  await page.locator('.dtab', { hasText: /^Setup$/ }).click()
  await expect(setup().getByTestId('setup-target-settings')).toContainText('weight faithful, from the game')
})

test('a setting the game can\'t keep goes back, and says why: a game that reads the clock', async () => {
  const fixtures = path.join(examples, '..', 'test', 'fixtures')
  // A game whose rule reads `now`, not deterministic: turning it on would break the rule (MOL0405).
  const clock = path.join(p.dir, 'clock')
  fs.mkdirSync(clock)
  fs.copyFileSync(path.join(fixtures, 'MOL0405.override.fail', 'main.mol'), path.join(clock, 'main.mol'))
  const clockJson = path.join(clock, 'molten.json')
  fs.writeFileSync(clockJson, '{\n  "schema": "molten-project@2",\n  "name": "clock",\n  "entry": "main.mol",\n  "deterministic": false,\n  "targets": ["browser", "steam"]\n}\n')
  const clockWas = fs.readFileSync(clockJson, 'utf8')
  await open(path.join(clock, 'main.mol'))
  await choose('browser')
  const s = setup().getByTestId('setup-game-settings')
  await expect(s.getByTestId('setup-deterministic')).not.toBeChecked({ timeout: 15000 })
  await s.getByTestId('setup-deterministic').click()
  await expect(s.getByTestId('settings-refused')).toContainText('MOL0405', { timeout: 15000 })
  await expect(s.getByTestId('settings-refused')).toContainText('Setting "deterministic": true was refused, so molten.json is as it was.')
  await expect(s.getByTestId('settings-refused')).toContainText('wall clock')
  await expect(s.getByTestId('setup-deterministic')).not.toBeChecked()
  expect(fs.readFileSync(clockJson, 'utf8')).toBe(clockWas)
  await shot('settings-refused-clock', s)
})
