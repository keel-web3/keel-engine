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
