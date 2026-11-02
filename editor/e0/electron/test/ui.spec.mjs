// The Electron arm's UI suite. Same checks as qt/test.cpp, no per-system branches. [private]
import { _electron, expect, test } from '@playwright/test'

let app, page
const vp = (msg) => page.evaluate((m) => window.require('electron').ipcRenderer.invoke('vp', m), msg)
const hull = async () => (await vp({ cmd: 'scene.get' })).objects.find((o) => o.id === 'hull')

test.beforeAll(async () => {
  app = await _electron.launch({ args: ['.'], env: { ...process.env, KEEL_E0_HIDE: '1' } })
  page = await app.firstWindow()
  await expect(page.locator('.status')).toContainText('Viewport')
})
test.afterAll(() => app.close())

test('inspector shows the selected part', async () => {
  await page.getByRole('treeitem', { name: 'Left wing' }).click()
  await expect(page.locator('.path')).toHaveText('ship(seed: 7).wing[0]')
  await page.getByRole('treeitem', { name: 'Hull' }).click()
})

test('edit, undo and redo reach the viewport', async () => {
  const x = page.getByLabel('X', { exact: true })
  await x.fill('0.61')
  await x.blur()
  await expect.poll(async () => (await hull()).x).toBeCloseTo(0.61)
  await page.getByRole('button', { name: 'Undo' }).click()
  await expect(x).toHaveValue('0.5')
  await expect.poll(async () => (await hull()).x).toBeCloseTo(0.5)
  await page.getByRole('button', { name: 'Redo' }).click()
  await expect.poll(async () => (await hull()).x).toBeCloseTo(0.61)
  await page.getByRole('button', { name: 'Undo' }).click()
})

test('tree is virtual and selects', async () => {
  const tree = page.getByTestId('Scene tree')
  expect(await tree.evaluate((e) => e.scrollHeight)).toBeGreaterThan(2000000)
  expect(await page.locator('.vslot').count()).toBeLessThan(80)
  await tree.evaluate((e) => { e.scrollTop = e.scrollHeight })
  await expect(page.getByRole('treeitem').last()).toContainText('99999')
  await tree.evaluate((e) => { e.scrollTop = 0 })
  await page.getByRole('treeitem', { name: 'Left wing' }).click()
  await expect(page.getByRole('treeitem', { name: 'Left wing' })).toHaveAttribute('aria-selected', 'true')
  await page.getByRole('treeitem', { name: 'Hull' }).click()
})

test('overlay crosses the process line', async () => {
  await page.getByTestId('overlay').click()
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).overlay).toBe(true)
  await page.getByTestId('overlay').click()
})

test('timeline scrubs', async () => {
  const box = await page.getByTestId('Timeline').boundingBox()
  await page.mouse.click(box.x + box.width / 2, box.y + 20)
  await expect(page.getByText(/^t \d/)).not.toHaveText('t 12.0')
})

test('tab moves between docks', async () => {
  await page.getByRole('tab', { name: 'Graph' }).dragTo(page.locator('[data-slot=right] .tabstrip'))
  await expect(page.locator('[data-slot=right] .tabstrip')).toContainText('Graph')
  await page.getByRole('tab', { name: 'Graph' }).dragTo(page.locator('[data-slot=bottom] .tabstrip'))
  await page.locator('[data-slot=right]').getByRole('tab', { name: 'Inspector' }).click()
})

const dragTab = async (name, x, y) => {
  const b = await page.getByRole('tab', { name }).boundingBox()
  await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2)
  await page.mouse.down()
  await page.mouse.move(b.x + b.width / 2 + 12, b.y + b.height / 2 + 12)
  await page.mouse.move(x, y, { steps: 4 })
  await page.mouse.up()
  await page.waitForTimeout(250) // panels glide into place
}

test('tab docks beside the viewport and comes back', async () => {
  const v = await page.getByTestId('Viewport').boundingBox()
  await dragTab('Graph', v.x + v.width - 10, v.y + v.height / 2)
  const after = await page.getByTestId('Viewport').boundingBox()
  expect(after.width).toBeLessThan(v.width * 0.7)
  const g = await page.locator('[data-panel=Graph]').boundingBox()
  expect(g.x).toBeGreaterThanOrEqual(after.x + after.width)
  await page.locator('[data-slot=bottom]').getByRole('tab', { name: 'Timeline' }).click()
  const strip = await page.locator('[data-slot=bottom] .tabstrip').boundingBox()
  await dragTab('Graph', strip.x + strip.width - 20, strip.y + strip.height / 2)
  await expect(page.locator('[data-slot=bottom] .tabstrip')).toContainText('Graph')
  expect((await page.getByTestId('Viewport').boundingBox()).width).toBeCloseTo(v.width, -1)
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
  await page.getByRole('tab', { name: 'Timeline' }).dblclick()
  const win = await float
  expect(app.windows().length).toBe(before + 1)
  await expect(win.getByRole('tab', { name: 'Timeline' })).toBeVisible()
  await expect(win.getByTestId('Timeline')).toBeVisible()
  await win.getByRole('tab', { name: 'Timeline' }).dblclick()
  await expect(page.locator('[data-slot=bottom] .tabstrip')).toContainText('Timeline')
})

const floatOf = async (name) => {
  const made = app.waitForEvent('window')
  await page.getByRole('tab', { name }).dblclick()
  const win = await made
  await expect(win.getByRole('tab', { name })).toBeVisible()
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
  await dragTab('Graph', f.x + f.width / 2, f.y + 34)
  await expect(win.locator('.tabstrip').first()).toContainText('Graph')
  await dragTab('Inspector', f.x + f.width - 40, f.y + f.height / 2 + 20)
  await expect(win.getByRole('tab', { name: 'Inspector' })).toBeVisible()
  expect(await win.locator('.pane').count()).toBe(2)
  const gone = win.waitForEvent('close')
  await win.getByRole('button', { name: 'Dock back' }).click()
  await gone
  for (const t of ['Scene', 'Graph', 'Inspector']) await expect(page.getByRole('tab', { name: t })).toHaveCount(1)
})

test('viewport drags between panes and windows and keeps drawing', async () => {
  const frames = async () => (await vp({ cmd: 'stats.get' })).frame
  const s = await page.locator('[data-panel=Scene]').boundingBox()
  await page.getByRole('tab', { name: 'Scene' }).click()
  await dragTab('Viewport', s.x + s.width / 2, s.y + s.height / 2)
  await expect(page.locator('[data-panel=Viewport]')).toBeVisible()
  await page.getByRole('tab', { name: 'Viewport' }).click()
  const win = await floatOf('Viewport')
  await expect(win.getByTestId('Viewport')).toBeVisible()
  const a = await frames()
  await expect.poll(frames).toBeGreaterThan(a)
  await win.getByRole('tab', { name: 'Viewport' }).dblclick()
  await expect(page.getByRole('tab', { name: 'Viewport' })).toHaveCount(1)
  await expect(page.getByTestId('Viewport')).toBeVisible()
})

test('cursors are ours', async () => {
  const c = await page.getByRole('tab', { name: 'Graph' }).evaluate((e) => getComputedStyle(e).cursor)
  expect(c).toContain('image-set')
})

test('a drop on its own panel pulls the tab out, and the rest fill the gap', async () => {
  const dock = await page.locator('.dock').boundingBox()
  const i = await page.locator('[data-panel=Inspector]').boundingBox()
  const titles = () => app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().map((w) => w.getTitle()))
  await dragTab('Inspector', i.x + i.width / 2, i.y + i.height / 2)
  await expect.poll(titles).toContain('Inspector')
  await expect(page.getByRole('tab', { name: 'Inspector' })).toHaveCount(0)
  await page.waitForTimeout(300)
  const edge = await page.evaluate(() => Math.max(...[...document.querySelectorAll('.pane')].map((e) => e.getBoundingClientRect().right)))
  expect(edge).toBeGreaterThan(dock.x + dock.width - 2)
  await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().find((w) => w.getTitle() === 'Inspector').close())
  await expect(page.getByRole('tab', { name: 'Inspector' })).toHaveCount(1)
})

test('viewport survives a kill', async () => {
  const y = page.getByLabel('Y', { exact: true })
  await y.fill('0.44')
  await y.blur()
  const pid = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('vp-pid'))
  process.kill(pid, 'SIGKILL')
  await expect(page.locator('.status')).toContainText('back in', { timeout: 3000 })
  await expect.poll(async () => (await hull()).y).toBeCloseTo(0.44)
  await page.getByRole('button', { name: 'Undo' }).click()
})
