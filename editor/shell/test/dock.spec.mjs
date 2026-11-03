// The shell's UI suite: the eight views, the dock and the viewport process. [private]
import { expect, test } from '@playwright/test'
import { launch, newProject, quit } from './launch.mjs'

let app, page
const errors = []
const vp = (msg) => page.evaluate((m) => window.require('electron').ipcRenderer.invoke('vp', m), msg)

test.beforeAll(async () => {
  ;({ app, page } = await launch(newProject()))
  await expect(page.locator('.status')).toContainText('Viewport')
  page.on('pageerror', (e) => errors.push(e.message))
})
test.afterAll(() => quit(app))

const dragTab = async (name, x, y) => {
  const b = await page.locator('.dtab', { hasText: new RegExp(`^${name}$`) }).boundingBox()
  await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2)
  await page.mouse.down()
  await page.mouse.move(b.x + b.width / 2 + 12, b.y + b.height / 2 + 12)
  await page.mouse.move(x, y, { steps: 4 })
  await page.mouse.up()
  await page.waitForTimeout(250) // panels glide into place
}

const expected = {
  scene: ['Scene', 'Shapes', 'Viewport', 'Replay', 'Console', 'Data', 'Inspector'], flow: ['Flow', 'Code'], recipe: ['Parts', 'Model', 'This object'], targets: ['Targets', 'Setup', 'Pipelines', 'Support', 'Compare', 'Machine art', 'Source', 'What survives'],
  tests: ['Test ladder', 'Run', 'Why it failed'], agents: ['Agents', 'Work', 'Allowed'], team: ['Shared view', 'Checkpoints', 'Memory', 'Bridge'], plan: ['Plan'], work: ['Sprints', 'Branch', 'Stills'],
}

test('every view shows its panels with no errors or broken images', async () => {
  for (const [i, [v, tabs]] of Object.entries(expected).entries()) {
    await page.keyboard.press(String(i + 1))
    await expect(page.locator(`.tab[data-view=${v}]`)).toHaveAttribute('aria-selected', 'true')
    await expect(page.locator('.dtab')).toHaveText(tabs)
    expect(await page.evaluate(() => [...document.images].filter((m) => !m.naturalWidth).length)).toBe(0)
  }
  expect(errors).toEqual([])
  await page.keyboard.press('1')
})

test('links between views work', async () => {
  await page.getByRole('button', { name: 'Flow', exact: true }).click()
  await expect(page.locator('.tab[data-view=flow]')).toHaveAttribute('aria-selected', 'true')
  await page.keyboard.press('1')
})

test('a view keeps its layout', async () => {
  await page.keyboard.press('2')
  const strip = await page.locator('[data-slot=f-flow] .tabstrip').boundingBox()
  await dragTab('Code', strip.x + 200, strip.y + strip.height / 2)
  await expect(page.locator('[data-slot=f-flow] .tabstrip')).toContainText('Code')
  await page.keyboard.press('1')
  await page.keyboard.press('2')
  await expect(page.locator('[data-slot=f-flow] .tabstrip')).toContainText('Code')
  await page.keyboard.press('1')
})

test('overlay crosses the process line', async () => {
  await page.getByTestId('overlay').click()
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).overlay).toBe(true)
  await page.getByTestId('overlay').click()
})

test('tab docks beside the viewport and comes back', async () => {
  const v = await page.getByTestId('Viewport').boundingBox()
  await dragTab('Replay', v.x + v.width - 10, v.y + v.height / 2)
  const after = await page.getByTestId('Viewport').boundingBox()
  expect(after.width).toBeLessThan(v.width * 0.7)
  const g = await page.locator('[data-panel=Replay]').boundingBox()
  expect(g.x).toBeGreaterThanOrEqual(after.x + after.width)
  const strip = await page.locator('[data-slot=s-view] .tabstrip').boundingBox()
  await dragTab('Replay', strip.x + strip.width - 20, strip.y + strip.height / 2)
  await expect(page.locator('[data-slot=s-view] .tabstrip')).toContainText('Replay')
  await page.locator('.dtab', { hasText: /^Viewport$/ }).click()
})

test('tab docks to a window edge', async () => {
  const d = await page.locator('.dock').boundingBox()
  await dragTab('Scene', d.x + d.width / 2, d.y + d.height - 6)
  const s = await page.locator('[data-panel=Scene]').boundingBox()
  expect(s.width).toBeGreaterThan(d.width * 0.9)
  await dragTab('Scene', d.x + 6, d.y + d.height / 2 - 40)
  expect((await page.locator('[data-panel=Scene]').boundingBox()).height).toBeGreaterThan(d.height * 0.9)
})

test('tab tears off into a window and returns', async () => {
  const before = app.windows().length
  const float = app.waitForEvent('window')
  await page.locator('.dtab', { hasText: /^Replay$/ }).dblclick()
  const win = await float
  expect(app.windows().length).toBe(before + 1)
  await expect(win.locator('.dtab', { hasText: /^Replay$/ })).toBeVisible()
  await win.locator('.dtab', { hasText: /^Replay$/ }).dblclick()
  await expect(page.locator('[data-slot=s-view] .tabstrip')).toContainText('Replay')
})

const floatOf = async (name) => {
  const made = app.waitForEvent('window')
  await page.locator('.dtab', { hasText: new RegExp(`^${name}$`) }).dblclick()
  const win = await made
  await expect(win.locator('.dtab', { hasText: new RegExp(`^${name}$`) })).toBeVisible()
  return win
}
const placeFloat = (title) => app.evaluate(({ BrowserWindow }, t) => {
  const main = BrowserWindow.getAllWindows().find((w) => w.getTitle().includes('KEEL'))
  const f = BrowserWindow.getAllWindows().find((w) => w.getTitle() === t)
  const c = main.getContentBounds()
  f.setBounds({ x: c.x + 400, y: c.y + 120, width: 500, height: 400 })
  return { x: 400, y: 120, width: 500, height: 400 }
}, title)

test('tab locks into a floating window and splits it', async () => {
  const win = await floatOf('Scene')
  const f = await placeFloat('Scene')
  await win.waitForTimeout(200)
  await dragTab('Replay', f.x + f.width / 2, f.y + 34)
  await expect(win.locator('.tabstrip').first()).toContainText('Replay')
  await dragTab('Inspector', f.x + f.width - 40, f.y + f.height / 2 + 20)
  await expect(win.locator('.dtab', { hasText: /^Inspector$/ })).toBeVisible()
  expect(await win.locator('.pane').count()).toBe(2)
  const gone = win.waitForEvent('close')
  await win.getByRole('button', { name: 'Dock back' }).click()
  await gone
  for (const t of ['Scene', 'Replay', 'Inspector']) await expect(page.locator('.dtab', { hasText: new RegExp(`^${t}$`) })).toHaveCount(1)
})

test('viewport drags between panes and windows and keeps drawing', async () => {
  const frames = async () => (await vp({ cmd: 'stats.get' })).frame
  const s = await page.locator('[data-panel=Scene]').boundingBox()
  await page.locator('.dtab', { hasText: /^Scene$/ }).click()
  await dragTab('Viewport', s.x + s.width / 2, s.y + s.height / 2)
  await expect(page.locator('[data-panel=Viewport]')).toBeVisible()
  await page.locator('.dtab', { hasText: /^Viewport$/ }).click()
  const win = await floatOf('Viewport')
  await expect(win.getByTestId('Viewport')).toBeVisible()
  const a = await frames()
  await expect.poll(frames).toBeGreaterThan(a)
  await win.locator('.dtab', { hasText: /^Viewport$/ }).dblclick()
  await expect(page.locator('.dtab', { hasText: /^Viewport$/ })).toHaveCount(1)
  await expect(page.getByTestId('Viewport')).toBeVisible()
})

test('cursors are ours', async () => {
  const c = await page.locator('.dtab', { hasText: /^Replay$/ }).evaluate((e) => getComputedStyle(e).cursor)
  expect(c).toContain('image-set')
})

test('a drop on its own panel pulls the tab out, and the rest fill the gap', async () => {
  const dock = await page.locator('.dock').boundingBox()
  const i = await page.locator('[data-panel=Inspector]').boundingBox()
  const titles = () => app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().map((w) => w.getTitle()))
  await dragTab('Inspector', i.x + i.width / 2, i.y + i.height / 2)
  await expect.poll(titles).toContain('Inspector')
  await expect(page.locator('.dtab', { hasText: /^Inspector$/ })).toHaveCount(0)
  await page.waitForTimeout(300)
  const edge = await page.evaluate(() => Math.max(...[...document.querySelectorAll('.pane')].map((e) => e.getBoundingClientRect().right)))
  expect(edge).toBeGreaterThan(dock.x + dock.width - 2)
  await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().find((w) => w.getTitle() === 'Inspector').close())
  await expect(page.locator('.dtab', { hasText: /^Inspector$/ })).toHaveCount(1)
})

test('viewport survives a kill', async () => {
  const pid = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('vp-pid'))
  process.kill(pid, 'SIGKILL')
  await expect(page.locator('.status')).toContainText('back in', { timeout: 3000 })
})

test('every panel body fills its pane, so no style elsewhere squeezes it', async () => {
  await page.keyboard.press('1')
  const squeezed = await page.evaluate(() => [...document.querySelectorAll('.pane .pb')].filter((b) => b.offsetParent).map((b) => {
    const pane = b.closest('.pane').getBoundingClientRect(), r = b.getBoundingClientRect()
    return { pane: b.closest('.pane').dataset.slot, body: Math.round(r.width), of: Math.round(pane.width) }
  }).filter((x) => x.body < x.of - 4))
  expect(squeezed).toEqual([])
})
