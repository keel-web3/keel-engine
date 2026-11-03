// Projects: the start screen, examples from a manifest, New and Close, recent projects, developer mode and the Work
// view. [private]
import { test, expect } from '@playwright/test'
import { execFileSync } from 'node:child_process'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { launch, newProject, quit } from './launch.mjs'

const here = path.dirname(fileURLToPath(import.meta.url))
const examples = path.join(here, '..', '..', 'fixtures', 'examples')
const shots = process.env.KEEL_SETUP_SHOTS
const shot = async (page, name) => { if (shots) await page.screenshot({ path: path.join(shots, `${name}.png`) }) }
const saveTo = (app, dir) => app.evaluate(({ dialog }, d) => { dialog.showSaveDialog = async () => ({ canceled: false, filePath: d }) }, dir)
/** A dialog shows in the main window, or in a window of its own when it would sit over the live picture. */
const dialogOf = async (app, id) => {
  let found = null
  await expect.poll(async () => {
    for (const w of app.windows()) if (await w.getByTestId(id).count().catch(() => 0)) { found = w; return true }
    return false
  }, { timeout: 15000 }).toBe(true)
  return found
}
const answer = async (app, text) => {
  const input = (await dialogOf(app, 'dialog-input')).getByTestId('dialog-input')
  await input.fill(text)
  await input.press('Enter').catch(() => {}) // a dialog in its own window closes under the key
}

test('start from an example: a copy of its own, opened, with its title', async () => {
  const p = newProject()
  const { app, page } = await launch({ data: p.data }, { KEEL_PROJECT: '', KEEL_EXAMPLES: examples }, false)
  await expect(page.getByTestId('start')).toBeVisible()
  await expect(page.getByTestId('start-example-tiny')).toContainText('Tiny counter')
  await shot(page, 'start-screen')
  const dir = path.join(p.dir, 'my-tiny')
  await saveTo(app, dir)
  await page.getByTestId('start-from-tiny').click()
  await answer(app, 'My tiny')
  await expect(page.getByTestId('core-status')).toContainText('Core connected', { timeout: 15000 })
  await expect(page.getByTestId('start')).toHaveCount(0)
  await expect(page.getByTestId('project')).toContainText('My tiny')
  const m = JSON.parse(fs.readFileSync(path.join(dir, 'molten.json'), 'utf8'))
  expect(m.title).toBe('My tiny')
  expect(fs.readFileSync(path.join(dir, 'src', 'game.mol'), 'utf8')).toContain('module tiny.game')
  expect(fs.existsSync(path.join(examples, 'tiny', '.keel'))).toBe(false) // the example stays as it was
  expect(await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].getTitle())).toContain('My tiny')
  await quit(app)
})

test('a new project, closed, then opened again from the recent list and on the next start', async () => {
  const p = newProject()
  const { app, page } = await launch({ data: p.data }, { KEEL_PROJECT: '', KEEL_EXAMPLES: examples }, false)
  const dir = path.join(p.dir, 'space-race')
  await saveTo(app, dir)
  await page.getByTestId('start-new').click()
  await answer(app, 'Space race')
  await expect(page.getByTestId('project')).toContainText('Space race', { timeout: 15000 })
  expect(JSON.parse(fs.readFileSync(path.join(dir, 'molten.json'), 'utf8')).entry).toBe('src/game.mol')
  await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'file.close'))
  await expect(page.getByTestId('start')).toBeVisible()
  await expect(page.getByTestId('start-recent-space_race')).toContainText('Space race')
  await shot(page, 'start-recent')
  await page.getByTestId('start-recent-space_race').click()
  await expect(page.getByTestId('project')).toContainText('Space race', { timeout: 15000 })
  await quit(app)
  const back = await launch({ data: p.data }, { KEEL_PROJECT: '' })
  await expect(back.page.getByTestId('project')).toContainText('Space race')
  await quit(back.app)
})

test('a project names its game in molten.json, and Targets reads it', async () => {
  const p = newProject()
  const dir = path.join(p.dir, 'own')
  fs.cpSync(path.join(examples, 'tiny'), dir, { recursive: true })
  const { app, page } = await launch({ data: p.data, project: dir })
  const r = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('play-targets'))
  expect(fs.realpathSync(r.file)).toBe(fs.realpathSync(path.join(dir, 'src', 'game.mol')))
  expect(fs.existsSync(path.join(dir, 'play.json'))).toBe(false)
  await quit(app)
})

test('developer mode is off for a user: only their own views, and Settings turns it on', async () => {
  const p = newProject()
  const { app, page } = await launch(p, { KEEL_DEVELOPER: '' })
  await expect(page.locator('.tab[data-view=targets]')).toBeVisible()
  for (const v of ['agents', 'team', 'plan', 'work']) await expect(page.locator(`.tab[data-view=${v}]`)).toHaveCount(0)
  await expect(page.getByTestId('game-pick')).toHaveCount(0)
  await page.keyboard.press('6') // agents' key does nothing now
  await expect(page.locator('.tab[data-view=scene]')).toHaveAttribute('aria-selected', 'true')
  await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'settings'))
  const settings = await dialogOf(app, 'developer-mode')
  await settings.getByTestId('developer-mode').check()
  await settings.getByTestId('dialog-ok').click()
  await expect(page.locator('.tab[data-view=work]')).toBeVisible()
  await expect(page.getByTestId('game-pick')).toBeVisible()
  await quit(app)
  expect(JSON.parse(fs.readFileSync(path.join(p.data, 'settings.json'), 'utf8')).developer).toBe(true)
})

test('Work lists the sprint branches with their notes, checks and before and after stills', async () => {
  const p = newProject()
  const repo = path.join(p.dir, 'repo'), notes = path.join(p.dir, 'notes'), session = path.join(notes, 'local_1')
  const g = (...a) => execFileSync('git', ['-C', repo, ...a], { env: { ...process.env, GIT_AUTHOR_NAME: 't', GIT_AUTHOR_EMAIL: 't@t', GIT_COMMITTER_NAME: 't', GIT_COMMITTER_EMAIL: 't@t' } })
  fs.mkdirSync(path.join(repo, 'recipes', 'targets'), { recursive: true })
  execFileSync('git', ['init', '-q', '-b', 'main', repo])
  fs.writeFileSync(path.join(repo, 'README.md'), 'x\n')
  g('add', '.'); g('commit', '-qm', 'Start')
  g('branch', 'sprint/engine-line')
  g('checkout', '-qb', 'sprint/fog-pass')
  fs.writeFileSync(path.join(repo, 'recipes', 'targets', 'ps1.json'), JSON.stringify({ id: 'ps1', class: 'early-3d' }))
  g('add', '.'); g('commit', '-qm', 'Add fog to the early 3D class')
  fs.mkdirSync(path.join(session, 'fog-pass-stills'), { recursive: true })
  fs.writeFileSync(path.join(session, 'fog-pass.md'), '# Fog for early 3D\n\nFog on every early 3D target, with a budget check.\n\n| Check | Result |\n| --- | --- |\n| ps1 replay gate | 4953 compared, 0 different |\n')
  const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==', 'base64')
  for (const f of ['ps1-before.png', 'ps1-after.png', 'n64.png']) fs.writeFileSync(path.join(session, 'fog-pass-stills', f), png)
  const { app, page } = await launch(p, { KEEL_WORK_REPO: repo, KEEL_NOTES_DIR: notes })
  await page.locator('.tab[data-view=work]').click()
  await page.getByTestId('work-sprint/fog-pass').click()
  await expect(page.getByTestId('work-for')).toContainText('Fog for early 3D')
  await expect(page.getByTestId('work-touches')).toContainText('ps1')
  await expect(page.getByTestId('work-touches')).toContainText('early-3d')
  await expect(page.getByTestId('work-gates')).toContainText('0 different')
  await expect(page.getByTestId('work-log')).toContainText('Add fog to the early 3D class')
  await page.locator('.dtab', { hasText: /^Stills$/ }).click()
  await expect(page.getByTestId('work-pair-ps1')).toBeVisible()
  await shot(page, 'work-view')
  await quit(app)
})

// A user's own project: none of the mockup's samples, only what the project has. Samples are on for the other tests.
const user = { KEEL_PROJECT: '', KEEL_SAMPLES: '', KEEL_DEVELOPER: '', KEEL_WATCH_ON_OPEN: '0' }
const view = async (page, v) => { await page.locator(`.tab[data-view=${v}]`).click() }

test('New project is empty: no sample flow, ship, tests or data, only what the project has', async () => {
  const p = newProject()
  const { app, page } = await launch({ data: p.data }, { ...user, KEEL_EXAMPLES: examples }, false)
  await saveTo(app, path.join(p.dir, 'blank'))
  await page.getByTestId('start-new').click()
  await answer(app, 'Blank')
  await expect(page.getByTestId('project')).toContainText('Blank', { timeout: 15000 })
  await view(page, 'scene')
  // Its one kind, from its own replay, and the Inspector reads a row of it.
  await page.getByTestId('game-kind-Counter').click({ timeout: 30000 })
  await page.getByTestId('game-row-Counter-0').click()
  await expect(page.getByTestId('game-row-fields')).toContainText('steps')
  await expect(page.getByTestId('vp-poster')).toContainText('Watch its replay')
  await expect(page.getByTestId('replay-empty')).toBeVisible()
  for (const t of ['Fight over Earth', 'Situations', 'Art agent', 'drag to scrub', '4 of 8 pass']) await expect(page.locator('body')).not.toContainText(t)
  await shot(page, 'new-game-scene')
  await view(page, 'flow')
  await expect(page.locator('body')).not.toContainText('Ship.fly')
  // Flow is the game's own declarations; one opens its line in Code.
  await page.getByTestId('project-flow').locator('[data-testid$="-Counter"]').click({ timeout: 20000 })
  await expect(page.locator('[data-panel="Code"]').getByTestId('source')).toContainText('kind Counter')
  await expect(page.getByTestId('code-file-game.mol')).toBeVisible()
  await shot(page, 'new-game-flow')
  await view(page, 'recipe')
  await expect(page.locator('body')).not.toContainText('Engine pod')
  await view(page, 'tests')
  await expect(page.locator('body')).not.toContainText('dock_buys_fuel')
  await view(page, 'targets')
  await page.locator('.dtab', { hasText: /^Machine art$/ }).click()
  await expect(page.getByTestId('art-example')).toHaveCount(0)
  await expect(page.getByTestId('target-setup').getByTestId('setup-machine')).toBeVisible({ timeout: 15000 })
  await expect(page.getByTestId('setup-no-game')).toHaveCount(0) // molten new's src/game.mol is the game
  await expect(page.locator('body')).not.toContainText('Showing KEEL\'s example game')
  await shot(page, 'new-game-targets')
  await quit(app)
})

test('Open Example opens an example from its own folder, from the start screen and the File menu', async () => {
  const p = newProject()
  const mine = path.join(p.dir, 'examples')
  fs.cpSync(examples, mine, { recursive: true }) // opening one writes its .keel folder, so not in the fixture
  const { app, page } = await launch({ data: p.data }, { ...user, KEEL_EXAMPLES: mine }, false)
  await expect(page.getByTestId('start-open-tiny')).toBeVisible()
  await expect.poll(() => app.evaluate(({ Menu }) => Menu.getApplicationMenu().getMenuItemById('file.example:tiny')?.label ?? null)).toBe('Tiny counter')
  await page.getByTestId('start-open-tiny').click()
  await expect(page.getByTestId('project')).toContainText('Tiny counter', { timeout: 15000 })
  const open = JSON.parse(fs.readFileSync(path.join(p.data, 'settings.json'), 'utf8')).lastProject
  expect(fs.realpathSync(open)).toBe(fs.realpathSync(path.join(mine, 'tiny')))
  await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'file.close'))
  await expect(page.getByTestId('start')).toBeVisible()
  await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'file.example:tiny'))
  await expect(page.getByTestId('project')).toContainText('Tiny counter', { timeout: 15000 })
  await quit(app)
})

// The flight game is in the private repo's games/examples.json. Run with KEEL_PRIVATE_DIR set to a copy of it.
test('Open Example opens the flight game from the private repo, as its own project', async () => {
  test.skip(!process.env.KEEL_PRIVATE_DIR, 'needs the private repo')
  const p = newProject()
  test.setTimeout(600000) // the first build of the game for this computer
  const { app, page } = await launch({ data: p.data }, { ...user, KEEL_WATCH_ON_OPEN: '1' }, false)
  await expect(page.getByTestId('start-open-space')).toBeVisible({ timeout: 15000 })
  await shot(page, 'open-example-start')
  await page.getByTestId('start-open-space').click()
  await expect(page.getByTestId('project')).toContainText('Space', { timeout: 20000 })
  expect(fs.realpathSync(JSON.parse(fs.readFileSync(path.join(p.data, 'settings.json'), 'utf8')).lastProject)).toBe(fs.realpathSync(path.join(process.env.KEEL_PRIVATE_DIR, 'games', 'space')))
  // Scene: the game's kinds from its replay, a ship among them.
  await view(page, 'scene')
  await page.getByTestId('game-kind-Ship').click({ timeout: 60000 })
  await page.getByTestId('game-row-Ship-0').click()
  await expect(page.getByTestId('game-row-fields')).toContainText('role')
  // The viewport plays its replay once it's built.
  await expect(page.getByTestId('game-stats')).toContainText('fps', { timeout: 540000 })
  await page.waitForTimeout(3000)
  await shot(page, 'open-example-space-scene')
  // Flow and Code read its modules.
  await view(page, 'flow')
  await page.getByTestId('project-flow').locator('[data-testid$="-Ship"]').first().click({ timeout: 30000 })
  await expect(page.locator('[data-panel="Code"]').getByTestId('source')).toContainText('kind Ship')
  await shot(page, 'open-example-space-flow')
  await view(page, 'targets')
  await page.waitForTimeout(3000)
  await shot(page, 'open-example-space-targets')
  await quit(app)
})
